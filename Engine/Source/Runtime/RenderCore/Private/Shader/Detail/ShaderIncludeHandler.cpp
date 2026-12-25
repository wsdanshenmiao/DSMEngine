#include "Shader/Detail/ShaderIncludeHandler.h"

#include "ContentPaths.h"
#include "Macro.h"
#include "PlatformUtils.h"
#include "Shader/Detail/ShaderDependency.h"
#include "Utils/Utils.h"

#include <atomic>
#include <format>
#include <limits>
#include <string>
#include <system_error>

namespace DSM::ShaderCacheDetail {
    namespace {
        bool ContainsTraversalSegment(std::string_view path)
        {
            return path.find("/../") != std::string_view::npos ||
                path.ends_with("/..") ||
                path.find("/./") != std::string_view::npos ||
                path.ends_with("/.");
        }

        std::string CanonicalizeIncludePath(std::string_view requestedPath)
        {
            auto generic = std::filesystem::path{ requestedPath }.generic_string();
            const auto engineMarker = generic.rfind("/EngineShaders/");
            const auto projectMarker = generic.rfind("/GameShaders/");
            auto virtualMarker = std::string::npos;
            if (engineMarker != std::string::npos) {
                virtualMarker = engineMarker;
            }
            if (projectMarker != std::string::npos &&
                (virtualMarker == std::string::npos || projectMarker > virtualMarker)) {
                virtualMarker = projectMarker;
            }
            if (virtualMarker == std::string::npos) {
                return {};
            }
            return generic.substr(virtualMarker);
        }

        class ShaderIncludeHandler final : public IDxcIncludeHandler
        {
        public:
            ShaderIncludeHandler(
                IDxcUtils* utils,
                std::string mainVirtualPath,
                ShaderSourceSet* sources)
                : m_Utils(utils),
                  m_MainVirtualPath(std::move(mainVirtualPath)),
                  m_Sources(sources) {}

            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override
            {
                if (object == nullptr) {
                    return E_POINTER;
                }
                if (riid == __uuidof(IUnknown) || riid == __uuidof(IDxcIncludeHandler)) {
                    *object = this;
                    AddRef();
                    return S_OK;
                }
                *object = nullptr;
                return E_NOINTERFACE;
            }

            ULONG STDMETHODCALLTYPE AddRef() override
            {
                return ++m_RefCount;
            }

            ULONG STDMETHODCALLTYPE Release() override
            {
                const ULONG count = --m_RefCount;
                if (count == 0) {
                    delete this;
                }
                return count;
            }

            HRESULT STDMETHODCALLTYPE LoadSource(
                LPCWSTR fileName,
                IDxcBlob** includeSource) override
            {
                if (fileName == nullptr || includeSource == nullptr ||
                    m_Utils == nullptr || m_Sources == nullptr) {
                    return E_POINTER;
                }
                *includeSource = nullptr;

                const auto requested = Utility::WStringToUTF8(fileName);
                const auto resolved = ResolveShaderInclude(requested, m_MainVirtualPath);
                if (!resolved) {
                    DSM_CORE_ERROR("Shader include 无法解析: {} ({})",
                        requested, resolved.error());
                    return E_FAIL;
                }

                auto loaded = LoadShaderSourceFile(resolved->virtualPath);
                if (!loaded) {
                    DSM_CORE_ERROR("Shader include 读取失败: {} ({})",
                        resolved->virtualPath, loaded.error());
                    return E_FAIL;
                }
                if (loaded->bytes.empty() ||
                    loaded->bytes.size() > std::numeric_limits<UINT32>::max()) {
                    DSM_CORE_ERROR("Shader include 字节长度无效: {}",
                        resolved->virtualPath);
                    return E_FAIL;
                }

                auto added = m_Sources->AddFile(std::move(*loaded));
                if (!added) {
                    DSM_CORE_ERROR("Shader include 发生内容变化: {}",
                        added.error());
                    return E_FAIL;
                }

                RefPtr<IDxcBlobEncoding> blob{};
                const HRESULT result = m_Utils->CreateBlob(
                    (*added)->bytes.data(),
                    static_cast<UINT32>((*added)->bytes.size()),
                    DXC_CP_UTF8,
                    blob.GetAddressOf());
                if (FAILED(result)) {
                    DSM_CORE_ERROR("创建 Shader include blob 失败: {} ({})",
                        resolved->virtualPath,
                        Utility::FormatHResult(static_cast<int32_t>(result)));
                    return result;
                }
                *includeSource = blob.Detach();
                return S_OK;
            }

        private:
            std::atomic<ULONG> m_RefCount{ 1 };
            IDxcUtils* m_Utils = nullptr;
            std::string m_MainVirtualPath{};
            ShaderSourceSet* m_Sources = nullptr;
        };
    }

    bool IsAllowedShaderDependency(
        std::string_view canonicalDependencyVirtualPath,
        std::string_view canonicalMainVirtualPath) noexcept
    {
        const bool engineMain = canonicalMainVirtualPath.starts_with("/EngineShaders/");
        const bool projectMain = canonicalMainVirtualPath.starts_with("/GameShaders/");
        if (!engineMain && !projectMain) {
            return false;
        }
        if (ContainsTraversalSegment(canonicalDependencyVirtualPath) ||
            canonicalDependencyVirtualPath.find('\\') != std::string_view::npos ||
            canonicalDependencyVirtualPath.find(':') != std::string_view::npos) {
            return false;
        }
        const bool engineDependency =
            canonicalDependencyVirtualPath.starts_with("/EngineShaders/");
        const bool projectDependency =
            canonicalDependencyVirtualPath.starts_with("/GameShaders/");
        if (!engineDependency && !projectDependency) {
            return false;
        }
        return !(engineMain && projectDependency);
    }

    std::expected<ShaderResolvedInclude, std::string>
    ResolveShaderInclude(
        std::string_view requestedPath,
        std::string_view mainVirtualPath)
    {
        if (requestedPath.empty() || mainVirtualPath.empty()) {
            return std::unexpected("Shader include 或主文件路径为空");
        }

        const auto generic = std::filesystem::path{ requestedPath }.generic_string();
        if (ContainsTraversalSegment(generic)) {
            return std::unexpected(std::format(
                "Shader include 包含 . 或 .. 路径段: {}", requestedPath));
        }

        const auto virtualPath = CanonicalizeIncludePath(requestedPath);
        if (virtualPath.empty()) {
            return std::unexpected(std::format(
                "Shader include 必须使用 /EngineShaders/ 或 /GameShaders/: {}",
                requestedPath));
        }
        if (!IsAllowedShaderDependency(virtualPath, mainVirtualPath)) {
            if (mainVirtualPath.starts_with("/EngineShaders/") &&
                virtualPath.starts_with("/GameShaders/")) {
                return std::unexpected(std::format(
                    "引擎 Shader 不能 include /GameShaders/: {}", requestedPath));
            }
            return std::unexpected(std::format(
                "Shader include 虚拟根无效: {}", virtualPath));
        }

        auto resolved = ContentPaths::ResolveVirtualForRead(virtualPath);
        if (!resolved) {
            return std::unexpected(std::format(
                "Shader include 虚拟路径无法解析: {} ({})",
                virtualPath, resolved.error().message));
        }

        std::error_code error;
        if (!std::filesystem::is_regular_file(*resolved, error) || error) {
            return std::unexpected(std::format(
                "Shader include 文件不存在: {}", virtualPath));
        }
        return ShaderResolvedInclude{
            .virtualPath = virtualPath,
            .physicalPath = *resolved
        };
    }

    RefPtr<IDxcIncludeHandler> CreateShaderIncludeHandler(
        IDxcUtils* utils,
        std::string_view mainVirtualPath,
        ShaderSourceSet* sources)
    {
        auto* raw = new ShaderIncludeHandler(
            utils, std::string{mainVirtualPath}, sources);
        RefPtr<IDxcIncludeHandler> result{ raw };
        raw->Release();
        return result;
    }
}

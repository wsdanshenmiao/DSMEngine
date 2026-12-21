#include "Runtime/RenderCore/Shader/Detail/ShaderIncludeHandler.h"

#include "Runtime/Core/ContentPaths.h"
#include "Runtime/Core/Macro.h"
#include "Runtime/Graphics/D3D12/D3D12Common.h"
#include "Runtime/Core/Utils/Utils.h"

#include <atomic>
#include <format>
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
            ShaderIncludeHandler(IDxcUtils* utils, const std::filesystem::path& mainFile)
                : m_Utils(utils), m_MainFile(mainFile) {}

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

            HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR fileName, IDxcBlob** includeSource) override
            {
                if (fileName == nullptr || includeSource == nullptr || m_Utils == nullptr) {
                    return E_POINTER;
                }
                *includeSource = nullptr;

                const auto requested = Utility::WStringToUTF8(fileName);
                const auto resolved = ResolveShaderInclude(requested, m_MainFile);
                if (!resolved) {
                    DSM_CORE_ERROR("Shader include 无法解析: {} ({})",
                        requested, resolved.error());
                    return E_FAIL;
                }

                RefPtr<IDxcBlobEncoding> blob{};
                const HRESULT result = m_Utils->LoadFile(
                    resolved->c_str(), nullptr, blob.GetAddressOf());
                if (FAILED(result)) {
                    DSM_CORE_ERROR("Shader include 读取失败: {} ({})",
                        resolved->string(), GetHRErrorMessage(result));
                    return result;
                }
                *includeSource = blob.Detach();
                return S_OK;
            }

        private:
            std::atomic<ULONG> m_RefCount{ 1 };
            IDxcUtils* m_Utils = nullptr;
            std::filesystem::path m_MainFile{};
        };
    }

    std::expected<std::filesystem::path, std::string> ResolveShaderInclude(
        std::string_view requestedPath,
        const std::filesystem::path& mainFile)
    {
        if (requestedPath.empty() || mainFile.empty()) {
            return std::unexpected("Shader include 或主文件路径为空");
        }

        const auto generic = std::filesystem::path{ requestedPath }.generic_string();
        if (ContainsTraversalSegment(generic)) {
            return std::unexpected(std::format(
                "Shader include 包含 . 或 .. 路径段: {}", requestedPath));
        }

        const auto mainVirtualPath = ContentPaths::ToVirtualPath(mainFile);
        if (!mainVirtualPath || !mainVirtualPath->IsShaderPath()) {
            return std::unexpected("Shader 主文件不属于引擎或项目 shader 挂载");
        }

        const auto virtualPath = CanonicalizeIncludePath(requestedPath);
        if (virtualPath.empty()) {
            return std::unexpected(std::format(
                "Shader include 必须使用 /EngineShaders/ 或 /GameShaders/: {}",
                requestedPath));
        }

        const bool engineMain = mainVirtualPath->mount ==
            VirtualPath::s_EngineShaderMount;
        if (engineMain && virtualPath.starts_with("/GameShaders/")) {
            return std::unexpected(std::format(
                "引擎 Shader 不能 include /GameShaders/: {}", requestedPath));
        }
        if (!virtualPath.starts_with("/EngineShaders/") &&
            !virtualPath.starts_with("/GameShaders/")) {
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
        return *resolved;
    }

    RefPtr<IDxcIncludeHandler> CreateShaderIncludeHandler(
        IDxcUtils* utils,
        const std::filesystem::path& mainFile)
    {
        auto* raw = new ShaderIncludeHandler(utils, mainFile);
        RefPtr<IDxcIncludeHandler> result{ raw };
        raw->Release();
        return result;
    }
}

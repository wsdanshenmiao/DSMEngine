#include "Shader/ShaderCompiler.h"

#include "ContentPaths.h"
#include "Macro.h"
#include "Shader/Detail/ShaderIncludeHandler.h"
#include "Utils/Utils.h"
#include "PlatformUtils.h"

#include <algorithm>
#include <array>
#include <objbase.h>
#include <filesystem>
#include <format>
#include <optional>
#include <vector>

namespace DSM {
    namespace {
        std::optional<std::string> MakeDxcFailure(
            HRESULT result,
            std::string_view action)
        {
            if (SUCCEEDED(result)) {
                return std::nullopt;
            }
            return std::format(
                "{}失败: {}",
                action,
                Utility::FormatHResult(static_cast<int32_t>(result)));
        }

        std::wstring GetCompileTarget(ShaderType type, ShaderMode mode)
        {
            std::wstring target;
            switch (type) {
            case ShaderType::Vertex: target = L"vs_"; break;
            case ShaderType::Hull: target = L"hs_"; break;
            case ShaderType::Domain: target = L"ds_"; break;
            case ShaderType::Geometry: target = L"gs_"; break;
            case ShaderType::Pixel: target = L"ps_"; break;
            case ShaderType::Compute: target = L"cs_"; break;
            case ShaderType::Mesh: target = L"ms_"; break;
            case ShaderType::Amplification: target = L"as_"; break;
            case ShaderType::Library: target = L"lib_"; break;
            default: return {};
            }

            switch (mode) {
            case ShaderMode::SM_6_0: target += L"6_0"; break;
            case ShaderMode::SM_6_1: target += L"6_1"; break;
            case ShaderMode::SM_6_2: target += L"6_2"; break;
            case ShaderMode::SM_6_3: target += L"6_3"; break;
            case ShaderMode::SM_6_4: target += L"6_4"; break;
            case ShaderMode::SM_6_5: target += L"6_5"; break;
            case ShaderMode::SM_6_6: target += L"6_6"; break;
            case ShaderMode::SM_6_7: target += L"6_7"; break;
            case ShaderMode::SM_6_8: target += L"6_8"; break;
            default: return {};
            }
            return target;
        }

        ShaderCompileError MakeError(
            ShaderErrorCode code,
            const ShaderCompileDesc& desc,
            std::string diagnostic)
        {
            return ShaderCompileError{
                .code = code,
                .virtualPath = desc.fileName,
                .entryPoint = desc.enterPoint,
                .diagnostic = std::move(diagnostic)
            };
        }
    }

    ShaderCompiler::ShaderCompiler()
    {
        if (auto failure = MakeDxcFailure(
            DxcCreateInstance(CLSID_DxcUtils, IID_PPV_ARGS(m_DxcUtils.GetAddressOf())),
            "创建 DXC Utils")) {
            m_InitializationError = std::move(*failure);
            DSM_CORE_ERROR("{}", m_InitializationError);
            return;
        }
        if (auto failure = MakeDxcFailure(
            DxcCreateInstance(CLSID_DxcCompiler, IID_PPV_ARGS(m_DxcCompiler.GetAddressOf())),
            "创建 DXC Compiler")) {
            m_InitializationError = std::move(*failure);
            DSM_CORE_ERROR("{}", m_InitializationError);
        }
    }

    std::expected<ShaderByteCode, ShaderCompileError>
    ShaderCompiler::Compile(
        const ShaderCompileDesc& desc,
        const ShaderCompilerOptions& options)
    {
        if (!m_InitializationError.empty()) {
            return std::unexpected(MakeError(
                ShaderErrorCode::CompileFailed, desc, m_InitializationError));
        }

        const auto resolvedPath = ContentPaths::ResolveShader(desc.fileName);
        if (resolvedPath.empty() || !std::filesystem::is_regular_file(resolvedPath)) {
            return std::unexpected(MakeError(
                ShaderErrorCode::SourceNotFound, desc,
                "Shader 主文件不存在: " + resolvedPath.string()));
        }

        const auto target = GetCompileTarget(desc.type, desc.mode);
        if (target.empty()) {
            return std::unexpected(MakeError(
                ShaderErrorCode::InvalidDesc, desc, "无效的 ShaderType 或 ShaderMode"));
        }

        std::vector<const wchar_t*> arguments{};
        if (options.warningsAsErrors) {
            arguments.push_back(L"-WX");
        }
        if (options.strictMode) {
            arguments.push_back(L"-Ges");
        }
        if (options.debugInfo) {
            arguments.push_back(L"-Zi");
            arguments.push_back(L"-Qembed_debug");
        }
        if (!options.optimize) {
            arguments.push_back(L"-Od");
        }

        std::vector<DxcDefine> defines{};
        defines.reserve(desc.defines.GetDefines().size());
        for (const auto& [name, value] : desc.defines.GetDefines()) {
            defines.push_back(DxcDefine{
                .Name = name.c_str(),
                .Value = value.empty() ? nullptr : value.c_str()
            });
        }

        const std::wstring fileName = resolvedPath.wstring();
        const std::wstring entryPoint = Utility::UTF8ToWString(desc.enterPoint);

        RefPtr<IDxcCompilerArgs> compilerArgs{};
        if (auto failure = MakeDxcFailure(m_DxcUtils->BuildArguments(
                fileName.c_str(),
                entryPoint.empty() ? nullptr : entryPoint.c_str(),
                target.c_str(),
                arguments.empty() ? nullptr : arguments.data(),
                static_cast<uint32_t>(arguments.size()),
                defines.empty() ? nullptr : defines.data(),
                static_cast<uint32_t>(defines.size()),
                compilerArgs.GetAddressOf()), "构建 DXC 参数")) {
            DSM_CORE_ERROR("{}", *failure);
            return std::unexpected(MakeError(
                ShaderErrorCode::CompileFailed, desc, std::move(*failure)));
        }

        RefPtr<IDxcBlobEncoding> sourceEncoding{};
        if (auto failure = MakeDxcFailure(
                m_DxcUtils->LoadFile(fileName.c_str(), nullptr, sourceEncoding.GetAddressOf()),
                "读取 Shader 主文件")) {
            DSM_CORE_ERROR("{}", *failure);
            return std::unexpected(MakeError(
                ShaderErrorCode::SourceNotFound, desc, std::move(*failure)));
        }
        if (sourceEncoding == nullptr) {
            return std::unexpected(MakeError(
                ShaderErrorCode::SourceNotFound, desc, "DXC 返回空源文件"));
        }

        DxcBuffer sourceBuffer{};
        sourceBuffer.Ptr = sourceEncoding->GetBufferPointer();
        sourceBuffer.Size = sourceEncoding->GetBufferSize();
        sourceBuffer.Encoding = DXC_CP_UTF8;

        auto includeHandler = ShaderCacheDetail::CreateShaderIncludeHandler(
            m_DxcUtils.Get(), resolvedPath);
        RefPtr<IDxcResult> result{};
        if (auto failure = MakeDxcFailure(m_DxcCompiler->Compile(
                &sourceBuffer,
                compilerArgs->GetArguments(),
                compilerArgs->GetCount(),
                includeHandler.Get(),
                IID_PPV_ARGS(result.GetAddressOf())), "提交 DXC 编译")) {
            DSM_CORE_ERROR("{}", *failure);
            return std::unexpected(MakeError(
                ShaderErrorCode::CompileFailed, desc, std::move(*failure)));
        }
        if (result == nullptr) {
            return std::unexpected(MakeError(
                ShaderErrorCode::CompileFailed, desc, "DXC 返回空结果"));
        }

        RefPtr<IDxcBlobUtf8> errors{};
        if (auto failure = MakeDxcFailure(
                result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(errors.GetAddressOf()), nullptr),
                "读取 DXC 诊断")) {
            DSM_CORE_ERROR("{}", *failure);
            return std::unexpected(MakeError(
                ShaderErrorCode::CompileFailed, desc, std::move(*failure)));
        }
        std::string diagnostic =
            errors != nullptr ? std::string{ errors->GetStringPointer(), errors->GetStringLength() } : std::string{};

        HRESULT compileStatus = E_FAIL;
        if (auto failure = MakeDxcFailure(
                result->GetStatus(&compileStatus), "读取 DXC 编译状态")) {
            DSM_CORE_ERROR("{}", *failure);
            return std::unexpected(MakeError(
                ShaderErrorCode::CompileFailed, desc, std::move(*failure)));
        }
        if (FAILED(compileStatus)) {
            if (diagnostic.empty()) {
                diagnostic = Utility::FormatHResult(static_cast<int32_t>(compileStatus));
            }
            return std::unexpected(MakeError(
                ShaderErrorCode::CompileFailed, desc, std::move(diagnostic)));
        }

        RefPtr<IDxcBlob> byteCode{};
        RefPtr<IDxcBlobUtf16> shaderName{};
        if (auto failure = MakeDxcFailure(
                result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(byteCode.GetAddressOf()), shaderName.GetAddressOf()),
                "读取 DXC 字节码")) {
            DSM_CORE_ERROR("{}", *failure);
            return std::unexpected(MakeError(
                ShaderErrorCode::CompileFailed, desc, std::move(*failure)));
        }
        if (byteCode == nullptr || byteCode->GetBufferSize() == 0) {
            return std::unexpected(MakeError(
                ShaderErrorCode::CompileFailed, desc, "DXC 编译结果为空"));
        }

        const auto* begin = static_cast<const uint8_t*>(byteCode->GetBufferPointer());
        std::vector<uint8_t> bytes{ begin, begin + byteCode->GetBufferSize() };
        return ShaderByteCode{ desc, std::move(bytes) };
    }

    std::string ShaderCompiler::GetVersion() const
    {
        RefPtr<IDxcVersionInfo> versionInfo{};
        if (m_DxcCompiler == nullptr ||
            FAILED(m_DxcCompiler->QueryInterface(IID_PPV_ARGS(versionInfo.GetAddressOf())))) {
            return "unknown";
        }

        UINT major = 0;
        UINT minor = 0;
        if (FAILED(versionInfo->GetVersion(&major, &minor))) {
            return "unknown";
        }

        RefPtr<IDxcVersionInfo2> versionInfo2{};
        if (SUCCEEDED(versionInfo->QueryInterface(IID_PPV_ARGS(versionInfo2.GetAddressOf())))) {
            UINT32 commitCount = 0;
            char* commitHash = nullptr;
            const HRESULT commitResult =
                versionInfo2->GetCommitInfo(&commitCount, &commitHash);
            if (SUCCEEDED(commitResult) && commitHash != nullptr) {
                std::string version = std::format(
                    "{}.{}+{}.{}", major, minor, commitCount, commitHash);
                CoTaskMemFree(commitHash);
                return version;
            }
            if (commitHash != nullptr) {
                CoTaskMemFree(commitHash);
            }
        }
        return std::format("{}.{}", major, minor);
    }

    ShaderCompilerOptions ShaderCompiler::GetDefaultOptions() noexcept
    {
#if defined(NDEBUG)
        return ShaderCompilerOptions{
            .debugInfo = false,
            .optimize = true,
            .warningsAsErrors = true,
            .strictMode = true
        };
#else
        return ShaderCompilerOptions{
            .debugInfo = true,
            .optimize = false,
            .warningsAsErrors = true,
            .strictMode = true
        };
#endif
    }
}

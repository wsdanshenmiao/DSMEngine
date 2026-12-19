#include "UpscalerContext.h"

#if DSM_ENABLE_STREAMLINE

#include "Runtime/Core/Macro.h"
#include "Runtime/Graphics/CommandList.h"
#include "Runtime/Graphics/Texture.h"

#include <d3d12.h>
#include <dxgi1_6.h>
#include <sl.h>
#include <sl_dlss.h>
#include <sl_pcl.h>
#include <sl_version.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <string_view>

namespace DSM {
    namespace {
        sl::DLSSMode ToStreamlineMode(UpscalerMode mode)
        {
            switch (mode) {
            case UpscalerMode::DlssQuality:
                return sl::DLSSMode::eMaxQuality;
            case UpscalerMode::DlssBalanced:
                return sl::DLSSMode::eBalanced;
            case UpscalerMode::DlssPerformance:
                return sl::DLSSMode::eMaxPerformance;
            case UpscalerMode::DlssUltraPerformance:
                return sl::DLSSMode::eUltraPerformance;
            case UpscalerMode::Dlaa:
                return sl::DLSSMode::eDLAA;
            case UpscalerMode::Taa:
            default:
                return sl::DLSSMode::eOff;
            }
        }

        sl::float4x4 ToStreamlineMatrix(const Math::Matrix4& value)
        {
            sl::float4x4 result{};
            for (uint32_t row = 0; row < 4; ++row) {
                result.row[row] = {
                    value.Get(row, 0), value.Get(row, 1),
                    value.Get(row, 2), value.Get(row, 3)};
            }
            return result;
        }

        std::string NormalizeProjectId(std::string projectId)
        {
            const auto isSpace = [](unsigned char ch) {
                return std::isspace(ch) != 0;
            };
            const auto first = std::find_if_not(projectId.begin(), projectId.end(), isSpace);
            const auto last = std::find_if_not(projectId.rbegin(), projectId.rend(), isSpace).base();
            if (first >= last) {
                return {};
            }

            std::string normalized{first, last};
            if (normalized.size() == 38 && normalized.front() == '{' && normalized.back() == '}') {
                normalized = normalized.substr(1, 36);
            }
            if (normalized.size() != 36) {
                return {};
            }

            const auto isHex = [](unsigned char ch) {
                return std::isxdigit(ch) != 0;
            };
            for (size_t index = 0; index < normalized.size(); ++index) {
                const bool expectHyphen =
                    index == 8 || index == 13 || index == 18 || index == 23;
                const char ch = normalized[index];
                if ((expectHyphen && ch != '-') ||
                    (!expectHyphen && !isHex(static_cast<unsigned char>(ch)))) {
                    return {};
                }
            }
            return normalized;
        }

        void LogStreamlineMessage(sl::LogType type, const char* message)
        {
            const char* text = message != nullptr ? message : "";
            switch (type) {
            case sl::LogType::eError:
                DSM_CORE_ERROR("[Streamline] {}", text);
                break;
            case sl::LogType::eWarn:
                DSM_CORE_WARN("[Streamline] {}", text);
                break;
            default:
                DSM_CORE_INFO("[Streamline] {}", text);
                break;
            }
        }

    }

    struct UpscalerContext::Impl
    {
        IMessageCallback* callback = nullptr;
        std::string lastError{};
        sl::FrameToken* frameToken = nullptr;
        uint32_t frameIndex = UINT32_MAX;
        sl::ViewportHandle viewport{0};
        uint32_t applicationId = 0;
        std::string projectId{};
        std::string engineVersion{};
        bool initialized = false;
        bool deviceSet = false;
        bool dlssSupported = false;
        bool resetHistory = true;
        bool outOfVramWarned = false;
        UpscalerMode loggedMode = UpscalerMode::Taa;
        RenderExtent loggedRenderExtent{};
        RenderExtent loggedOutputExtent{};
        bool hasEvaluationLog = false;
    };

    UpscalerContext& UpscalerContext::Get()
    {
        static UpscalerContext context{};
        return context;
    }

    UpscalerContext::UpscalerContext()
        : m_Impl(std::make_unique<Impl>())
    {
    }

    UpscalerContext::~UpscalerContext()
    {
        Shutdown();
    }

    bool UpscalerContext::Initialize(
        uint32_t applicationId,
        const std::string& projectId,
        const std::string& engineVersion,
        bool enableDebugLog,
        IMessageCallback* callback)
    {
        if (m_Impl->initialized) {
            return true;
        }

        m_Impl->callback = callback;
        m_Impl->applicationId = applicationId;
        m_Impl->projectId = NormalizeProjectId(projectId);
        if (!projectId.empty() && m_Impl->projectId.empty()) {
            DSM_CORE_WARN(
                "Streamline projectId 格式无效，将按未配置处理：{}",
                projectId);
        }
        if (applicationId == 0 && m_Impl->projectId.empty()) {
            DSM_CORE_WARN(
                "Streamline applicationId=0 且没有有效 projectId，"
                "NGX DLSS Feature 可能无法通过支持检查");
        }
        m_Impl->engineVersion = engineVersion;

        sl::Feature features[] = {
            sl::kFeatureDLSS,
            sl::kFeaturePCL};
        sl::Preferences preferences{};
        preferences.applicationId = applicationId;
        preferences.engine = sl::EngineType::eCustom;
        preferences.engineVersion = m_Impl->engineVersion.c_str();
        preferences.projectId = m_Impl->projectId.empty()
            ? nullptr : m_Impl->projectId.c_str();
        preferences.renderAPI = sl::RenderAPI::eD3D12;
        preferences.featuresToLoad = features;
        preferences.numFeaturesToLoad = uint32_t(std::size(features));
        preferences.logMessageCallback = &LogStreamlineMessage;
        preferences.logLevel = enableDebugLog
            ? sl::LogLevel::eDefault : sl::LogLevel::eOff;
        preferences.flags = sl::PreferenceFlags::eUseFrameBasedResourceTagging;

        const sl::Result result = slInit(preferences);
        if (result != sl::Result::eOk) {
            m_Impl->lastError = std::format("slInit 失败，错误码 {}", int32_t(result));
            DSM_CORE_WARN("Streamline 不可用，DLSS 将回退到 TAA：{}", m_Impl->lastError);
            return false;
        }

        m_Impl->initialized = true;
        m_Impl->lastError.clear();
        DSM_CORE_INFO(
            "Streamline SDK {}.{}.{} 初始化成功，applicationId={}，"
            "engine=Custom，engineVersion={}，projectId={}",
            SL_VERSION_MAJOR,
            SL_VERSION_MINOR,
            SL_VERSION_PATCH,
            applicationId,
            m_Impl->engineVersion,
            m_Impl->projectId.empty() ? "<none>" : m_Impl->projectId);
        return true;
    }

    void UpscalerContext::Shutdown()
    {
        if (!m_Impl->initialized) {
            return;
        }
        slSetFeatureLoaded(sl::kFeatureDLSS, false);
        slSetFeatureLoaded(sl::kFeaturePCL, false);
        slShutdown();
        m_Impl->initialized = false;
        m_Impl->deviceSet = false;
        m_Impl->dlssSupported = false;
        m_Impl->frameToken = nullptr;
        m_Impl->frameIndex = UINT32_MAX;
    }

    bool UpscalerContext::BeginFrame(uint32_t frameIndex)
    {
        if (!m_Impl->initialized || !m_Impl->deviceSet) {
            return false;
        }
        const uint32_t tokenIndex = frameIndex;
        const sl::Result result = slGetNewFrameToken(m_Impl->frameToken, &tokenIndex);
        if (result != sl::Result::eOk || m_Impl->frameToken == nullptr) {
            m_Impl->lastError = std::format(
                "slGetNewFrameToken 失败，错误码 {}", int32_t(result));
            return false;
        }
        m_Impl->frameIndex = frameIndex;
        return true;
    }

    bool UpscalerContext::SetDevice(void* d3dDevice)
    {
        if (!m_Impl->initialized || d3dDevice == nullptr) {
            return false;
        }

        const sl::Result result = slSetD3DDevice(d3dDevice);
        if (result != sl::Result::eOk) {
            m_Impl->lastError = std::format(
                "slSetD3DDevice 失败，错误码 {}", int32_t(result));
            DSM_CORE_WARN("Streamline 设备绑定失败，DLSS 将回退到 TAA：{}",
                m_Impl->lastError);
            return false;
        }
        m_Impl->deviceSet = true;

        auto* device = static_cast<ID3D12Device*>(d3dDevice);
        IDXGIDevice* dxgiDevice = nullptr;
        IDXGIAdapter* adapter = nullptr;
        DXGI_ADAPTER_DESC adapterDesc{};
        sl::AdapterInfo adapterInfo{};
        if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&dxgiDevice))) &&
            SUCCEEDED(dxgiDevice->GetAdapter(&adapter)) &&
            SUCCEEDED(adapter->GetDesc(&adapterDesc))) {
            adapterInfo.deviceLUID = reinterpret_cast<uint8_t*>(&adapterDesc.AdapterLuid);
            adapterInfo.deviceLUIDSizeInBytes = sizeof(LUID);
        }

        bool featureLoaded = false;
        const sl::Result supportResult = slIsFeatureSupported(sl::kFeatureDLSS, adapterInfo);
        const sl::Result loadedResult = slIsFeatureLoaded(sl::kFeatureDLSS, featureLoaded);
        m_Impl->dlssSupported =
            supportResult == sl::Result::eOk &&
            loadedResult == sl::Result::eOk &&
            featureLoaded;

        if (adapter != nullptr) {
            adapter->Release();
        }
        if (dxgiDevice != nullptr) {
            dxgiDevice->Release();
        }

        if (!m_Impl->dlssSupported) {
            m_Impl->lastError = std::format(
                "DLSS 不可用，support={} loaded={}",
                int32_t(supportResult), int32_t(loadedResult));
            DSM_CORE_WARN("Streamline DLSS 不可用，将回退到 TAA：{}", m_Impl->lastError);
            return false;
        }

        m_Impl->lastError.clear();
        DSM_CORE_INFO("Streamline DLSS Feature 已加载");
        return true;
    }

    bool UpscalerContext::UpgradeInterface(void** interfacePointer)
    {
        if (!m_Impl->initialized || interfacePointer == nullptr || *interfacePointer == nullptr) {
            return false;
        }
        return slUpgradeInterface(interfacePointer) == sl::Result::eOk;
    }

    bool UpscalerContext::IsInitialized() const noexcept
    {
        return m_Impl->initialized;
    }

    bool UpscalerContext::IsDlssSupported() const noexcept
    {
        return m_Impl->initialized && m_Impl->deviceSet && m_Impl->dlssSupported;
    }

    const std::string& UpscalerContext::GetLastError() const noexcept
    {
        return m_Impl->lastError;
    }

    bool UpscalerContext::GetRenderExtent(
        UpscalerMode mode,
        uint32_t outputWidth,
        uint32_t outputHeight,
        RenderExtent& extent)
    {
        outputWidth = std::max(outputWidth, 1u);
        outputHeight = std::max(outputHeight, 1u);
        extent = {outputWidth, outputHeight};
        if (mode == UpscalerMode::Taa) {
            return true;
        }
        if (!IsDlssSupported()) {
            return false;
        }

        sl::DLSSOptions options{};
        options.mode = ToStreamlineMode(mode);
        options.outputWidth = outputWidth;
        options.outputHeight = outputHeight;
        options.colorBuffersHDR = sl::Boolean::eTrue;
        options.alphaUpscalingEnabled = sl::Boolean::eFalse;
        options.qualityPreset = sl::DLSSPreset::ePresetK;
        options.balancedPreset = sl::DLSSPreset::ePresetK;
        options.performancePreset = sl::DLSSPreset::ePresetM;
        options.ultraPerformancePreset = sl::DLSSPreset::ePresetL;
        options.dlaaPreset = sl::DLSSPreset::ePresetK;

        sl::DLSSOptimalSettings settings{};
        const sl::Result result = slDLSSGetOptimalSettings(options, settings);
        if (result != sl::Result::eOk ||
            settings.optimalRenderWidth == 0 ||
            settings.optimalRenderHeight == 0) {
            m_Impl->lastError = std::format(
                "slDLSSGetOptimalSettings 失败，错误码 {}", int32_t(result));
            return false;
        }
        extent = {settings.optimalRenderWidth, settings.optimalRenderHeight};
        return true;
    }

    bool UpscalerContext::Evaluate(const UpscalerEvaluateDesc& desc)
    {
        if (!IsDlssSupported() || m_Impl->frameToken == nullptr ||
            desc.commandList == nullptr || desc.color == nullptr ||
            desc.depth == nullptr || desc.motionVectors == nullptr ||
            desc.output == nullptr) {
            return false;
        }

        auto* nativeList = static_cast<ID3D12GraphicsCommandList*>(
            desc.commandList->GetNativeObject(ObjectTypes::D3D12_GraphicsCommandList));
        if (nativeList == nullptr) {
            return false;
        }

        auto native = [](ITexture* texture) {
            return static_cast<ID3D12Resource*>(
                texture->GetNativeObject(ObjectTypes::D3D12_Resource));
        };
        const auto* colorResource = native(desc.color);
        const auto* depthResource = native(desc.depth);
        const auto* motionResource = native(desc.motionVectors);
        const auto* outputResource = native(desc.output);
        if (colorResource == nullptr || depthResource == nullptr ||
            motionResource == nullptr || outputResource == nullptr) {
            return false;
        }

        constexpr D3D12_RESOURCE_STATES shaderResourceState =
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE |
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        sl::Resource color{
            sl::ResourceType::eTex2d,
            const_cast<ID3D12Resource*>(colorResource),
            shaderResourceState};
        sl::Resource depth{
            sl::ResourceType::eTex2d,
            const_cast<ID3D12Resource*>(depthResource),
            shaderResourceState};
        sl::Resource motion{
            sl::ResourceType::eTex2d,
            const_cast<ID3D12Resource*>(motionResource),
            shaderResourceState};
        sl::Resource output{
            sl::ResourceType::eTex2d,
            const_cast<ID3D12Resource*>(outputResource),
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS};

        sl::Extent renderExtent{
            0, 0, desc.renderExtent.width, desc.renderExtent.height};
        sl::Extent outputExtent{
            0, 0, desc.outputExtent.width, desc.outputExtent.height};
        sl::ResourceTag tags[] = {
            {&color, sl::kBufferTypeScalingInputColor, sl::ResourceLifecycle::eValidUntilEvaluate, &renderExtent},
            {&output, sl::kBufferTypeScalingOutputColor, sl::ResourceLifecycle::eValidUntilEvaluate, &outputExtent},
            {&depth, sl::kBufferTypeDepth, sl::ResourceLifecycle::eValidUntilEvaluate, &renderExtent},
            {&motion, sl::kBufferTypeMotionVectors, sl::ResourceLifecycle::eValidUntilEvaluate, &renderExtent}};
        auto* commandBuffer = reinterpret_cast<sl::CommandBuffer*>(nativeList);
        sl::Result result = slSetTagForFrame(
            *m_Impl->frameToken, m_Impl->viewport, tags, uint32_t(std::size(tags)), commandBuffer);
        if (result != sl::Result::eOk) {
            m_Impl->lastError = std::format(
                "slSetTagForFrame 失败，错误码 {}", int32_t(result));
            return false;
        }

        sl::Constants constants{};
        constants.cameraViewToClip = ToStreamlineMatrix(desc.projection);
        constants.clipToCameraView = ToStreamlineMatrix(Math::Matrix4::Inverse(desc.projection));
        const auto currentToPrevious =
            Math::Matrix4::Inverse(desc.currentViewProjection) * desc.previousViewProjection;
        constants.clipToPrevClip = ToStreamlineMatrix(currentToPrevious);
        constants.prevClipToClip = ToStreamlineMatrix(Math::Matrix4::Inverse(currentToPrevious));
        constants.jitterOffset = {
            float(desc.jitterPixels.Get(0)), -float(desc.jitterPixels.Get(1))};
        constants.mvecScale = {1.0f, 1.0f};
        constants.cameraPinholeOffset = {0.0f, 0.0f};
        constants.cameraPos = {
            float(desc.cameraPosition.Get(0)),
            float(desc.cameraPosition.Get(1)),
            float(desc.cameraPosition.Get(2))};
        constants.cameraUp = {
            float(desc.cameraUp.Get(0)),
            float(desc.cameraUp.Get(1)),
            float(desc.cameraUp.Get(2))};
        constants.cameraRight = {
            float(desc.cameraRight.Get(0)),
            float(desc.cameraRight.Get(1)),
            float(desc.cameraRight.Get(2))};
        constants.cameraFwd = {
            float(desc.cameraForward.Get(0)),
            float(desc.cameraForward.Get(1)),
            float(desc.cameraForward.Get(2))};
        constants.cameraNear = desc.cameraNear;
        constants.cameraFar = desc.cameraFar;
        constants.cameraFOV = desc.cameraFovY;
        constants.cameraAspectRatio = desc.cameraAspectRatio;
        constants.depthInverted = desc.reversedZ ? sl::Boolean::eTrue : sl::Boolean::eFalse;
        constants.cameraMotionIncluded = sl::Boolean::eTrue;
        constants.motionVectors3D = sl::Boolean::eFalse;
        constants.reset = (m_Impl->resetHistory || desc.resetHistory)
            ? sl::Boolean::eTrue : sl::Boolean::eFalse;
        constants.motionVectorsJittered = sl::Boolean::eFalse;

        result = slSetConstants(constants, *m_Impl->frameToken, m_Impl->viewport);
        if (result != sl::Result::eOk) {
            m_Impl->lastError = std::format(
                "slSetConstants 失败，错误码 {}", int32_t(result));
            return false;
        }

        sl::DLSSOptions options{};
        options.mode = ToStreamlineMode(desc.mode);
        options.outputWidth = desc.outputExtent.width;
        options.outputHeight = desc.outputExtent.height;
        options.colorBuffersHDR = sl::Boolean::eTrue;
        options.alphaUpscalingEnabled = sl::Boolean::eFalse;
        options.qualityPreset = sl::DLSSPreset::ePresetK;
        options.balancedPreset = sl::DLSSPreset::ePresetK;
        options.performancePreset = sl::DLSSPreset::ePresetM;
        options.ultraPerformancePreset = sl::DLSSPreset::ePresetL;
        options.dlaaPreset = sl::DLSSPreset::ePresetK;
        result = slDLSSSetOptions(m_Impl->viewport, options);
        if (result != sl::Result::eOk) {
            m_Impl->lastError = std::format(
                "slDLSSSetOptions 失败，错误码 {}", int32_t(result));
            return false;
        }

        // RenderGraph 会在批次结束时合并 barrier；Streamline 内部命令要求进入前资源已处于标签状态。
        desc.commandList->CommitBarriers();
        const sl::BaseStructure* evaluateInputs[] = {&m_Impl->viewport};
        result = slEvaluateFeature(
            sl::kFeatureDLSS,
            *m_Impl->frameToken,
            evaluateInputs,
            uint32_t(std::size(evaluateInputs)),
            commandBuffer);
        if (result != sl::Result::eOk && result != sl::Result::eWarnOutOfVRAM) {
            m_Impl->lastError = std::format(
                "slEvaluateFeature(DLSS) 失败，错误码 {}", int32_t(result));
            DSM_CORE_WARN("{}", m_Impl->lastError);
            m_Impl->dlssSupported = false;
            return false;
        }
        if (result == sl::Result::eWarnOutOfVRAM) {
            if (!m_Impl->outOfVramWarned) {
                DSM_CORE_WARN("DLSS 显存预算告警，继续保持 DLSS 活动；可能出现卡顿");
                m_Impl->outOfVramWarned = true;
            }
        }
        else {
            m_Impl->outOfVramWarned = false;
        }

        m_Impl->resetHistory = false;
        if (!m_Impl->hasEvaluationLog ||
            m_Impl->loggedMode != desc.mode ||
            m_Impl->loggedRenderExtent.width != desc.renderExtent.width ||
            m_Impl->loggedRenderExtent.height != desc.renderExtent.height ||
            m_Impl->loggedOutputExtent.width != desc.outputExtent.width ||
            m_Impl->loggedOutputExtent.height != desc.outputExtent.height) {
            DSM_CORE_INFO("{} 生效：渲染 {}x{} -> 输出 {}x{}",
                ToString(desc.mode),
                desc.renderExtent.width, desc.renderExtent.height,
                desc.outputExtent.width, desc.outputExtent.height);
            m_Impl->loggedMode = desc.mode;
            m_Impl->loggedRenderExtent = desc.renderExtent;
            m_Impl->loggedOutputExtent = desc.outputExtent;
            m_Impl->hasEvaluationLog = true;
        }
        desc.commandList->ClearState();
        return true;
    }

    void UpscalerContext::ResetHistory()
    {
        m_Impl->resetHistory = true;
    }

    void UpscalerContext::ReleaseResources()
    {
        if (m_Impl->initialized && m_Impl->deviceSet) {
            slFreeResources(sl::kFeatureDLSS, m_Impl->viewport);
        }
    }
}

#else

#include <algorithm>
#include <string>

namespace DSM {
    struct UpscalerContext::Impl
    {
        std::string lastError = "Streamline support is disabled in this build";
    };

    UpscalerContext& UpscalerContext::Get()
    {
        static UpscalerContext context{};
        return context;
    }

    UpscalerContext::UpscalerContext()
        : m_Impl(std::make_unique<Impl>())
    {
    }

    UpscalerContext::~UpscalerContext() = default;

    bool UpscalerContext::Initialize(
        uint32_t,
        const std::string&,
        const std::string&,
        bool,
        IMessageCallback*)
    {
        return false;
    }

    void UpscalerContext::Shutdown()
    {
    }

    bool UpscalerContext::BeginFrame(uint32_t)
    {
        return false;
    }

    bool UpscalerContext::SetDevice(void*)
    {
        return false;
    }

    bool UpscalerContext::UpgradeInterface(void**)
    {
        return false;
    }

    bool UpscalerContext::IsInitialized() const noexcept
    {
        return false;
    }

    bool UpscalerContext::IsDlssSupported() const noexcept
    {
        return false;
    }

    const std::string& UpscalerContext::GetLastError() const noexcept
    {
        return m_Impl->lastError;
    }

    bool UpscalerContext::GetRenderExtent(
        UpscalerMode mode,
        uint32_t outputWidth,
        uint32_t outputHeight,
        RenderExtent& extent)
    {
        extent = {
            std::max(outputWidth, 1u),
            std::max(outputHeight, 1u)};
        return mode == UpscalerMode::Taa;
    }

    bool UpscalerContext::Evaluate(const UpscalerEvaluateDesc&)
    {
        return false;
    }

    void UpscalerContext::ResetHistory()
    {
    }

    void UpscalerContext::ReleaseResources()
    {
    }
}

#endif

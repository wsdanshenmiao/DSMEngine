#include "Upscaler/UpscalerContext.h"

#if DSM_ENABLE_STREAMLINE

#include "Macro.h"
#include "CommandList.h"
#include "Texture.h"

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
#include <utility>

namespace DSM {
    namespace {
        // NGX 在极小输出下仍可能通过最优尺寸查询，却在首帧 Evaluate 失败。
        constexpr uint32_t kMinimumDlssOutputWidth = 64;
        constexpr uint32_t kMinimumDlssOutputHeight = 36;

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

        sl::DLSSOptions BuildDlssOptions(
            UpscalerMode mode,
            uint32_t outputWidth,
            uint32_t outputHeight)
        {
            sl::DLSSOptions options{};
            options.mode = ToStreamlineMode(mode);
            options.outputWidth = outputWidth;
            options.outputHeight = outputHeight;
            options.colorBuffersHDR = sl::Boolean::eTrue;
            options.alphaUpscalingEnabled = sl::Boolean::eFalse;
            // 与 Streamline 2.14.16 头文件推荐值一致，仅在有 A/B 证据时调整。
            options.qualityPreset = sl::DLSSPreset::ePresetK;
            options.balancedPreset = sl::DLSSPreset::ePresetK;
            options.performancePreset = sl::DLSSPreset::ePresetM;
            options.ultraPerformancePreset = sl::DLSSPreset::ePresetL;
            options.dlaaPreset = sl::DLSSPreset::ePresetK;
            return options;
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

        struct StreamlineStateGuard
        {
            ICommandList* commandList = nullptr;
            bool armed = false;

            ~StreamlineStateGuard()
            {
                if (armed && commandList != nullptr) {
                    commandList->ClearState();
                }
            }
        };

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
        bool hasOptions = false;
        UpscalerMode optionsMode = UpscalerMode::Taa;
        uint32_t optionsOutputWidth = 0;
        uint32_t optionsOutputHeight = 0;
        bool estimatedVramValid = false;
        uint64_t estimatedVramBytes = 0;
        uint64_t evaluationCount = 0;
        uint64_t evaluationFailureCount = 0;
        uint64_t optionsSetCount = 0;
        uint64_t vramWarnCount = 0;
        uint32_t firstVramWarnFrame = UINT32_MAX;
        uint32_t lastVramWarnFrame = UINT32_MAX;
        uint64_t stateQueryFailureCount = 0;
        int32_t lastEvaluateResult = 0;
        int32_t lastOptionsResult = 0;
        int32_t lastStateResult = 0;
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
        // 注入式图形调试/覆盖层（如 RenderDoc）下不能原地改 DXGI vtable，
        // 使用 Streamline 的 Factory 代理可与其共存。
        preferences.flags =
            sl::PreferenceFlags::eUseFrameBasedResourceTagging |
            sl::PreferenceFlags::eUseDXGIFactoryProxy;

        const sl::Result result = slInit(preferences);
        if (result != sl::Result::eOk) {
            m_Impl->lastError = std::format("slInit 失败，错误码 {}", int32_t(result));
            DSM_CORE_WARN("Streamline 不可用，DLSS 将回退到 TAA：{}", m_Impl->lastError);
            return false;
        }

        m_Impl->initialized = true;
        m_Impl->lastError.clear();
        m_Impl->hasOptions = false;
        m_Impl->resetHistory = true;
        m_Impl->outOfVramWarned = false;
        m_Impl->hasEvaluationLog = false;
        m_Impl->estimatedVramValid = false;
        m_Impl->estimatedVramBytes = 0;
        m_Impl->evaluationCount = 0;
        m_Impl->evaluationFailureCount = 0;
        m_Impl->optionsSetCount = 0;
        m_Impl->vramWarnCount = 0;
        m_Impl->firstVramWarnFrame = UINT32_MAX;
        m_Impl->lastVramWarnFrame = UINT32_MAX;
        m_Impl->stateQueryFailureCount = 0;
        m_Impl->lastEvaluateResult = int32_t(sl::Result::eOk);
        m_Impl->lastOptionsResult = int32_t(sl::Result::eOk);
        m_Impl->lastStateResult = int32_t(sl::Result::eOk);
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
        m_Impl->hasOptions = false;
        m_Impl->estimatedVramValid = false;
        m_Impl->hasEvaluationLog = false;
        m_Impl->resetHistory = true;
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
        LUID adapterLuid = device->GetAdapterLuid();
        sl::AdapterInfo adapterInfo{};
        adapterInfo.deviceLUID = reinterpret_cast<uint8_t*>(&adapterLuid);
        adapterInfo.deviceLUIDSizeInBytes = sizeof(LUID);

        bool featureLoaded = false;
        const sl::Result supportResult = slIsFeatureSupported(sl::kFeatureDLSS, adapterInfo);
        const sl::Result loadedResult = slIsFeatureLoaded(sl::kFeatureDLSS, featureLoaded);
        m_Impl->dlssSupported =
            supportResult == sl::Result::eOk &&
            loadedResult == sl::Result::eOk &&
            featureLoaded;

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
        RenderExtent& extent,
        UpscalerExtentInfo* info)
    {
        outputWidth = std::max(outputWidth, 1u);
        outputHeight = std::max(outputHeight, 1u);
        extent = {outputWidth, outputHeight};
        UpscalerExtentInfo resultInfo{};
        resultInfo.outputWidth = outputWidth;
        resultInfo.outputHeight = outputHeight;
        if (mode == UpscalerMode::Taa) {
            resultInfo.valid = true;
            resultInfo.optimalExtent = extent;
            resultInfo.minimumExtent = extent;
            resultInfo.maximumExtent = extent;
            if (info != nullptr) {
                *info = resultInfo;
            }
            return true;
        }
        if (!IsDlssSupported()) {
            resultInfo.result = -1;
            if (info != nullptr) {
                *info = resultInfo;
            }
            if (m_Impl->lastError.empty()) {
                m_Impl->lastError = "DLSS 当前不可用";
            }
            return false;
        }
        if (outputWidth < kMinimumDlssOutputWidth ||
            outputHeight < kMinimumDlssOutputHeight) {
            resultInfo.result = int32_t(sl::Result::eErrorInvalidParameter);
            if (info != nullptr) {
                *info = resultInfo;
            }
            m_Impl->lastError = std::format(
                "DLSS 输出分辨率过低，要求至少 {}x{}，当前 {}x{}",
                kMinimumDlssOutputWidth,
                kMinimumDlssOutputHeight,
                outputWidth,
                outputHeight);
            return false;
        }

        const sl::DLSSOptions options =
            BuildDlssOptions(mode, outputWidth, outputHeight);
        sl::DLSSOptimalSettings settings{};
        const sl::Result result = slDLSSGetOptimalSettings(options, settings);
        resultInfo.result = int32_t(result);
        resultInfo.optimalExtent = {
            settings.optimalRenderWidth, settings.optimalRenderHeight};
        resultInfo.minimumExtent = {
            settings.renderWidthMin, settings.renderHeightMin};
        resultInfo.maximumExtent = {
            settings.renderWidthMax, settings.renderHeightMax};
        resultInfo.optimalSharpness = settings.optimalSharpness;

        const auto withinPositive = [](uint32_t value, uint32_t low, uint32_t high) {
            return low == 0 || value >= low
                ? (high == 0 || value <= high)
                : false;
        };
        const bool valid = result == sl::Result::eOk &&
            settings.optimalRenderWidth > 0 &&
            settings.optimalRenderHeight > 0 &&
            settings.optimalRenderWidth <= outputWidth &&
            settings.optimalRenderHeight <= outputHeight &&
            withinPositive(
                settings.optimalRenderWidth,
                settings.renderWidthMin,
                settings.renderWidthMax) &&
            withinPositive(
                settings.optimalRenderHeight,
                settings.renderHeightMin,
                settings.renderHeightMax);
        resultInfo.valid = valid;
        if (info != nullptr) {
            *info = resultInfo;
        }
        if (!valid) {
            m_Impl->lastError = std::format(
                "slDLSSGetOptimalSettings 无效，错误码 {}，输出 {}x{}，optimal={}x{}，min={}x{}，max={}x{}",
                int32_t(result),
                outputWidth,
                outputHeight,
                settings.optimalRenderWidth,
                settings.optimalRenderHeight,
                settings.renderWidthMin,
                settings.renderHeightMin,
                settings.renderWidthMax,
                settings.renderHeightMax);
            return false;
        }
        extent = resultInfo.optimalExtent;
        m_Impl->lastError.clear();
        return true;
    }

    bool UpscalerContext::Evaluate(const UpscalerEvaluateDesc& desc)
    {
        auto fail = [&](std::string message, bool countFailure = true) {
            m_Impl->lastError = std::move(message);
            if (countFailure) {
                ++m_Impl->evaluationFailureCount;
            }
            DSM_CORE_WARN("{}", m_Impl->lastError);
            return false;
        };

        if (!IsDlssSupported() || m_Impl->frameToken == nullptr ||
            desc.commandList == nullptr || desc.color == nullptr ||
            desc.depth == nullptr || desc.motionVectors == nullptr ||
            desc.output == nullptr) {
            return fail("DLSS Evaluate 参数或运行状态无效", false);
        }

        auto* nativeList = static_cast<ID3D12GraphicsCommandList*>(
            desc.commandList->GetNativeObject(ObjectTypes::D3D12_GraphicsCommandList));
        if (nativeList == nullptr) {
            return fail("DLSS Evaluate 无法获取 D3D12 命令列表");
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
            return fail("DLSS Evaluate 无法获取输入或输出原生资源");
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
        StreamlineStateGuard stateGuard{desc.commandList, true};
        sl::Result result = slSetTagForFrame(
            *m_Impl->frameToken, m_Impl->viewport, tags, uint32_t(std::size(tags)), commandBuffer);
        if (result != sl::Result::eOk) {
            return fail(std::format(
                "slSetTagForFrame 失败，错误码 {}", int32_t(result)));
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
        constants.motionVectorsDilated = sl::Boolean::eFalse;
        constants.motionVectorsJittered = sl::Boolean::eFalse;

        result = slSetConstants(constants, *m_Impl->frameToken, m_Impl->viewport);
        if (result != sl::Result::eOk) {
            return fail(std::format(
                "slSetConstants 失败，错误码 {}", int32_t(result)));
        }

        const bool optionsDirty =
            !m_Impl->hasOptions ||
            m_Impl->optionsMode != desc.mode ||
            m_Impl->optionsOutputWidth != desc.outputExtent.width ||
            m_Impl->optionsOutputHeight != desc.outputExtent.height;
        if (optionsDirty) {
            const sl::DLSSOptions options = BuildDlssOptions(
                desc.mode, desc.outputExtent.width, desc.outputExtent.height);
            result = slDLSSSetOptions(m_Impl->viewport, options);
            ++m_Impl->optionsSetCount;
            m_Impl->lastOptionsResult = int32_t(result);
            if (result != sl::Result::eOk) {
                return fail(std::format(
                    "slDLSSSetOptions 失败，错误码 {}", int32_t(result)));
            }
            m_Impl->hasOptions = true;
            m_Impl->optionsMode = desc.mode;
            m_Impl->optionsOutputWidth = desc.outputExtent.width;
            m_Impl->optionsOutputHeight = desc.outputExtent.height;
        }

        // RenderGraph 会在批次结束时合并 barrier；Streamline 内部命令要求进入前资源已处于标签状态。
        desc.commandList->CommitBarriers();
        const sl::BaseStructure* evaluateInputs[] = {&m_Impl->viewport};
        ++m_Impl->evaluationCount;
        desc.commandList->BeginEvent("Streamline DLSS Evaluate");
        result = slEvaluateFeature(
            sl::kFeatureDLSS,
            *m_Impl->frameToken,
            evaluateInputs,
            uint32_t(std::size(evaluateInputs)),
            commandBuffer);
        desc.commandList->EndEvent();
        m_Impl->lastEvaluateResult = int32_t(result);
        if (result != sl::Result::eOk && result != sl::Result::eWarnOutOfVRAM) {
            m_Impl->dlssSupported = false;
            return fail(std::format(
                "slEvaluateFeature(DLSS) 失败，错误码 {}", int32_t(result)));
        }
        if (result == sl::Result::eWarnOutOfVRAM) {
            ++m_Impl->vramWarnCount;
            const uint32_t frame = m_Impl->frameIndex;
            if (m_Impl->firstVramWarnFrame == UINT32_MAX) {
                m_Impl->firstVramWarnFrame = frame;
            }
            m_Impl->lastVramWarnFrame = frame;
            if (!m_Impl->outOfVramWarned) {
                DSM_CORE_WARN(
                    "DLSS 显存预算告警（帧 {}），继续保持 DLSS 活动；可能出现卡顿",
                    frame);
                m_Impl->outOfVramWarned = true;
            }
        }

        sl::DLSSState state{};
        const sl::Result stateResult = slDLSSGetState(m_Impl->viewport, state);
        m_Impl->lastStateResult = int32_t(stateResult);
        if (stateResult == sl::Result::eOk) {
            m_Impl->estimatedVramValid = true;
            m_Impl->estimatedVramBytes = state.estimatedVRAMUsageInBytes;
        }
        else {
            m_Impl->estimatedVramValid = false;
            ++m_Impl->stateQueryFailureCount;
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
        m_Impl->resetHistory = true;
        m_Impl->hasOptions = false;
        m_Impl->optionsMode = UpscalerMode::Taa;
        m_Impl->optionsOutputWidth = 0;
        m_Impl->optionsOutputHeight = 0;
        m_Impl->hasEvaluationLog = false;
        m_Impl->loggedMode = UpscalerMode::Taa;
        m_Impl->loggedRenderExtent = {};
        m_Impl->loggedOutputExtent = {};
        m_Impl->estimatedVramValid = false;
        m_Impl->estimatedVramBytes = 0;
    }

    UpscalerRuntimeStats UpscalerContext::GetRuntimeStats() const noexcept
    {
        UpscalerRuntimeStats stats{};
        stats.initialized = m_Impl->initialized;
        stats.dlssSupported = IsDlssSupported();
        stats.estimatedVramValid = m_Impl->estimatedVramValid;
        stats.estimatedVramBytes = m_Impl->estimatedVramBytes;
        stats.evaluationCount = m_Impl->evaluationCount;
        stats.evaluationFailureCount = m_Impl->evaluationFailureCount;
        stats.optionsSetCount = m_Impl->optionsSetCount;
        stats.vramWarnCount = m_Impl->vramWarnCount;
        stats.firstVramWarnFrame = m_Impl->firstVramWarnFrame;
        stats.lastVramWarnFrame = m_Impl->lastVramWarnFrame;
        stats.stateQueryFailureCount = m_Impl->stateQueryFailureCount;
        stats.lastEvaluateResult = m_Impl->lastEvaluateResult;
        stats.lastOptionsResult = m_Impl->lastOptionsResult;
        stats.lastStateResult = m_Impl->lastStateResult;
        return stats;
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
        RenderExtent& extent,
        UpscalerExtentInfo* info)
    {
        extent = {
            std::max(outputWidth, 1u),
            std::max(outputHeight, 1u)};
        const bool supported = mode == UpscalerMode::Taa;
        if (info != nullptr) {
            info->outputWidth = extent.width;
            info->outputHeight = extent.height;
            info->optimalExtent = extent;
            info->minimumExtent = extent;
            info->maximumExtent = extent;
            info->valid = supported;
            info->result = supported ? 0 : -1;
        }
        return supported;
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

    UpscalerRuntimeStats UpscalerContext::GetRuntimeStats() const noexcept
    {
        return UpscalerRuntimeStats{};
    }
}

#endif

#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __UPSCALER_CONTEXT_H__
#define __UPSCALER_CONTEXT_H__

#include "Runtime/Render/Upscaler/UpscalerSettings.h"
#include "Runtime/Math/MathCommon.h"

#include <cstdint>
#include <memory>
#include <string>

namespace DSM {
    class ICommandList;
    class ITexture;
    class IMessageCallback;

    struct UpscalerEvaluateDesc
    {
        ICommandList* commandList = nullptr;
        ITexture* color = nullptr;
        ITexture* depth = nullptr;
        ITexture* motionVectors = nullptr;
        ITexture* output = nullptr;
        UpscalerMode mode = UpscalerMode::Taa;
        RenderExtent renderExtent{};
        RenderExtent outputExtent{};
        Math::Matrix4 currentViewProjection{};
        Math::Matrix4 previousViewProjection{};
        Math::Matrix4 projection{};
        Math::Vector3 cameraPosition{};
        Math::Vector3 cameraUp{};
        Math::Vector3 cameraRight{};
        Math::Vector3 cameraForward{};
        Math::Vector2 jitterPixels{};
        float cameraNear = 0.1f;
        float cameraFar = 1000.0f;
        float cameraFovY = 0.0f;
        float cameraAspectRatio = 1.0f;
        bool reversedZ = false;
        bool resetHistory = false;
    };

    class DSM_RUNTIME_API UpscalerContext final
    {
    public:
        static UpscalerContext& Get();
        ~UpscalerContext();

        bool Initialize(
            uint32_t applicationId,
            const std::string& projectId,
            const std::string& engineVersion,
            bool enableDebugLog,
            IMessageCallback* callback);
        void Shutdown();
        bool BeginFrame(uint32_t frameIndex);
        bool SetDevice(void* d3dDevice);
        bool UpgradeInterface(void** interfacePointer);
        bool IsInitialized() const noexcept;
        bool IsDlssSupported() const noexcept;
        const std::string& GetLastError() const noexcept;

        bool GetRenderExtent(
            UpscalerMode mode,
            uint32_t outputWidth,
            uint32_t outputHeight,
            RenderExtent& extent);
        bool Evaluate(const UpscalerEvaluateDesc& desc);
        void ResetHistory();
        void ReleaseResources();

    private:
        UpscalerContext();
        UpscalerContext(const UpscalerContext&) = delete;
        UpscalerContext& operator=(const UpscalerContext&) = delete;

        struct Impl;
        std::unique_ptr<Impl> m_Impl;
    };
}

#endif // __UPSCALER_CONTEXT_H__

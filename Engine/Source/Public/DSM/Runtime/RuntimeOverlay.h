#pragma once

#include "DSM/Engine/DSMEngineRuntimeApi.h"

#include <cstdint>

namespace DSM
{
    enum class RuntimeOverlayNativeApi : uint32_t
    {
        D3D12 = 1
    };

    struct RuntimeOverlayInitDesc
    {
        uint32_t structSize = sizeof(RuntimeOverlayInitDesc);
        RuntimeOverlayNativeApi nativeApi = RuntimeOverlayNativeApi::D3D12;
        void* windowHandle = nullptr;
        void* device = nullptr;
        void* commandQueue = nullptr;
        void* srvDescriptorHeap = nullptr;
        void (*allocateSrvDescriptor)(void* context, uint64_t* cpuHandle, uint64_t* gpuHandle) = nullptr;
        void (*freeSrvDescriptor)(void* context, uint64_t gpuHandle) = nullptr;
        void* descriptorContext = nullptr;
        uint32_t framesInFlight = 0;
        uint32_t renderTargetFormat = 0;
        uint32_t depthStencilFormat = 0;
    };

    // Runtime 只依赖此通用 overlay 契约，不暴露任何编辑器或第三方 UI 类型。
    class IRuntimeOverlay
    {
    public:
        virtual ~IRuntimeOverlay() = default;

        virtual bool Initialize(const RuntimeOverlayInitDesc& desc) = 0;
        virtual void Shutdown() = 0;
        virtual void BeginFrame() = 0;
        virtual void Render(void* nativeCommandList) = 0;

        virtual bool BeginWindow(const char* title) = 0;
        virtual void EndWindow() = 0;
        virtual bool SliderFloat(const char* label, float* value, float minValue, float maxValue) = 0;
        virtual bool BeginCombo(const char* label, const char* previewValue) = 0;
        virtual bool Selectable(const char* label, bool selected, bool enabled) = 0;
        virtual void EndCombo() = 0;
        virtual void Text(const char* text) = 0;
        virtual void BeginDisabled(bool disabled) = 0;
        virtual void EndDisabled() = 0;
    };

    DSM_RUNTIME_API void DSM_SetRuntimeOverlay(IRuntimeOverlay* overlay);
    DSM_RUNTIME_API IRuntimeOverlay* DSM_GetRuntimeOverlay();
}

#include "DSMImGui.h"

#include <d3d12.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <backends/imgui_impl_dx12.h>
#include <backends/imgui_impl_win32.h>

#include <windows.h>

#include <cstdint>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND hWnd,
    UINT msg,
    WPARAM wParam,
    LPARAM lParam);

namespace
{
    DSM::RuntimeOverlayInitDesc g_activeDesc{};
    WNDPROC g_previousWindowProc = nullptr;
    HWND g_hookedWindow = nullptr;

    LRESULT CALLBACK DSMImGuiWindowProc(
        HWND window,
        UINT message,
        WPARAM wParam,
        LPARAM lParam)
    {
        // 同时让 ImGui 和 GLFW 收到消息；GLFW 仍负责窗口事件与按键轮询。
        ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam);
        if (g_previousWindowProc != nullptr)
        {
            return CallWindowProcW(g_previousWindowProc, window, message, wParam, lParam);
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    bool AttachWindowProc(HWND window)
    {
        if (window == nullptr)
        {
            return false;
        }

        SetLastError(0);
        const LONG_PTR previous = SetWindowLongPtrW(
            window,
            GWLP_WNDPROC,
            reinterpret_cast<LONG_PTR>(&DSMImGuiWindowProc));
        if (previous == 0 && GetLastError() != 0)
        {
            return false;
        }

        g_previousWindowProc = reinterpret_cast<WNDPROC>(previous);
        g_hookedWindow = window;
        return true;
    }

    void DetachWindowProc()
    {
        if (g_hookedWindow != nullptr && IsWindow(g_hookedWindow))
        {
            const LONG_PTR current = GetWindowLongPtrW(g_hookedWindow, GWLP_WNDPROC);
            if (current == reinterpret_cast<LONG_PTR>(&DSMImGuiWindowProc))
            {
                SetWindowLongPtrW(
                    g_hookedWindow,
                    GWLP_WNDPROC,
                    reinterpret_cast<LONG_PTR>(g_previousWindowProc));
            }
        }
        g_hookedWindow = nullptr;
        g_previousWindowProc = nullptr;
    }

    class ImGuiRuntimeOverlay final : public DSM::IRuntimeOverlay
    {
    public:
        bool Initialize(const DSM::RuntimeOverlayInitDesc& desc) override
        {
            if (desc.structSize < sizeof(DSM::RuntimeOverlayInitDesc) ||
                desc.nativeApi != DSM::RuntimeOverlayNativeApi::D3D12 ||
                desc.windowHandle == nullptr ||
                desc.device == nullptr ||
                desc.commandQueue == nullptr ||
                desc.srvDescriptorHeap == nullptr ||
                desc.allocateSrvDescriptor == nullptr ||
                desc.freeSrvDescriptor == nullptr ||
                desc.framesInFlight == 0 ||
                !ImGui_ImplWin32_Init(desc.windowHandle))
            {
                return false;
            }
            if (!AttachWindowProc(static_cast<HWND>(desc.windowHandle)))
            {
                ImGui_ImplWin32_Shutdown();
                return false;
            }

            ImGui_ImplDX12_InitInfo initInfo{};
            initInfo.Device = static_cast<ID3D12Device*>(desc.device);
            initInfo.CommandQueue = static_cast<ID3D12CommandQueue*>(desc.commandQueue);
            initInfo.NumFramesInFlight = static_cast<int>(desc.framesInFlight);
            initInfo.RTVFormat = static_cast<DXGI_FORMAT>(desc.renderTargetFormat);
            initInfo.DSVFormat = static_cast<DXGI_FORMAT>(desc.depthStencilFormat);
            initInfo.SrvDescriptorHeap = static_cast<ID3D12DescriptorHeap*>(desc.srvDescriptorHeap);
            initInfo.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* cpuHandle,
                                               D3D12_GPU_DESCRIPTOR_HANDLE* gpuHandle) {
                if (g_activeDesc.allocateSrvDescriptor != nullptr)
                {
                    g_activeDesc.allocateSrvDescriptor(
                        g_activeDesc.descriptorContext,
                        reinterpret_cast<uint64_t*>(cpuHandle),
                        reinterpret_cast<uint64_t*>(gpuHandle));
                }
            };
            initInfo.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE,
                                              D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle) {
                if (g_activeDesc.freeSrvDescriptor != nullptr)
                {
                    g_activeDesc.freeSrvDescriptor(
                        g_activeDesc.descriptorContext,
                        static_cast<uint64_t>(gpuHandle.ptr));
                }
            };

            g_activeDesc = desc;
            if (!ImGui_ImplDX12_Init(&initInfo))
            {
                DetachWindowProc();
                ImGui_ImplWin32_Shutdown();
                g_activeDesc = {};
                return false;
            }

            initialized = true;
            return true;
        }

        void Shutdown() override
        {
            if (!initialized)
            {
                return;
            }
            ImGui_ImplDX12_Shutdown();
            DetachWindowProc();
            ImGui_ImplWin32_Shutdown();
            initialized = false;
            g_activeDesc = {};
        }

        void BeginFrame() override
        {
            ImGui_ImplDX12_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();
        }

        void Render(void* nativeCommandList) override
        {
            ImGui::Render();
            if (nativeCommandList == nullptr)
            {
                return;
            }
            ImGui_ImplDX12_RenderDrawData(
                ImGui::GetDrawData(),
                static_cast<ID3D12GraphicsCommandList*>(nativeCommandList));
        }

        bool BeginWindow(const char* title) override { return ImGui::Begin(title); }
        void EndWindow() override { ImGui::End(); }
        bool SliderFloat(const char* label, float* value, float minValue, float maxValue) override
        {
            return ImGui::SliderFloat(label, value, minValue, maxValue);
        }
        bool BeginCombo(const char* label, const char* previewValue) override
        {
            return ImGui::BeginCombo(label, previewValue);
        }
        bool Selectable(const char* label, bool selected, bool enabled) override
        {
            if (!enabled)
            {
                ImGui::BeginDisabled();
            }
            const bool changed = ImGui::Selectable(label, selected);
            if (!enabled)
            {
                ImGui::EndDisabled();
            }
            return changed && enabled;
        }
        void EndCombo() override { ImGui::EndCombo(); }
        void Text(const char* text) override { ImGui::TextUnformatted(text); }
        void BeginDisabled(bool disabled) override
        {
            if (disabled)
            {
                ImGui::BeginDisabled();
            }
        }
        void EndDisabled() override { ImGui::EndDisabled(); }

    private:
        bool initialized = false;
    };

    ImGuiRuntimeOverlay g_overlay;
    bool g_contextInitialized = false;
}

extern "C" bool DSMImGui_Initialize()
{
    if (!g_contextInitialized)
    {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.ConfigFlags |= ImGuiConfigFlags_IsSRGB;
        io.ConfigWindowsResizeFromEdges = true;
        g_contextInitialized = true;
    }
    DSM::DSM_SetRuntimeOverlay(&g_overlay);
    return true;
}

extern "C" void DSMImGui_Shutdown()
{
    DSM::DSM_SetRuntimeOverlay(nullptr);
    g_overlay.Shutdown();
    if (g_contextInitialized)
    {
        ImGui::DestroyContext();
        g_contextInitialized = false;
    }
}

extern "C" DSM::IRuntimeOverlay* DSMImGui_GetOverlay()
{
    return &g_overlay;
}

extern "C" void* DSMImGui_GetCurrentWindow()
{
    return g_contextInitialized ? static_cast<void*>(ImGui::GetCurrentWindow()) : nullptr;
}

#include "RendererDX12.h"
#include "Runtime/Graphics/D3D12.h"
#include "Runtime/Core/Event/ApplicationEvent.h"
#include "Runtime/Core/Window.h"
#include "Runtime/Assets/TextureManager.h"
#include "Runtime/Assets/Model.h"
#include "Runtime/Render/WindowUI.h"
#include "Runtime/Core/InstrumentorTimer.h"
#include "Runtime/Render/Upscaler/UpscalerContext.h"
#include "DSM/Runtime/RuntimeOverlay.h"
#include "Runtime/Graphics/D3D12/DescriptorHeap.h"

using namespace DSM::D3D12;

namespace DSM{
    namespace
    {
        void AllocateOverlaySrv(void* context, uint64_t* cpuHandle, uint64_t* gpuHandle)
        {
            auto* heap = static_cast<IDescriptorHeap*>(context);
            if (heap == nullptr || cpuHandle == nullptr || gpuHandle == nullptr)
            {
                return;
            }
            const uint32_t index = heap->AllocateDescriptor();
            *cpuHandle = static_cast<uint64_t>(heap->GetCpuHandleShaderVisible(index).ptr);
            *gpuHandle = static_cast<uint64_t>(heap->GetGpuHandle(index).ptr);
        }

        void FreeOverlaySrv(void* context, uint64_t gpuHandle)
        {
            auto* heap = static_cast<IDescriptorHeap*>(context);
            if (heap == nullptr || gpuHandle == 0)
            {
                return;
            }
            heap->ReleaseDescriptor(heap->GetOffsetOfGpuHandle(static_cast<size_t>(gpuHandle)));
        }
    }

    RendererDX12::RendererDX12(const RenderParameters& renderDesc)
    {
        desc = renderDesc;
        desc.callback = desc.callback == nullptr ? &m_Callback : desc.callback;
        DeviceDesc deviceDesc{};
        deviceDesc.errorCB = desc.callback;
        deviceDesc.logBufferLifetime = desc.logBufferLifetime;
        deviceDesc.enableDebugLayer = desc.enableDebugLayer;
        device = CreateDevice(deviceDesc);
        UpscalerContext::Get().SetDevice(device->GetNativeObject(ObjectTypes::D3D12_Device));

        TextureManager::Init(device);
        Model::Create(device);

        m_hWnd = static_cast<HWND>(desc.window->GetNativeWindowHandle());

        UINT width = desc.window->GetWidth();
        UINT height = desc.window->GetHeight();

        ZeroMemory(&m_SwapChainDesc, sizeof(m_SwapChainDesc));
        m_SwapChainDesc.Width = width;
        m_SwapChainDesc.Height = height;
        m_SwapChainDesc.SampleDesc.Count = desc.swapChainSampleCount;
        m_SwapChainDesc.SampleDesc.Quality = desc.swapChainSampleQuality;
        m_SwapChainDesc.BufferUsage = DXGI_USAGE_SHADER_INPUT | DXGI_USAGE_RENDER_TARGET_OUTPUT;
        m_SwapChainDesc.BufferCount = desc.swapChainBufferCount;
        m_SwapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        m_SwapChainDesc.Flags = desc.allowModeSwitch ? DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH : 0;

        switch (desc.swapChainFormat) {
        case Format::SRGBA8_UNORM:
            m_SwapChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            break;
        case Format::SBGRA8_UNORM:
            m_SwapChainDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            break;
        default:
            m_SwapChainDesc.Format = D3D12::ConvertFormat(desc.swapChainFormat);
            break;
        }

        RefPtr<IDXGIFactory2> dxgiFactory = nullptr;
        auto hr = CreateDXGIFactory2(desc.enableDebugLayer ? DXGI_CREATE_FACTORY_DEBUG : 0, IID_PPV_ARGS(dxgiFactory.GetAddressOf()));
        DSM_CORE_ASSERT(SUCCEEDED(hr), "Failed to create dxgifactory.");
        
        RefPtr<IDXGIFactory5> pDxgiFactory5;
        if (SUCCEEDED(dxgiFactory->QueryInterface(IID_PPV_ARGS(&pDxgiFactory5)))) {
            BOOL supported = 0;
            if (SUCCEEDED(pDxgiFactory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &supported, sizeof(supported))))
                m_TearingSupported = (supported != 0);
        }

        if (m_TearingSupported) {
            m_SwapChainDesc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
        }

        m_FullScreenDesc = {};
        m_FullScreenDesc.RefreshRate.Numerator = desc.refreshRate;
        m_FullScreenDesc.RefreshRate.Denominator = 1;
        m_FullScreenDesc.ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER_PROGRESSIVE;
        m_FullScreenDesc.Scaling = DXGI_MODE_SCALING_UNSPECIFIED;
        m_FullScreenDesc.Windowed = !desc.startFullscreen;
        
        RefPtr<IDXGISwapChain1> pSwapChain1;
        auto queue = device->GetNativeQueue(ObjectTypes::D3D12_CommandQueue, CommandQueueType::Graphics);
        hr = dxgiFactory->CreateSwapChainForHwnd(queue, m_hWnd, &m_SwapChainDesc, &m_FullScreenDesc, nullptr, &pSwapChain1);
        DSM_CORE_ASSERT(SUCCEEDED(hr), "Failed to create swapchain.");
        hr = pSwapChain1->QueryInterface(IID_PPV_ARGS(m_SwapChain.GetAddressOf()));
        DSM_CORE_ASSERT(SUCCEEDED(hr), "Failed to convert swapchain.");

        CreateRenderTarget(width, height);

        ID3D12Device* device12 = device->GetNativeObject(ObjectTypes::D3D12_Device);
        hr = device12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_FrameFence));
        DSM_CORE_ASSERT(SUCCEEDED(hr), "Failed to create frame fence.");

        for(UINT bufferIndex = 0; bufferIndex < m_SwapChainDesc.BufferCount; bufferIndex++) {
            m_FrameFenceEvents.push_back( CreateEvent(nullptr, false, true, nullptr) );
        }
    }

    RendererDX12::~RendererDX12()
    {
        TextureManager::Destroy();
        Model::Destroy();
        // 需要等待GPU处理完所有事件，否则交换链的资源无法正常释放
        device->WaitForIdle();
        device->RunGarbageCollection();
        m_SwapChainBuffers.clear();

        for(UINT bufferIndex = 0; bufferIndex < m_SwapChainDesc.BufferCount; bufferIndex++) {
            CloseHandle(m_FrameFenceEvents[bufferIndex]);
        }
        m_FrameFenceEvents.clear();

        m_FrameFence = nullptr;
    }

    void RendererDX12::InitWindowUI(WindowUI *windowUI)
    {
        m_WindowUI = windowUI;
        InitializeWindowUIOverlay();
    }

    void RendererDX12::InitializeWindowUIOverlay()
    {
        if (m_WindowUI == nullptr)
        {
            return;
        }
        IRuntimeOverlay* overlay = DSM_GetRuntimeOverlay();
        if (overlay == nullptr)
        {
            return;
        }
        D3D12::IDevice* backDevice = Utility::CheckedCast<D3D12::IDevice*>(device.Get());
        IDescriptorHeap* descriptorHeap =
            backDevice->GetDescriptorHeap(DescriptorHeapType::ShaderResourceView);
        m_OverlayDescriptorHeap = descriptorHeap;

        RuntimeOverlayInitDesc overlayDesc{};
        overlayDesc.nativeApi = RuntimeOverlayNativeApi::D3D12;
        overlayDesc.windowHandle = m_hWnd;
        overlayDesc.device = device->GetNativeObject(ObjectTypes::D3D12_Device);
        overlayDesc.commandQueue = device->GetNativeQueue(
            ObjectTypes::D3D12_CommandQueue,
            CommandQueueType::Graphics);
        overlayDesc.srvDescriptorHeap = descriptorHeap->GetShaderVisibleHeap();
        overlayDesc.allocateSrvDescriptor = &AllocateOverlaySrv;
        overlayDesc.freeSrvDescriptor = &FreeOverlaySrv;
        overlayDesc.descriptorContext = descriptorHeap;
        overlayDesc.framesInFlight = GetBackBufferCount();
        overlayDesc.renderTargetFormat = static_cast<uint32_t>(m_SwapChainDesc.Format);
        overlayDesc.depthStencilFormat = static_cast<uint32_t>(DXGI_FORMAT_UNKNOWN);
        overlay->Initialize(overlayDesc);
    }

    void RendererDX12::DestroyWindowUI()
    {
        if (IRuntimeOverlay* overlay = DSM_GetRuntimeOverlay(); overlay != nullptr) {
            overlay->Shutdown();
        }
        m_OverlayDescriptorHeap = nullptr;
        m_WindowUI = nullptr;
    }

    void RendererDX12::BeginWindowUI()
    {
        if(m_WindowUI == nullptr) 
            return;

        if (IRuntimeOverlay* overlay = DSM_GetRuntimeOverlay(); overlay != nullptr) {
            overlay->BeginFrame();
        }
        m_WindowUI->OnGUI();
    }

    void RendererDX12::RenderWindowUI(ITexture* finalColor)
    {
        if(m_WindowUI == nullptr) 
            return;
        if(finalColor == nullptr) {
            return;
        }
        IRuntimeOverlay* overlay = DSM_GetRuntimeOverlay();
        if (overlay == nullptr) {
            return;
        }

        auto backDevice = Utility::CheckedCast<D3D12::IDevice*>(device.Get());
        IDescriptorHeap* descriptorHeap =
            backDevice->GetDescriptorHeap(DescriptorHeapType::ShaderResourceView);
        // 描述符堆重建后需要重新绑定 overlay 后端。
        if (m_OverlayDescriptorHeap != descriptorHeap) {
            overlay->Shutdown();
            InitializeWindowUIOverlay();
        }

        auto fb = swapChainFramebuffers[GetCurrentBackBufferIndex()].Get();

        auto cmdList = device->CreateCommandList(CommandListParameters().SetDebugName("ImGui Command List"));
        cmdList->Open();

        std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> RTVs{};
        for(const auto& rt : fb->GetDesc().colorAttachments){
            if(rt.texture == nullptr) 
                continue;
            cmdList->SetTextureState(rt.texture, rt.subresources, ResourceStates::RenderTarget);    
            auto rtv = rt.texture->GetNativeView(ObjectTypes::D3D12_RenderTargetViewDescriptor, Format::RGBA8_UNORM, rt.subresources);
            RTVs.push_back(D3D12_CPU_DESCRIPTOR_HANDLE{rtv.integer});
        }
        cmdList->CommitBarriers();
        if(RTVs.empty()){
            cmdList->Close();
            return;
        }

        ID3D12GraphicsCommandList* nativeList = cmdList->GetNativeObject(ObjectTypes::D3D12_GraphicsCommandList);
        nativeList->OMSetRenderTargets(RTVs.size(), RTVs.data(), false, nullptr);
        auto heap = descriptorHeap->GetShaderVisibleHeap();
        nativeList->SetDescriptorHeaps(1, &heap);

        // 图输出在图尾通常是 Common，交给 ImGui 前统一切到 SRV。
        cmdList->SetTextureState(finalColor, AllSubresources, ResourceStates::ShaderResource);
        cmdList->CommitBarriers();

        overlay->Render(nativeList);

        for(const auto& rt : fb->GetDesc().colorAttachments){
            if (rt.texture == nullptr) continue;
            cmdList->SetTextureState(rt.texture, rt.subresources, ResourceStates::Present);
        }

        cmdList->Close();
        device->ExecuteCommandList(cmdList);
    }

    void RendererDX12::OnEvent(Event &event)
    {
        if (m_WindowUI == nullptr) {
            return;
        }
        m_WindowUI->OnEvent(event);
    }

    void RendererDX12::ResizeSwapChain(uint32_t width, uint32_t height)
    {
        if (device != nullptr) {
            device->WaitForIdle();
            device->RunGarbageCollection();
        }

        for(auto& event : m_FrameFenceEvents){
            SetEvent(event);
        }

        m_SwapChainBuffers.clear();

        auto hr = m_SwapChain->ResizeBuffers(
            desc.swapChainBufferCount, 
            width, height, 
            m_SwapChainDesc.Format,
            m_SwapChainDesc.Flags);

        DSM_CORE_ASSERT(SUCCEEDED(hr), "Resize swapchain Failed");

        CreateRenderTarget(width, height);
    }

    bool RendererDX12::BeginFrame()
    {
        auto bufferIndex = m_SwapChain->GetCurrentBackBufferIndex();
        WaitForSingleObject(m_FrameFenceEvents[bufferIndex], INFINITE);
        
        return true;
    }
    void RendererDX12::Present()
    {
        UINT presentFlags = 0;
        if (!desc.vsyncEnabled && m_FullScreenDesc.Windowed && m_TearingSupported)
            presentFlags |= DXGI_PRESENT_ALLOW_TEARING;

        auto hr = m_SwapChain->Present(desc.vsyncEnabled ? 1 : 0, presentFlags);
        DSM_CORE_ASSERT(SUCCEEDED(hr), "Failed to present.");

        auto bufferIndex = GetCurrentBackBufferIndex();
        ID3D12CommandQueue* graphicsQueue = device->GetNativeObject(ObjectTypes::D3D12_CommandQueue);
        m_FrameFence->SetEventOnCompletion(frameIndex, m_FrameFenceEvents[bufferIndex]);
        graphicsQueue->Signal(m_FrameFence, frameIndex);
    }
    
    void RendererDX12::CreateRenderTarget(uint32_t width, uint32_t height)
    {
        m_SwapChainBuffers.resize(m_SwapChainDesc.BufferCount);
        for(uint32_t i = 0; i < GetBackBufferCount(); ++i){
            RefPtr<ID3D12Resource> resource;
            auto hr = m_SwapChain->GetBuffer(i, IID_PPV_ARGS(resource.GetAddressOf()));
            DSM_CORE_ASSERT(SUCCEEDED(hr), "Get swapchain buffer failed.");
            
            m_SwapChainDesc.Width = width;
            m_SwapChainDesc.Height = height;
            TextureDesc texDesc{};
            texDesc.width = m_SwapChainDesc.Width;
            texDesc.height = m_SwapChainDesc.Height;
            texDesc.format = desc.swapChainFormat;
            texDesc.sampleCount = desc.swapChainSampleCount;
            texDesc.sampleQuality = desc.swapChainSampleQuality;
            texDesc.initialState = ResourceStates::Present;
            texDesc.isRenderTarget = true;
            texDesc.keepInitialState = true;
            texDesc.debugName = "SwapChain Buffer";

            m_SwapChainBuffers[i] = device->CreateHandleForNativeTexture(ObjectTypes::D3D12_Resource, resource.Get(), texDesc);
        }
    }
}

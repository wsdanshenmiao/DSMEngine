#include "GraphicsDevice.h"

#include "D3D12RHI.h"

namespace DSM
{
    DeviceHandle CreateGraphicsDevice(const GraphicsDeviceDesc& desc)
    {
        D3D12::DeviceDesc backendDesc{};
        backendDesc.errorCB = desc.messageCallback;
        backendDesc.enableDebugLayer = desc.enableDebugLayer;
        backendDesc.logBufferLifetime = desc.logBufferLifetime;
        return D3D12::CreateDevice(backendDesc);
    }
}

#pragma once
#ifndef __GRAPHICS_DEVICE_FACTORY_H__
#define __GRAPHICS_DEVICE_FACTORY_H__

#include "DSM/Engine/ModuleExport.h"
#include "Device.h"

namespace DSM
{
    struct GraphicsDeviceDesc
    {
        IMessageCallback* messageCallback = nullptr;
        bool enableDebugLayer = true;
        bool logBufferLifetime = false;
    };

    DSM_GRAPHICS_API DeviceHandle CreateGraphicsDevice(
        const GraphicsDeviceDesc& desc);
}

#endif

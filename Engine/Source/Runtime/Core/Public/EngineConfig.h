#pragma once
#ifndef __CORE_ENGINE_CONFIG_H__
#define __CORE_ENGINE_CONFIG_H__

#include "DSM/Engine/ModuleExport.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace DSM {
    struct ShaderCacheSettings
    {
        uint32_t engineBudgetMiB = 512;
        uint32_t projectBudgetMiB = 256;
        uint32_t maxEntryMiB = 64;
    };

    // 分层运行配置（Base -> Default 覆盖）；只向其他模块暴露类型明确的读取接口。
    class EngineConfig
    {
    public:
        DSM_CORE_API static void LoadBase();
        DSM_CORE_API static void LoadProjectLayer();

        DSM_CORE_API static std::string GetString(
            std::string_view key,
            std::string_view defaultValue);
        DSM_CORE_API static bool GetBool(
            std::string_view key,
            bool defaultValue);
        DSM_CORE_API static uint32_t GetUInt32(
            std::string_view key,
            uint32_t defaultValue);
        DSM_CORE_API static ShaderCacheSettings GetShaderCacheSettings();
    };
}

#endif

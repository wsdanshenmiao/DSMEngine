#pragma once
#ifndef __CORE_ENGINE_CONFIG_H__
#define __CORE_ENGINE_CONFIG_H__

#include <nlohmann/json.hpp>
#include "DSM/Engine/DSMEngineRuntimeApi.h"

#include <string>
#include <string_view>
#include <type_traits>

namespace DSM {

    // 分层运行配置（对齐 UE 的 Config 语义：Base → Default 逐 key 覆盖）：
    //   Engine/Config/BaseEngine.json        —— 引擎默认值（Base 层，随引擎分发）
    //   <项目>/Config/DefaultEngine.json     —— 项目覆盖（Default 层）
    // 读取必须提供默认值：配置缺失或类型不符时回退默认值并告警，
    // 保证无配置文件时行为与硬编码默认值完全一致。
    class DSM_RUNTIME_API EngineConfig
    {
    public:
        // 加载引擎 Base 层，并在项目根已就位时自动叠加项目层。
        // 在 ContentPaths::Initialize 之后调用；Base 文件缺失时视为空配置。
        static void LoadBase();

        // 项目根就位（或编辑器内切换项目）后重建合并结果：Base + 项目层。
        // 由 ContentPaths::SetProjectRoot 统一触发，业务代码不需要直接调。
        static void LoadProjectLayer();

        // 按点路径读取配置，如 Get<uint32_t>("window.width", 1600)。
        template <typename T>
        static T Get(std::string_view key, const T& defaultValue)
        {
            const nlohmann::json* node = FindKey(key);
            if (node == nullptr) {
                return defaultValue;
            }

            if constexpr (std::is_same_v<T, std::string>) {
                if (!node->is_string()) return WarnAndDefault(key, defaultValue);
            }
            else if constexpr (std::is_same_v<T, bool>) {
                if (!node->is_boolean()) return WarnAndDefault(key, defaultValue);
            }
            else if constexpr (std::is_arithmetic_v<T>) {
                if (!node->is_number()) return WarnAndDefault(key, defaultValue);
            }
            else {
                static_assert(std::is_same_v<T, void>,
                    "EngineConfig::Get 仅支持 std::string / bool / 算术类型");
            }

            try {
                return node->get<T>();
            }
            catch (...) {
                return WarnAndDefault(key, defaultValue);
            }
        }

    private:
        static const nlohmann::json* FindKey(std::string_view key);

        template <typename T>
        static T WarnAndDefault(std::string_view key, const T& defaultValue)
        {
            WarnTypeMismatch(key);
            return defaultValue;
        }

        static void WarnTypeMismatch(std::string_view key);
    };
}

#endif // !__CORE_ENGINE_CONFIG_H__

#include "EngineConfig.h"

#include "ContentPaths.h"
#include "Macro.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

namespace DSM {
    namespace {
        nlohmann::json s_BaseConfig = nlohmann::json::object();
        nlohmann::json s_MergedConfig = nlohmann::json::object();

        // 日志系统尚未创建时（如 SetProjectRoot 先于 StartEngine）静默跳过
        void LogConfigWarn(const std::string& message)
        {
            if (GetGlobalLogSystem() != nullptr) {
                DSM_CORE_WARN("{}", message);
            }
        }

        nlohmann::json ParseConfigFile(const std::filesystem::path& path, bool required, const char* layerName)
        {
            if (!std::filesystem::exists(path)) {
                if (required) {
                    LogConfigWarn(layerName + std::string{" 配置缺失，使用空配置: "} + path.generic_string());
                }
                return nlohmann::json::object();
            }
            std::ifstream in{ path };
            if (!in) {
                LogConfigWarn(layerName + std::string{" 配置不可读，使用空配置: "} + path.generic_string());
                return nlohmann::json::object();
            }
            // ignore_comments=true：配置文件允许 // 注释
            auto parsed = nlohmann::json::parse(in, nullptr, false, true);
            if (parsed.is_discarded()) {
                LogConfigWarn(layerName + std::string{" 配置解析失败，使用空配置: "} + path.generic_string());
                return nlohmann::json::object();
            }
            if (!parsed.is_object()) {
                LogConfigWarn(layerName + std::string{" 配置根必须是对象，使用空配置: "} + path.generic_string());
                return nlohmann::json::object();
            }
            return parsed;
        }

        // 递归合并：双方都是对象则逐 key 下钻，否则 override 叶子覆盖 base
        void MergeInto(nlohmann::json& base, const nlohmann::json& overrideLayer)
        {
            for (auto it = overrideLayer.begin(); it != overrideLayer.end(); ++it) {
                auto baseIt = base.find(it.key());
                if (baseIt != base.end() && baseIt->is_object() && it.value().is_object()) {
                    MergeInto(*baseIt, it.value());
                }
                else {
                    base[it.key()] = it.value();
                }
            }
        }
    }

    namespace {
        const nlohmann::json* FindKey(std::string_view key)
        {
            const nlohmann::json* node = &s_MergedConfig;
            size_t begin = 0;
            while (node != nullptr && begin <= key.size()) {
                const size_t dot = key.find('.', begin);
                const auto part = key.substr(
                    begin,
                    dot == std::string_view::npos ? dot : dot - begin);
                if (part.empty() || !node->is_object()) {
                    return nullptr;
                }
                const auto it = node->find(std::string{part});
                node = it != node->end() ? &(*it) : nullptr;
                if (dot == std::string_view::npos) {
                    break;
                }
                begin = dot + 1;
            }
            return node;
        }

        void WarnTypeMismatch(std::string_view key)
        {
            LogConfigWarn("配置键类型不符，回退默认值: " + std::string{key});
        }
    }

    void EngineConfig::LoadBase()
    {
        const auto& repoRoot = ContentPaths::GetRepositoryRoot();
        if (repoRoot.empty()) {
            s_BaseConfig = nlohmann::json::object();
        }
        else {
            s_BaseConfig = ParseConfigFile(
                repoRoot / "Engine" / "Config" / "BaseEngine.json", true, "引擎 Base");
        }
        // 项目根可能先于 Base 加载就位（如 RestirDI 启动顺序），这里统一叠加
        LoadProjectLayer();
    }

    void EngineConfig::LoadProjectLayer()
    {
        s_MergedConfig = s_BaseConfig;
        const auto& projectRoot = ContentPaths::GetProjectRoot();
        if (projectRoot.empty()) {
            return;
        }
        const auto projectConfig = ParseConfigFile(
            projectRoot / "Config" / "DefaultEngine.json", false, "项目 Default");
        MergeInto(s_MergedConfig, projectConfig);
    }

    std::string EngineConfig::GetString(
        std::string_view key,
        std::string_view defaultValue)
    {
        const nlohmann::json* node = FindKey(key);
        if (node == nullptr) {
            return std::string{defaultValue};
        }
        if (!node->is_string()) {
            WarnTypeMismatch(key);
            return std::string{defaultValue};
        }
        return node->get<std::string>();
    }

    bool EngineConfig::GetBool(std::string_view key, bool defaultValue)
    {
        const nlohmann::json* node = FindKey(key);
        if (node == nullptr) {
            return defaultValue;
        }
        if (!node->is_boolean()) {
            WarnTypeMismatch(key);
            return defaultValue;
        }
        return node->get<bool>();
    }

    uint32_t EngineConfig::GetUInt32(std::string_view key, uint32_t defaultValue)
    {
        const nlohmann::json* node = FindKey(key);
        if (node == nullptr) {
            return defaultValue;
        }
        if (!node->is_number_unsigned() && !node->is_number_integer()) {
            WarnTypeMismatch(key);
            return defaultValue;
        }
        const int64_t value = node->get<int64_t>();
        if (value < 0 || value > static_cast<int64_t>(UINT32_MAX)) {
            WarnTypeMismatch(key);
            return defaultValue;
        }
        return static_cast<uint32_t>(value);
    }

    ShaderCacheSettings EngineConfig::GetShaderCacheSettings()
    {
        constexpr ShaderCacheSettings defaults{};
        const auto readPositive = [](std::string_view key, uint32_t defaultValue) {
            const uint32_t value = GetUInt32(key, defaultValue);
            if (value == 0) {
                LogConfigWarn("配置值必须大于 0，回退默认值: " + std::string{key});
                return defaultValue;
            }
            return value;
        };

        return ShaderCacheSettings{
            .engineBudgetMiB = readPositive(
                "shaderCache.engineBudgetMiB", defaults.engineBudgetMiB),
            .projectBudgetMiB = readPositive(
                "shaderCache.projectBudgetMiB", defaults.projectBudgetMiB),
            .maxEntryMiB = readPositive(
                "shaderCache.maxEntryMiB", defaults.maxEntryMiB)
        };
    }
}

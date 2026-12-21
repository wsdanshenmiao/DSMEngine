#include "EngineConfig.h"

#include "Runtime/EngineRuntime/DSMEngine.h"
#include "Runtime/Core/ContentPaths.h"
#include "Runtime/Core/Macro.h"

#include <filesystem>
#include <fstream>

namespace DSM {
    namespace {
        nlohmann::json s_BaseConfig = nlohmann::json::object();
        nlohmann::json s_MergedConfig = nlohmann::json::object();

        // 日志系统尚未创建时（如 SetProjectRoot 先于 StartEngine）静默跳过
        void LogConfigWarn(const std::string& message)
        {
            if (DSMEngine::sm_GlobalContext.loggerSystem != nullptr) {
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

    const nlohmann::json* EngineConfig::FindKey(std::string_view key)
    {
        const nlohmann::json* node = &s_MergedConfig;
        size_t begin = 0;
        while (node != nullptr && begin <= key.size()) {
            const size_t dot = key.find('.', begin);
            const auto part = key.substr(begin, dot == std::string_view::npos ? dot : dot - begin);
            if (part.empty()) {
                return nullptr;
            }
            if (!node->is_object()) {
                return nullptr;
            }
            auto it = node->find(std::string{ part });
            node = (it != node->end()) ? &(*it) : nullptr;
            if (dot == std::string_view::npos) {
                break;
            }
            begin = dot + 1;
        }
        return node;
    }

    void EngineConfig::WarnTypeMismatch(std::string_view key)
    {
        LogConfigWarn("配置键类型不符，回退默认值: " + std::string{ key });
    }
}

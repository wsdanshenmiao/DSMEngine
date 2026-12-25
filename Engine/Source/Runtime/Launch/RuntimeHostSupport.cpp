#include "RuntimeHostSupport.h"
#include "DSM/Engine/DSMEngineRuntimeApi.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <unordered_set>

namespace
{
    std::string ToLower(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return value;
    }

    bool ReadJson(const std::filesystem::path& path, nlohmann::json& result, std::string& error)
    {
        std::ifstream stream{path};
        if (!stream)
        {
            error = "无法打开 JSON 文件: " + path.string();
            return false;
        }
        try
        {
            stream >> result;
            return true;
        }
        catch (const std::exception& exception)
        {
            error = "JSON 解析失败 " + path.string() + ": " + exception.what();
            return false;
        }
    }

    bool IsPortableRelativePath(const std::filesystem::path& path)
    {
        if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory())
        {
            return false;
        }
        for (const auto& part : path)
        {
            const std::string text = part.string();
            if (text == ".." || text == ".")
            {
                return false;
            }
        }
        return true;
    }
}

namespace DSM::HostSupport
{
    bool ResolvePathWithin(
        const std::filesystem::path& root,
        const std::filesystem::path& relative,
        std::filesystem::path& result,
        std::string& error)
    {
        if (!IsPortableRelativePath(relative))
        {
            error = "产物路径必须是根目录内的规范相对路径: " + relative.generic_string();
            return false;
        }
        std::error_code ec;
        const auto canonicalRoot = std::filesystem::weakly_canonical(root, ec);
        if (ec)
        {
            error = "无法规范化根目录: " + root.string();
            return false;
        }
        const auto candidate = std::filesystem::weakly_canonical(canonicalRoot / relative, ec);
        if (ec || !std::filesystem::is_regular_file(candidate))
        {
            error = "模块文件不存在: " + (canonicalRoot / relative).string();
            return false;
        }
        const auto canonicalRelative = candidate.lexically_relative(canonicalRoot);
        if (canonicalRelative.empty() ||
            canonicalRelative.native().starts_with(L"..") ||
            canonicalRelative.is_absolute())
        {
            error = "模块路径越出 manifest 所在根目录: " + relative.generic_string();
            return false;
        }
        result = candidate;
        return true;
    }

    bool ReadProjectDescriptor(
        const std::filesystem::path& projectFile,
        ProjectHostInfo& result,
        std::string& error)
    {
        nlohmann::json root{};
        if (!ReadJson(projectFile, root, error))
        {
            return false;
        }
        if (!root.is_object() ||
            root.value("schemaVersion", 0) != 1 ||
            !root.contains("projectId") ||
            !root["projectId"].is_string() ||
            !root.contains("runtime") ||
            !root["runtime"].is_object())
        {
            error = "项目描述必须使用 schemaVersion=1 并提供 projectId/runtime";
            return false;
        }

        ProjectHostInfo parsed{};
        parsed.projectId = root.at("projectId").get<std::string>();
        parsed.displayName = root.value("displayName", parsed.projectId);
        parsed.projectRoot = std::filesystem::absolute(projectFile).lexically_normal().parent_path();
        if (parsed.projectId.empty() || parsed.displayName.empty())
        {
            error = "projectId 与 displayName 不得为空";
            return false;
        }

        const auto& runtime = root.at("runtime");
        const std::string contentRootText = runtime.value("contentRoot", "Content");
        const std::filesystem::path contentRootRelative{contentRootText};
        if (!IsPortableRelativePath(contentRootRelative))
        {
            error = "runtime.contentRoot 必须是项目根内的相对路径";
            return false;
        }
        std::error_code ec;
        parsed.contentRoot = std::filesystem::weakly_canonical(
            parsed.projectRoot / contentRootRelative,
            ec);
        if (ec || !std::filesystem::is_directory(parsed.contentRoot))
        {
            error = "项目 Content 根目录不存在: " + (parsed.projectRoot / contentRootRelative).string();
            return false;
        }

        if (!runtime.contains("modules") || !runtime["modules"].is_array() ||
            runtime["modules"].empty())
        {
            error = "runtime.modules 必须是非空数组";
            return false;
        }
        std::unordered_set<std::string> moduleIds{};
        for (const auto& module : runtime.at("modules"))
        {
            if (!module.is_object() || !module.contains("id") ||
                !module["id"].is_string())
            {
                error = "runtime.modules 条目缺少 id";
                return false;
            }
            const auto id = module.at("id").get<std::string>();
            if (id.empty() || !moduleIds.emplace(id).second)
            {
                error = "runtime.modules 存在空 ID 或重复 ID: " + id;
                return false;
            }
            parsed.runtimeModuleIds.push_back(id);
        }

        if (runtime.contains("plugins"))
        {
            const auto& plugins = runtime["plugins"];
            if (!plugins.is_array())
            {
                error = "runtime.plugins 必须是数组";
                return false;
            }
            std::unordered_set<std::string> pluginIds{};
            for (const auto& plugin : plugins)
            {
                if (!plugin.is_object() || !plugin.contains("id") ||
                    !plugin["id"].is_string() ||
                    plugin.at("id").get<std::string>().empty())
                {
                    error = "runtime.plugins 条目缺少 id";
                    return false;
                }
                const auto id = plugin.at("id").get<std::string>();
                if (!pluginIds.emplace(id).second)
                {
                    error = "runtime.plugins 存在重复 ID: " + id;
                    return false;
                }
                parsed.runtimePluginIds.push_back(id);
            }
        }

        if (root.contains("editor") && root["editor"].is_object() &&
            root["editor"].contains("plugins"))
        {
            const auto& plugins = root["editor"]["plugins"];
            if (!plugins.is_array())
            {
                error = "editor.plugins 必须是数组";
                return false;
            }
            std::unordered_set<std::string> pluginIds{};
            for (const auto& plugin : plugins)
            {
                if (!plugin.is_object() || !plugin.contains("id") ||
                    !plugin["id"].is_string() ||
                    plugin.at("id").get<std::string>().empty())
                {
                    error = "editor.plugins 条目缺少 id";
                    return false;
                }
                const auto id = plugin.at("id").get<std::string>();
                if (!pluginIds.emplace(id).second)
                {
                    error = "editor.plugins 存在重复 ID: " + id;
                    return false;
                }
                parsed.editorPluginIds.push_back(id);
            }
        }

        result = std::move(parsed);
        return true;
    }

    bool ReadRuntimeManifest(
        const std::filesystem::path& manifestFile,
        const ProjectHostInfo& project,
        std::vector<RuntimeManifestModule>& result,
        std::string& error)
    {
        nlohmann::json root{};
        if (!ReadJson(manifestFile, root, error))
        {
            return false;
        }
        if (!root.is_object() ||
            root.value("schemaVersion", 0) != 1 ||
            ToLower(root.value("projectId", std::string{})) != ToLower(project.projectId))
        {
            error = "runtime manifest schema 或 projectId 与项目描述不一致";
            return false;
        }
        if (!root.contains("target") || !root["target"].is_object() ||
            root["target"].value("os", std::string{}) != "windows" ||
            root["target"].value("architecture", std::string{}) != "x64")
        {
            error = "runtime manifest 目标平台或架构不匹配";
            return false;
        }
        if (root.value("engineApi", 0u) != DSM_RUNTIME_API_MAJOR ||
            root.value("engineBuildId", std::string{}) != kEngineBuildId)
        {
            error = "runtime manifest Engine API 或构建 ID 不匹配";
            return false;
        }
        if (!root.contains("modules") || !root["modules"].is_array() ||
            root["modules"].empty())
        {
            error = "runtime manifest 缺少 modules";
            return false;
        }

        std::vector<RuntimeManifestModule> modules{};
        std::unordered_set<std::string> ids{};
        const auto manifestRoot = std::filesystem::absolute(manifestFile).lexically_normal().parent_path();
        for (const auto& module : root.at("modules"))
        {
            if (!module.is_object() ||
                !module.contains("id") || !module["id"].is_string() ||
                !module.contains("path") || !module["path"].is_string() ||
                module.value("abiMajor", 0u) != DSM_PROJECT_MODULE_ABI_MAJOR ||
                module.value("abiMinor", 0u) > DSM_PROJECT_MODULE_ABI_MINOR)
            {
                error = "runtime manifest 模块描述无效或 ABI 不匹配";
                return false;
            }
            const auto id = module.at("id").get<std::string>();
            if (id.empty() || !ids.emplace(id).second)
            {
                error = "runtime manifest 存在空模块 ID 或重复 ID";
                return false;
            }
            std::filesystem::path modulePath{};
            if (!ResolvePathWithin(
                    manifestRoot,
                    std::filesystem::path{module.at("path").get<std::string>()},
                    modulePath,
                    error))
            {
                return false;
            }
            modules.push_back(RuntimeManifestModule{
                id,
                module.value("entry", std::string{"DSM_ProjectModule_GetApi"}),
                modulePath
            });
        }

        if (ids.size() != project.runtimeModuleIds.size())
        {
            error = "runtime manifest 模块集合与项目描述的 runtime.modules 不一致";
            return false;
        }
        for (const auto& id : project.runtimeModuleIds)
        {
            if (!ids.contains(id))
            {
                error = "runtime manifest 缺少项目模块: " + id;
                return false;
            }
        }

        result = std::move(modules);
        return true;
    }

    ProjectModuleSession::~ProjectModuleSession()
    {
        std::string ignored{};
        Stop(ignored);
    }

    bool ProjectModuleSession::Load(
        const std::vector<RuntimeManifestModule>& modules,
        std::string& error)
    {
        m_Modules.clear();
        m_KeepLoaded = false;
        for (const auto& record : modules)
        {
            LoadedModule loaded{};
            loaded.id = record.id;
            loaded.handle = LoadLibraryW(record.modulePath.wstring().c_str());
            if (loaded.handle == nullptr)
            {
                error = "加载项目模块失败: " + record.modulePath.string();
                m_Modules.push_back(std::move(loaded));
                FreeLoaded();
                return false;
            }
            using GetApiFn = const DSMProjectModuleApiV2* (*)(uint32_t);
            const auto getApi = reinterpret_cast<GetApiFn>(
                GetProcAddress(loaded.handle, record.entry.c_str()));
            const uint32_t hostAbi =
                (DSM_PROJECT_MODULE_ABI_MAJOR << 16u) | DSM_PROJECT_MODULE_ABI_MINOR;
            loaded.api = getApi != nullptr ? getApi(hostAbi) : nullptr;
            if (loaded.api == nullptr ||
                loaded.api->structSize < sizeof(DSMProjectModuleApiV2) ||
                loaded.api->abiMajor != DSM_PROJECT_MODULE_ABI_MAJOR ||
                loaded.api->id == nullptr ||
                record.id != loaded.api->id ||
                loaded.api->engineBuildId == nullptr ||
                loaded.api->engineBuildId != kEngineBuildId ||
                loaded.api->registerModule == nullptr ||
                loaded.api->startup == nullptr ||
                loaded.api->shutdown == nullptr)
            {
                error = "项目模块 ABI、ID 或构建版本不匹配: " + record.id;
                m_Modules.push_back(std::move(loaded));
                FreeLoaded();
                return false;
            }
            m_Modules.push_back(std::move(loaded));
        }
        return true;
    }

    void ProjectModuleSession::RollbackRegistered(LoadedModule* failed)
    {
        if (failed != nullptr)
        {
            if (failed->api != nullptr && failed->api->shutdown != nullptr)
            {
                (void)failed->api->shutdown(failed->state);
            }
            failed->registered = false;
            failed->started = false;
        }
        for (auto it = m_Modules.rbegin(); it != m_Modules.rend(); ++it)
        {
            if (it->registered)
            {
                (void)it->api->shutdown(it->state);
                it->registered = false;
                it->started = false;
            }
        }
    }

    bool ProjectModuleSession::Start(
        const DSMHostServiceTableV2& services,
        std::string& error)
    {
        for (auto& module : m_Modules)
        {
            void* state = nullptr;
            const int32_t result = module.api->registerModule(&services, &state);
            module.state = state;
            if (result != 0)
            {
                error = "项目模块 Register 失败: " + module.id;
                RollbackRegistered(&module);
                FreeLoaded();
                return false;
            }
            module.registered = true;
        }
        for (auto& module : m_Modules)
        {
            const int32_t result = module.api->startup(module.state);
            if (result != 0)
            {
                error = "项目模块 Startup 失败: " + module.id;
                RollbackRegistered();
                FreeLoaded();
                return false;
            }
            module.started = true;
        }
        return true;
    }

    bool ProjectModuleSession::Stop(std::string& error)
    {
        bool ok = true;
        for (auto it = m_Modules.rbegin(); it != m_Modules.rend(); ++it)
        {
            if (it->registered)
            {
                const int32_t result = it->api->shutdown(it->state);
                if (result != 0)
                {
                    if (ok)
                    {
                        error = "项目模块 Shutdown 失败，拒绝卸载: " + it->id;
                    }
                    ok = false;
                    m_KeepLoaded = true;
                }
                it->registered = false;
                it->started = false;
            }
        }
        if (ok)
        {
            FreeLoaded();
        }
        return ok;
    }

    bool ProjectModuleSession::ValidateProject(std::string& error)
    {
        for (auto it = m_Modules.rbegin(); it != m_Modules.rend(); ++it)
        {
            if (it->api != nullptr && it->api->validateProject != nullptr)
            {
                const int32_t result = it->api->validateProject(it->state);
                if (result != 0)
                {
                    error = "项目模块项目验证失败: " + it->id +
                        " (result=" + std::to_string(result) + ")";
                    return false;
                }
            }
        }
        return true;
    }

    std::vector<std::string> ProjectModuleSession::GetIds() const
    {
        std::vector<std::string> ids{};
        ids.reserve(m_Modules.size());
        for (const auto& module : m_Modules)
        {
            ids.push_back(module.id);
        }
        return ids;
    }

    void ProjectModuleSession::FreeLoaded()
    {
        if (m_KeepLoaded)
        {
            return;
        }
        for (auto it = m_Modules.rbegin(); it != m_Modules.rend(); ++it)
        {
            if (it->handle != nullptr)
            {
                FreeLibrary(it->handle);
                it->handle = nullptr;
            }
            it->api = nullptr;
            it->state = nullptr;
        }
        m_Modules.clear();
    }
}

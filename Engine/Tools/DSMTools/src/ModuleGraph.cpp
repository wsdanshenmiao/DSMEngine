#include "Common.hpp"

#include <algorithm>
#include <functional>
#include <iostream>
#include <optional>
#include <set>
#include <system_error>
#include <unordered_map>
#include <unordered_set>

namespace dsm::tools
{
    namespace
    {
        struct ValidationContext
        {
            std::filesystem::path root;
            std::vector<std::string> errors;
            std::unordered_map<std::string, std::string> targetOwners;
            std::unordered_map<std::string, std::string> pluginIds;

            void addError(std::string message)
            {
                errors.push_back(std::move(message));
            }
        };

        struct SourcePlugin
        {
            std::string id;
            std::string target;
            std::vector<std::string> hosts;
            std::string phase;
            std::string file;
        };

        bool string_ends_with_ci(std::string_view value, std::string_view suffix)
        {
            if (value.size() < suffix.size())
            {
                return false;
            }
            return to_lower_ascii(std::string{value.substr(
                       value.size() - suffix.size())}) ==
                to_lower_ascii(std::string{suffix});
        }

        std::string optional_string(const Json& object, const char* key)
        {
            const auto iterator = object.find(key);
            if (iterator == object.end() || !iterator->is_string())
            {
                return {};
            }
            return iterator->get<std::string>();
        }

        bool has_integer_value(const Json& object, const char* key, int expected)
        {
            const auto iterator = object.find(key);
            return iterator != object.end() && iterator->is_number_integer() &&
                iterator->get<int>() == expected;
        }

        std::vector<std::string> read_string_array(
            ValidationContext& context,
            const Json& object,
            const char* key,
            const std::string& label,
            bool missingIsError)
        {
            const auto iterator = object.find(key);
            if (iterator == object.end() || iterator->is_null())
            {
                if (missingIsError)
                {
                    context.addError(label + " 必须是数组");
                }
                return {};
            }
            if (!iterator->is_array())
            {
                context.addError(label + " 必须是数组");
                return {};
            }
            std::vector<std::string> items;
            std::set<std::string> unique;
            for (const auto& value : *iterator)
            {
                if (!value.is_string() ||
                    trim_ascii(value.get<std::string>()).empty())
                {
                    context.addError(label + " 含空值");
                    continue;
                }
                const auto item = value.get<std::string>();
                if (!unique.insert(item).second)
                {
                    context.addError(label + " 含重复值");
                    continue;
                }
                items.push_back(item);
            }
            return items;
        }

        std::optional<std::filesystem::path> contained_path(
            ValidationContext& context,
            const std::filesystem::path& base,
            const std::string& relative,
            const std::string& label)
        {
            try
            {
                return resolve_safe_relative_path(base, relative, label);
            }
            catch (const ToolError&)
            {
                context.addError(label + " 无效或越界: " + relative);
                return std::nullopt;
            }
        }

        std::vector<std::filesystem::path> collect_matching_files(
            const std::filesystem::path& root,
            std::string_view suffix,
            const std::string& excludedComponent = {})
        {
            std::vector<std::filesystem::path> files;
            std::error_code error;
            if (!std::filesystem::is_directory(root, error) || error)
            {
                return files;
            }
            std::filesystem::recursive_directory_iterator iterator(
                root,
                std::filesystem::directory_options::skip_permission_denied,
                error);
            const std::filesystem::recursive_directory_iterator end;
            while (!error && iterator != end)
            {
                std::error_code statusError;
                if (iterator->is_regular_file(statusError) && !statusError &&
                    string_ends_with_ci(
                        path_to_utf8(iterator->path().filename()),
                        suffix))
                {
                    bool excluded = false;
                    if (!excludedComponent.empty())
                    {
                        const std::string excludedLower =
                            to_lower_ascii(excludedComponent);
                        for (const auto& component :
                             iterator->path().lexically_relative(root))
                        {
                            if (to_lower_ascii(path_to_utf8(component)) ==
                                excludedLower)
                            {
                                excluded = true;
                                break;
                            }
                        }
                    }
                    if (!excluded)
                    {
                        files.push_back(iterator->path());
                    }
                }
                iterator.increment(error);
            }
            std::sort(
                files.begin(),
                files.end(),
                [](const auto& left, const auto& right)
                {
                    return to_lower_ascii(path_to_generic_utf8(left)) <
                        to_lower_ascii(path_to_generic_utf8(right));
                });
            return files;
        }

        std::optional<SourcePlugin> read_source_plugin(
            ValidationContext& context,
            const std::filesystem::path& file,
            const std::string& category)
        {
            Json manifest;
            try
            {
                manifest = read_json_file(file, "插件 manifest");
            }
            catch (const std::exception& error)
            {
                context.addError(
                    "插件 manifest JSON 无效: " + path_to_utf8(file) +
                    ": " + error.what());
                return std::nullopt;
            }
            const std::array<const char*, 15> required{
                "schemaVersion",
                "id",
                "displayName",
                "version",
                "buildTarget",
                "module",
                "entry",
                "hosts",
                "loadPhase",
                "engineApi",
                "editorApi",
                "pluginAbi",
                "requires",
                "provides",
                "capabilities"};
            for (const auto* key : required)
            {
                if (!manifest.contains(key))
                {
                    context.addError(
                        "插件源码 manifest 缺少 " + std::string{key} +
                        ": " + path_to_utf8(file));
                    return std::nullopt;
                }
            }
            if (!has_integer_value(manifest, "schemaVersion", 1))
            {
                context.addError(
                    "插件源码 manifest schemaVersion 必须为 1: " +
                    path_to_utf8(file));
            }
            if (!has_integer_value(manifest, "pluginAbi", 2))
            {
                context.addError(
                    "插件源码 manifest pluginAbi 必须为 2: " +
                    path_to_utf8(file));
            }
            const auto target = optional_string(manifest, "buildTarget");
            if (trim_ascii(target).empty())
            {
                context.addError(
                    "插件源码 manifest buildTarget 必须是构建目标名字符串: " +
                    path_to_utf8(file));
            }
            if (manifest.contains("target"))
            {
                context.addError(
                    "插件源码 manifest 不得包含部署字段 target，构建目标请使用 "
                    "buildTarget: " + path_to_utf8(file));
            }
            for (const auto* generated :
                {"engineBuildId", "sha256"})
            {
                if (manifest.contains(generated))
                {
                    context.addError(
                        "插件源码 manifest 不得包含生成字段 " +
                        std::string{generated} + ": " + path_to_utf8(file));
                }
            }
            const auto phase = optional_string(manifest, "loadPhase");
            if (phase != "runtime" && phase != "editor" &&
                phase != "engine" && phase != "project")
            {
                context.addError(
                    "插件 loadPhase 无效: " + path_to_utf8(file));
            }
            const auto hosts = read_string_array(
                context,
                manifest,
                "hosts",
                "插件 hosts: " + path_to_utf8(file.filename()),
                false);
            if (hosts.empty())
            {
                context.addError(
                    "插件 hosts 不能为空: " + path_to_utf8(file));
            }
            const bool hasRuntime =
                std::find(hosts.begin(), hosts.end(), "runtime") != hosts.end();
            const bool hasEditor =
                std::find(hosts.begin(), hosts.end(), "editor") != hosts.end();
            for (const auto& host : hosts)
            {
                if (host != "runtime" && host != "editor")
                {
                    context.addError(
                        "插件 hosts 含未知值 [" + host + "]: " +
                        path_to_utf8(file));
                }
            }
            if (hasRuntime && !hasEditor &&
                phase != "engine" && phase != "project")
            {
                context.addError(
                    "仅 Runtime 插件只允许 engine/project 阶段: " +
                    path_to_utf8(file));
            }
            else if (hasEditor && !hasRuntime &&
                phase != "project" && phase != "editor")
            {
                context.addError(
                    "仅 Editor 插件只允许 project/editor 阶段: " +
                    path_to_utf8(file));
            }
            else if (hasRuntime && hasEditor &&
                phase != "engine" && phase != "project")
            {
                context.addError(
                    "双 Host 插件只允许 engine/project 阶段: " +
                    path_to_utf8(file));
            }
            for (const auto* field :
                {"requires", "provides", "capabilities"})
            {
                (void)read_string_array(
                    context,
                    manifest,
                    field,
                    "插件 " + std::string{field} + ": " +
                        path_to_utf8(file.filename()),
                    false);
            }

            const auto id = optional_string(manifest, "id");
            if (trim_ascii(id).empty())
            {
                context.addError(
                    "插件 id 为空: " + path_to_utf8(file));
            }
            else
            {
                const auto inserted =
                    context.pluginIds.emplace(id, path_to_utf8(file));
                if (!inserted.second)
                {
                    context.addError(
                        "插件 ID 重复: " + id + " (" + path_to_utf8(file) +
                        ", " + inserted.first->second + ")");
                }
            }
            if (!target.empty())
            {
                const auto inserted = context.targetOwners.emplace(
                    target,
                    path_to_utf8(file));
                if (!inserted.second)
                {
                    context.addError(
                        category + " 插件 target 与现有目标重名: " + target +
                        " (" + path_to_utf8(file) + ")");
                }
            }
            return SourcePlugin{id, target, hosts, phase, path_to_utf8(file)};
        }

        void test_runtime_manifest(
            ValidationContext& context,
            const std::filesystem::path& manifestPath,
            const Json& descriptor)
        {
            Json manifest;
            try
            {
                manifest = read_json_file(manifestPath, "Runtime manifest");
            }
            catch (const std::exception&)
            {
                context.addError(
                    "Runtime manifest JSON 无效: " +
                    path_to_utf8(manifestPath));
                return;
            }
            if (!has_integer_value(manifest, "schemaVersion", 1) ||
                optional_string(manifest, "projectId") !=
                    optional_string(descriptor, "projectId"))
            {
                context.addError(
                    "Runtime manifest schema 或 projectId 不匹配: " +
                    path_to_utf8(manifestPath));
                return;
            }
            const auto targetIterator = manifest.find("target");
            const bool targetValid =
                targetIterator != manifest.end() && targetIterator->is_object() &&
                optional_string(*targetIterator, "os") == "windows" &&
                optional_string(*targetIterator, "architecture") == "x64";
            if (!targetValid ||
                !has_integer_value(manifest, "engineApi", 1))
            {
                context.addError(
                    "Runtime manifest 平台/架构/Engine API 不匹配: " +
                    path_to_utf8(manifestPath));
            }
            const auto runtimeIterator = descriptor.find("runtime");
            const Json* declaredModules = nullptr;
            if (runtimeIterator != descriptor.end() &&
                runtimeIterator->is_object())
            {
                const auto modulesIterator = runtimeIterator->find("modules");
                if (modulesIterator != runtimeIterator->end() &&
                    modulesIterator->is_array())
                {
                    declaredModules = &(*modulesIterator);
                }
            }
            const auto manifestModulesIterator = manifest.find("modules");
            const Json* manifestModules = nullptr;
            if (manifestModulesIterator != manifest.end() &&
                manifestModulesIterator->is_array())
            {
                manifestModules = &(*manifestModulesIterator);
            }
            if (declaredModules == nullptr || manifestModules == nullptr)
            {
                context.addError(
                    "Runtime manifest modules 无效: " +
                    path_to_utf8(manifestPath));
                return;
            }
            if (manifestModules->size() != declaredModules->size())
            {
                context.addError(
                    "Runtime manifest 模块数量与项目描述不一致: " +
                    path_to_utf8(manifestPath));
            }
            const auto manifestRoot = manifestPath.parent_path();
            for (const auto& declared : *declaredModules)
            {
                if (!declared.is_object())
                {
                    continue;
                }
                const auto id = optional_string(declared, "id");
                const Json* entry = nullptr;
                for (const auto& candidate : *manifestModules)
                {
                    if (candidate.is_object() &&
                        optional_string(candidate, "id") == id)
                    {
                        entry = &candidate;
                        break;
                    }
                }
                if (entry == nullptr)
                {
                    context.addError(
                        "Runtime manifest 缺少模块 " + id + ": " +
                        path_to_utf8(manifestPath));
                    continue;
                }
                const auto moduleRelative = optional_string(*entry, "path");
                const auto modulePath = contained_path(
                    context,
                    manifestRoot,
                    moduleRelative,
                    "Runtime manifest 模块路径 " + id);
                std::error_code error;
                if (!modulePath ||
                    !std::filesystem::is_regular_file(*modulePath, error) ||
                    error)
                {
                    context.addError(
                        "Runtime manifest 模块路径无效或不存在: " + id +
                        " -> " + moduleRelative);
                }
                const auto majorIt = entry->find("abiMajor");
                const auto minorIt = entry->find("abiMinor");
                if (majorIt == entry->end() ||
                    !majorIt->is_number_integer() ||
                    majorIt->get<int>() != 2 ||
                    (minorIt != entry->end() &&
                        (!minorIt->is_number_integer() ||
                            minorIt->get<int>() > 0)))
                {
                    context.addError(
                        "Runtime manifest 模块 ABI 不匹配: " + id);
                }
            }
        }

        void validate_engine_module_graph(
            ValidationContext& context,
            const Json& data,
            const std::filesystem::path& manifestPath)
        {
            if (!has_integer_value(data, "schemaVersion", 1))
            {
                context.addError(
                    "CMake 生成的模块图 schemaVersion 必须为 1: " +
                    path_to_utf8(manifestPath));
            }
            const auto modulesIterator = data.find("engineModules");
            if (modulesIterator == data.end() || !modulesIterator->is_array())
            {
                context.addError(
                    "CMake 生成的模块图缺少 engineModules 数组: " +
                    path_to_utf8(manifestPath));
                return;
            }

            std::vector<const Json*> modules;
            std::unordered_map<std::string, const Json*> byId;
            for (const auto& value : *modulesIterator)
            {
                if (!value.is_object())
                {
                    context.addError("CMake 生成的模块图含非 object 模块");
                    continue;
                }
                modules.push_back(&value);
                const auto id = optional_string(value, "id");
                if (trim_ascii(id).empty())
                {
                    context.addError("CMake 生成的模块图存在缺少 id 的模块");
                    continue;
                }
                if (!byId.emplace(id, &value).second)
                {
                    context.addError("重复模块 id: " + id);
                    continue;
                }
                if (!context.targetOwners.emplace(
                        id,
                        "CMake generated module graph").second)
                {
                    context.addError("重复目标名: " + id);
                }
            }

            std::unordered_set<std::string> usedExternalSystems;
            std::vector<std::string> externalOrder;
            for (const auto* module : modules)
            {
                const auto id = optional_string(*module, "id");
                const auto type = optional_string(*module, "type");
                auto publicDeps = read_string_array(
                    context,
                    *module,
                    "publicDeps",
                    "模块 " + id + " publicDeps",
                    false);
                auto privateDeps = read_string_array(
                    context,
                    *module,
                    "privateDeps",
                    "模块 " + id + " privateDeps",
                    false);
                for (const auto* deps : {&publicDeps, &privateDeps})
                {
                    for (const auto& dependency : *deps)
                    {
                        const auto dependencyIterator = byId.find(dependency);
                        if (dependencyIterator == byId.end())
                        {
                            context.addError(
                                "未知依赖: " + id + " -> " + dependency);
                            continue;
                        }
                        const auto dependencyType =
                            optional_string(*dependencyIterator->second, "type");
                        if (id != "DSMEngineRuntime" &&
                            dependencyType == "static" && type != "static")
                        {
                            context.addError(
                                "产品目标 " + id +
                                " 不得直接依赖内部静态模块 " + dependency);
                        }
                    }
                }
                const auto externalSystems = read_string_array(
                    context,
                    *module,
                    "externalSystems",
                    "模块 " + id + " externalSystems",
                    false);
                for (const auto& system : externalSystems)
                {
                    if (usedExternalSystems.insert(system).second)
                    {
                        externalOrder.push_back(system);
                    }
                }
            }

            const auto deploymentsIterator = data.find("externalDeployments");
            for (const auto& system : externalOrder)
            {
                const Json* deployment = nullptr;
                if (deploymentsIterator != data.end() &&
                    deploymentsIterator->is_object() &&
                    deploymentsIterator->contains(system))
                {
                    deployment = &(*deploymentsIterator)[system];
                }
                if (deployment == nullptr)
                {
                    if (system == "DXC" || system == "Streamline")
                    {
                        context.addError(
                            "CMake 模块图缺少外部系统部署定义: " + system);
                    }
                    continue;
                }
                if (!deployment->is_object())
                {
                    context.addError(
                        "外部系统部署定义必须是 object: " + system);
                    continue;
                }
                const auto files = read_string_array(
                    context,
                    *deployment,
                    "files",
                    "外部系统 " + system + " files",
                    true);
                if (files.empty())
                {
                    context.addError("外部系统 " + system + " 没有运行文件列表");
                }
                if (system == "DXC" &&
                    trim_ascii(optional_string(*deployment, "version")).empty())
                {
                    context.addError("CMake 模块图的 DXC 部署缺少固定版本");
                }
                const auto source = optional_string(*deployment, "source");
                if (!source.empty())
                {
                    const auto sourceDirectory = contained_path(
                        context,
                        context.root,
                        source,
                        "外部系统 " + system + " 源目录");
                    if (sourceDirectory)
                    {
                        std::error_code error;
                        if (!std::filesystem::is_directory(*sourceDirectory, error) ||
                            error)
                        {
                            context.addError(
                                "外部系统 " + system + " 源目录不存在: " +
                                path_to_utf8(*sourceDirectory));
                        }
                        else
                        {
                            for (const auto& file : files)
                            {
                                if (!is_safe_file_name(file))
                                {
                                    context.addError(
                                        "外部系统 " + system +
                                        " 文件名含非法路径: " + file);
                                    continue;
                                }
                                const auto candidate =
                                    *sourceDirectory / path_from_utf8(file);
                                std::error_code fileError;
                                if (!std::filesystem::is_regular_file(
                                        candidate,
                                        fileError) ||
                                    fileError)
                                {
                                    context.addError(
                                        "外部系统 " + system +
                                        " 缺少运行文件: " + file);
                                }
                            }
                        }
                    }
                }
            }

            std::unordered_map<std::string, int> state;
            std::vector<std::string> stack;
            std::function<void(const std::string&)> visit =
                [&](const std::string& id)
                {
                    if (state[id] == 1)
                    {
                        std::string cycle;
                        bool started = false;
                        for (const auto& entry : stack)
                        {
                            if (entry == id)
                            {
                                started = true;
                            }
                            if (started)
                            {
                                if (!cycle.empty())
                                {
                                    cycle += " -> ";
                                }
                                cycle += entry;
                            }
                        }
                        if (!cycle.empty())
                        {
                            cycle += " -> ";
                        }
                        cycle += id;
                        context.addError("循环依赖: " + cycle);
                        return;
                    }
                    if (state[id] == 2)
                    {
                        return;
                    }
                    state[id] = 1;
                    stack.push_back(id);
                    const auto module = byId.find(id);
                    if (module != byId.end())
                    {
                        const auto deps = read_string_array(
                            context,
                            *module->second,
                            "publicDeps",
                            "模块 " + id + " publicDeps",
                            false);
                        const auto privateDeps = read_string_array(
                            context,
                            *module->second,
                            "privateDeps",
                            "模块 " + id + " privateDeps",
                            false);
                        for (const auto& dependency : deps)
                        {
                            if (byId.contains(dependency))
                            {
                                visit(dependency);
                            }
                        }
                        for (const auto& dependency : privateDeps)
                        {
                            if (byId.contains(dependency))
                            {
                                visit(dependency);
                            }
                        }
                    }
                    stack.pop_back();
                    state[id] = 2;
                };
            for (const auto* module : modules)
            {
                const auto id = optional_string(*module, "id");
                if (!id.empty())
                {
                    visit(id);
                }
            }
        }
    }

    ModuleGraphValidationResult validate_module_graph(
        const ValidateModuleGraphOptions& options)
    {
        ValidationContext context;
        context.root = normalized_absolute(options.root);
        std::error_code rootError;
        if (!std::filesystem::is_directory(context.root, rootError) || rootError)
        {
            throw ToolError(
                "仓库根目录不存在或不是目录: " + path_to_utf8(context.root));
        }

        std::filesystem::path manifestPath;
        if (!options.manifest.empty())
        {
            manifestPath = options.manifest.is_absolute()
                ? normalized_absolute(options.manifest)
                : normalized_absolute(context.root / options.manifest);
        }
        else
        {
            const auto defaultManifest =
                context.root / "build" / "cmake" / "engine" / "generated" /
                "dsm_modules.json";
            std::error_code error;
            if (std::filesystem::is_regular_file(defaultManifest, error) && !error)
            {
                manifestPath = normalized_absolute(defaultManifest);
            }
        }
        const bool hasManifest = !manifestPath.empty();
        std::size_t moduleCount = 0;
        if (hasManifest)
        {
            if (!std::filesystem::is_regular_file(manifestPath))
            {
                throw ToolError(
                    "CMake 生成的模块图不存在: " + path_to_utf8(manifestPath));
            }
            const Json data = read_json_file(
                manifestPath,
                "CMake 生成的模块图");
            const auto iterator = data.find("engineModules");
            if (iterator != data.end() && iterator->is_array())
            {
                moduleCount = iterator->size();
            }
            validate_engine_module_graph(context, data, manifestPath);
        }

        std::filesystem::path selectedProject;
        std::optional<Json> selectedDescriptor;
        std::vector<std::filesystem::path> projectDirectories;
        if (!options.projectFile.empty())
        {
            selectedProject = options.projectFile.is_absolute()
                ? normalized_absolute(options.projectFile)
                : normalized_absolute(context.root / options.projectFile);
            std::error_code error;
            if (!std::filesystem::is_regular_file(selectedProject, error) || error)
            {
                context.addError(
                    "项目描述不存在: " + path_to_utf8(selectedProject));
            }
            else if (!string_ends_with_ci(
                         path_to_utf8(selectedProject.extension()),
                         ".dsmproj"))
            {
                context.addError(
                    "ProjectFile 必须使用 .dsmproj 扩展名: " +
                    path_to_utf8(selectedProject));
            }
            else
            {
                projectDirectories.push_back(selectedProject.parent_path());
            }
        }
        else
        {
            const auto projectsRoot = context.root / "Projects";
            std::error_code error;
            if (std::filesystem::is_directory(projectsRoot, error) && !error)
            {
                std::filesystem::directory_iterator iterator(
                    projectsRoot,
                    std::filesystem::directory_options::skip_permission_denied,
                    error);
                const std::filesystem::directory_iterator end;
                while (!error && iterator != end)
                {
                    std::error_code statusError;
                    if (iterator->is_directory(statusError) && !statusError)
                    {
                        projectDirectories.push_back(iterator->path());
                    }
                    iterator.increment(error);
                }
                std::sort(
                    projectDirectories.begin(),
                    projectDirectories.end(),
                    [](const auto& left, const auto& right)
                    {
                        return to_lower_ascii(path_to_utf8(left.filename())) <
                            to_lower_ascii(path_to_utf8(right.filename()));
                    });
            }
        }

        std::size_t projectCount = 0;
        for (const auto& projectDirectory : projectDirectories)
        {
            auto projectFiles = collect_matching_files(
                projectDirectory,
                ".dsmproj");
            projectFiles.erase(
                std::remove_if(
                    projectFiles.begin(),
                    projectFiles.end(),
                    [&](const auto& file)
                    {
                        return !path_equal(
                            file.parent_path(),
                            projectDirectory);
                    }),
                projectFiles.end());
            if (projectFiles.empty())
            {
                continue;
            }
            if (projectFiles.size() > 1)
            {
                context.addError(
                    "每个项目目录只能有一个 .dsmproj: " +
                    path_to_utf8(projectDirectory));
                continue;
            }
            const auto descriptorPath = normalized_absolute(projectFiles.front());
            ++projectCount;
            Json descriptor;
            try
            {
                descriptor = read_json_file(descriptorPath, "项目描述");
            }
            catch (const std::exception&)
            {
                context.addError(
                    "项目描述 JSON 无效: " + path_to_utf8(descriptorPath));
                continue;
            }
            if (path_equal(descriptorPath, selectedProject))
            {
                selectedDescriptor = descriptor;
            }
            if (!has_integer_value(descriptor, "schemaVersion", 1) ||
                trim_ascii(optional_string(descriptor, "projectId")).empty() ||
                trim_ascii(optional_string(descriptor, "displayName")).empty())
            {
                context.addError(
                    "项目描述必须使用 schemaVersion=1 并提供 "
                    "projectId/displayName: " + path_to_utf8(descriptorPath));
            }
            for (const auto* forbidden :
                {"modules", "plugins", "tools"})
            {
                if (descriptor.contains(forbidden))
                {
                    context.addError(
                        "项目描述顶层不得出现 " + std::string{forbidden} +
                        "，请放入 runtime/editor/build 命名空间: " +
                        path_to_utf8(descriptorPath));
                }
            }

            const Json* runtime = nullptr;
            const auto runtimeIt = descriptor.find("runtime");
            if (runtimeIt != descriptor.end() && runtimeIt->is_object())
            {
                runtime = &(*runtimeIt);
            }
            const Json* moduleEntries = nullptr;
            if (runtime != nullptr)
            {
                const auto modulesIt = runtime->find("modules");
                if (modulesIt != runtime->end() && modulesIt->is_array() &&
                    !modulesIt->empty())
                {
                    moduleEntries = &(*modulesIt);
                }
            }
            if (moduleEntries == nullptr)
            {
                context.addError(
                    "项目描述缺少 runtime.modules: " +
                    path_to_utf8(descriptorPath));
            }
            else
            {
                std::unordered_set<std::string> moduleIds;
                for (const auto& entry : *moduleEntries)
                {
                    if (!entry.is_object())
                    {
                        context.addError(
                            "runtime.modules 条目必须是 object: " +
                            path_to_utf8(descriptorPath));
                        continue;
                    }
                    const auto id = optional_string(entry, "id");
                    const auto target = optional_string(entry, "target");
                    if (trim_ascii(id).empty() || trim_ascii(target).empty())
                    {
                        context.addError(
                            "runtime.modules 条目缺少 id/target: " +
                            path_to_utf8(descriptorPath));
                        continue;
                    }
                    if (!moduleIds.insert(id).second)
                    {
                        context.addError("重复 runtime module id: " + id);
                    }
                    if (!context.targetOwners
                             .emplace(target, path_to_utf8(descriptorPath))
                             .second)
                    {
                        context.addError("项目模块 target 重名: " + target);
                    }
                    const auto sourceDirectory =
                        moduleEntries->size() == 1
                        ? projectDirectory / "Source"
                        : projectDirectory / "Source" /
                            path_from_utf8(target);
                    std::error_code error;
                    bool hasSource = false;
                    if (std::filesystem::is_directory(sourceDirectory, error) &&
                        !error)
                    {
                        const auto sourceFiles = collect_matching_files(
                            sourceDirectory,
                            ".cpp");
                        hasSource = std::any_of(
                            sourceFiles.begin(),
                            sourceFiles.end(),
                            [&](const auto& file)
                            {
                                return path_equal(
                                    file.parent_path(),
                                    sourceDirectory);
                            });
                    }
                    if (!hasSource)
                    {
                        context.addError(
                            "项目 Runtime 模块缺少源码: " + target + " -> " +
                            path_to_utf8(sourceDirectory));
                    }
                }

                const auto contentRootValue =
                    optional_string(*runtime, "contentRoot");
                if (!contentRootValue.empty())
                {
                    const auto contentRoot = contained_path(
                        context,
                        projectDirectory,
                        contentRootValue,
                        "项目 runtime.contentRoot");
                    std::error_code contentError;
                    if (!contentRoot ||
                        !std::filesystem::is_directory(*contentRoot, contentError) ||
                        contentError)
                    {
                        context.addError(
                            "项目 runtime.contentRoot 无效: " +
                            path_to_utf8(descriptorPath));
                    }
                    else
                    {
                        const auto startupScene =
                            optional_string(*runtime, "startupScene");
                        if (!startupScene.empty())
                        {
                            if (startupScene.rfind("/Game/", 0) != 0 ||
                                !string_ends_with_ci(
                                    startupScene,
                                    ".dsmscene"))
                            {
                                context.addError(
                                    "runtime.startupScene 必须使用 /Game/ 下的 "
                                    ".dsmscene: " + startupScene);
                            }
                            else
                            {
                                const auto relativeScene =
                                    startupScene.substr(6);
                                const auto scenePath = contained_path(
                                    context,
                                    *contentRoot,
                                    relativeScene,
                                    "runtime.startupScene");
                                std::error_code sceneError;
                                if (!scenePath ||
                                    !std::filesystem::is_regular_file(
                                        *scenePath,
                                        sceneError) ||
                                    sceneError)
                                {
                                    context.addError(
                                        "runtime.startupScene 不存在或越界: " +
                                        startupScene);
                                }
                            }
                        }
                    }
                }
            }

            std::unordered_map<std::string, SourcePlugin> sourcePlugins;
            const auto pluginRoot = projectDirectory / "Plugins";
            for (const auto& manifestFile : collect_matching_files(
                     pluginRoot,
                     ".dsmplugin.json"))
            {
                auto plugin = read_source_plugin(
                    context,
                    manifestFile,
                    "project");
                if (!plugin)
                {
                    continue;
                }
                if (!sourcePlugins.emplace(plugin->id, *plugin).second)
                {
                    context.addError(
                        "项目插件 ID 重复: " + plugin->id);
                }
            }

            std::unordered_set<std::string> declaredRuntimePlugins;
            std::unordered_set<std::string> declaredEditorPlugins;
            if (runtime != nullptr)
            {
                const auto runtimePluginsIt = runtime->find("plugins");
                if (runtimePluginsIt != runtime->end() &&
                    runtimePluginsIt->is_array())
                {
                    for (const auto& declared : *runtimePluginsIt)
                    {
                        if (!declared.is_object())
                        {
                            continue;
                        }
                        const auto id = optional_string(declared, "id");
                        if (trim_ascii(id).empty())
                        {
                            context.addError(
                                "runtime.plugins 条目缺少 id: " +
                                path_to_utf8(descriptorPath));
                            continue;
                        }
                        if (!declaredRuntimePlugins.insert(id).second)
                        {
                            context.addError(
                                "runtime.plugins 声明重复: " + id);
                            continue;
                        }
                        const auto source = sourcePlugins.find(id);
                        if (source == sourcePlugins.end())
                        {
                            context.addError(
                                "runtime.plugins 声明的插件没有源码 manifest: " +
                                id);
                        }
                        else if (std::find(
                                     source->second.hosts.begin(),
                                     source->second.hosts.end(),
                                     "runtime") == source->second.hosts.end())
                        {
                            context.addError(
                                "runtime.plugins 声明的插件未提供 runtime host: " +
                                id);
                        }
                    }
                }
            }
            const auto editorIt = descriptor.find("editor");
            if (editorIt != descriptor.end() && editorIt->is_object())
            {
                const auto editorPluginsIt = editorIt->find("plugins");
                if (editorPluginsIt != editorIt->end() &&
                    editorPluginsIt->is_array())
                {
                    for (const auto& declared : *editorPluginsIt)
                    {
                        if (!declared.is_object())
                        {
                            continue;
                        }
                        const auto id = optional_string(declared, "id");
                        if (trim_ascii(id).empty())
                        {
                            context.addError(
                                "editor.plugins 条目缺少 id: " +
                                path_to_utf8(descriptorPath));
                            continue;
                        }
                        if (!declaredEditorPlugins.insert(id).second)
                        {
                            context.addError(
                                "editor.plugins 声明重复: " + id);
                            continue;
                        }
                        const auto source = sourcePlugins.find(id);
                        if (source == sourcePlugins.end())
                        {
                            context.addError(
                                "editor.plugins 声明的插件没有源码 manifest: " +
                                id);
                        }
                        else if (std::find(
                                     source->second.hosts.begin(),
                                     source->second.hosts.end(),
                                     "editor") == source->second.hosts.end())
                        {
                            context.addError(
                                "editor.plugins 声明的插件未提供 editor host: " +
                                id);
                        }
                    }
                }
            }
            for (const auto& pair : sourcePlugins)
            {
                const auto& plugin = pair.second;
                const bool runtimeDeclared =
                    declaredRuntimePlugins.contains(plugin.id);
                const bool editorDeclared =
                    declaredEditorPlugins.contains(plugin.id);
                if (!runtimeDeclared && !editorDeclared)
                {
                    context.addError(
                        "项目存在未在 runtime.plugins 或 editor.plugins "
                        "声明的插件: " + plugin.id);
                }
                const bool hasRuntime = std::find(
                    plugin.hosts.begin(),
                    plugin.hosts.end(),
                    "runtime") != plugin.hosts.end();
                const bool hasEditor = std::find(
                    plugin.hosts.begin(),
                    plugin.hosts.end(),
                    "editor") != plugin.hosts.end();
                if (hasRuntime && !runtimeDeclared)
                {
                    context.addError(
                        "项目 Runtime 插件未在 runtime.plugins 声明: " +
                        plugin.id);
                }
                if (hasEditor && !editorDeclared)
                {
                    context.addError(
                        "项目 Editor 插件未在 editor.plugins 声明: " +
                        plugin.id);
                }
            }

            const auto buildIt = descriptor.find("build");
            if (buildIt != descriptor.end() && buildIt->is_object())
            {
                const auto toolsIt = buildIt->find("tools");
                if (toolsIt != buildIt->end() && toolsIt->is_array())
                {
                    std::unordered_set<std::string> toolIds;
                    for (const auto& entry : *toolsIt)
                    {
                        if (!entry.is_object())
                        {
                            continue;
                        }
                        const auto id = optional_string(entry, "id");
                        const auto target = optional_string(entry, "target");
                        const auto source = optional_string(entry, "source");
                        if (trim_ascii(id).empty() ||
                            trim_ascii(target).empty() ||
                            trim_ascii(source).empty())
                        {
                            context.addError(
                                "build.tools 条目缺少 id/target/source: " +
                                path_to_utf8(descriptorPath));
                            continue;
                        }
                        if (!toolIds.insert(id).second)
                        {
                            context.addError("build.tools id 重复: " + id);
                        }
                        if (!context.targetOwners
                                 .emplace(target, path_to_utf8(descriptorPath))
                                 .second)
                        {
                            context.addError(
                                "项目 tools target 重名: " + target);
                        }
                        const auto sourcePath = contained_path(
                            context,
                            projectDirectory,
                            source,
                            "项目目标源码目录");
                        std::error_code sourceError;
                        if (!sourcePath ||
                            !std::filesystem::is_directory(
                                *sourcePath,
                                sourceError) ||
                            sourceError)
                        {
                            context.addError(
                                "项目目标源码目录不存在或越界: " + source);
                        }
                    }
                }
            }

            if (!options.skipRuntimeManifest)
            {
                auto runtimeManifests = collect_matching_files(
                    projectDirectory,
                    ".runtime.json",
                    "Intermediate");
                if (!options.configurationDirectory.empty())
                {
                    const std::string expected =
                        to_lower_ascii(options.configurationDirectory);
                    runtimeManifests.erase(
                        std::remove_if(
                            runtimeManifests.begin(),
                            runtimeManifests.end(),
                            [&](const auto& file)
                            {
                                return to_lower_ascii(path_to_utf8(
                                           file.parent_path().filename())) !=
                                    expected;
                            }),
                        runtimeManifests.end());
                }
                for (const auto& manifestFile : runtimeManifests)
                {
                    test_runtime_manifest(
                        context,
                        normalized_absolute(manifestFile),
                        descriptor);
                }
            }
        }

        if (!options.runtimeManifest.empty() &&
            !options.skipRuntimeManifest)
        {
            const auto runtimeManifest = options.runtimeManifest.is_absolute()
                ? normalized_absolute(options.runtimeManifest)
                : normalized_absolute(context.root / options.runtimeManifest);
            std::error_code error;
            if (!std::filesystem::is_regular_file(runtimeManifest, error) || error)
            {
                context.addError(
                    "RuntimeManifest 不存在: " +
                    path_to_utf8(runtimeManifest));
            }
            else if (selectedDescriptor)
            {
                test_runtime_manifest(
                    context,
                    runtimeManifest,
                    *selectedDescriptor);
            }
        }

        for (const auto& manifestFile : collect_matching_files(
                 context.root / "Engine" / "Plugins",
                 ".dsmplugin.json"))
        {
            (void)read_source_plugin(context, manifestFile, "engine");
        }

        ModuleGraphValidationResult result;
        result.ok = context.errors.empty();
        result.manifest = hasManifest ? path_to_utf8(manifestPath) : "";
        result.moduleCount = moduleCount;
        result.projectCount = projectCount;
        result.pluginCount = context.pluginIds.size();
        result.errors = context.errors;

        if (options.jsonOutput)
        {
            Json output;
            output["ok"] = result.ok;
            if (hasManifest)
            {
                output["manifest"] = result.manifest;
            }
            else
            {
                output["manifest"] = nullptr;
            }
            output["moduleCount"] = result.moduleCount;
            output["projectCount"] = result.projectCount;
            output["pluginCount"] = result.pluginCount;
            output["errors"] = result.errors;
            std::cout << output.dump(2) << "\n";
        }
        else if (result.ok)
        {
            if (hasManifest)
            {
                std::cout << "模块图检查通过：" << result.moduleCount
                          << " 个 Engine 模块，" << result.projectCount
                          << " 个项目，" << result.pluginCount << " 个插件\n";
            }
            else
            {
                std::cout << "模块图检查通过：" << result.projectCount
                          << " 个项目，" << result.pluginCount
                          << " 个插件（尚未加载 CMake 生成的模块图）\n";
            }
        }
        else
        {
            for (const auto& error : result.errors)
            {
                std::cerr << "ERROR: " << error << "\n";
            }
        }
        return result;
    }
}

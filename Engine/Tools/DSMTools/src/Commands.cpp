#include "Common.hpp"

#include <algorithm>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <system_error>
#include <unordered_map>
#include <unordered_set>

namespace dsm::tools
{
    namespace
    {
        struct CaseInsensitiveLess
        {
            bool operator()(const std::string& left, const std::string& right) const
            {
                const std::string leftLower = to_lower_ascii(left);
                const std::string rightLower = to_lower_ascii(right);
                if (leftLower != rightLower)
                {
                    return leftLower < rightLower;
                }
                return left < right;
            }
        };

        const Json& require_object_value(const Json& value, const std::string& label)
        {
            if (!value.is_object())
            {
                throw ToolError(label + " 必须是 JSON object");
            }
            return value;
        }

        const Json& require_array_value(const Json& value, const std::string& label)
        {
            if (!value.is_array())
            {
                throw ToolError(label + " 必须是 JSON array");
            }
            return value;
        }

        std::string require_string_value(
            const Json& object,
            const char* key,
            const std::string& label)
        {
            const auto iterator = object.find(key);
            if (iterator == object.end() || !iterator->is_string())
            {
                throw ToolError(label + " 缺少字符串字段 " + key);
            }
            const auto value = iterator->get<std::string>();
            if (trim_ascii(value).empty())
            {
                throw ToolError(label + " 字段 " + key + " 不能为空");
            }
            return value;
        }

        std::vector<std::string> read_string_array(
            const Json& object,
            const char* key,
            const std::string& label,
            bool required)
        {
            const auto iterator = object.find(key);
            if (iterator == object.end() || iterator->is_null())
            {
                if (required)
                {
                    throw ToolError(label + " 缺少数组字段 " + key);
                }
                return {};
            }
            if (!iterator->is_array())
            {
                throw ToolError(label + " 字段 " + key + " 必须是数组");
            }
            std::vector<std::string> result;
            std::set<std::string> seen;
            for (const auto& entry : *iterator)
            {
                if (!entry.is_string())
                {
                    throw ToolError(label + " 字段 " + key + " 含非字符串值");
                }
                const auto value = entry.get<std::string>();
                if (trim_ascii(value).empty())
                {
                    throw ToolError(label + " 字段 " + key + " 含空值");
                }
                if (!seen.insert(value).second)
                {
                    throw ToolError(label + " 字段 " + key + " 含重复值: " + value);
                }
                result.push_back(value);
            }
            return result;
        }

        void require_regular_file(
            const std::filesystem::path& path,
            const std::string& label)
        {
            std::error_code error;
            if (!std::filesystem::is_regular_file(path, error) || error)
            {
                throw ToolError(label + " 不存在: " + path_to_utf8(path));
            }
        }

        std::vector<std::filesystem::path> collect_files_recursive(
            const std::filesystem::path& root)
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
                if (iterator->is_regular_file(statusError) && !statusError)
                {
                    files.push_back(iterator->path());
                }
                iterator.increment(error);
            }
            return files;
        }

        std::vector<std::filesystem::path> collect_files_direct(
            const std::filesystem::path& root)
        {
            std::vector<std::filesystem::path> files;
            std::error_code error;
            if (!std::filesystem::is_directory(root, error) || error)
            {
                return files;
            }
            std::filesystem::directory_iterator iterator(
                root,
                std::filesystem::directory_options::skip_permission_denied,
                error);
            const std::filesystem::directory_iterator end;
            while (!error && iterator != end)
            {
                std::error_code statusError;
                if (iterator->is_regular_file(statusError) && !statusError)
                {
                    files.push_back(iterator->path());
                }
                iterator.increment(error);
            }
            return files;
        }

        void sort_paths(std::vector<std::filesystem::path>& paths)
        {
            std::sort(
                paths.begin(),
                paths.end(),
                [](const auto& left, const auto& right)
                {
                    return CaseInsensitiveLess{}(
                        path_to_generic_utf8(left),
                        path_to_generic_utf8(right));
                });
        }

        std::filesystem::path normalize_root(
            const std::filesystem::path& root,
            const std::string& label)
        {
            if (root.empty())
            {
                throw UsageError("缺少 --root: " + label);
            }
            std::error_code error;
            if (!std::filesystem::is_directory(root, error) || error)
            {
                throw ToolError(
                    "仓库根目录不存在或不是目录: " + path_to_utf8(root));
            }
            return normalized_absolute(root);
        }
    }

    void stage_runtime_closure(const StageRuntimeOptions& options)
    {
        if (!is_safe_file_name(options.target))
        {
            throw ToolError("staging 目标名不得包含路径: " + options.target);
        }
        if (!is_safe_file_name(options.configDirectory))
        {
            throw ToolError(
                "配置目录名无效: " + options.configDirectory);
        }
        const auto root = normalize_root(options.root, "stage-runtime");
        if (options.manifest.empty())
        {
            throw UsageError("缺少 --manifest");
        }
        const auto manifestPath =
            normalized_absolute(path_from_utf8(options.manifest));
        require_regular_file(manifestPath, "CMake 生成的模块图");
        const Json moduleData = read_json_file(manifestPath, "CMake 生成的模块图");

        const auto schemaIterator = moduleData.find("schemaVersion");
        if (schemaIterator == moduleData.end() || !schemaIterator->is_number_integer() ||
            schemaIterator->get<int>() != 1)
        {
            throw ToolError("CMake 生成的模块图 schemaVersion 必须为 1");
        }
        const auto& modulesValue = moduleData.find("engineModules");
        if (modulesValue == moduleData.end() || !modulesValue->is_array())
        {
            throw ToolError("CMake 生成的模块图缺少 engineModules 数组");
        }

        struct ModuleRecord
        {
            std::string id;
            std::string type;
            std::string status;
            std::string outputName;
            std::vector<std::string> publicDeps;
            std::vector<std::string> privateDeps;
            std::vector<std::string> externalSystems;
        };

        std::vector<ModuleRecord> modules;
        std::unordered_map<std::string, std::size_t> moduleIndex;
        for (std::size_t index = 0; index < modulesValue->size(); ++index)
        {
            const auto& module = require_object_value(
                (*modulesValue)[index],
                "engineModules[" + std::to_string(index) + "]");
            ModuleRecord record;
            record.id = require_string_value(
                module,
                "id",
                "engineModules[" + std::to_string(index) + "]");
            if (!moduleIndex.emplace(record.id, index).second)
            {
                throw ToolError("CMake 模块图存在重复模块 id: " + record.id);
            }
            record.type = require_string_value(
                module,
                "type",
                "模块 " + record.id);
            if (module.contains("status"))
            {
                if (!module["status"].is_string())
                {
                    throw ToolError("模块 " + record.id + " 的 status 必须是字符串");
                }
                record.status = module["status"].get<std::string>();
            }
            if (module.contains("outputName"))
            {
                if (!module["outputName"].is_string())
                {
                    throw ToolError("模块 " + record.id + " 的 outputName 必须是字符串");
                }
                record.outputName = module["outputName"].get<std::string>();
                if (!record.outputName.empty() &&
                    !is_safe_file_name(record.outputName))
                {
                    throw ToolError(
                        "模块 " + record.id + " 的 outputName 含非法路径: " +
                        record.outputName);
                }
            }
            if (record.outputName.empty())
            {
                record.outputName = record.id;
            }
            record.publicDeps = read_string_array(
                module,
                "publicDeps",
                "模块 " + record.id,
                false);
            record.privateDeps = read_string_array(
                module,
                "privateDeps",
                "模块 " + record.id,
                false);
            record.externalSystems = read_string_array(
                module,
                "externalSystems",
                "模块 " + record.id,
                false);
            modules.push_back(std::move(record));
        }

        const auto targetIterator = moduleIndex.find(options.target);
        if (targetIterator == moduleIndex.end())
        {
            throw ToolError(
                "模块清单中不存在 staging 目标: " + options.target);
        }

        std::vector<std::size_t> sharedModules;
        std::vector<std::string> externalSystems;
        std::unordered_set<std::string> externalSeen;
        std::unordered_map<std::string, int> visitState;
        std::vector<std::string> visitStack;

        std::function<void(const std::string&, const std::string&)> visit =
            [&](const std::string& id, const std::string& parent)
            {
                const auto found = moduleIndex.find(id);
                if (found == moduleIndex.end())
                {
                    if (parent.empty())
                    {
                        throw ToolError(
                            "模块清单中不存在 staging 目标: " + id);
                    }
                    throw ToolError(
                        "模块依赖不存在: " + parent + " -> " + id);
                }
                const int state = visitState[id];
                if (state == 2)
                {
                    return;
                }
                if (state == 1)
                {
                    std::string cycle;
                    bool started = false;
                    for (const auto& entry : visitStack)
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
                    throw ToolError("模块依赖存在循环: " + cycle);
                }

                visitState[id] = 1;
                visitStack.push_back(id);
                const auto& module = modules[found->second];
                if (module.type == "shared" && module.status != "legacy")
                {
                    sharedModules.push_back(found->second);
                }
                for (const auto& system : module.externalSystems)
                {
                    if (externalSeen.insert(system).second)
                    {
                        externalSystems.push_back(system);
                    }
                }
                for (const auto& dependency : module.publicDeps)
                {
                    visit(dependency, id);
                }
                for (const auto& dependency : module.privateDeps)
                {
                    visit(dependency, id);
                }
                visitStack.pop_back();
                visitState[id] = 2;
            };
        visit(options.target, "");

        const auto destination = normalized_absolute(options.destination);
        ensure_directory(destination);
        const auto engineBinaries = normalized_absolute(
            root / "Engine" / "Binaries" / path_from_utf8(options.configDirectory));

        std::vector<std::filesystem::path> searchDirectories;
        for (const auto& candidate :
            {engineBinaries, normalized_absolute(options.sourceDirectory)})
        {
            std::error_code error;
            if (!std::filesystem::is_directory(candidate, error) || error)
            {
                continue;
            }
            const bool duplicate = std::any_of(
                searchDirectories.begin(),
                searchDirectories.end(),
                [&](const auto& existing)
                {
                    return path_equal(existing, candidate);
                });
            if (!duplicate)
            {
                searchDirectories.push_back(candidate);
            }
        }

        const auto findDeployable =
            [&](const std::string& fileName) -> std::optional<std::filesystem::path>
            {
                for (const auto& directory : searchDirectories)
                {
                    std::error_code error;
                    const auto candidate = directory / path_from_utf8(fileName);
                    if (std::filesystem::is_regular_file(candidate, error) && !error)
                    {
                        return normalized_absolute(candidate);
                    }
                }
                return std::nullopt;
            };

        std::set<std::string, CaseInsensitiveLess> stagedFiles;
        const auto stageDeployable =
            [&](const std::string& fileName,
                const std::string& label,
                bool optional)
            {
                const auto source = findDeployable(fileName);
                if (!source)
                {
                    if (optional)
                    {
                        return;
                    }
                    std::string searched;
                    for (const auto& directory : searchDirectories)
                    {
                        if (!searched.empty())
                        {
                            searched += "; ";
                        }
                        searched += path_to_utf8(directory);
                    }
                    throw ToolError(
                        "依赖闭包缺少 " + label + " 文件: " + fileName +
                        "（搜索: " + searched + "）");
                }
                copy_file(
                    *source,
                    destination / path_from_utf8(fileName),
                    label,
                    true);
                stagedFiles.insert(fileName);
            };

        Json sharedOutputs = Json::array();
        for (const auto index : sharedModules)
        {
            const auto& module = modules[index];
            const std::string dllName = module.outputName + ".dll";
            stageDeployable(dllName, module.id, false);
            stageDeployable(module.outputName + ".pdb", module.id, true);
            Json output;
            output["id"] = module.id;
            output["file"] = dllName;
            sharedOutputs.push_back(std::move(output));
        }

        Json externalOutputs = Json::array();
        const auto deploymentsIterator = moduleData.find("externalDeployments");
        for (const auto& system : externalSystems)
        {
            const Json* deployment = nullptr;
            if (deploymentsIterator != moduleData.end() &&
                deploymentsIterator->is_object() &&
                deploymentsIterator->contains(system))
            {
                deployment = &(*deploymentsIterator)[system];
            }
            if (deployment == nullptr)
            {
                if (system == "DXC" || system == "Streamline")
                {
                    throw ToolError("模块清单缺少外部系统部署定义: " + system);
                }
                continue;
            }
            require_object_value(*deployment, "外部系统部署 " + system);
            if (deployment->contains("feature") &&
                (*deployment)["feature"].is_string() &&
                (*deployment)["feature"].get<std::string>() == "streamline" &&
                !options.streamline)
            {
                continue;
            }

            const auto fileIterator = deployment->find("files");
            if (fileIterator == deployment->end() || !fileIterator->is_array() ||
                fileIterator->empty())
            {
                throw ToolError("外部系统 " + system + " 部署 files 无效");
            }
            std::vector<std::string> files;
            for (const auto& fileValue : *fileIterator)
            {
                if (!fileValue.is_string())
                {
                    throw ToolError("外部系统 " + system + " files 含非字符串值");
                }
                const auto fileName = fileValue.get<std::string>();
                if (!is_safe_file_name(fileName))
                {
                    throw ToolError(
                        "外部系统 " + system + " 文件名含非法路径: " + fileName);
                }
                files.push_back(fileName);
            }

            std::filesystem::path systemSource;
            if (system == "DXC")
            {
                if (options.dxcRuntimeDirectory.empty())
                {
                    throw ToolError(
                        "未找到 DXC 运行库；请运行 "
                        "python Engine/Tools/dsm.py install-dxc，"
                        "或传入 --dxc-runtime-directory");
                }
                systemSource = normalized_absolute(options.dxcRuntimeDirectory);
                for (const auto& fileName : files)
                {
                    const auto candidate =
                        systemSource / path_from_utf8(fileName);
                    std::error_code error;
                    if (!std::filesystem::is_regular_file(candidate, error) || error)
                    {
                        std::string version = "unknown";
                        if (deployment->contains("version") &&
                            (*deployment)["version"].is_string())
                        {
                            version = (*deployment)["version"].get<std::string>();
                        }
                        throw ToolError(
                            "未找到 DXC " + version + " 运行库文件: " +
                            path_to_utf8(candidate));
                    }
                }
            }
            else
            {
                const auto sourceValue = deployment->find("source");
                if (sourceValue == deployment->end() ||
                    !sourceValue->is_string() ||
                    trim_ascii(sourceValue->get<std::string>()).empty())
                {
                    throw ToolError(
                        "外部系统 " + system + " 缺少相对 source 目录");
                }
                systemSource = resolve_safe_relative_path(
                    root,
                    sourceValue->get<std::string>(),
                    "外部系统 " + system + " source");
                std::error_code error;
                if (!std::filesystem::is_directory(systemSource, error) || error)
                {
                    throw ToolError(
                        "外部系统 " + system + " 源目录不存在: " +
                        path_to_utf8(systemSource));
                }
            }

            Json deployedFiles = Json::array();
            for (const auto& fileName : files)
            {
                const auto source = systemSource / path_from_utf8(fileName);
                require_regular_file(
                    source,
                    system + " 运行库文件");
                copy_file(
                    source,
                    destination / path_from_utf8(fileName),
                    system,
                    true);
                stagedFiles.insert(fileName);
                deployedFiles.push_back(fileName);
            }
            Json output;
            output["system"] = system;
            output["files"] = std::move(deployedFiles);
            externalOutputs.push_back(std::move(output));
        }

        Json closure;
        closure["schemaVersion"] = 1;
        closure["target"] = options.target;
        closure["config"] = options.configDirectory;
        closure["streamline"] = options.streamline;
        closure["sharedModules"] = std::move(sharedOutputs);
        closure["externalSystems"] = std::move(externalOutputs);
        Json fileList = Json::array();
        for (const auto& file : stagedFiles)
        {
            fileList.push_back(file);
        }
        closure["files"] = std::move(fileList);
        const auto closurePath =
            destination / path_from_utf8("dsm." + options.target + ".closure.json");
        write_json_file(closurePath, closure);
        std::cout << "Runtime closure staged: " << path_to_utf8(closurePath) << "\n";
    }

    void stage_sdk(const StageSdkOptions& options)
    {
        if (options.configuration != "Debug" &&
            options.configuration != "Release")
        {
            throw UsageError(
                "配置只接受 Debug 或 Release: " + options.configuration);
        }
        const auto root = normalize_root(options.root, "stage-sdk");
        const std::string configDirectory =
            options.configuration + (options.capture ? "-Capture" : "");
        const auto binaryRoot = normalized_absolute(root / "Engine" / "Binaries");
        const auto configRoot = normalized_absolute(
            binaryRoot / path_from_utf8(configDirectory));
        if (!path_is_within(binaryRoot, configRoot, false))
        {
            throw ToolError(
                "SDK 配置目录越出 Engine/Binaries: " +
                path_to_utf8(configRoot));
        }

        const auto sdkRoot = configRoot / "Sdk";
        const auto importRoot = configRoot / "ImportLibs";
        remove_all_within(configRoot, sdkRoot, false);
        remove_all_within(configRoot, importRoot, false);

        const auto includeRoot = sdkRoot / "Include";
        const auto schemaRoot = sdkRoot / "Schema";
        const auto sampleRoot = sdkRoot / "Samples" / "SamplePlugin";
        for (const auto& directory :
            {includeRoot, schemaRoot, sampleRoot, importRoot})
        {
            ensure_directory(directory);
        }

        const std::array<std::string, 4> publicHeaders{
            "DSM/Engine/ModuleExport.h",
            "DSM/Engine/DSMEngineRuntimeApi.h",
            "DSM/ProjectModuleApi/DSMProjectModuleApi.h",
            "DSM/PluginApi/DSMPluginApi.h"};
        for (const auto& relative : publicHeaders)
        {
            const auto source = root / "Engine" / "Source" / "Contracts" /
                path_from_utf8(relative);
            require_regular_file(source, "SDK 公共头");
            copy_file(
                source,
                includeRoot / path_from_utf8(relative),
                "SDK 公共头",
                false);
        }

        struct HeaderGroup
        {
            std::string source;
            std::string destination;
        };
        const std::array<HeaderGroup, 4> headerGroups{{
            {"Engine/Source/Runtime/Math/Public", "Runtime/Math"},
            {"Engine/Source/Runtime/Core/Public", "Runtime/Core"},
            {"Engine/Source/Runtime/Scene/Public", "Runtime/Scene"},
            {"Engine/Source/Runtime/EngineRuntime/Public", "Runtime/EngineRuntime"}}};
        for (const auto& group : headerGroups)
        {
            const auto sourceRoot = root / path_from_utf8(group.source);
            std::error_code error;
            if (!std::filesystem::is_directory(sourceRoot, error) || error)
            {
                throw ToolError(
                    "SDK 头文件目录不存在: " + path_to_utf8(sourceRoot));
            }
            auto headers = collect_files_recursive(sourceRoot);
            sort_paths(headers);
            for (const auto& header : headers)
            {
                const auto relative =
                    std::filesystem::relative(header, sourceRoot);
                copy_file(
                    header,
                    includeRoot / path_from_utf8(group.destination) / relative,
                    "SDK 头文件",
                    false);
            }
        }

        const auto schemaSourceRoot =
            root / "Engine" / "Source" / "Contracts" / "DSM" / "Schema";
        auto schemaFiles = collect_files_direct(schemaSourceRoot);
        schemaFiles.erase(
            std::remove_if(
                schemaFiles.begin(),
                schemaFiles.end(),
                [](const auto& path)
                {
                    const std::string name = path_to_utf8(path.filename());
                    constexpr std::string_view suffix = ".schema.json";
                    return name.size() < suffix.size() ||
                        name.compare(
                            name.size() - suffix.size(),
                            suffix.size(),
                            suffix) != 0;
                }),
            schemaFiles.end());
        sort_paths(schemaFiles);
        for (const auto& schemaFile : schemaFiles)
        {
            copy_file(
                schemaFile,
                schemaRoot / schemaFile.filename(),
                "SDK schema",
                false);
        }

        const auto sampleSource = root / "Engine" / "Plugins" / "SamplePlugin";
        auto sampleFiles = collect_files_direct(sampleSource);
        sort_paths(sampleFiles);
        for (const auto& sampleFile : sampleFiles)
        {
            copy_file(
                sampleFile,
                sampleRoot / sampleFile.filename(),
                "SDK 样例",
                false);
        }

        const std::array<std::string, 3> requiredImports{
            "DSMEngineRuntime.lib",
            "DSMEditor.lib",
            "DSMImGui.lib"};
        for (const auto& libraryName : requiredImports)
        {
            const auto source = configRoot / path_from_utf8(libraryName);
            require_regular_file(
                source,
                "SDK 导入库 " + path_to_utf8(source));
            copy_file(
                source,
                importRoot / path_from_utf8(libraryName),
                "SDK 导入库",
                false);
        }

        auto sdkFiles = collect_files_recursive(sdkRoot);
        sdkFiles.erase(
            std::remove_if(
                sdkFiles.begin(),
                sdkFiles.end(),
                [](const auto& path)
                {
                    return to_lower_ascii(path_to_utf8(path.filename())) ==
                        "sdk.json";
                }),
            sdkFiles.end());
        sort_paths(sdkFiles);
        Json includeEntries = Json::array();
        for (const auto& file : sdkFiles)
        {
            Json entry;
            entry["path"] = path_to_generic_utf8(
                std::filesystem::relative(file, sdkRoot));
            entry["sha256"] = sha256_file(file);
            includeEntries.push_back(std::move(entry));
        }

        auto importFiles = collect_files_direct(importRoot);
        sort_paths(importFiles);
        Json importEntries = Json::array();
        for (const auto& file : importFiles)
        {
            Json entry;
            entry["path"] = path_to_utf8(file.filename());
            entry["sha256"] = sha256_file(file);
            importEntries.push_back(std::move(entry));
        }

        Json manifest;
        manifest["schemaVersion"] = 1;
        manifest["configuration"] = configDirectory;
        manifest["include"] = std::move(includeEntries);
        manifest["importLibs"] = std::move(importEntries);
        write_json_file(sdkRoot / "sdk.json", manifest);
        std::cout << "SDK staged: " << path_to_utf8(sdkRoot) << "\n";
    }

    void stage_plugin(const StagePluginOptions& options)
    {
        if (!is_safe_file_name(options.target))
        {
            throw ToolError("插件 target 名不得包含路径: " + options.target);
        }
        const auto modulePath = normalized_absolute(options.modulePath);
        const auto sourceManifest =
            normalized_absolute(options.sourceManifest);
        require_regular_file(modulePath, "插件模块");
        require_regular_file(sourceManifest, "插件源码 manifest");
        Json source = read_json_file(sourceManifest, "插件源码 manifest");
        const std::array<const char*, 7> required{
            "schemaVersion",
            "id",
            "version",
            "hosts",
            "loadPhase",
            "entry",
            "pluginAbi"};
        for (const auto* key : required)
        {
            if (!source.contains(key))
            {
                throw ToolError(
                    "插件源码 manifest 缺少字段 " + std::string{key} +
                    ": " + path_to_utf8(sourceManifest));
            }
        }

        std::vector<std::filesystem::path> outputDirectories;
        for (const auto& path : options.outputDirectories)
        {
            if (path.empty())
            {
                throw ToolError(
                    "插件输出目录不能为空: " + options.target);
            }
            const auto normalized = normalized_absolute(path);
            const bool duplicate = std::any_of(
                outputDirectories.begin(),
                outputDirectories.end(),
                [&](const auto& existing)
                {
                    return path_equal(existing, normalized);
                });
            if (!duplicate)
            {
                outputDirectories.push_back(normalized);
            }
        }
        if (outputDirectories.empty())
        {
            throw UsageError("stage-plugin 至少需要一个 --output-directory");
        }

        auto pdbPath = modulePath;
        pdbPath.replace_extension(".pdb");
        std::error_code pdbError;
        const bool hasPdb =
            std::filesystem::is_regular_file(pdbPath, pdbError) && !pdbError;
        const std::string moduleName = path_to_utf8(modulePath.filename());

        for (const auto& outputDirectory : outputDirectories)
        {
            ensure_directory(outputDirectory);
            const auto stagedModule = outputDirectory /
                path_from_utf8(moduleName);
            if (!path_equal(modulePath, stagedModule))
            {
                copy_file(
                    modulePath,
                    stagedModule,
                    "插件模块",
                    false);
            }
            if (hasPdb)
            {
                const auto stagedPdb = outputDirectory /
                    path_from_utf8(path_to_utf8(pdbPath.filename()));
                if (!path_equal(pdbPath, stagedPdb))
                {
                    copy_file(
                        pdbPath,
                        stagedPdb,
                        "插件 PDB",
                        false);
                }
            }

            Json manifest = source;
            for (const auto* generatedKey :
                {"module", "engineBuildId", "target", "sha256"})
            {
                manifest.erase(generatedKey);
            }
            manifest["module"] = moduleName;
            manifest["engineBuildId"] = options.buildId;
            Json target;
            target["os"] = "windows";
            target["architecture"] = "x64";
            manifest["target"] = std::move(target);
            manifest["sha256"] = sha256_file(stagedModule);
            const auto manifestOutput = outputDirectory /
                path_from_utf8(options.target + ".dsmplugin.json");
            write_json_file(manifestOutput, manifest);
            remove_sidecars(outputDirectory, options.target);
        }
        std::cout << "Plugin staged: " << options.target << "\n";
    }

    void generate_runtime_manifest(
        const GenerateRuntimeManifestOptions& options)
    {
        const auto projectFile = normalized_absolute(options.projectFile);
        const auto modulePath = normalized_absolute(options.modulePath);
        require_regular_file(projectFile, "项目描述");
        require_regular_file(modulePath, "项目模块");
        const Json project = read_json_file(projectFile, "项目描述");

        std::string projectId;
        if (project.contains("projectId"))
        {
            projectId = require_string_value(project, "projectId", "项目描述");
        }
        else
        {
            projectId = require_string_value(project, "name", "项目描述");
        }
        const auto runtimeIterator = project.find("runtime");
        if (runtimeIterator == project.end() || !runtimeIterator->is_object())
        {
            throw ToolError("项目描述缺少 runtime: " + path_to_utf8(projectFile));
        }
        const auto modulesIterator = runtimeIterator->find("modules");
        if (modulesIterator == runtimeIterator->end() ||
            !modulesIterator->is_array() ||
            modulesIterator->empty())
        {
            throw ToolError(
                "项目描述缺少 runtime.modules: " + path_to_utf8(projectFile));
        }

        std::vector<std::string> declaredModuleIds;
        for (std::size_t index = 0; index < modulesIterator->size(); ++index)
        {
            const auto& declared = require_object_value(
                (*modulesIterator)[index],
                "runtime.modules[" + std::to_string(index) + "]");
            declaredModuleIds.push_back(require_string_value(
                declared,
                "id",
                "runtime.modules[" + std::to_string(index) + "]"));
        }
        std::string moduleId = options.moduleId;
        if (moduleId.empty())
        {
            moduleId = declaredModuleIds.front();
        }
        if (std::find(
                declaredModuleIds.begin(),
                declaredModuleIds.end(),
                moduleId) == declaredModuleIds.end())
        {
            throw ToolError(
                "项目描述未声明 runtime module id [" + moduleId +
                "]: " + path_to_utf8(projectFile));
        }

        const auto outputPath = normalized_absolute(options.outputPath);
        const auto outputDirectory = outputPath.parent_path();
        ensure_directory(outputDirectory);
        if (!path_is_within(outputDirectory, modulePath, false))
        {
            throw ToolError(
                "Runtime 模块必须位于 runtime manifest 所在目录或其子目录: " +
                path_to_utf8(modulePath));
        }
        const std::string relativeModulePath = path_to_generic_utf8(
            std::filesystem::relative(modulePath, outputDirectory));

        std::vector<Json> existingModules;
        std::error_code existsError;
        if (std::filesystem::is_regular_file(outputPath, existsError) && !existsError)
        {
            try
            {
                const Json existing =
                    read_json_file(outputPath, "已有 runtime manifest");
                if (existing.value("schemaVersion", 0) == 1 &&
                    existing.value("projectId", std::string{}) == projectId &&
                    existing.contains("modules") &&
                    existing["modules"].is_array())
                {
                    for (const auto& entry : existing["modules"])
                    {
                        if (!entry.is_object())
                        {
                            continue;
                        }
                        const auto id = entry.value("id", std::string{});
                        if (id != moduleId)
                        {
                            existingModules.push_back(entry);
                        }
                    }
                }
            }
            catch (const std::exception&)
            {
                existingModules.clear();
            }
        }

        Json currentModule;
        currentModule["id"] = moduleId;
        currentModule["path"] = relativeModulePath;
        currentModule["entry"] = "DSM_ProjectModule_GetApi";
        currentModule["abiMajor"] = 2;
        currentModule["abiMinor"] = 0;

        std::vector<Json> mergedModules = existingModules;
        mergedModules.push_back(std::move(currentModule));
        Json manifestModules = Json::array();
        for (const auto& declaredId : declaredModuleIds)
        {
            for (const auto& entry : mergedModules)
            {
                if (entry.value("id", std::string{}) == declaredId)
                {
                    manifestModules.push_back(entry);
                    break;
                }
            }
        }

        Json manifest;
        manifest["schemaVersion"] = 1;
        manifest["projectId"] = projectId;
        Json target;
        target["os"] = "windows";
        target["architecture"] = "x64";
        manifest["target"] = std::move(target);
        manifest["engineApi"] = 1;
        manifest["engineBuildId"] = options.buildId;
        manifest["modules"] = std::move(manifestModules);
        write_json_file(outputPath, manifest);

        remove_sidecars(
            outputDirectory,
            path_to_utf8(modulePath.stem()));
        std::cout << "Runtime manifest generated: " << path_to_utf8(outputPath)
                  << "\n";
    }
}

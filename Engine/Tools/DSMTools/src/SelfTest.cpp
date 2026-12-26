#include "Common.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <iostream>
#include <sstream>
#include <system_error>
#include <thread>

namespace dsm::tools
{
    namespace
    {
        void expect(bool condition, std::string_view message)
        {
            if (!condition)
            {
                throw ToolError("self-test 失败: " + std::string{message});
            }
        }

        template <typename Callable>
        void expect_error_contains(Callable&& callable, std::string_view expected)
        {
            try
            {
                callable();
            }
            catch (const std::exception& error)
            {
                const std::string message = error.what();
                if (message.find(expected) == std::string::npos)
                {
                    throw ToolError(
                        "self-test 错误信息不符，期望包含 [" +
                        std::string{expected} + "]，实际: " + message);
                }
                return;
            }
            throw ToolError(
                "self-test 期望抛出错误: " + std::string{expected});
        }

        Json make_module(
            std::string id,
            std::string type,
            std::string outputName,
            const std::vector<std::string>& publicDeps = {},
            const std::vector<std::string>& privateDeps = {},
            const std::vector<std::string>& externalSystems = {})
        {
            Json module;
            module["id"] = std::move(id);
            module["type"] = std::move(type);
            module["role"] = "test";
            module["publicDeps"] = publicDeps;
            module["privateDeps"] = privateDeps;
            module["externalSystems"] = externalSystems;
            module["features"] = Json::array();
            module["outputName"] = std::move(outputName);
            return module;
        }

        Json& find_module(Json& manifest, std::string_view id)
        {
            for (auto& module : manifest["engineModules"])
            {
                if (module.value("id", std::string{}) == id)
                {
                    return module;
                }
            }
            throw ToolError("self-test 模块不存在: " + std::string{id});
        }

        bool json_array_contains(
            const Json& array,
            std::string_view value)
        {
            for (const auto& entry : array)
            {
                if (entry.is_string() && entry.get<std::string>() == value)
                {
                    return true;
                }
            }
            return false;
        }

        void test_sha256(const std::filesystem::path& work)
        {
            expect(
                sha256_bytes("") ==
                    "e3b0c44298fc1c149afbf4c8996fb924"
                    "27ae41e4649b934ca495991b7852b855",
                "SHA-256 空输入");
            expect(
                sha256_bytes("abc") ==
                    "ba7816bf8f01cfea414140de5dae2223"
                    "b00361a396177a9cb410ff61f20015ad",
                "SHA-256 abc");
            const auto file = work / "sha.txt";
            write_text_file(file, "abc");
            expect(
                sha256_file(file) == sha256_bytes("abc"),
                "SHA-256 文件");
        }

        void test_runtime_closure(const std::filesystem::path& work)
        {
            const auto root = work / "runtime";
            const auto engineBinaries =
                root / "Engine" / "Binaries" / "Debug";
            const auto streamlineBinaries =
                root / "Engine" / "Source" / "ThirdParty" / "Streamline" /
                "bin" / "x64";
            const auto dxcDirectory = root / "dxc" / "bin";
            ensure_directory(engineBinaries);
            ensure_directory(streamlineBinaries);
            ensure_directory(dxcDirectory);
            write_text_file(engineBinaries / "DSMRuntime.dll", "runtime-dll");
            write_text_file(engineBinaries / "DSMRuntime.pdb", "runtime-pdb");
            write_text_file(engineBinaries / "DSMPrivate.dll", "private-dll");
            write_text_file(dxcDirectory / "dxcompiler.dll", "dxc");
            write_text_file(dxcDirectory / "dxil.dll", "dxil");
            write_text_file(streamlineBinaries / "sl.common.dll", "common");
            write_text_file(streamlineBinaries / "sl.dlss.dll", "dlss");

            Json manifest;
            manifest["schemaVersion"] = 1;
            manifest["engineModules"] = Json::array();
            manifest["engineModules"].push_back(
                make_module("TestCore", "static", "TestCore"));
            manifest["engineModules"].push_back(
                make_module(
                    "RuntimeShared",
                    "shared",
                    "DSMRuntime",
                    {"TestCore"},
                    {"PrivateShared"},
                    {"DXC", "Streamline"}));
            manifest["engineModules"].push_back(
                make_module("PrivateShared", "shared", "DSMPrivate"));
            manifest["engineModules"].push_back(
                make_module("TestHost", "executable", "TestHost", {"RuntimeShared"}));
            Json dxc;
            dxc["version"] = "1.8.2405";
            dxc["files"] = Json::array({"dxcompiler.dll", "dxil.dll"});
            Json streamline;
            streamline["feature"] = "streamline";
            streamline["source"] =
                "Engine/Source/ThirdParty/Streamline/bin/x64";
            streamline["files"] =
                Json::array({"sl.common.dll", "sl.dlss.dll"});
            manifest["externalDeployments"] = Json::object();
            manifest["externalDeployments"]["DXC"] = std::move(dxc);
            manifest["externalDeployments"]["Streamline"] =
                std::move(streamline);

            const auto manifestPath =
                root / "build" / "generated" / "dsm_modules.json";
            write_json_file(manifestPath, manifest);

            StageRuntimeOptions options;
            options.target = "TestHost";
            options.root = root;
            options.manifest = path_to_utf8(manifestPath);
            options.sourceDirectory = engineBinaries;
            options.destination = work / "runtime-stage" / "default";
            options.configDirectory = "Debug";
            options.dxcRuntimeDirectory = dxcDirectory;
            options.streamline = true;
            stage_runtime_closure(options);

            const auto closure = read_json_file(
                options.destination / "dsm.TestHost.closure.json",
                "closure");
            expect(closure["schemaVersion"] == 1, "closure schemaVersion");
            expect(closure["streamline"] == true, "closure streamline ON");
            expect(closure["sharedModules"].size() == 2, "shared traversal");
            expect(closure["externalSystems"].size() == 2, "external traversal");
            expect(
                json_array_contains(closure["files"], "DSMRuntime.dll"),
                "shared DLL 入清单");
            expect(
                json_array_contains(closure["files"], "DSMRuntime.pdb"),
                "可选 PDB 存在时入清单");
            expect(
                !json_array_contains(closure["files"], "DSMPrivate.pdb"),
                "可选 PDB 缺失不报错");
            expect(
                json_array_contains(closure["files"], "dxcompiler.dll") &&
                    json_array_contains(closure["files"], "dxil.dll"),
                "DXC 入清单");
            expect(
                json_array_contains(closure["files"], "sl.dlss.dll"),
                "Streamline 入清单");
            expect(
                std::filesystem::is_regular_file(
                    options.destination / "DSMPrivate.dll"),
                "shared DLL 已复制");

            StageRuntimeOptions capture = options;
            capture.destination = work / "runtime-stage" / "capture";
            capture.configDirectory = "Debug-Capture";
            capture.streamline = false;
            stage_runtime_closure(capture);
            const auto captureClosure = read_json_file(
                capture.destination / "dsm.TestHost.closure.json",
                "capture closure");
            expect(
                captureClosure["streamline"] == false,
                "Capture streamline=false");
            expect(
                captureClosure["externalSystems"].size() == 1,
                "Capture 不部署 Streamline");
            expect(
                !json_array_contains(captureClosure["files"], "sl.common.dll"),
                "Capture 文件清单无 Streamline");

            Json missingDep = manifest;
            find_module(missingDep, "TestHost")["privateDeps"] =
                Json::array({"MissingModule"});
            const auto missingManifest = work / "missing-dep.json";
            write_json_file(missingManifest, missingDep);
            StageRuntimeOptions missing = options;
            missing.manifest = path_to_utf8(missingManifest);
            missing.destination = work / "runtime-stage" / "missing";
            expect_error_contains(
                [&]() { stage_runtime_closure(missing); },
                "模块依赖不存在");

            Json duplicate = manifest;
            duplicate["engineModules"].push_back(
                find_module(duplicate, "RuntimeShared"));
            const auto duplicateManifest = work / "duplicate-module.json";
            write_json_file(duplicateManifest, duplicate);
            StageRuntimeOptions duplicated = options;
            duplicated.manifest = path_to_utf8(duplicateManifest);
            duplicated.destination = work / "runtime-stage" / "duplicate";
            expect_error_contains(
                [&]() { stage_runtime_closure(duplicated); },
                "重复模块 id");

            Json traversal = manifest;
            find_module(traversal, "RuntimeShared")["outputName"] =
                "../outside";
            const auto traversalManifest = work / "traversal-module.json";
            write_json_file(traversalManifest, traversal);
            StageRuntimeOptions traversed = options;
            traversed.manifest = path_to_utf8(traversalManifest);
            traversed.destination = work / "runtime-stage" / "traversal";
            expect_error_contains(
                [&]() { stage_runtime_closure(traversed); },
                "outputName 含非法路径");

            Json cycle = manifest;
            find_module(cycle, "RuntimeShared")["privateDeps"] =
                Json::array({"TestHost"});
            const auto cycleManifest = work / "cycle-module.json";
            write_json_file(cycleManifest, cycle);
            StageRuntimeOptions cyclic = options;
            cyclic.manifest = path_to_utf8(cycleManifest);
            cyclic.destination = work / "runtime-stage" / "cycle";
            expect_error_contains(
                [&]() { stage_runtime_closure(cyclic); },
                "循环");

            StageRuntimeOptions noDxc = options;
            noDxc.dxcRuntimeDirectory.clear();
            noDxc.destination = work / "runtime-stage" / "no-dxc";
            expect_error_contains(
                [&]() { stage_runtime_closure(noDxc); },
                "DXC");
        }

        void test_runtime_manifest_and_plugin(const std::filesystem::path& work)
        {
            const auto projectRoot = work / "project";
            const auto outputDirectory =
                projectRoot / "Binaries" / "Debug";
            const auto moduleDirectory = outputDirectory / "Modules";
            ensure_directory(moduleDirectory);
            const auto projectFile = projectRoot / "Sample.dsmproj";
            Json project;
            project["schemaVersion"] = 1;
            project["projectId"] = "sample";
            project["displayName"] = "Sample";
            project["runtime"] = Json::object();
            project["runtime"]["modules"] = Json::array({
                Json{{"id", "sample.a"}, {"target", "SampleA"}},
                Json{{"id", "sample.b"}, {"target", "SampleB"}}});
            write_json_file(projectFile, project);

            const auto moduleA = outputDirectory / "SampleA.dll";
            const auto moduleB = moduleDirectory / "SampleB.dll";
            write_text_file(moduleA, "module-a");
            write_text_file(moduleB, "module-b");
            for (const auto& sidecar : {
                     "SampleA.lib",
                     "SampleA.exp",
                     "SampleA.ilk",
                     "compile.SampleA.pdb"})
            {
                write_text_file(outputDirectory / sidecar, "sidecar");
            }
            const auto runtimeManifest =
                outputDirectory / "Sample.runtime.json";
            GenerateRuntimeManifestOptions first;
            first.projectFile = projectFile;
            first.modulePath = moduleA;
            first.moduleId = "sample.a";
            first.outputPath = runtimeManifest;
            generate_runtime_manifest(first);
            expect(
                !std::filesystem::exists(outputDirectory / "SampleA.lib") &&
                    !std::filesystem::exists(outputDirectory / "SampleA.exp") &&
                    !std::filesystem::exists(outputDirectory / "SampleA.ilk") &&
                    !std::filesystem::exists(
                        outputDirectory / "compile.SampleA.pdb"),
                "runtime manifest 清理副产物");

            GenerateRuntimeManifestOptions second = first;
            second.modulePath = moduleB;
            second.moduleId = "sample.b";
            generate_runtime_manifest(second);
            const auto generated =
                read_json_file(runtimeManifest, "runtime manifest");
            expect(generated["schemaVersion"] == 1, "runtime schema");
            expect(generated["projectId"] == "sample", "runtime projectId");
            expect(generated["engineApi"] == 1, "runtime engineApi");
            expect(generated["modules"].size() == 2, "runtime 合并模块");
            expect(generated["modules"][0]["path"] == "SampleA.dll", "模块 A 路径");
            expect(
                generated["modules"][1]["path"] == "Modules/SampleB.dll",
                "模块 B 相对路径");
            expect(
                generated["modules"][1]["entry"] ==
                    "DSM_ProjectModule_GetApi",
                "模块入口");
            expect(
                generated["modules"][1]["abiMajor"] == 2 &&
                    generated["modules"][1]["abiMinor"] == 0,
                "模块 ABI");

            const auto outsideModule = work / "outside" / "Outside.dll";
            ensure_directory(outsideModule.parent_path());
            write_text_file(outsideModule, "outside");
            GenerateRuntimeManifestOptions outside = first;
            outside.modulePath = outsideModule;
            outside.moduleId = "sample.a";
            outside.outputPath = runtimeManifest;
            expect_error_contains(
                [&]() { generate_runtime_manifest(outside); },
                "必须位于 runtime manifest 所在目录");

            const auto pluginRoot = work / "plugin";
            const auto pluginModule = pluginRoot / "DSMPlugin.dll";
            const auto pluginPdb = pluginRoot / "DSMPlugin.pdb";
            ensure_directory(pluginRoot);
            write_text_file(pluginModule, "plugin-binary");
            write_text_file(pluginPdb, "plugin-pdb");
            const auto sourceManifest =
                pluginRoot / "Source.dsmplugin.json";
            Json plugin;
            plugin["schemaVersion"] = 1;
            plugin["id"] = "sample.plugin";
            plugin["displayName"] = "Sample Plugin";
            plugin["version"] = "1.0.0";
            plugin["buildTarget"] = "SamplePlugin";
            plugin["module"] = "Old.dll";
            plugin["entry"] = "DSM_GetPluginApi";
            plugin["hosts"] = Json::array({"editor"});
            plugin["loadPhase"] = "editor";
            plugin["engineApi"] = 1;
            plugin["editorApi"] = 1;
            plugin["pluginAbi"] = 2;
            plugin["requires"] = Json::array();
            plugin["provides"] = Json::array();
            plugin["capabilities"] = Json::array({"sample.panel"});
            write_json_file(sourceManifest, plugin);
            const auto firstOutput = work / "plugin-stage" / "one";
            const auto secondOutput = work / "plugin-stage" / "two";
            ensure_directory(firstOutput);
            write_text_file(firstOutput / "SamplePlugin.lib", "lib");
            write_text_file(firstOutput / "SamplePlugin.exp", "exp");
            write_text_file(firstOutput / "SamplePlugin.ilk", "ilk");
            write_text_file(firstOutput / "compile.SamplePlugin.pdb", "pdb");

            StagePluginOptions stage;
            stage.target = "SamplePlugin";
            stage.modulePath = pluginModule;
            stage.sourceManifest = sourceManifest;
            stage.outputDirectories = {firstOutput, secondOutput};
            stage_plugin(stage);
            for (const auto& output : {firstOutput, secondOutput})
            {
                expect(
                    std::filesystem::is_regular_file(output / "DSMPlugin.dll"),
                    "插件 DLL 已复制");
                expect(
                    std::filesystem::is_regular_file(output / "DSMPlugin.pdb"),
                    "插件 PDB 已复制");
                const auto stagedManifest =
                    read_json_file(output / "SamplePlugin.dsmplugin.json", "plugin");
                expect(
                    stagedManifest["module"] == "DSMPlugin.dll",
                    "插件 module 字段");
                expect(
                    stagedManifest["engineBuildId"] == "development",
                    "插件 buildId");
                expect(
                    stagedManifest["target"]["os"] == "windows" &&
                        stagedManifest["target"]["architecture"] == "x64",
                    "插件 target 字段");
                expect(
                    stagedManifest["sha256"] == sha256_bytes("plugin-binary"),
                    "插件 SHA-256");
            }
            expect(
                !std::filesystem::exists(firstOutput / "SamplePlugin.lib") &&
                    !std::filesystem::exists(firstOutput / "SamplePlugin.exp") &&
                    !std::filesystem::exists(firstOutput / "SamplePlugin.ilk") &&
                    !std::filesystem::exists(
                        firstOutput / "compile.SamplePlugin.pdb"),
                "插件 staging 清理副产物");
        }

        void test_sdk_staging(const std::filesystem::path& work)
        {
            const auto root = work / "sdk-root";
            const auto configRoot =
                root / "Engine" / "Binaries" / "Debug";
            ensure_directory(configRoot);
            const std::vector<std::string> publicHeaders{
                "DSM/Engine/ModuleExport.h",
                "DSM/Engine/DSMEngineRuntimeApi.h",
                "DSM/ProjectModuleApi/DSMProjectModuleApi.h",
                "DSM/PluginApi/DSMPluginApi.h"};
            for (const auto& relative : publicHeaders)
            {
                write_text_file(
                    root / "Engine" / "Source" / "Contracts" /
                        path_from_utf8(relative),
                    "header:" + relative);
            }
            for (const auto& group : {
                     "Math",
                     "Core",
                     "Scene",
                     "EngineRuntime"})
            {
                write_text_file(
                    root / "Engine" / "Source" / "Runtime" / group / "Public" /
                        "Header.h",
                    "runtime:" + std::string{group});
            }
            write_text_file(
                root / "Engine" / "Source" / "Contracts" / "DSM" / "Schema" /
                    "sample.schema.json",
                "{}");
            write_text_file(
                root / "Engine" / "Source" / "Contracts" / "DSM" / "Schema" /
                    "ignored.json",
                "{}");
            write_text_file(
                root / "Engine" / "Plugins" / "SamplePlugin" /
                    "SamplePlugin.cpp",
                "source");
            write_text_file(
                root / "Engine" / "Plugins" / "SamplePlugin" /
                    "SamplePlugin.dsmplugin.json",
                "{}");
            for (const auto& library : {
                     "DSMEngineRuntime.lib",
                     "DSMEditor.lib",
                     "DSMImGui.lib"})
            {
                write_text_file(configRoot / library, library);
            }
            const auto stale = configRoot / "Sdk" / "stale.txt";
            write_text_file(stale, "stale");

            StageSdkOptions options;
            options.root = root;
            options.configuration = "Debug";
            stage_sdk(options);
            expect(!std::filesystem::exists(stale), "SDK 清理旧目录");
            const auto sdkRoot = configRoot / "Sdk";
            const auto manifest = read_json_file(sdkRoot / "sdk.json", "sdk");
            expect(manifest["schemaVersion"] == 1, "SDK schemaVersion");
            expect(manifest["configuration"] == "Debug", "SDK configuration");
            expect(manifest["include"].size() == 11, "SDK include 数量");
            expect(manifest["importLibs"].size() == 3, "SDK importLibs 数量");
            expect(
                manifest["include"][0]["path"] ==
                    "Include/DSM/Engine/DSMEngineRuntimeApi.h",
                "SDK 排序和路径前缀");
            for (const auto& relative : {
                     "Include/DSM/PluginApi/DSMPluginApi.h",
                     "Include/Runtime/Core/Header.h",
                     "Schema/sample.schema.json",
                     "Samples/SamplePlugin/SamplePlugin.cpp"})
            {
                bool found = false;
                for (const auto& entry : manifest["include"])
                {
                    if (entry["path"] == relative)
                    {
                        found = true;
                        break;
                    }
                }
                expect(found, std::string{"SDK 布局缺少 "} + relative);
            }
            expect(
                !std::filesystem::exists(
                    sdkRoot / "Schema" / "ignored.json"),
                "SDK 仅复制 schema.json");
            expect(
                std::filesystem::is_regular_file(
                    configRoot / "ImportLibs" / "DSMEditor.lib"),
                "SDK ImportLibs");
        }

        void test_module_graph(const std::filesystem::path& work)
        {
            const auto root = work / "graph-root";
            Json graph;
            graph["schemaVersion"] = 1;
            graph["engineModules"] = Json::array({
                make_module("TestCore", "static", "TestCore"),
                make_module(
                    "TestRuntime",
                    "executable",
                    "TestRuntime",
                    {},
                    {},
                    {"DXC"})});
            Json dxc;
            dxc["version"] = "1.8.2405";
            dxc["files"] = Json::array({"dxcompiler.dll", "dxil.dll"});
            graph["externalDeployments"] = Json::object();
            graph["externalDeployments"]["DXC"] = std::move(dxc);
            const auto graphPath =
                root / "build" / "cmake" / "engine" / "generated" /
                "dsm_modules.json";
            write_json_file(graphPath, graph);

            const auto projectRoot = root / "Projects" / "Graph";
            ensure_directory(projectRoot / "Source");
            ensure_directory(projectRoot / "Content" / "Scenes");
            ensure_directory(projectRoot / "Plugins" / "GraphPlugin");
            write_text_file(
                projectRoot / "Source" / "GraphModule.cpp",
                "int value = 1;");
            write_text_file(
                projectRoot / "Content" / "Scenes" / "Main.dsmscene",
                "{}");
            Json project;
            project["schemaVersion"] = 1;
            project["projectId"] = "graph";
            project["displayName"] = "Graph";
            project["runtime"] = Json::object();
            project["runtime"]["contentRoot"] = "Content";
            project["runtime"]["startupScene"] =
                "/Game/Scenes/Main.dsmscene";
            project["runtime"]["modules"] = Json::array({
                Json{{"id", "graph.runtime"}, {"target", "GraphModule"}}});
            project["editor"] = Json::object();
            project["editor"]["plugins"] =
                Json::array({Json{{"id", "graph.plugin"}}});
            project["build"] = Json::object();
            project["build"]["tools"] = Json::array();
            const auto projectFile = projectRoot / "Graph.dsmproj";
            write_json_file(projectFile, project);

            Json plugin;
            plugin["schemaVersion"] = 1;
            plugin["id"] = "graph.plugin";
            plugin["displayName"] = "Graph Plugin";
            plugin["version"] = "1.0.0";
            plugin["buildTarget"] = "GraphPlugin";
            plugin["module"] = "GraphPlugin.dll";
            plugin["entry"] = "DSM_GetPluginApi";
            plugin["hosts"] = Json::array({"editor"});
            plugin["loadPhase"] = "editor";
            plugin["engineApi"] = 1;
            plugin["editorApi"] = 1;
            plugin["pluginAbi"] = 2;
            plugin["requires"] = Json::array();
            plugin["provides"] = Json::array();
            plugin["capabilities"] = Json::array();
            write_json_file(
                projectRoot / "Plugins" / "GraphPlugin" /
                    "GraphPlugin.dsmplugin.json",
                plugin);

            const auto moduleFile =
                projectRoot / "Binaries" / "Debug" / "GraphModule.dll";
            ensure_directory(moduleFile.parent_path());
            write_text_file(moduleFile, "graph-module");
            GenerateRuntimeManifestOptions runtime;
            runtime.projectFile = projectFile;
            runtime.modulePath = moduleFile;
            runtime.moduleId = "graph.runtime";
            runtime.outputPath =
                projectRoot / "Binaries" / "Debug" / "Graph.runtime.json";
            generate_runtime_manifest(runtime);

            ValidateModuleGraphOptions options;
            options.root = root;
            options.manifest = graphPath;
            options.projectFile = projectFile;
            options.runtimeManifest = runtime.outputPath;
            options.configurationDirectory = "Debug";
            const auto result = validate_module_graph(options);
            if (!result.ok)
            {
                std::ostringstream message;
                message << "模块图应通过";
                for (const auto& error : result.errors)
                {
                    message << "\n  " << error;
                }
                throw ToolError(message.str());
            }
            expect(result.moduleCount == 2, "模块图模块数量");
            expect(result.projectCount == 1, "模块图项目数量");
            expect(result.pluginCount == 1, "模块图插件数量");
        }

        struct TemporaryDirectory
        {
            std::filesystem::path path;

            ~TemporaryDirectory()
            {
                std::error_code error;
                std::filesystem::remove_all(path, error);
            }
        };
    }

    void run_self_test(const std::filesystem::path& requestedWorkRoot)
    {
        const auto base = requestedWorkRoot.empty()
            ? std::filesystem::temp_directory_path()
            : normalized_absolute(requestedWorkRoot);
        ensure_directory(base);
        const auto nonce =
            std::chrono::steady_clock::now().time_since_epoch().count();
        const auto threadId = std::hash<std::thread::id>{}(std::this_thread::get_id());
        TemporaryDirectory temporary{
            normalized_absolute(
                base / ("dsmtool-selftest-" + std::to_string(nonce) + "-" +
                        std::to_string(threadId)))};
        ensure_directory(temporary.path);

        test_sha256(temporary.path);
        test_runtime_closure(temporary.path);
        test_runtime_manifest_and_plugin(temporary.path);
        test_sdk_staging(temporary.path);
        test_module_graph(temporary.path);

        std::cout << "DSMTool self-test passed: 5 groups\n";
    }
}

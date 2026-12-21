#include "DSM/Engine/DSMEngineRuntimeApi.h"
#include "DSM/ProjectModuleApi/DSMProjectModuleApi.h"
#include "DSM/PluginApi/DSMPluginManager.h"
#include "Editor/DSMEditor.h"
#include "Runtime/Core/ContentPaths.h"
#include "Runtime/EngineRuntime/DSMEngine.h"
#include "Runtime/Launch/RuntimeHostSupport.h"

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace
{
    void HostLog(void*, uint32_t, const char* message)
    {
        if (message != nullptr)
        {
            std::cout << message << '\n';
        }
    }

    std::filesystem::path ExecutableDirectory()
    {
        wchar_t buffer[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        return length == 0
            ? std::filesystem::path{}
            : std::filesystem::path{buffer}.parent_path();
    }

    void PluginUiText(void*, const char*) {}
    int32_t PluginUiButton(void*, const char*) { return 0; }
    int32_t PluginUiCheckbox(void*, const char*, int32_t*) { return 0; }

    int ValidatePlugin(const std::string& pluginName, const std::filesystem::path& requestedRoot)
    {
        const std::filesystem::path root = requestedRoot.empty()
            ? ExecutableDirectory() / "EditorPlugins"
            : requestedRoot;
        const std::wstring requestedPlugin(pluginName.begin(), pluginName.end());
        const wchar_t* roots[] = {root.c_str()};
        DSM::DSMPluginManager manager{};
        if (!manager.LoadRoots(roots, 1, DSM_PLUGIN_HOST_EDITOR, requestedPlugin.c_str()))
        {
            std::cerr << manager.LastError() << '\n';
            return 20;
        }
        if (manager.GetPluginCount() == 0)
        {
            std::cerr << "未找到插件: " << pluginName << '\n';
            return 21;
        }

        DSMEditorUiContextV1 ui{};
        ui.structSize = sizeof(ui);
        ui.text = &PluginUiText;
        ui.button = &PluginUiButton;
        ui.checkbox = &PluginUiCheckbox;
        for (uint32_t index = 0; index < manager.GetPanelCount(); ++index)
        {
            manager.InvokePanel(index, &ui);
        }
        for (uint32_t index = 0; index < manager.GetCommandCount(); ++index)
        {
            manager.InvokeCommand(index);
        }

        const char* pluginId = manager.GetPluginId(0);
        const std::string verified = pluginId != nullptr ? pluginId : pluginName;
        if (!manager.Unload())
        {
            std::cerr << manager.LastError() << '\n';
            return 23;
        }
        std::cout << "插件验证通过: " << verified << '\n';
        return 0;
    }
}

int main(int argc, char** argv)
{
    std::filesystem::path projectFile{};
    std::filesystem::path runtimeManifest{};
    bool headless = false;
    bool validateProject = false;
    std::string validatePlugin{};
    std::filesystem::path pluginRoot{};

    for (int index = 1; index < argc; ++index)
    {
        const std::string argument = argv[index];
        if (argument == "--project" && index + 1 < argc)
        {
            projectFile = argv[++index];
        }
        else if (argument == "--runtime-manifest" && index + 1 < argc)
        {
            runtimeManifest = argv[++index];
        }
        else if (argument == "--validate-project")
        {
            validateProject = true;
            if (index + 1 < argc && argv[index + 1][0] != '-')
            {
                projectFile = argv[++index];
            }
        }
        else if (argument == "--headless")
        {
            headless = true;
        }
        else if (argument == "--validate-plugin" && index + 1 < argc)
        {
            validatePlugin = argv[++index];
        }
        else if (argument == "--plugin-root" && index + 1 < argc)
        {
            pluginRoot = argv[++index];
        }
        else if ((argument == "--scene" || argument == "--smoke-frames") && index + 1 < argc)
        {
            ++index;
        }
    }

    if (!validatePlugin.empty())
    {
        return ValidatePlugin(validatePlugin, pluginRoot);
    }
    if (projectFile.empty() || runtimeManifest.empty())
    {
        std::cerr << "用法: DSMEditorHost.exe --project <file.dsmproj> --runtime-manifest <file.runtime.json> [--headless --validate-project]\n";
        return 2;
    }

    DSM::HostSupport::ProjectHostInfo project{};
    std::vector<DSM::HostSupport::RuntimeManifestModule> modules{};
    std::string error{};
    if (!DSM::HostSupport::ReadProjectDescriptor(projectFile, project, error) ||
        !DSM::HostSupport::ReadRuntimeManifest(runtimeManifest, project, modules, error))
    {
        std::cerr << error << '\n';
        return 3;
    }

    DSM::ContentPaths::Initialize(projectFile);
    DSM::ContentPaths::SetProjectRoot(project.projectRoot);
    if (!DSM_InitializeRuntimeModules())
    {
        std::cerr << "Engine Runtime 模块初始化失败\n";
        return 4;
    }

    DSM::DSMEngine engine{};
    DSM::EngineParameters parameters{};
    parameters.enableDebugLayer = false;
    if (!engine.StartEngine(parameters))
    {
        std::cerr << "Engine Runtime 启动失败\n";
        return 5;
    }

    const std::string projectFileText = std::filesystem::absolute(projectFile).lexically_normal().string();
    const std::string runtimeManifestText = std::filesystem::absolute(runtimeManifest).lexically_normal().string();
    DSMHostServiceTableV1 services{};
    services.structSize = sizeof(services);
    services.abiMajor = DSM_PROJECT_MODULE_ABI_MAJOR;
    services.abiMinor = DSM_PROJECT_MODULE_ABI_MINOR;
    services.engine = &engine;
    services.projectFile = projectFileText.c_str();
    services.runtimeManifest = runtimeManifestText.c_str();
    services.argc = argc;
    services.argv = argv;
    services.validationFlags = validateProject ? DSM_PROJECT_VALIDATE_PROJECT : 0u;
    services.log = &HostLog;

    DSM::HostSupport::ProjectModuleSession session{};
    if (!session.Load(modules, error) || !session.Start(services, error))
    {
        std::cerr << error << '\n';
        engine.ShutDownEngine();
        return 6;
    }

    const std::filesystem::path executableDirectory = ExecutableDirectory();
    const std::filesystem::path configDirectory = executableDirectory.filename();
    const std::filesystem::path projectPluginRoot =
        project.projectRoot / "Binaries" / configDirectory / "EditorPlugins";
    std::vector<std::wstring> pluginRootStorage{};
    pluginRootStorage.push_back((executableDirectory / "EditorPlugins").wstring());
    std::error_code pluginRootError{};
    if (std::filesystem::is_directory(projectPluginRoot, pluginRootError))
    {
        pluginRootStorage.push_back(projectPluginRoot.wstring());
    }
    std::vector<const wchar_t*> pluginRoots{};
    pluginRoots.reserve(pluginRootStorage.size());
    for (const auto& root : pluginRootStorage)
    {
        pluginRoots.push_back(root.c_str());
    }
    DSM::DSMPluginManager pluginManager{};
    if (!pluginManager.LoadRoots(
            pluginRoots.data(),
            static_cast<uint32_t>(pluginRoots.size()),
            DSM_PLUGIN_HOST_EDITOR))
    {
        std::cerr << pluginManager.LastError() << '\n';
        (void)session.Stop(error);
        engine.ShutDownEngine();
        return 9;
    }
    for (const auto& declaredId : project.editorPluginIds)
    {
        bool found = false;
        for (uint32_t index = 0; index < pluginManager.GetPluginCount(); ++index)
        {
            const char* loadedId = pluginManager.GetPluginId(index);
            if (loadedId != nullptr && declaredId == loadedId)
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            std::cerr << "项目声明的 Editor 插件未加载: " << declaredId << '\n';
            (void)pluginManager.Unload();
            (void)session.Stop(error);
            engine.ShutDownEngine();
            return 10;
        }
    }

    const bool validationMode = validateProject || headless;
    int exitCode = 0;
    if (validationMode)
    {
        {
            DSM::DSMEditor editor{};
            editor.SetPluginManager(&pluginManager);
            editor.StartEditor(&engine);
            if (!editor.RunFrame())
            {
                error = "Editor 验证帧执行失败";
                exitCode = 7;
            }
        }
        if (exitCode == 0 && !session.ValidateProject(error))
        {
            std::cerr << error << '\n';
            exitCode = 8;
        }
        if (exitCode == 0)
        {
            std::cout << "DSMEditorHost 项目验证通过: " << project.displayName << '\n';
        }
    }
    else
    {
        DSM::DSMEditor editor{};
        editor.SetPluginManager(&pluginManager);
        editor.StartEditor(&engine);
        editor.Run();
        editor.ShutDownEditor();
    }

    if (!pluginManager.Unload())
    {
        std::cerr << pluginManager.LastError() << '\n';
        exitCode = exitCode == 0 ? 11 : exitCode;
    }
    if (!session.Stop(error))
    {
        std::cerr << error << '\n';
        exitCode = exitCode == 0 ? 9 : exitCode;
    }
    engine.ShutDownEngine();
    return exitCode;
}

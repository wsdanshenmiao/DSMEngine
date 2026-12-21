#include "DSM/Engine/DSMEngineRuntimeApi.h"
#include "DSM/ProjectModuleApi/DSMProjectModuleApi.h"
#include "DSM/PluginApi/DSMPluginManager.h"
#include "Runtime/Core/ContentPaths.h"
#include "Runtime/EngineRuntime/DSMEngine.h"
#include "Runtime/Launch/RuntimeHostSupport.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <windows.h>

namespace
{
    void HostLog(void*, uint32_t, const char* message)
    {
        if (message != nullptr)
        {
            std::cout << message << '\n';
        }
    }

    DSM::UpscalerMode ParseUpscaler(const std::string& value)
    {
        if (value == "dlss-quality") return DSM::UpscalerMode::DlssQuality;
        if (value == "dlss-balanced") return DSM::UpscalerMode::DlssBalanced;
        if (value == "dlss-performance") return DSM::UpscalerMode::DlssPerformance;
        if (value == "dlss-ultra-performance") return DSM::UpscalerMode::DlssUltraPerformance;
        if (value == "dlaa") return DSM::UpscalerMode::Dlaa;
        return DSM::UpscalerMode::Taa;
    }

    std::filesystem::path ExecutableDirectory()
    {
        wchar_t buffer[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        return length == 0
            ? std::filesystem::path{}
            : std::filesystem::path{buffer}.parent_path();
    }
}

int main(int argc, char** argv)
{
    std::filesystem::path projectFile{};
    std::filesystem::path runtimeManifest{};
    bool validateRuntime = false;
    bool validateProject = false;
    bool enableStreamline = true;
    bool enableDebugLayer = false;
    int smokeFrames = 0;
    DSM::UpscalerMode upscalerMode = DSM::UpscalerMode::Taa;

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
        else if (argument == "--validate-runtime")
        {
            validateRuntime = true;
        }
        else if (argument == "--validate-project")
        {
            validateProject = true;
        }
        else if (argument == "--no-streamline")
        {
            enableStreamline = false;
        }
        else if (argument == "--debug-layer")
        {
            enableDebugLayer = true;
        }
        else if (argument == "--smoke-frames" && index + 1 < argc)
        {
            smokeFrames = std::atoi(argv[++index]);
        }
        else if (argument.starts_with("--upscaler="))
        {
            upscalerMode = ParseUpscaler(argument.substr(std::string{"--upscaler="}.size()));
        }
    }

    if (projectFile.empty() || runtimeManifest.empty())
    {
        std::cerr << "用法: DSMEngine.exe --project <file.dsmproj> --runtime-manifest <file.runtime.json>\n";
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
    parameters.enableDebugLayer = enableDebugLayer;
    parameters.enableStreamline = enableStreamline;
    parameters.upscalerMode = upscalerMode;
    if (!engine.StartEngine(parameters))
    {
        std::cerr << "Engine Runtime 启动失败\n";
        return 5;
    }

    const std::string projectFileText = projectFile.string();
    const std::string runtimeManifestText = runtimeManifest.string();
    DSMHostServiceTableV1 services{};
    services.structSize = sizeof(services);
    services.abiMajor = DSM_PROJECT_MODULE_ABI_MAJOR;
    services.abiMinor = DSM_PROJECT_MODULE_ABI_MINOR;
    services.engine = &engine;
    services.projectFile = projectFileText.c_str();
    services.runtimeManifest = runtimeManifestText.c_str();
    services.argc = argc;
    services.argv = argv;
    services.validationFlags =
        (validateRuntime ? DSM_PROJECT_VALIDATE_RUNTIME : 0u) |
        (validateProject ? DSM_PROJECT_VALIDATE_PROJECT : 0u);
    services.log = &HostLog;

    DSM::HostSupport::ProjectModuleSession session{};
    if (!session.Load(modules, error) || !session.Start(services, error))
    {
        std::cerr << error << '\n';
        engine.ShutDownEngine();
        return 6;
    }

    const std::vector<std::string> loadedIds = session.GetIds();
    for (const auto& id : loadedIds)
    {
        std::cout << "DSMEngine 已加载项目模块: " << id << '\n';
    }

    const std::filesystem::path runtimePluginRoot = ExecutableDirectory() / "Plugins";
    const wchar_t* runtimePluginRoots[] = {runtimePluginRoot.c_str()};
    DSM::DSMPluginManager runtimePluginManager{};
    if (!runtimePluginManager.LoadRoots(
            runtimePluginRoots,
            1,
            DSM_PLUGIN_HOST_RUNTIME))
    {
        std::cerr << runtimePluginManager.LastError() << '\n';
        (void)session.Stop(error);
        engine.ShutDownEngine();
        return 8;
    }

    int exitCode = 0;
    if (validateRuntime || validateProject)
    {
        if (!session.ValidateProject(error))
        {
            std::cerr << error << '\n';
            exitCode = 7;
        }
    }
    else
    {
        if (smokeFrames > 0)
        {
            for (int frame = 0; frame < smokeFrames && engine.IsRunning(); ++frame)
            {
                engine.Update();
            }
        }
        else
        {
            engine.Run();
        }
    }

    if (!runtimePluginManager.Unload())
    {
        std::cerr << runtimePluginManager.LastError() << '\n';
        exitCode = exitCode == 0 ? 9 : exitCode;
    }
    if (!session.Stop(error))
    {
        std::cerr << error << '\n';
        exitCode = exitCode == 0 ? 8 : exitCode;
    }
    engine.ShutDownEngine();
    return exitCode;
}

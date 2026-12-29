#include "DSM/Engine/DSMEngineRuntimeApi.h"
#include "DSM/ProjectModuleApi/DSMProjectModuleApi.h"
#include "DSMEditor.h"
#include "ContentPaths.h"
#include "DSMEngine.h"
#include "RuntimeHostSupport.h"

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace
{
}

int main(int argc, char** argv)
{
    std::filesystem::path projectFile{};
    std::filesystem::path runtimeManifest{};
    bool headless = false;
    bool validateProject = false;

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
        else if ((argument == "--scene" || argument == "--smoke-frames") && index + 1 < argc)
        {
            ++index;
        }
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

    DSM::DSMEngine engine{};
    DSM::EngineParameters parameters{};
    parameters.enableDebugLayer = false;
    if (!engine.StartEngine(parameters))
    {
        std::cerr << "Engine Runtime 启动失败\n";
        return 5;
    }

    const std::string projectFileText = std::filesystem::absolute(projectFile).lexically_normal().string();
    DSMHostServiceTableV2 services{};
    services.structSize = sizeof(services);
    services.abiMajor = DSM_PROJECT_MODULE_ABI_MAJOR;
    services.abiMinor = DSM_PROJECT_MODULE_ABI_MINOR;
    services.projectFile = projectFileText.c_str();
    services.argc = argc;
    services.argv = argv;

    DSM::HostSupport::ProjectModuleSession session{};
    if (!session.Load(modules, error) || !session.Start(services, error))
    {
        std::cerr << error << '\n';
        engine.ShutDownEngine();
        return 6;
    }

    const bool validationMode = validateProject || headless;
    int exitCode = 0;
    if (validationMode)
    {
        {
            DSM::DSMEditor editor{};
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
        editor.StartEditor(&engine);
        editor.Run();
        editor.ShutDownEditor();
    }

    if (!session.Stop(error))
    {
        std::cerr << error << '\n';
        exitCode = exitCode == 0 ? 9 : exitCode;
    }
    engine.ShutDownEngine();
    return exitCode;
}

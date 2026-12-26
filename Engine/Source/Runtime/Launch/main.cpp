#include "DSM/Engine/DSMEngineRuntimeApi.h"
#include "DSM/ProjectModuleApi/DSMProjectModuleApi.h"
#include "DSMPluginManager.h"
#include "ContentPaths.h"
#include "DlssValidation.h"
#include "DSMEngine.h"
#include "RuntimeHostSupport.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <windows.h>

namespace
{
    DSM::UpscalerMode ParseUpscaler(const std::string& value)
    {
        if (value == "dlss-quality") return DSM::UpscalerMode::DlssQuality;
        if (value == "dlss-balanced") return DSM::UpscalerMode::DlssBalanced;
        if (value == "dlss-performance") return DSM::UpscalerMode::DlssPerformance;
        if (value == "dlss-ultra-performance") return DSM::UpscalerMode::DlssUltraPerformance;
        if (value == "dlaa") return DSM::UpscalerMode::Dlaa;
        return DSM::UpscalerMode::Taa;
    }

    bool ParseResolution(
        const std::string& value,
        uint32_t& width,
        uint32_t& height)
    {
        const size_t separator = value.find_first_of("xX");
        if (separator == std::string::npos ||
            separator == 0 ||
            separator + 1 >= value.size()) {
            return false;
        }
        uint32_t parsedWidth = 0;
        uint32_t parsedHeight = 0;
        const auto widthResult = std::from_chars(
            value.data(), value.data() + separator, parsedWidth);
        const auto heightResult = std::from_chars(
            value.data() + separator + 1, value.data() + value.size(), parsedHeight);
        if (widthResult.ec != std::errc{} ||
            heightResult.ec != std::errc{} ||
            widthResult.ptr != value.data() + separator ||
            heightResult.ptr != value.data() + value.size() ||
            parsedWidth == 0 ||
            parsedHeight == 0) {
            return false;
        }
        width = parsedWidth;
        height = parsedHeight;
        return true;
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
    bool disableVSync = false;
    bool deferredPipeline = false;
    int smokeFrames = 0;
    DSM::UpscalerMode upscalerMode = DSM::UpscalerMode::Taa;
    uint32_t windowWidth = 0;
    uint32_t windowHeight = 0;
    std::string scenePath{};
    std::string validationScenario{};
    std::string validationOutput{".tmp/verification/dlss-validation"};
    std::string validationTag{};
    std::string validationScreenshot{};
    uint32_t validationFrames = 360;
    uint32_t validationWarmup = 60;
    uint32_t validationScreenshotFrames = 1;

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
        else if (argument == "--no-vsync")
        {
            disableVSync = true;
        }
        else if (argument == "--deferred")
        {
            deferredPipeline = true;
        }
        else if (argument == "--smoke-frames" && index + 1 < argc)
        {
            smokeFrames = std::atoi(argv[++index]);
        }
        else if (argument == "--scene" && index + 1 < argc)
        {
            scenePath = argv[++index];
        }
        else if (argument.starts_with("--resolution="))
        {
            if (!ParseResolution(
                    argument.substr(std::string{"--resolution="}.size()),
                    windowWidth,
                    windowHeight)) {
                std::cerr << "无效分辨率，应为 WIDTHxHEIGHT\n";
                return 2;
            }
        }
        else if (argument.starts_with("--dlss-validation="))
        {
            validationScenario = argument.substr(std::string{"--dlss-validation="}.size());
        }
        else if (argument.starts_with("--validation-output="))
        {
            validationOutput = argument.substr(std::string{"--validation-output="}.size());
        }
        else if (argument.starts_with("--validation-tag="))
        {
            validationTag = argument.substr(std::string{"--validation-tag="}.size());
        }
        else if (argument.starts_with("--validation-screenshot="))
        {
            validationScreenshot = argument.substr(std::string{"--validation-screenshot="}.size());
        }
        else if (argument == "--validation-screenshot-frames" && index + 1 < argc)
        {
            const int frames = std::atoi(argv[++index]);
            validationScreenshotFrames =
                frames > 0 ? static_cast<uint32_t>(frames) : 1u;
        }
        else if (argument == "--validation-frames" && index + 1 < argc)
        {
            const int frames = std::atoi(argv[++index]);
            validationFrames = frames > 0 ? static_cast<uint32_t>(frames) : 0u;
        }
        else if (argument == "--validation-warmup" && index + 1 < argc)
        {
            const int frames = std::atoi(argv[++index]);
            validationWarmup = frames > 0 ? static_cast<uint32_t>(frames) : 0u;
        }
        else if (argument.starts_with("--upscaler="))
        {
            upscalerMode = ParseUpscaler(argument.substr(std::string{"--upscaler="}.size()));
        }
    }

    if (!validationScenario.empty() &&
        validationScenario != "benchmark" &&
        validationScenario != "events") {
        std::cerr << "无效 --dlss-validation，只支持 benchmark 或 events\n";
        return 2;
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

    DSM::DSMEngine engine{};
    DSM::EngineParameters parameters{};
    parameters.enableDebugLayer = enableDebugLayer;
    parameters.enableStreamline = enableStreamline;
    parameters.disableVSync = disableVSync;
    parameters.upscalerMode = upscalerMode;
    parameters.windowWidth = windowWidth;
    parameters.windowHeight = windowHeight;
    if (!engine.StartEngine(parameters))
    {
        std::cerr << "Engine Runtime 启动失败\n";
        return 5;
    }

    const std::string projectFileText = projectFile.string();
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

    const std::vector<std::string> loadedIds = session.GetIds();
    for (const auto& id : loadedIds)
    {
        std::cout << "DSMEngine 已加载项目模块: " << id << '\n';
    }

    const std::filesystem::path executableDirectory = ExecutableDirectory();
    const std::filesystem::path configDirectory = executableDirectory.filename();
    const std::filesystem::path projectPluginRoot =
        project.projectRoot / "Binaries" / configDirectory / "Plugins";
    std::vector<std::wstring> pluginRootStorage{};
    pluginRootStorage.push_back((executableDirectory / "Plugins").wstring());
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
    DSM::DSMPluginManager runtimePluginManager{};
    if (!runtimePluginManager.LoadRoots(
            pluginRoots.data(),
            static_cast<uint32_t>(pluginRoots.size()),
            DSM_PLUGIN_HOST_RUNTIME))
    {
        std::cerr << runtimePluginManager.LastError() << '\n';
        (void)session.Stop(error);
        engine.ShutDownEngine();
        return 8;
    }
    for (const auto& declaredId : project.runtimePluginIds)
    {
        bool found = false;
        for (uint32_t index = 0; index < runtimePluginManager.GetPluginCount(); ++index)
        {
            const char* loadedId = runtimePluginManager.GetPluginId(index);
            if (loadedId != nullptr && declaredId == loadedId)
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            std::cerr << "项目声明的 Runtime 插件未加载: " << declaredId << '\n';
            (void)runtimePluginManager.Unload();
            (void)session.Stop(error);
            engine.ShutDownEngine();
            return 10;
        }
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
    else if (!validationScenario.empty())
    {
        DSM::DlssValidationOptions options{};
        options.outputDirectory = validationOutput;
        options.tag = validationTag.empty()
            ? std::string(validationScenario) + "-dlss-validation"
            : validationTag;
        options.pipeline = deferredPipeline ? "Deferred" : "Forward";
        options.scenePath = scenePath;
        options.screenshotPath = validationScreenshot;
        options.screenshotFrames = validationScreenshotFrames;
        options.scenario = validationScenario == "events"
            ? DSM::DlssValidationScenario::Events
            : DSM::DlssValidationScenario::Benchmark;
        options.requestedUpscaler = upscalerMode;
        options.frames = validationFrames;
        options.warmupFrames = validationWarmup;
        options.vsyncEnabled = !disableVSync;
        if (!DSM::RunDlssValidation(engine, options, error))
        {
            std::cerr << error << '\n';
            exitCode = 11;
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

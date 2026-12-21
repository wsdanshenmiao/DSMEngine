#include "App/GaussianSplattingApp.h"

#include "Asset/GaussianPlyLoader.h"
#include "Render/GaussianSplattingPass.h"
#include "Render/GaussianSplattingRenderPipeline.h"
#include "Validation/GaussianSplattingValidation.h"

#include "Editor/DSMEditor.h"
#include "Runtime/Project/Project.h"
#include "Runtime/Core/ContentPaths.h"
#include "Runtime/EngineRuntime/DSMEngine.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <numeric>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

namespace DSM::GaussianSplatting {
namespace {

    std::filesystem::path ExecutableDirectory()
    {
        std::wstring path(32768, L'\0');
        const DWORD length = GetModuleFileNameW(
            nullptr,
            path.data(),
            static_cast<DWORD>(path.size()));
        if (length == 0 || length >= path.size()) {
            return std::filesystem::current_path();
        }
        path.resize(length);
        return std::filesystem::path(path).parent_path();
    }

    std::filesystem::path FindRepositoryRoot(std::filesystem::path start)
    {
        if (start.empty()) {
            return {};
        }
        if (std::filesystem::is_regular_file(start)) {
            start = start.parent_path();
        }
        for (auto current = std::filesystem::absolute(start);
             !current.empty();
             current = current.parent_path()) {
            if (std::filesystem::is_directory(current / "Engine") &&
                std::filesystem::is_directory(current / "Projects")) {
                return current.lexically_normal();
            }
            if (current == current.parent_path()) {
                break;
            }
        }
        return {};
    }

    std::filesystem::path ResolveInputPath(
        const std::filesystem::path& path,
        const std::filesystem::path& launchDirectory,
        const std::filesystem::path& repositoryRoot)
    {
        if (path.is_absolute()) {
            return path.lexically_normal();
        }
        const auto workingRelative =
            std::filesystem::absolute(launchDirectory / path).lexically_normal();
        if (std::filesystem::exists(workingRelative) || repositoryRoot.empty()) {
            return workingRelative;
        }
        const auto repositoryRelative =
            std::filesystem::absolute(repositoryRoot / path).lexically_normal();
        return std::filesystem::exists(repositoryRelative)
            ? repositoryRelative
            : workingRelative;
    }

    std::filesystem::path ResolveOutputPath(
        const std::filesystem::path& path,
        const std::filesystem::path& launchDirectory,
        const std::filesystem::path& repositoryRoot)
    {
        if (path.empty()) {
            return {};
        }
        if (path.is_absolute()) {
            return path.lexically_normal();
        }
        const auto base = std::filesystem::exists(launchDirectory / "Engine")
            ? launchDirectory
            : (!repositoryRoot.empty() ? repositoryRoot : launchDirectory);
        return std::filesystem::absolute(base / path).lexically_normal();
    }

}

    int Run(int argc, char** argv)
    {
        const auto launchDirectory = std::filesystem::current_path();
        const auto executableDirectory = ExecutableDirectory();
        const auto repositoryRoot = FindRepositoryRoot(executableDirectory);
        std::filesystem::path projectDescriptor{};
        std::optional<std::filesystem::path> loadPly{};
        std::optional<std::filesystem::path> validateAsset{};
        std::filesystem::path outputDirectory{};
        bool enableDebugLayer = false;
        bool validateGpu = false;
        bool validateRender = false;
        bool validateEditor = false;
        bool measureFrameTiming = false;
        bool flipY = false;
        uint32_t smokeFrames = 0;

        for (int index = 1; index < argc; ++index) {
            const std::string_view argument = argv[index];
            if (argument == "--project" && index + 1 < argc) {
                projectDescriptor = argv[++index];
            }
            else if (argument == "--validate-asset" && index + 1 < argc) {
                validateAsset = std::filesystem::path{argv[++index]};
            }
            else if (argument == "--load-ply" && index + 1 < argc) {
                loadPly = std::filesystem::path{argv[++index]};
            }
            else if (argument == "--output" && index + 1 < argc) {
                outputDirectory = argv[++index];
            }
            else if (argument == "--debug-layer") {
                enableDebugLayer = true;
            }
            else if (argument == "--validate-gpu") {
                validateGpu = true;
            }
            else if (argument == "--validate-render") {
                validateRender = true;
            }
            else if (argument == "--validate-editor") {
                validateEditor = true;
            }
            else if (argument == "--smoke-frames" && index + 1 < argc) {
                smokeFrames = static_cast<uint32_t>(std::strtoul(argv[++index], nullptr, 10));
            }
            else if (argument == "--smoke-timing") {
                measureFrameTiming = true;
            }
            else if (argument == "--flip-y") {
                flipY = true;
            }
            else {
                std::fprintf(stderr, "GaussianSplatting 参数无效: %s\n", argv[index]);
                return 2;
            }
        }

        if (validateAsset) {
            auto path = *validateAsset;
            path = ResolveInputPath(path, launchDirectory, repositoryRoot);
            ValidationOptions validationOptions{};
            validationOptions.flipY = flipY;
            validationOptions.outputDirectory = ResolveOutputPath(
                outputDirectory,
                launchDirectory,
                repositoryRoot);
            return RunAssetValidation(path, validationOptions);
        }

        if (projectDescriptor.empty()) {
            projectDescriptor = repositoryRoot.empty()
                ? executableDirectory.parent_path().parent_path() /
                    "GaussianSplatting.dsmproj"
                : repositoryRoot /
                    "Projects/GaussianSplatting/GaussianSplatting.dsmproj";
        }
        if (!projectDescriptor.is_absolute()) {
            projectDescriptor = ResolveInputPath(
                projectDescriptor,
                launchDirectory,
                repositoryRoot);
        }
        if (!std::filesystem::is_regular_file(projectDescriptor)) {
            std::fprintf(
                stderr,
                "GaussianSplatting 项目描述文件不存在: %s\n",
                projectDescriptor.string().c_str());
            return 1;
        }

        ContentPaths::Initialize(projectDescriptor);
        ContentPaths::SetProjectRoot(projectDescriptor.parent_path());

        std::filesystem::path plyPath{};
        if (loadPly) {
            plyPath = *loadPly;
            plyPath = ResolveInputPath(plyPath, launchDirectory, repositoryRoot);
        }
        else {
            const auto fixture = ContentPaths::ResolveVirtualForRead(
                "/Game/Fixtures/SyntheticSplats.ply");
            if (!fixture) {
                std::fprintf(stderr, "GaussianSplatting 默认 fixture 不存在。\n");
                return 1;
            }
            plyPath = *fixture;
        }

        auto sceneResult = LoadGaussianPly(
            plyPath,
            GaussianPlyLoadOptions{.flipY = flipY});
        if (!sceneResult) {
            std::fprintf(stderr, "%s\n", sceneResult.error().c_str());
            return 1;
        }
        auto scene = std::make_shared<GaussianScene>(std::move(*sceneResult));

        DSMEngine engine{};
        EngineParameters parameters{};
        parameters.enableDebugLayer = enableDebugLayer;
        if (!engine.StartEngine(parameters)) {
            return 1;
        }

        auto pipeline = std::make_unique<GaussianSplattingRenderPipeline>(scene);
        auto* pipelinePtr = pipeline.get();
        engine.SetRenderPipeline(std::move(pipeline));
        if (!Project::GetInstance().LoadProject(projectDescriptor.string())) {
            std::fprintf(
                stderr,
                "GaussianSplatting 项目加载失败: %s\n",
                projectDescriptor.string().c_str());
            engine.ShutDownEngine();
            return 3;
        }

        if (smokeFrames > 0 || validateGpu || validateRender || validateEditor) {
            const uint32_t frameCount = std::max(smokeFrames, 2u);
            auto device = DSMEngine::sm_GlobalContext.renderer->GetDevice();
            std::unique_ptr<DSMEditor> validationEditor{};
            if (validateEditor) {
                validationEditor = std::make_unique<DSMEditor>();
                validationEditor->StartEditor(&engine);
            }
            std::vector<double> frameTimes{};
            frameTimes.reserve(frameCount);
            uint32_t executedFrames = 0u;
            for (uint32_t frame = 0; frame < frameCount; ++frame) {
                const auto start = std::chrono::steady_clock::now();
                bool continueRendering = true;
                if (validationEditor) {
                    continueRendering = validationEditor->RunFrame();
                }
                else {
                    engine.Update();
                }
                if (!continueRendering) {
                    break;
                }
                if (measureFrameTiming) {
                    device->WaitForIdle();
                }
                const auto end = std::chrono::steady_clock::now();
                frameTimes.push_back(
                    std::chrono::duration<double, std::milli>(end - start).count());
                ++executedFrames;
            }
            device->WaitForIdle();

            if (measureFrameTiming) {
                const size_t skip = std::min<size_t>(2, frameTimes.size());
                std::vector<double> steady{
                    frameTimes.begin() + static_cast<std::ptrdiff_t>(skip),
                    frameTimes.end()};
                if (!steady.empty()) {
                    std::sort(steady.begin(), steady.end());
                    const double average =
                        std::accumulate(steady.begin(), steady.end(), 0.0) /
                        double(steady.size());
                    const double p50 = steady[(steady.size() - 1u) / 2u];
                    const double p90 = steady[
                        size_t(double(steady.size() - 1u) * 0.9)];
                    std::printf(
                        "帧时：平均 %.2f ms，P50 %.2f ms，P90 %.2f ms（排除前 2 帧）\n",
                        average,
                        p50,
                        p90);
                }
            }

            int exitCode = 0;
            if (validateEditor) {
                const bool editorPassed = executedFrames == frameCount;
                std::printf(
                    "Editor 验证：%s，执行帧=%u/%u\n",
                    editorPassed ? "通过" : "失败",
                    executedFrames,
                    frameCount);
                if (!editorPassed) {
                    exitCode = 10;
                }
            }
            if (outputDirectory.empty()) {
                outputDirectory =
                    launchDirectory / "build" / "verification" /
                    "gaussian-splatting" / "run";
            }
            else if (outputDirectory.is_relative()) {
                outputDirectory = ResolveOutputPath(
                    outputDirectory,
                    launchDirectory,
                    repositoryRoot);
            }
            if (validateGpu) {
                GaussianGpuDiagnostics diagnostics{};
                std::string error{};
                if (!pipelinePtr->CaptureDiagnostics(
                        *DSMEngine::sm_GlobalContext.renderer,
                        diagnostics,
                        error)) {
                    std::fprintf(stderr, "GPU 诊断失败: %s\n", error.c_str());
                    exitCode = 4;
                }
                else {
                    std::printf(
                        "Gaussian GPU：有效高斯=%u，瓦片记录=%u，溢出=%u，最大瓦片=%u，排序容量=%u\n",
                        diagnostics.stats.activeGaussians,
                        diagnostics.stats.totalHits,
                        diagnostics.stats.overflowHits,
                        diagnostics.stats.maxTileCount,
                        pipelinePtr->GetRecordCapacity());
                    if (diagnostics.stats.overflowHits != 0u) {
                        exitCode = 5;
                    }

                    auto& renderer = *DSMEngine::sm_GlobalContext.renderer;
                    const auto extent = renderer.GetOutputExtent();
                    const auto& camera = renderer.GetCamera();
                    const auto validationCamera = MakeGaussianCamera(
                        camera.GetViewMatrix(),
                        camera.GetPosition(),
                        camera.GetFovY(),
                        camera.GetAspectRatio(),
                        camera.GetNearZ(),
                        camera.GetFarZ(),
                        extent.width,
                        extent.height);
                    auto validationOutput = outputDirectory;
                    if (validationOutput.empty()) {
                        validationOutput =
                            launchDirectory / "build" / "verification" /
                            "gaussian-splatting" / "gpu";
                    }
                    const auto validation = ValidateGpuFrame(
                        *scene,
                        validationCamera,
                        diagnostics,
                        validationOutput);
                    std::printf(
                        "GPU 对照验证：%s，可见差异=%u，瓦片差异=%u，排序=%s，"
                        "中心误差=%.5f，conic 相对误差=%.6f\n",
                        validation.passed ? "通过" : "失败",
                        validation.visibilityMismatches,
                        validation.tileCountMismatches,
                        validation.sortPassed ? "通过" : "失败",
                        validation.maximumCenterError,
                        validation.maximumConicRelativeError);
                    if (!validation.passed && exitCode == 0) {
                        exitCode = 6;
                    }
                }
            }

            if (validateRender) {
                CapturedImage image{};
                std::string captureError{};
                if (!CaptureFrameImage(
                        *DSMEngine::sm_GlobalContext.renderer,
                        image,
                        captureError)) {
                    std::fprintf(stderr, "最终颜色捕获失败: %s\n", captureError.c_str());
                    exitCode = exitCode == 0 ? 7 : exitCode;
                }
                else {
                    std::error_code directoryError{};
                    std::filesystem::create_directories(outputDirectory, directoryError);
                    const auto bmpPath = outputDirectory / "final.bmp";
                    if (directoryError ||
                        !WriteImageBmp(bmpPath, image, captureError)) {
                        std::fprintf(
                            stderr,
                            "最终颜色 BMP 写入失败: %s\n",
                            captureError.c_str());
                        exitCode = exitCode == 0 ? 8 : exitCode;
                    }
                    else {
                        const auto imageValidation =
                            ValidateImage(image, outputDirectory);
                        std::printf(
                            "图像验证：%s，尺寸=%ux%u，非背景像素=%u，唯一颜色=%u\n",
                            imageValidation.passed ? "通过" : "失败",
                            image.width,
                            image.height,
                            imageValidation.nonBackgroundPixels,
                            imageValidation.uniqueColors);
                        if (!imageValidation.passed && exitCode == 0) {
                            exitCode = 9;
                        }

                        if (scene->GetGaussianCount() <= 4096) {
                            auto& renderer = *DSMEngine::sm_GlobalContext.renderer;
                            const auto extent = renderer.GetOutputExtent();
                            const auto& camera = renderer.GetCamera();
                            const auto referenceCamera = MakeGaussianCamera(
                                camera.GetViewMatrix(),
                                camera.GetPosition(),
                                camera.GetFovY(),
                                camera.GetAspectRatio(),
                                camera.GetNearZ(),
                                camera.GetFarZ(),
                                extent.width,
                                extent.height);
                            CapturedImage referenceImage{};
                            if (RenderCpuReference(
                                    *scene,
                                    referenceCamera,
                                    referenceImage,
                                    captureError) &&
                                WriteImageBmp(
                                    outputDirectory / "reference.bmp",
                                    referenceImage,
                                    captureError)) {
                                const auto comparison = CompareImages(
                                    image,
                                    referenceImage,
                                    outputDirectory);
                                std::printf(
                                    "CPU/GPU 图像对照：%s，MAE=%.3f/255，最大误差=%u\n",
                                    comparison.passed ? "通过" : "失败",
                                    comparison.meanAbsoluteError,
                                    comparison.maximumChannelError);
                                if (!comparison.passed && exitCode == 0) {
                                    exitCode = 11;
                                }
                            }
                            else {
                                std::fprintf(
                                    stderr,
                                    "CPU 参考图像生成失败: %s\n",
                                    captureError.c_str());
                                if (exitCode == 0) {
                                    exitCode = 12;
                                }
                            }
                        }
                    }
                }
            }

            if (validationEditor) {
                validationEditor->ShutDownEditor();
            }
            engine.ShutDownEngine();
            return exitCode;
        }

        DSMEditor editor{};
        editor.StartEditor(&engine);
        editor.Run();
        editor.ShutDownEditor();

        engine.ShutDownEngine();
        return 0;
    }

}


#include "Editor/DSMEditor.h"
#include "Editor/Project.h"
#include "Editor/Serializer/Serializer.h"
#include "Runtime/DSMEngine.h"
#include "Runtime/Core/ContentPaths.h"
#include "Runtime/Core/InstrumentorTimer.h"
#include "Runtime/Core/Window.h"
#include "Runtime/Framework/Scene.h"
#include "Runtime/Framework/Component/MeshRenderer.h"
#include "Runtime/Framework/Component/Light.h"
#include "Runtime/Framework/Component/TransformComponent.h"
#include "Runtime/Render/Renderer/GraphicsRenderer.h"
#include "Runtime/Render/Renderer/ForwardRenderer/ForwardRenderPipeline.h"
#include "Runtime/Render/Renderer/DeferredRenderer/DeferredRenderPipeline.h"
#include "Runtime/Render/RenderGraph/RenderGraphBuilder.h"
#include "Runtime/Render/RenderGraph/RenderGraphContext.h"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <vector>

#include <d3d12.h>

using namespace DSM;

namespace {
    std::optional<UpscalerMode> ParseUpscalerMode(std::string_view value)
    {
        if (value == "taa") return UpscalerMode::Taa;
        if (value == "dlss-quality") return UpscalerMode::DlssQuality;
        if (value == "dlss-balanced") return UpscalerMode::DlssBalanced;
        if (value == "dlss-performance") return UpscalerMode::DlssPerformance;
        if (value == "dlss-ultra-performance") return UpscalerMode::DlssUltraPerformance;
        if (value == "dlaa") return UpscalerMode::Dlaa;
        return std::nullopt;
    }

    struct RgTestResources
    {
        RGTextureHandle kept{};
    };

    std::filesystem::path ResolveProjectArgument(const std::filesystem::path& projectPath)
    {
        if (projectPath.empty() || projectPath.is_absolute()) {
            return projectPath.lexically_normal();
        }

        std::error_code error;
        const auto direct = std::filesystem::absolute(projectPath, error);
        if (!error && std::filesystem::is_regular_file(direct)) {
            return direct.lexically_normal();
        }

        // xmake run 会以可执行文件目录作为工作目录；显式给出的仓库相对
        // 项目路径仍应可用，因此退回仓库根再解析一次。
        ContentPaths::Initialize();
        const auto repositoryRelative =
            (ContentPaths::GetRepositoryRoot() / projectPath).lexically_normal();
        if (std::filesystem::is_regular_file(repositoryRelative)) {
            return repositoryRelative;
        }
        return direct.lexically_normal();
    }

    Math::Vector3 ReadVector3(const nlohmann::json& value, const Math::Vector3& fallback)
    {
        if (!value.is_array() || value.size() != 3) {
            return fallback;
        }
        return Math::Vector3{
            value.at(0).get<float>(),
            value.at(1).get<float>(),
            value.at(2).get<float>()};
    }

    Math::Quaternion ReadQuaternion(const nlohmann::json& value)
    {
        if (!value.is_array() || value.size() != 4) {
            return Math::Quaternion{};
        }
        return Math::Quaternion{
            value.at(0).get<float>(),
            value.at(1).get<float>(),
            value.at(2).get<float>(),
            value.at(3).get<float>()};
    }

    int GenerateScenesFromSpec(const std::filesystem::path& specPath)
    {
        std::ifstream specFile{specPath};
        if (!specFile.is_open()) {
            std::fprintf(stderr, "场景清单无法打开: %s\n", specPath.string().c_str());
            return 11;
        }

        nlohmann::json spec{};
        try {
            specFile >> spec;
        }
        catch (const std::exception& error) {
            std::fprintf(stderr, "场景清单解析失败: %s\n", error.what());
            return 11;
        }

        if (!spec.is_array()) {
            std::fprintf(stderr, "场景清单必须是 JSON 数组\n");
            return 11;
        }

        for (const auto& sceneSpec : spec) {
            const std::string sceneVirtualPath = sceneSpec.value("scenePath", std::string{});
            const std::string sceneName = sceneSpec.value("name", sceneVirtualPath);
            if (sceneVirtualPath.empty() || !sceneSpec.contains("models") ||
                !sceneSpec.at("models").is_array()) {
                std::fprintf(stderr, "场景条目缺少 scenePath 或 models: %s\n", sceneVirtualPath.c_str());
                return 11;
            }

            Scene scene{};
            scene.SetSceneFilePath(sceneVirtualPath);

            const auto lightObject = scene.GetObjectByID(scene.CreateObject("Stress Key Light")).lock();
            if (lightObject != nullptr) {
                auto* light = lightObject->AddComponent<Light>();
                light->SetType(LightType::Directional)
                    .SetColor(Math::Vector4{3.0f, 3.0f, 3.0f, 1.0f})
                    .SetDirection(Math::Vector3{-0.45f, -1.0f, -0.35f});
            }

            for (const auto& modelSpec : sceneSpec.at("models")) {
                const std::string assetPath = modelSpec.value("assetPath", std::string{});
                const std::string modelName = modelSpec.value("name", assetPath);
                if (assetPath.empty()) {
                    std::fprintf(stderr, "场景 %s 包含空模型路径\n", sceneName.c_str());
                    return 11;
                }

                const auto model = Model::LoadModel(assetPath);
                if (model == nullptr || model->meshes.empty()) {
                    std::fprintf(stderr, "模型加载失败: %s\n", assetPath.c_str());
                    return 11;
                }

                const auto rootObject = scene.GetObjectByID(scene.CreateObject(modelName)).lock();
                if (rootObject == nullptr) {
                    std::fprintf(stderr, "模型根对象创建失败: %s\n", modelName.c_str());
                    return 11;
                }

                if (auto* transform = rootObject->GetComponent<TransformComponent>(); transform != nullptr) {
                    transform->SetPosition(ReadVector3(
                        modelSpec.value("position", nlohmann::json::array({0.0f, 0.0f, 0.0f})),
                        Math::Vector3{}));
                    transform->SetScale(ReadVector3(
                        modelSpec.value("scale", nlohmann::json::array({1.0f, 1.0f, 1.0f})),
                        Math::Vector3{1.0f, 1.0f, 1.0f}));
                    transform->SetRotation(ReadQuaternion(
                        modelSpec.value("rotation", nlohmann::json::array({0.0f, 0.0f, 0.0f, 1.0f}))));
                }

                for (size_t meshIndex = 0; meshIndex < model->meshes.size(); ++meshIndex) {
                    const auto& mesh = model->meshes[meshIndex];
                    const auto child = scene.GetObjectByID(scene.CreateObject(mesh->GetName())).lock();
                    if (child == nullptr) {
                        std::fprintf(stderr, "模型子对象创建失败: %s / %zu\n", modelName.c_str(), meshIndex);
                        return 11;
                    }

                    auto* meshRenderer = child->AddComponent<MeshRenderer>();
                    meshRenderer->SetMesh(mesh);
                    meshRenderer->SetModel(model);

                    std::map<std::shared_ptr<Material>, size_t> materials{};
                    std::vector<std::shared_ptr<Material>> meshMaterials{};
                    for (const auto& [subMeshIndex, materialIndex] :
                         model->meshMaterialIndices.at(meshIndex) | std::views::enumerate) {
                        if (materialIndex >= model->materials.size()) {
                            std::fprintf(stderr, "模型材质索引越界: %s / %llu\n",
                                assetPath.c_str(),
                                static_cast<unsigned long long>(materialIndex));
                            return 11;
                        }

                        size_t localMaterialIndex = 0;
                        const auto material = model->materials[materialIndex];
                        if (const auto existing = materials.find(material); existing != materials.end()) {
                            localMaterialIndex = existing->second;
                        }
                        else {
                            localMaterialIndex = materials.size();
                            materials[material] = localMaterialIndex;
                            meshMaterials.push_back(material);
                        }
                        meshRenderer->SetMaterialIndex(subMeshIndex, localMaterialIndex);
                    }
                    meshRenderer->SetMaterials(std::move(meshMaterials));
                    rootObject->AddChild(child);
                }
            }

            const auto scenePhysicalPath = ContentPaths::ResolveVirtualForWrite(sceneVirtualPath);
            if (!scenePhysicalPath.has_value() ||
                !Serializer::SerializeToFile(scenePhysicalPath->string(), scene)) {
                std::fprintf(stderr, "场景保存失败: %s\n", sceneVirtualPath.c_str());
                return 12;
            }
            std::printf("场景已生成: %s，模型数=%llu\n",
                sceneVirtualPath.c_str(),
                static_cast<unsigned long long>(sceneSpec.at("models").size()));
        }

        return 0;
    }

    // ---- RenderGraph culling 双向测试用的最小 pass ----
    // 死 pass：写出命名 transient 但无人读，预期被 Compile 剔除。
    // 若剔除失效，ExecutePass 会触发断言，而不是静默通过。
    class RgTestDeadPass final
    {
    public:
        void Setup(RenderGraphBuilder& builder)
        {
            const auto handle = builder.CreateTexture(
                { TextureDesc().SetWidth(16).SetHeight(16)
                        .SetFormat(Format::RGBA8_UNORM)
                        .SetIsRenderTarget(true)
                        .SetDebugName("RGTest.Dead"),
                    "RGTest.Dead",
                    RGResourceKind::Transient,
                    ResourceStates::RenderTarget,
                    ResourceStates::Unknown });
            builder.Write(handle, ResourceStates::RenderTarget);
        }
        void ExecutePass(RenderGraphContext&)
        {
            DSM_CORE_ASSERT(false, "culling 失效：本该被剔除的 RgTestDeadPass 被执行");
        }
        void OnResize(GraphicsRenderer&, uint32_t, uint32_t) {}
    };

    // 对照组写者：写出的资源被 RgTestReaderPass 读取，预期两者都存活。
    class RgTestKeptWriterPass final
    {
    public:
        void Setup(RenderGraphBuilder& builder)
        {
            auto& resources = builder.GetBlackboard().Create<RgTestResources>();
            m_Handle = builder.CreateTexture(
                { TextureDesc().SetWidth(16).SetHeight(16)
                        .SetFormat(Format::RGBA8_UNORM)
                        .SetIsRenderTarget(true)
                        .SetDebugName("RGTest.Kept"),
                    "RGTest.Kept",
                    RGResourceKind::Transient,
                    ResourceStates::RenderTarget,
                    ResourceStates::Unknown });
            resources.kept = m_Handle;
            builder.Write(m_Handle, ResourceStates::RenderTarget);
        }
        void ExecutePass(RenderGraphContext&) {}
        void OnResize(GraphicsRenderer&, uint32_t, uint32_t) {}
    private:
        RGTextureHandle m_Handle{};
    };

    class RgTestReaderPass final
    {
    public:
        void Setup(RenderGraphBuilder& builder)
        {
            m_Handle = builder.GetBlackboard().GetChecked<RgTestResources>().kept;
            builder.Read(m_Handle, ResourceStates::ShaderResource);
            builder.NeverCull();
        }
        void ExecutePass(RenderGraphContext&) {}
        void OnResize(GraphicsRenderer&, uint32_t, uint32_t) {}
    private:
        RGTextureHandle m_Handle{};
    };
}

int main(int argc, char** argv)
{
    std::filesystem::path projectPath{};
    bool validateProject = false;
    bool debugLayer = false;
    bool debugCallbackProbe = false;
    bool deferredPipeline = false;
    bool smokeFrameTiming = false;
    // 性能基准默认不写 Instrumentor；需要 CPU trace 时显式传 --profile。
    bool enableProfiling = false;
    // 以下开关用于隔离 TAA/后处理/阴影成本，不作为正常画质配置。
    bool disableTaa = false;
    bool disablePostEffects = false;
    bool lowShadows = false;
    bool rgCullingTest = false;
    bool validateRuntime = false;
    bool enableStreamline = true;
    std::filesystem::path sceneSpecPath{};
    std::string scenePathOverride{};
    UpscalerMode upscalerMode = UpscalerMode::Taa;
    int smokeFrames = 0;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument{argv[index]};
        if (argument == "--project" && index + 1 < argc) {
            projectPath = argv[++index];
        }
        else if (argument == "--validate-project") {
            validateProject = true;
        }
        else if (argument == "--smoke-frames" && index + 1 < argc) {
            smokeFrames = std::atoi(argv[++index]);
        }
        else if (argument == "--debug-layer") {
            debugLayer = true;
        }
        else if (argument == "--debug-callback-probe") {
            debugCallbackProbe = true;
        }
        else if (argument == "--smoke-timing") {
            smokeFrameTiming = true;
        }
        else if (argument == "--no-profiling") {
            enableProfiling = false;
        }
        else if (argument == "--profile") {
            enableProfiling = true;
        }
        else if (argument == "--no-taa") {
            disableTaa = true;
        }
        else if (argument == "--no-post-effects") {
            disablePostEffects = true;
        }
        else if (argument == "--low-shadows") {
            lowShadows = true;
        }
        else if (argument == "--deferred") {
            deferredPipeline = true;
        }
        else if (argument == "--rg-culling-test") {
            rgCullingTest = true;
        }
        else if (argument == "--scene-spec" && index + 1 < argc) {
            sceneSpecPath = argv[++index];
        }
        else if (argument == "--scene" && index + 1 < argc) {
            scenePathOverride = argv[++index];
        }
        else if (argument == "--validate-runtime") {
            validateRuntime = true;
        }
        else if (argument == "--no-streamline") {
            enableStreamline = false;
        }
        else if (argument.starts_with("--upscaler=")) {
            const auto parsed = ParseUpscalerMode(
                argument.substr(std::string_view{"--upscaler="}.size()));
            if (!parsed.has_value()) {
                std::fprintf(stderr, "无效的超分模式: %s\n", std::string{argument}.c_str());
                return 2;
            }
            upscalerMode = *parsed;
        }
        else {
            std::fprintf(stderr, "PBR 参数无效: %s\n", argv[index]);
            return 2;
        }
    }
    if ((validateProject || validateRuntime) && projectPath.empty()) {
        std::fprintf(stderr, "--validate-project / --validate-runtime 需要 --project <file.dsmproj>\n");
        return 2;
    }
    if (!sceneSpecPath.empty() && projectPath.empty()) {
        std::fprintf(stderr, "--scene-spec 需要 --project <file.dsmproj>\n");
        return 2;
    }
    if (!scenePathOverride.empty() && projectPath.empty()) {
        std::fprintf(stderr, "--scene 需要 --project <file.dsmproj>\n");
        return 2;
    }
    if (debugCallbackProbe && !debugLayer) {
        std::fprintf(stderr, "--debug-callback-probe 需要同时启用 --debug-layer\n");
        return 2;
    }
    if (!enableStreamline && upscalerMode != UpscalerMode::Taa) {
        std::fprintf(stderr, "--no-streamline 只能与 --upscaler=taa 一起使用\n");
        return 2;
    }
    if (disableTaa) {
        auto settings = TaaPass::GetSettings();
        settings.enable = false;
        TaaPass::SetSettings(settings);
    }
    if (disablePostEffects) {
        PostEffectManager::sm_Enable = false;
    }
    if (lowShadows) {
        Shadows::sm_Setting.directionalSetting.size = ShadowSetting::MapSize::_512;
        Shadows::sm_Setting.directionalSetting.cascadeCount = 1;
        Shadows::sm_Setting.otherSetting.size = ShadowSetting::MapSize::_256;
    }

    // 项目根先于引擎启动就位（与 RayTracing 的 RestirDI 启动顺序一致）：
    // 管线构造会触发 shader 编译，编译与缓存落点都依赖项目根已设置。
    if (!projectPath.empty()) {
        projectPath = ResolveProjectArgument(projectPath);
        if (!std::filesystem::is_regular_file(projectPath)) {
            std::fprintf(stderr, "PBR 项目描述文件不存在: %s\n", projectPath.string().c_str());
            return 2;
        }
        ContentPaths::Initialize(projectPath);
        ContentPaths::SetProjectRoot(projectPath.parent_path());
    }

    DSMEngine engine;
    EngineParameters params{};
    params.enableDebugLayer = debugLayer;
    params.enableStreamline = enableStreamline;
    params.upscalerMode = upscalerMode;
    if (!engine.StartEngine(params)) {
        return 1;
    }
    if (deferredPipeline) {
        auto pipeline = std::make_unique<DeferredRenderPipeline>();
        if (rgCullingTest) {
            pipeline->AddPass<RgTestDeadPass>();
            pipeline->AddPass<RgTestKeptWriterPass>();
            pipeline->AddPass<RgTestReaderPass>();
            pipeline->GetRenderGraph().SetDumpCompileInfo(true);
        }
        engine.SetRenderPipeline(std::move(pipeline));
    }
    else {
        auto pipeline = std::make_unique<ForwardRenderPipeline>();
        if (rgCullingTest) {
            pipeline->AddPass<RgTestDeadPass>();
            pipeline->AddPass<RgTestKeptWriterPass>();
            pipeline->AddPass<RgTestReaderPass>();
            pipeline->GetRenderGraph().SetDumpCompileInfo(true);
        }
        engine.SetRenderPipeline(std::move(pipeline));
    }

    if (!projectPath.empty() && !Project::GetInstance().LoadProject(projectPath.string())) {
        std::fprintf(stderr, "PBR 项目加载失败: %s\n", projectPath.string().c_str());
        engine.ShutDownEngine();
        return 3;
    }
    if (!sceneSpecPath.empty()) {
        sceneSpecPath = ResolveProjectArgument(sceneSpecPath);
        const int sceneResult = GenerateScenesFromSpec(sceneSpecPath);
        engine.ShutDownEngine();
        return sceneResult;
    }
    if (!scenePathOverride.empty()) {
        Project::GetInstance().LoadScene(scenePathOverride);
        const auto& scene = DSMEngine::sm_GlobalContext.scene;
        if (scene == nullptr || scene->GetSceneFilePath() != scenePathOverride) {
            std::fprintf(stderr, "场景加载失败: %s\n", scenePathOverride.c_str());
            engine.ShutDownEngine();
            return 13;
        }
    }
    // profiler 采用显式 opt-in；Instrumentor 每个事件都会 flush，默认开启会显著污染帧时间。
    if (Project::GetInstance().IsProjectOpen() && enableProfiling) {
        const auto profilingDir = Project::GetInstance().GetSavedDirectory() / "Profiling";
        std::error_code ec;
        std::filesystem::create_directories(profilingDir, ec);
        Instrumentor::BeginSession("PBR", (profilingDir / "PBR.json").string());
    }
    if (validateRuntime) {
        const auto& window = DSMEngine::sm_GlobalContext.window;
        const auto projectDirectoryName = projectPath.parent_path().filename().string();
        const bool titlePassed = window != nullptr &&
            window->GetTitle() == projectDirectoryName;

        bool layoutPassed = false;
        {
            DSMEditor editor{};
            editor.StartEditor(&engine);
            const char* iniFilename = ImGui::GetIO().IniFilename;
            const auto expectedIni = (Project::GetInstance().GetSavedDirectory() /
                "imgui.ini").lexically_normal();
            layoutPassed = iniFilename != nullptr &&
                std::filesystem::path{ iniFilename }.lexically_normal() == expectedIni;
        }

        const auto logDirectory = Project::GetInstance().GetSavedDirectory() / "Logs";
        bool logPassed = false;
        std::error_code logError;
        for (std::filesystem::directory_iterator it{ logDirectory, logError }, end;
             !logError && it != end; it.increment(logError)) {
            if (it->is_regular_file() &&
                it->path().filename().string().starts_with("DSMEngine-")) {
                logPassed = true;
                break;
            }
        }

        std::fprintf(stdout,
            "运行时路径验证：项目=%s，标题=%s，布局=%s，日志=%s\n",
            projectDirectoryName.c_str(), titlePassed ? "通过" : "失败",
            layoutPassed ? "通过" : "失败", logPassed ? "通过" : "失败");
        Instrumentor::EndSession();
        engine.ShutDownEngine();
        return titlePassed && layoutPassed && logPassed ? 0 : 9;
    }
    if (validateProject) {
        const auto& scene = DSMEngine::sm_GlobalContext.scene;
        const size_t objectCount = scene != nullptr ? scene->GetAllObjects().size() : 0;
        size_t loadedMeshCount = 0;
        size_t opaqueMaterialCount = 0;
        size_t maskedMaterialCount = 0;
        size_t blendedMaterialCount = 0;
        std::unordered_set<const Material*> materials{};
        Math::AxisAlignedBox sceneBounds{};
        if (scene != nullptr) {
            for (const auto [entity, renderer] : scene->GetObjectsWithComponents<MeshRenderer>().each()) {
                if (renderer.GetModel() != nullptr && renderer.GetMesh() != nullptr) {
                    ++loadedMeshCount;
                    sceneBounds = Math::AxisAlignedBox::Union(sceneBounds, renderer.GetBounds());
                    for (const auto& material : renderer.GetMaterials()) {
                        if (material == nullptr || !materials.emplace(material.get()).second) {
                            continue;
                        }
                        switch (material->GetAlphaMode()) {
                        case Material::AlphaMode::Mask:
                            ++maskedMaterialCount;
                            break;
                        case Material::AlphaMode::Blend:
                            ++blendedMaterialCount;
                            break;
                        case Material::AlphaMode::Opaque:
                        default:
                            ++opaqueMaterialCount;
                            break;
                        }
                    }
                }
            }
        }
        const bool cleanScene = scene != nullptr && !scene->IsDirty();
        const auto sceneVirtual = ContentPaths::ResolveVirtualForRead(
            Project::GetInstance().GetSceneFilePath());
        const auto engineSkybox = ContentPaths::ResolveVirtualForRead("/Engine/Textures/DefaultSkybox/daylight0.png");
        const auto projectWrite = ContentPaths::ResolveVirtualForWrite("/Game/Generated/virtual-path-check.tmp");
        const auto engineWrite = ContentPaths::ResolveVirtualForWrite("/Engine/Generated/virtual-path-check.tmp");
        const bool virtualPathPassed = sceneVirtual.has_value() && engineSkybox.has_value() &&
            projectWrite.has_value() && !engineWrite.has_value();
        std::fprintf(stdout, "PBR 项目验证：对象=%zu，有效网格=%zu，加载后未标脏=%s，虚拟路径=%s，文件=%s\n",
            objectCount, loadedMeshCount, cleanScene ? "是" : "否",
            virtualPathPassed ? "通过" : "失败", projectPath.string().c_str());
        std::fprintf(stdout, "材质 alpha：Opaque=%zu，Mask=%zu，Blend=%zu\n",
            opaqueMaterialCount, maskedMaterialCount, blendedMaterialCount);
        if (sceneBounds.IsValid()) {
            const auto size = sceneBounds.GetSize();
            std::fprintf(stdout, "世界包围盒：Min=(%.3f, %.3f, %.3f)，Max=(%.3f, %.3f, %.3f)，Size=(%.3f, %.3f, %.3f)\n",
                static_cast<double>(sceneBounds.GetMin().Get(0)),
                static_cast<double>(sceneBounds.GetMin().Get(1)),
                static_cast<double>(sceneBounds.GetMin().Get(2)),
                static_cast<double>(sceneBounds.GetMax().Get(0)),
                static_cast<double>(sceneBounds.GetMax().Get(1)),
                static_cast<double>(sceneBounds.GetMax().Get(2)),
                static_cast<double>(size.Get(0)),
                static_cast<double>(size.Get(1)),
                static_cast<double>(size.Get(2)));
        }
        engine.ShutDownEngine();
        return objectCount > 0 && loadedMeshCount > 0 && cleanScene && virtualPathPassed ? 0 : 4;
    }

    // 无消息循环渲染若干帧，用于验证帧图执行、跨队列同步与资源状态转换。
    // 需要编辑器上下文（ImGui / RenderUI），但走 RunFrame 而非 Run，跑完即退出。
    // 不调用 ShutDownEditor，避免验证过程把项目写回磁盘。
    if (smokeFrames > 0) {
        int renderedFrames = 0;
        {
            DSMEditor editor{};
            editor.StartEditor(&engine);
            auto* renderer = DSMEngine::sm_GlobalContext.renderer.get();
            if (renderer == nullptr) {
                std::fprintf(stderr, "smoke 渲染失败: renderer 未初始化\n");
                engine.ShutDownEngine();
                return 5;
            }

            // 普通 debug-layer smoke 不制造预期错误。只有显式请求回调探针时，
            // 才提交一次非法资源描述，确认 info queue 错误回调确实生效。
            uint64_t debugErrorBaseline = 0;
            if (debugLayer) {
                auto* nativeDevice = static_cast<ID3D12Device*>(
                    renderer->GetDevice()->GetNativeObject(ObjectTypes::D3D12_Device));
                if (nativeDevice == nullptr) {
                    std::fprintf(stderr, "debug layer 验证失败: 无法获取原生 D3D12 Device\n");
                    engine.ShutDownEngine();
                    return 7;
                }
                debugErrorBaseline = renderer->GetDevice()->GetDebugLayerErrorCount();

                if (debugCallbackProbe) {
                    D3D12_HEAP_PROPERTIES heapProps{};
                    heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;
                    D3D12_RESOURCE_DESC resDesc{};
                    resDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
                    resDesc.Width = 0;  // 非法：验证层必报 ERROR
                    resDesc.Height = 16;
                    resDesc.DepthOrArraySize = 1;
                    resDesc.MipLevels = 1;
                    resDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                    resDesc.SampleDesc.Count = 1;
                    resDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
                    ID3D12Resource* dummy = nullptr;
                    nativeDevice->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE,
                        &resDesc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&dummy));
                    if (dummy != nullptr) dummy->Release();

                    const uint64_t probeErrorCount =
                        renderer->GetDevice()->GetDebugLayerErrorCount();
                    std::fprintf(stdout,
                        "info queue 通路验证：制造 1 次参数错误后 errorCount=%llu\n",
                        static_cast<unsigned long long>(probeErrorCount));
                    if (probeErrorCount <= debugErrorBaseline) {
                        std::fprintf(stderr, "info queue 回调未生效，验证错误无法断言\n");
                        engine.ShutDownEngine();
                        return 7;
                    }
                    // 探针错误属于预期结果，不能计入渲染期间错误。
                    debugErrorBaseline = probeErrorCount;
                }
            }
            auto frameStart = std::chrono::steady_clock::now();
            std::vector<double> frameTimeSamples{};
            frameTimeSamples.reserve(smokeFrames);
            for (int frame = 0; frame < smokeFrames; ++frame) {
                const auto frameBegin = std::chrono::steady_clock::now();
                if (!editor.RunFrame()) break;
                const auto frameEnd = std::chrono::steady_clock::now();
                frameTimeSamples.push_back(
                    std::chrono::duration<double, std::milli>(frameEnd - frameBegin).count());
                ++renderedFrames;
                if (smokeFrameTiming && (frame + 1) % 20 == 0) {
                    const auto now = std::chrono::steady_clock::now();
                    const double ms = std::chrono::duration<double, std::milli>(now - frameStart).count();
                    std::fprintf(stdout, "smoke 帧 %d-%d 平均耗时 %.2f ms/帧\n",
                        frame - 18, frame + 1, ms / 20.0);
                    frameStart = now;
                }
            }
            if (smokeFrameTiming && frameTimeSamples.size() > 20) {
                // 首帧包含 PSO/描述符创建，使用排除预热帧后的 P50/P90 作稳定指标。
                auto begin = frameTimeSamples.begin() + 20;
                std::vector<double> steadySamples{ begin, frameTimeSamples.end() };
                std::sort(steadySamples.begin(), steadySamples.end());
                const size_t count = steadySamples.size();
                const double average =
                    std::accumulate(steadySamples.begin(), steadySamples.end(), 0.0)
                    / double(count);
                const double p50 = steadySamples[(count - 1) / 2];
                const double p90 = steadySamples[size_t(double(count - 1) * 0.9)];
                std::fprintf(
                    stdout,
                    "smoke 稳态：平均 %.2f ms，P50 %.2f ms，P90 %.2f ms（排除前 20 帧）\n",
                    average,
                    p50,
                    p90);
            }
            renderer->GetDevice()->WaitForIdle();

            const auto& frameOutput = renderer->GetFrameGraphOutput();
            if (!frameOutput.Valid()
                || frameOutput.viewportWidth != renderer->GetOutputExtent().width
                || frameOutput.viewportHeight != renderer->GetOutputExtent().height) {
                std::fprintf(stderr, "smoke 渲染失败: RenderGraph 没有返回有效最终颜色\n");
                engine.ShutDownEngine();
                return 10;
            }

            if (debugLayer) {
                const uint64_t renderErrors =
                    renderer->GetDevice()->GetDebugLayerErrorCount() - debugErrorBaseline;
                std::fprintf(stdout, "渲染期间 D3D12 验证错误：%llu 条\n",
                    static_cast<unsigned long long>(renderErrors));
                if (renderErrors != 0) {
                    engine.ShutDownEngine();
                    return 8;
                }
            }
        }
        std::fprintf(stdout, "smoke 渲染完成：%d 帧，GPU 已空闲\n", renderedFrames);
        engine.ShutDownEngine();
        return renderedFrames > 0 ? 0 : 6;
    }

    DSMEditor editor{};
    editor.StartEditor(&engine);
    editor.Run();
    editor.ShutDownEditor();
    engine.ShutDownEngine();
    return 0;
}

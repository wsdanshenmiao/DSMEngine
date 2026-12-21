#include "Runtime/Core/ContentPaths.h"
#include "Runtime/EngineRuntime/DSMEngine.h"
#include "Runtime/Render/Renderer/GraphicsRenderer.h"
#include "Runtime/RenderCore/Shader/Detail/ShaderCacheKey.h"
#include "Runtime/RenderCore/Shader/Detail/ShaderDiskCache.h"
#include "Runtime/RenderCore/Shader/Detail/ShaderIncludeHandler.h"
#include "Runtime/RenderCore/Shader/ShaderCache.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <string_view>
#include <vector>

namespace {
    using namespace DSM;
    using namespace DSM::ShaderCacheDetail;

    bool Check(bool condition, std::string_view message)
    {
        if (!condition) {
            std::cerr << "[FAIL] " << message << '\n';
        }
        return condition;
    }

    StableHash128 MakeDependencyHash(std::string_view path, std::string_view content)
    {
        StableHasher128 hasher{};
        hasher.WriteString(path);
        hasher.WriteBytes(content.data(), content.size());
        return hasher.Finish();
    }
}

int main()
{
    auto repositoryRoot = std::filesystem::current_path();
    while (!repositoryRoot.empty() &&
        !(std::filesystem::is_directory(repositoryRoot / "Engine") &&
            std::filesystem::is_directory(repositoryRoot / "Projects"))) {
        const auto parent = repositoryRoot.parent_path();
        if (parent == repositoryRoot) {
            std::cerr << "[FAIL] 无法定位 DSMEngine 仓库根\n";
            return 1;
        }
        repositoryRoot = parent;
    }
    const auto root = repositoryRoot / "build/verification/shader-cache/data";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    if (!Check(!error, "清理 ShaderCache 测试目录失败")) {
        return 1;
    }

    const auto projectA = root / "ProjectA";
    const auto projectB = root / "ProjectB";
    for (const auto& project : { projectA, projectB }) {
        std::filesystem::create_directories(project / "Shaders/Test");
    }
    std::ofstream(projectA / "Shaders/Test/Root.hlsl")
        << "float4 main() : SV_Target { return float4(0, 0, 0, 1); }\n";
    std::ofstream(projectA / "Shaders/Test/Child.hlsli")
        << "static const float GProjectValue = 1.0f;\n";
    std::ofstream(projectB / "Shaders/Test/Root.hlsl")
        << "float4 main() : SV_Target { return float4(1, 0, 0, 1); }\n";

    ContentPaths::Initialize();
    ContentPaths::SetProjectRoot(projectA);
    const auto generationA = ContentPaths::GetProjectGeneration();
    ContentPaths::SetProjectRoot(projectB);
    const auto generationB = ContentPaths::GetProjectGeneration();
    ContentPaths::SetProjectRoot(projectA);
    const auto generationA2 = ContentPaths::GetProjectGeneration();
    if (!Check(generationA != generationB && generationB != generationA2,
        "项目 generation 未随项目根变化递增")) {
        return 1;
    }

    const auto engineMain = ContentPaths::ResolveShader(
        "/EngineShaders/Common/Common.hlsli");
    const auto projectMain = ContentPaths::ResolveShader(
        "/GameShaders/Test/Root.hlsl");
    if (!Check(!engineMain.empty() && !projectMain.empty(),
        "无法解析 include 测试主文件")) {
        return 1;
    }

    const auto engineInclude = ResolveShaderInclude(
        "/EngineShaders/Common/Common.hlsli", projectMain);
    const auto projectInclude = ResolveShaderInclude(
        "/GameShaders/Test/Child.hlsli", projectMain);
    const auto engineProjectInclude = ResolveShaderInclude(
        "/GameShaders/Test/Child.hlsli", engineMain);
    const auto bareInclude = ResolveShaderInclude(
        "Common/Common.hlsli", projectMain);
    const auto traversalInclude = ResolveShaderInclude(
        "/EngineShaders/Common/../Common/Common.hlsli", projectMain);
    if (!Check(engineInclude && std::filesystem::is_regular_file(*engineInclude),
            "项目 Shader 无法 include 引擎 Shader") ||
        !Check(projectInclude && std::filesystem::is_regular_file(*projectInclude),
            "项目 Shader 无法 include 项目 Shader") ||
        !Check(!engineProjectInclude, "引擎 Shader 被允许 include 项目 Shader") ||
        !Check(!bareInclude, "Shader include 仍允许裸相对路径") ||
        !Check(!traversalInclude, "Shader include 仍允许 .. 路径段")) {
        return 1;
    }

    const auto desc = ShaderCompileDesc{}
        .SetType(ShaderType::Pixel)
        .SetMode(ShaderMode::SM_6_6)
        .SetEnterPoint("main")
        .SetFilename("/GameShaders/Test/Root.hlsl");
    const auto dependencyA = MakeDependencyHash("Test/Root.hlsl", "content-a");
    const auto dependencyB = MakeDependencyHash("Test/Root.hlsl", "content-b");

    const auto releaseOptions = ShaderCompilerOptions{
        .debugInfo = false,
        .optimize = true,
        .warningsAsErrors = true,
        .strictMode = true
    };
    const auto debugOptions = ShaderCompilerOptions{
        .debugInfo = true,
        .optimize = false,
        .warningsAsErrors = true,
        .strictMode = true
    };

    const auto releaseKey = BuildShaderCompileKey(desc, releaseOptions, "1.8.2405", dependencyA);
    const auto debugKey = BuildShaderCompileKey(desc, debugOptions, "1.8.2405", dependencyA);
    const auto versionKey = BuildShaderCompileKey(desc, releaseOptions, "1.9.0", dependencyA);
    const auto sourceKey = BuildShaderCompileKey(desc, releaseOptions, "1.8.2405", dependencyB);
    if (!Check(releaseKey && debugKey && versionKey && sourceKey,
        "合法 ShaderCompileDesc 无法构建缓存 key")) {
        return 1;
    }

    if (!Check(releaseKey->desc.fileName == "/GameShaders/Test/Root.hlsl",
            "缓存 key 没有规范化虚拟路径") ||
        !Check(*releaseKey != *debugKey, "Debug/Release options 未区分 key") ||
        !Check(*releaseKey != *versionKey, "DXC 版本未区分 key") ||
        !Check(*releaseKey != *sourceKey, "依赖 hash 未区分 key")) {
        return 1;
    }

    ShaderMemoryKey memoryA{ generationA, *releaseKey };
    ShaderMemoryKey memoryB{ generationB, *releaseKey };
    if (!Check(memoryA != memoryB, "内存 key 未区分项目 generation")) {
        return 1;
    }

    ShaderDiskCacheConfig config{};
    config.engineCacheRoot = root / "EngineCache";
    config.projectIntermediateRoot = projectA / "Intermediate";
    ShaderDiskCache diskCache{ config };
    const std::vector<uint8_t> payload{ 0x44, 0x53, 0x4d, 0x31, 0x02, 0x03, 0x04 };
    auto storeResult = diskCache.Store(*releaseKey, payload);
    if (!Check(storeResult.has_value(), "写入 Shader 磁盘缓存失败")) {
        return 1;
    }

    auto loadResult = diskCache.Load(*releaseKey);
    if (!Check(loadResult && loadResult->has_value(), "读取 Shader 磁盘缓存失败")) {
        return 1;
    }
    const auto* loaded = static_cast<const uint8_t*>((**loadResult).GetByteCode());
    if (!Check((**loadResult).GetByteCodeSize() == payload.size() &&
            std::equal(payload.begin(), payload.end(), loaded),
        "Shader 磁盘缓存 payload 不一致")) {
        return 1;
    }

    const auto path = diskCache.ResolvePath(*releaseKey);
    {
        std::ofstream trailing{ path, std::ios::binary | std::ios::app };
        trailing.put(static_cast<char>(0x7f));
    }
    auto trailingResult = diskCache.Load(*releaseKey);
    if (!Check(trailingResult && !trailingResult->has_value() &&
            !std::filesystem::exists(path),
        "带尾随数据的 Shader 缓存没有删除并回退 miss")) {
        return 1;
    }
    if (!Check(diskCache.Store(*releaseKey, payload).has_value(),
        "尾随数据回退后重新写入 Shader 磁盘缓存失败")) {
        return 1;
    }

    {
        std::ofstream corrupt{ path, std::ios::binary | std::ios::trunc };
        corrupt.write("BAD!", 4);
    }
    auto corruptResult = diskCache.Load(*releaseKey);
    if (!Check(corruptResult && !corruptResult->has_value() &&
            !std::filesystem::exists(path),
        "损坏 Shader 缓存没有删除并回退 miss")) {
        return 1;
    }

    if (!Check(diskCache.Store(*releaseKey, payload).has_value(),
        "重新写入 Shader 磁盘缓存失败")) {
        return 1;
    }
    {
        std::fstream corrupt{ path, std::ios::binary | std::ios::in | std::ios::out };
        corrupt.seekp(-1, std::ios::end);
        corrupt.put(static_cast<char>(0xff));
    }
    auto checksumResult = diskCache.Load(*releaseKey);
    if (!Check(checksumResult && !checksumResult->has_value() &&
            !std::filesystem::exists(path),
        "checksum 不匹配的 Shader 缓存没有删除并回退 miss")) {
        return 1;
    }

    const auto runtimeRoot = root / "runtime";
    _putenv_s("LOCALAPPDATA", runtimeRoot.string().c_str());
    DSMEngine engine{};
    EngineParameters parameters{};
    parameters.enableDebugLayer = false;
    if (!Check(engine.StartEngine(parameters), "启动 DSMEngine 失败")) {
        return 1;
    }

    auto& shaderCache = DSMEngine::sm_GlobalContext.renderer->GetShaderCache();
    const auto concurrentDesc = ShaderCompileDesc{}
        .SetType(ShaderType::Pixel)
        .SetMode(ShaderMode::SM_6_6)
        .SetEnterPoint("main")
        .SetFilename("/GameShaders/Test/Root.hlsl");
    std::vector<std::future<std::expected<ShaderHandle, ShaderCompileError>>> futures{};
    for (size_t index = 0; index < 8; ++index) {
        futures.push_back(std::async(std::launch::async, [&shaderCache, concurrentDesc] {
            return shaderCache.Get(concurrentDesc);
        }));
    }
    bool allHandlesValid = true;
    for (auto& future : futures) {
        auto result = future.get();
        if (!result) {
            std::cerr << "[FAIL] 并发编译错误: " << result.error().diagnostic << '\n';
            allHandlesValid = false;
        }
        else if (*result == nullptr) {
            std::cerr << "[FAIL] 并发编译返回空 handle\n";
            allHandlesValid = false;
        }
    }
    const auto stats = shaderCache.GetStats();
    std::cerr << "[INFO] concurrent stats: compile=" << stats.compilations
        << " memory=" << stats.memoryHits
        << " disk=" << stats.diskHits
        << " shader=" << stats.shaderCreations
        << " failures=" << stats.failures << '\n';

    ContentPaths::SetProjectRoot(projectB);
    auto projectBResult = shaderCache.Get(concurrentDesc);
    const auto statsAfterSwitch = shaderCache.GetStats();
    const bool projectBSucceeded =
        projectBResult.has_value() && *projectBResult != nullptr;
    engine.ShutDownEngine();
    if (!Check(allHandlesValid, "并发 ShaderCache::Get 返回无效 handle") ||
        !Check(stats.compilations == 1, "同 key 并发请求重复编译") ||
        !Check(stats.shaderCreations == 1, "同 key 并发请求重复创建 IShader") ||
        !Check(stats.failures == 0, "并发 ShaderCache::Get 出现失败") ||
        !Check(projectBSucceeded, "项目切换后 ShaderCache::Get 失败") ||
        !Check(statsAfterSwitch.compilations == 2,
            "项目切换后仍命中旧项目 shader") ||
        !Check(statsAfterSwitch.shaderCreations == 2,
            "项目切换后的 shader handle 未重新创建")) {
        return 1;
    }

    std::cout << "ShaderCacheTests 通过\n";
    return 0;
}

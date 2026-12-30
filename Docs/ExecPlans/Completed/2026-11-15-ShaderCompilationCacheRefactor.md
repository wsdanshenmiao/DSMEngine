# Shader 编译与缓存模块重构

**状态**: completed
**创建日期**: 2026-11-15
**关联 Review**: `Docs/Reviews/2026-11-15-ShaderCompileCacheReview.md`
**关联计划**: `Docs/ExecPlans/Active/2026-11-12-RenderAndContentPipeline.md`

## 摘要 (Summary)

将当前位于 `Engine/Source/Runtime/Render/` 根目录下的 shader 获取、编译和缓存代码
集中到独立 `Shader/` 模块，并修正缓存身份、磁盘文件可靠性、项目切换和生命周期问题。

目标结构为三个实际模块：

1. `ShaderCompiler`：DXC、include、编译参数和结构化诊断。
2. `ShaderDiskCache`：缓存 key 落盘、文件格式、校验、原子写入和损坏恢复。
3. `ShaderCache`：对外获取接口、项目 generation、内存 handle、in-flight 和生命周期。

`ShaderDependencyResolver` 暂不独立成模块。当前依赖 hash 逻辑放到 `ShaderCache.cpp`
或内部 `ShaderCacheKey.cpp`，等热重载、增量缓存或 ShaderCompileWorker 正式落地后再提升。

用户可见结果：

- shader 相关入口集中到独立目录，pass 不再直接接触 DXC 头文件。
- 项目切换、Debug/Release 切换和 DXC 版本变化不会错误复用缓存。
- 损坏或不完整缓存会自动失效并重编译。
- 渲染器销毁时 shader cache 与 device 生命周期一致。
- 编译失败返回结构化错误，不再用空字节码表示所有失败。

## 背景 (Context)

当前事实：

- `Runtime/Render/ShaderCompiler.{h,cpp}` 约 307 行，包含 DXC、include handler、参数和诊断。
- `Runtime/Render/ShaderCache.{h,cpp}` 约 265 行，混合内存 handle、磁盘 key 和文件 IO。
- `Runtime/Render/Shader.{h,cpp}` 仍保留一套绕过 `ShaderCache` 的直接编译路径。
- 当前有 26 个 shader 文件、27 处 `ShaderCache::Get`、2 处 `GetByteCode`。
- shader 编译仍在主线程同步执行，没有正式异步 ShaderCompileWorker。
- 磁盘缓存当前 key 未包含项目 generation、Debug/Release 和 DXC 版本。
- 磁盘缓存文件没有 magic、格式版本、长度或 checksum，写入也不是原子的。
- `RendererDX12` 调用 `ShaderCache::Init`，但没有调用 `ShaderCache::Shutdown`。
- shader include 已统一使用 `/EngineShaders/` 和 `/GameShaders/` 虚拟路径，
  并由 `Tools/CheckShaderIncludes.ps1` 静态检查。

当前功能在单项目、固定 Release、单线程、缓存文件完整的条件下通过；
问题主要出现在项目切换、多构建配置、损坏缓存、生命周期和未来异步编译场景。

## 范围

本轮包含：

- shader 类型、编译、缓存代码目录迁移。
- 缓存 key 和项目 generation。
- 磁盘缓存格式、校验、原子写入和损坏恢复。
- `ShaderCache` 由 renderer 持有，替代静态全局生命周期。
- 旧 `Shader::GetPass` / `Material::FindPass` 直编路径清理。
- 27 处缓存调用迁移。
- 针对缓存身份的自动化测试。

本轮不包含：

- ShaderCompileWorker 独立进程或线程池。
- 热重载 UI、文件监听和运行时 PSO 重建。
- PSO 库缓存（`ID3D12PipelineLibrary`）。
- 材质资产化。
- 多后端 RHI。

## 目标文件结构

```text
Engine/Source/Runtime/Render/Shader/
    ShaderTypes.h
    ShaderCompiler.h
    ShaderCompiler.cpp

    ShaderCache.h
    ShaderCache.cpp

    Detail/
        ShaderIncludeHandler.h
        ShaderIncludeHandler.cpp

        ShaderCacheKey.h
        ShaderCacheKey.cpp

        ShaderDiskCache.h
        ShaderDiskCache.cpp
```

调用方只允许包含：

```cpp
#include "Runtime/Render/Shader/ShaderCache.h"
```

`Detail/` 仅供 Shader 模块内部使用，pass、Material 和项目代码不得包含。

`ShaderTypes.h` 不包含 `dxcapi.h` 或 D3D12 头文件。DXC 相关类型只存在于
`ShaderCompiler.h/cpp` 和 `Detail/ShaderIncludeHandler.*`。

### 命名空间规则

- 公共类型继续使用 `DSM`。
- 只在单个 `.cpp` 中使用的 helper 放入匿名命名空间。
- 跨内部头文件使用，但不应暴露给 pass 的类型使用 `DSM::ShaderCacheDetail`。
- 不使用含义过宽的 `DSM::Detail`。

`Detail/` 是文件组织目录，`ShaderCacheDetail` 是符号归属；两者用途一致，但命名空间
必须能表达具体模块归属。后续其他模块也可以按同样方式使用
`DSM::<Module>Detail`，避免不同模块的内部 `Key`、`Entry` 等名称发生语义混淆。

`Engine/xmake.lua` 已使用 `Source/Runtime/**.cpp`，目录迁移不应修改构建规则；
只有 include 路径和调用方需要更新。

## 公共类型

```cpp
namespace DSM {
    enum class ShaderErrorCode {
        InvalidDesc,
        SourceNotFound,
        IncludeNotFound,
        CompileFailed,
        DeviceUnavailable,
        CreateShaderFailed,
        CacheCorrupt,
        CacheIoFailed,
    };

    struct ShaderCompileError {
        ShaderErrorCode code = ShaderErrorCode::CompileFailed;
        std::string virtualPath;
        std::string entryPoint;
        std::string diagnostic;
    };

    struct ShaderCompilerOptions {
        bool debugInfo = false;
        bool optimize = true;
        bool warningsAsErrors = true;
        bool strictMode = true;
    };

    struct ShaderCompileDesc {
        ShaderType type = ShaderType::None;
        ShaderMode mode = ShaderMode::SM_6_6;
        std::string fileName;       // canonical virtual path
        std::string enterPoint;
        ShaderDefines defines;
    };

    class ShaderByteCode {
    public:
        // 兼容现有直接编译调用。迁移完成、旧 Shader::GetPass 删除后再移除。
        explicit ShaderByteCode(const ShaderCompileDesc& desc);

        // 新编译链的数据构造接口，由 ShaderCompiler 使用。
        ShaderByteCode(
            const ShaderCompileDesc& desc,
            std::vector<uint8_t> bytes);

        const void* GetByteCode() const noexcept;
        std::uint64_t GetByteCodeSize() const noexcept;
        const ShaderCompileDesc& GetDesc() const noexcept;
        bool IsValid() const noexcept;

        bool operator==(const ShaderByteCode& other) const = default;

    private:
        ShaderCompileDesc m_Desc;
        std::vector<uint8_t> m_Bytes;
    };
}
```

约束：

- `ShaderByteCode` 继续是封装类型，不改成公开字段的聚合 struct。
- 原有 `GetByteCode`、`GetByteCodeSize`、`GetDesc`、`IsValid` 接口保留。
- 直接编译构造函数只用于迁移期兼容，S5 删除旧编译路径后再移除。
- `fileName` 在进入缓存前必须规范化为 `/EngineShaders/...` 或 `/GameShaders/...`。
- 物理路径不得作为缓存身份。
- `ShaderCompileDesc` 的所有字段必须有明确默认值。

## ShaderCompiler 接口

```cpp
namespace DSM {
    class ShaderCompiler {
    public:
        ShaderCompiler();
        ~ShaderCompiler();

        ShaderCompiler(const ShaderCompiler&) = delete;
        ShaderCompiler& operator=(const ShaderCompiler&) = delete;

        std::expected<ShaderByteCode, ShaderCompileError>
        Compile(
            const ShaderCompileDesc& desc,
            const ShaderCompilerOptions& options);

        std::string GetVersion() const;
        const ShaderCompilerOptions& GetDefaultOptions() const noexcept;

    private:
        RefPtr<IDxcUtils> m_DxcUtils;
        RefPtr<IDxcCompiler3> m_DxcCompiler;
    };
}
```

实现要求：

- `Compile` 内部将虚拟路径解析成物理路径。
- include handler 只接受虚拟根和主 shader 目录内的物理相对路径。
- 必须检查 `IDxcResult::GetStatus`。
- 编译参数只由 `ShaderCompilerOptions` 生成。
- 仓库 UTF-8 shader 使用 `DXC_CP_UTF8`；若发现兼容问题，再记录证据并回退。
- 非法 stage/mode 返回 `InvalidDesc`，不使用恒真的字符串断言。

## 内部 Cache Key 接口

```cpp
namespace DSM::ShaderCacheDetail {
    struct StableHash128 {
        uint64_t low = 0;
        uint64_t high = 0;

        bool operator==(const StableHash128&) const = default;
        std::string ToHex() const;
    };

    struct ShaderCompileKey {
        // desc.fileName 就是唯一的 canonical virtual path，不再复制一份字符串。
        ShaderCompileDesc desc;
        StableHash128 dependencyHash;
        ShaderCompilerOptions options;
        std::string compilerVersion;
        uint32_t formatVersion = 1;
    };

    struct ShaderMemoryKey {
        uint64_t projectGeneration = 0;
        ShaderCompileKey compile;
    };

    std::expected<ShaderCompileKey, ShaderCompileError>
    BuildShaderCompileKey(
        const ShaderCompileDesc& desc,
        const ShaderCompilerOptions& options,
        const std::string& compilerVersion);
}
```

`ShaderCompileDesc` 是源码身份的单一来源。`ShaderCompileKey` 保存一份已经规范化的 desc，
磁盘 key、内存 key 和诊断都直接读取 `desc.fileName`，不再维护 `canonicalVirtualPath` 副本。
`ShaderOrigin` 可由 `desc.fileName` 的虚拟根推导，也不进入 key。

`ContentPaths` 增加项目 generation：

```cpp
namespace DSM::ContentPaths {
    uint64_t GetProjectGeneration() noexcept;
}
```

`SetProjectRoot`、`ClearProjectRoot` 和 `Initialize` 导致项目上下文有效变化时必须递增。
Core 不依赖 Render，由 `ShaderCache` 主动读取 generation。

稳定 hash 要求：

- 不直接依赖 `std::hash<std::string>`。
- 使用固定算法，例如 FNV-1a 128 或项目自定义稳定摘要。
- 文件依赖使用相对虚拟路径 + 内容，不包含仓库绝对路径。

## ShaderDiskCache 接口

```cpp
namespace DSM::ShaderCacheDetail {
    struct ShaderDiskCacheConfig {
        std::filesystem::path engineCacheRoot;
        std::filesystem::path projectIntermediateRoot;
    };

    struct ShaderDiskCacheError {
        std::filesystem::path path;
        std::string message;
    };

    class ShaderDiskCache {
    public:
        explicit ShaderDiskCache(ShaderDiskCacheConfig config);

        // nullopt = miss；unexpected = 文件存在但无效或 IO 失败。
        std::expected<std::optional<ShaderByteCode>, ShaderDiskCacheError>
        Load(const ShaderCompileKey& key) const;

        std::expected<void, ShaderDiskCacheError>
        Store(
            const ShaderCompileKey& key,
            std::span<const uint8_t> byteCode);

        std::filesystem::path ResolvePath(
            const ShaderCompileKey& key) const;

    private:
        ShaderDiskCacheConfig m_Config;
    };
}
```

缓存文件头：

```text
magic
formatVersion
shaderCompileKeyHash
payloadSize
payloadChecksum
payload
```

写入要求：

1. 写入同目录临时文件。
2. flush 成功。
3. 原子 rename 到正式文件。
4. 失败时删除临时文件。
5. 读取失败或 checksum 不符时删除正式文件并返回 cache miss。

`ShaderDiskCache` 不持有 `IDevice`、`ShaderHandle` 或项目全局状态。

## ShaderCache 接口

```cpp
namespace DSM {
    struct ShaderCacheStats {
        uint64_t memoryHits = 0;
        uint64_t diskHits = 0;
        uint64_t compilations = 0;
        uint64_t failures = 0;
    };

    class ShaderCache {
    public:
        explicit ShaderCache(
            IDevice& device,
            ShaderCacheDetail::ShaderDiskCacheConfig diskConfig);

        ~ShaderCache();

        ShaderCache(const ShaderCache&) = delete;
        ShaderCache& operator=(const ShaderCache&) = delete;

        std::expected<ShaderHandle, ShaderCompileError>
        Get(const ShaderCompileDesc& desc);

        std::expected<ShaderByteCode, ShaderCompileError>
        GetByteCode(const ShaderCompileDesc& desc);

        void OnProjectChanged(uint64_t generation);

        ShaderCacheStats GetStats() const noexcept;
        void ResetStats() noexcept;
    };
}
```

内部条目：

```cpp
struct CacheEntry {
    ShaderCacheDetail::ShaderMemoryKey key{};
    ShaderByteCode byteCode{};
    ShaderHandle shader{};
    uint64_t lastAccessFrame = 0;
};
```

第一版不实现 LRU，但结构保留 `lastAccessFrame`，后续按 generation 和大小清理。

同步编译阶段：

- map 查找使用短锁。
- DXC 编译和磁盘 IO 不持有 map 锁。
- in-flight 可用 `unordered_map<ShaderCompileKey, shared_future<ShaderByteCode>>`。
- `OnProjectChanged` 清空内存 handle 和旧 generation 的 in-flight 发布权。

## 所有权与调用方

`GraphicsRenderer` 持有 `ShaderCache`：

```cpp
class GraphicsRenderer {
public:
    ShaderCache& GetShaderCache();
    const ShaderCache& GetShaderCache() const;

private:
    std::unique_ptr<ShaderCache> m_ShaderCache;
};
```

创建顺序：

```text
CreateDevice
ShaderCache
TextureManager / Model
RenderPipeline
```

销毁顺序：

```text
RenderPipeline
ShaderCache
TextureManager / Model
Device
```

Pass 调用从：

```cpp
ShaderCache::Get(desc)
```

迁移为：

```cpp
renderer.GetShaderCache().Get(desc)
```

`GetByteCode` 同样迁移。失败时 pass 构造函数应抛出带 shader 路径和 entry 的异常，
或把错误返回给管线初始化流程，不能继续把空 handle 传给 PSO 创建。

## 实施计划 (Implementation Plan)

### S0：建立基线与迁移保护

- 记录当前 `ShaderCache::Get` 27 处、`GetByteCode` 2 处调用点。
- 保存 RenderLab 冷/热缓存日志和 RayTracing 项目侧缓存结果。
- 确认旧 `Shader::GetPass` / `Material::FindPass` 无业务调用。

完成判据：调用点清单和基线日志写入本计划进展。

### S1：目录迁移与类型拆分

- 新建 `Runtime/Render/Shader/`。
- 移动 `ShaderCompiler` 和 `ShaderCache`。
- 提取 `ShaderTypes.h`。
- 将 `ShaderIncludeHandler` 放入 `Detail/`。
- 更新所有 include 路径。

完成判据：`xmake build` 通过，pass 不再间接包含 DXC 头文件。

### S2：缓存身份与项目 generation

- 新增 `ShaderCompileOptions`。
- 新增 `ShaderCompileKey` 和 `ShaderMemoryKey`。
- `ContentPaths` 增加项目 generation。
- 将 Debug/Release、编译参数和 DXC 版本进入 key。
- 统一 canonical virtual path。

完成判据：项目切换、Debug/Release 和 DXC options 变化生成不同 key。

### S3：磁盘缓存可靠性

- 实现 `ShaderDiskCache`。
- 增加 magic、格式版本、key、长度和 checksum。
- 实现临时文件 + 原子 rename。
- 损坏缓存删除并回退编译。

完成判据：人为截断、篡改和空缓存文件均不会返回错误 shader。

### S4：ShaderCache 实例化与生命周期

- 将静态 `ShaderCache` 改为 `GraphicsRenderer` 持有。
- 迁移 27 处 `Get` 和 2 处 `GetByteCode`。
- 移除 `ShaderCache::Init/Shutdown` 静态生命周期。
- 保证 renderer 销毁时 cache 先于 device 释放。

完成判据：创建/销毁 renderer 多次不泄漏、不悬空、不遗留旧 handle。

### S5：旧编译路径清理

- 删除 `Material::FindPass`。
- 删除 `Shader::GetPass`、`sm_CompiledShaders` 和 keyword 编译状态。
- 如果 `Shader::Find` 仍用于材质身份，仅保留路径/资产语义，不承担编译。

完成判据：`rg "GetPass\(|FindPass\(" Engine/Source Projects` 不再存在编译调用。

### S6：并发与 bytecode 复用

- 将 DXC 编译移出全局锁。
- 增加同 key in-flight 合并。
- `Get` 与 `GetByteCode` 共享同一缓存条目。
- 增加 generation epoch，阻止旧任务发布。

完成判据：自动化并发测试中同 key 只产生一次 DXC 编译。

## 验证 (Validation)

命令工作目录：`E:\Code\DSMEngine`。

```powershell
xmake build
.\Tools\CheckShaderIncludes.ps1
.\Tools\dsm.ps1 check Projects\RayTracing\RayTracing.dsmproj
```

缓存基线：

```powershell
$env:LOCALAPPDATA = "E:\Code\DSMEngine\build\verification\shader-cache-refactor\ddc"
xmake run RenderLab --validate-project --project Projects\RenderLab\RenderLab.dsmproj
```

期望：

- 首次冷跑编译 57 个引擎 shader。
- 二次热跑编译 0，磁盘命中 57。
- Debug 与 Release 不共享缓存文件。
- 修改一个 `.hlsli` 后，依赖它的 shader key 变化。

运行回归：

```powershell
xmake run RenderLab --smoke-frames 8 --debug-layer --project Projects\RenderLab\RenderLab.dsmproj
xmake run RenderLab --smoke-frames 4 --debug-layer --deferred --project Projects\RenderLab\RenderLab.dsmproj
xmake run TemporalAATests
```

RayTracing 项目侧缓存：

```powershell
# 使用临时项目根和全新 Intermediate/ShaderCache
xmake run RayTracing --validate-editor --frames 25 --project <temp>\RayTracing.dsmproj --output <output>
```

期望生成 6 个项目侧 DXIL，25 帧 editor validation 通过，D3D12/DXGI 消息为空。

新增自动化测试至少覆盖：

1. 项目 A/B 同名 `/GameShaders/...` 不命中同一内存条目。
2. Debug 与 Release options 生成不同磁盘 key。
3. DXC version 变化生成不同 key。
4. 截断、错误 magic、错误 checksum 的缓存文件会删除并重编译。
5. 同 key 并发 `Get` 只编译一次。
6. `OnProjectChanged` 后旧 in-flight 结果不发布。
7. 删除 renderer 后不存在遗留 ShaderHandle。

## 进展 (Progress)

- [x] 完成 shader include 虚拟路径迁移和静态检查。
- [x] 完成当前 shader 编译/缓存架构 Review。
- [x] 完成本轮 ExecPlan 设计。
- [x] S0 基线记录：26 个 shader 文件、27 处 `Get`、2 处 `GetByteCode`。
- [x] S1 目录迁移：代码已集中到 `Runtime/Render/Shader/`，旧根目录 shader 编译/缓存文件已删除。
- [x] S2 缓存身份：项目 generation、规范化路径、options、DXC 版本和依赖 hash 已进入 key。
- [x] S3 磁盘缓存可靠性：magic、格式版本、长度、checksum、原子 rename 和损坏回退已完成。
- [x] S4 renderer 持有缓存：`GraphicsRenderer` 管理 `ShaderCache` 生命周期。
- [x] S5 旧路径清理：`Shader::GetPass`、`Material::FindPass` 和 `TestTriangle` 直编示例已删除。
- [x] S6 并发与 bytecode 复用：锁外编译、in-flight 合并、共享 entry 和 generation 校验已完成。
- [x] 新增 `ShaderCacheTests`，覆盖 key、磁盘格式、损坏回退、并发合并和项目切换。

## 意外与发现 (Surprises & Discoveries)

1. DXC 会把以 `/` 开头的 include 路径拼接到当前 includer 目录后，嵌套 include 还会重复
   `/EngineShaders/` 或 `/GameShaders/` 段。include handler 必须从最后一个虚拟根标记截取。
2. DXC 编译失败时仍可能返回非空 object blob，必须检查 `IDxcResult::GetStatus`。
3. `ShaderCache` 当前有 27 个 `Get` 调用，但只在主线程同步执行；异步编译尚未正式落地。
4. `Shader::GetPass` / `Material::FindPass` 没有业务调用方，旧直编路径可以清理。

## 决策记录 (Decision Log)

### D1：采用三个模块，而不是四个

决定：`ShaderCompiler`、`ShaderCache`、内部 `ShaderDiskCache`。

原因：当前没有热重载、异步编译或第二个依赖图消费者。独立
`ShaderDependencyResolver` 暂时没有实际变化边界，先作为内部函数。

### D2：ShaderCache 由 GraphicsRenderer 持有

决定：移除静态 device 生命周期，`ShaderCache` 成为 per-renderer 服务。

原因：device、shader handle 和内存缓存应共享同一生命周期，避免悬空指针和跨 renderer 复用。

### D3：磁盘缓存必须包含完整编译身份

决定：key 包含项目 generation、canonical path、dependency hash、stage/mode/entry/defines、
编译 options、DXC version 和 format version。

原因：缺少任一维度都可能返回语义错误的 DXIL。

### D4：缓存文件必须可验证且原子发布

决定：使用带 magic/version/key/size/checksum 的文件格式和临时文件 + rename。

原因：缓存命中的前提是文件可信，不能把“非空文件”当作成功。

### D5：Dependency Resolver 延后

决定：第一版保留来源树或内部 include hash，不做独立图服务。

原因：当前规模不值得引入第二个抽象层；当 ShaderCompileWorker 或热重载落地后再升级。

## 结果与复盘 (Outcomes & Retrospective)

最终结果：

- shader 相关代码集中在 `Runtime/Render/Shader/`，公共调用方只依赖 `ShaderCache.h`。
- `ShaderCompiler`、`ShaderCache` 和内部 `ShaderDiskCache` 的职责边界已落地。
- renderer 生命周期与 shader cache 一致，`GraphicsRenderer` 析构时释放缓存。
- 项目 generation、Debug/Release options、DXC 版本和依赖 hash 均进入缓存身份。
- 损坏缓存会删除并回退重编译。
- 进程内同 key 并发请求只执行一次 DXC 编译。
- `Get` 和 `GetByteCode` 共享 bytecode entry。
- 旧 `Shader::GetPass`/`Material::FindPass` 直接编译路径已删除。
- `Shader` 保留为材质引用所需的文件身份对象，不再承担编译职责。

验证数据：

- `xmake build`：通过。
- `ShaderCacheTests`：通过；同 key 8 线程 `compile=1, memory=7`，项目 A/B 切换后重新编译。
- RenderLab 冷跑：编译 57，磁盘命中 0。
- RenderLab 热跑：编译 0，磁盘命中 57。
- 故意写坏一个缓存：文件被删除，只重编译 1 个 shader。
- Forward 8 帧 / Deferred 4 帧 debug-layer smoke：渲染期 D3D12 ERROR 0。
- TemporalAATests、VirtualFileSystemTests、SceneBoundsTests：通过。
- RayTracing 25 帧 editor validation：通过，D3D12/DXGI 消息为空。
- 项目侧缓存会生成 6 个新格式 DXIL；历史旧格式文件不自动删除。
- `Tools/CheckShaderIncludes.ps1` 与 `dsm.ps1 check`：通过。

环境限制：

- `cmake --preset engine` 固定使用 `Visual Studio 18 2026`，当前 CMake 没有该生成器。
- 使用 VS2022 临时目录可配置；完整 Engine 构建被既有 `1zu` C++23 字面量在较旧 MSVC 19.38 上的兼容问题阻断。
- 本次 CMake 验证中，新 Shader 模块已通过编译阶段；该问题与缓存重构无关。

后续建议：

- 清理 `%LOCALAPPDATA%` 和项目 `Intermediate` 中历史无 magic 的旧 DXIL。
- 增加基于 generation/容量的缓存淘汰。
- 当引入热重载或 ShaderCompileWorker 时，再把依赖 hash 提升为独立 `ShaderDependencyResolver`。

## 风险与回滚

| 风险 | 缓解 |
|---|---|
| 27 个调用点迁移造成行为变化 | 分阶段迁移；先保持同步语义和相同日志输出 |
| per-renderer 缓存改变全局调用约定 | 先添加 `GraphicsRenderer::GetShaderCache()`，再逐批迁移 |
| 新磁盘格式使旧缓存失效 | 提升 format version；旧缓存可安全删除 |
| `DXC_CP_UTF8` 暴露编码问题 | 先单独验证中文注释和诊断，保留一次独立提交 |
| in-flight 引入生命周期竞态 | 在 renderer 实例化和 generation epoch 完成后实施 |
| 缓存 key 变化导致冷启动变慢 | 接受一次性失效，并记录冷/热基线 |

回滚边界：

- 目录迁移和 include 路径可独立回滚。
- 新 key/磁盘格式可回滚到旧 `kCacheVersion` 读取路径，但只允许短期过渡。
- renderer 持有 cache 的改动可在调用点迁移前保持兼容转发。

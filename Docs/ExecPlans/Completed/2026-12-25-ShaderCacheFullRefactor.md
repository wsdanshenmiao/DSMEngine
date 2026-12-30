# Shader 缓存系统完整重构

```text
状态：completed | 最后更新：2026-12-25
当前里程碑：M4 已完成，计划关闭并归档。
下一步：无。
阻塞与待确认：无。
最近一次有效验证：Engine/RenderLab Debug/Release 构建通过；Debug 与 Release 均为冷启动编译 57，第二进程编译 0、磁盘命中 57；损坏回退、include 闭包、容量淘汰、旧文件清理、项目缓存和 Shader include gate 均通过。
本轮需要先读的文件：本计划「验证」「进展」「决策记录」，`ShaderCache.cpp`、`ShaderCompiler.cpp`、`ShaderDiskCache.cpp`、`ShaderDependency.cpp`。
```

## 摘要 (Summary)

把 Shader 缓存从“对整棵 Shader 来源树做 hash 的平铺文件缓存”改成“只跟踪实际参与编译的文件、使用依赖清单校验内容、带容量管理和安全清理的新磁盘缓存”。

当前生产路径没有独立渲染线程，也没有后台 Shader 编译线程；所有 `ShaderCache` 调用都在主线程同步执行。因此本计划先明确 `ShaderCache` 是主线程组件，删除没有调用方使用的并发合并机制，再实现依赖闭包和磁盘生命周期改造。

最终效果：

- 修改无关 Shader 不再让其他 Shader 缓存失效。
- 同一进程内修改主文件或 include 后，通过显式刷新入口触发内容校验和重新编译。
- 项目切换不会混用旧项目的内存状态和磁盘路径。
- 引擎缓存继续在用户 DDC 中跨项目复用，项目缓存继续落在各自 `Intermediate`。
- 损坏文件、过期临时文件、孤儿文件和超预算缓存能够安全清理。

## 背景 (Context)

### 当前实现

- 入口和内存缓存位于 `Engine/Source/Runtime/RenderCore/Private/Shader/ShaderCache.cpp`。
- 磁盘格式和原子发布位于 `Engine/Source/Runtime/RenderCore/Private/Shader/Detail/ShaderDiskCache.cpp`。
- 编译和 include 读取位于 `Engine/Source/Runtime/RenderCore/Private/Shader/ShaderCompiler.cpp` 与 `Engine/Source/Runtime/RenderCore/Private/Shader/Detail/ShaderIncludeHandler.cpp`。
- 当前离线基线 `5c99222` 已按单独计划删除 `Engine/Tests` 与全部测试 target；本轮验证使用真实 Runtime、隔离 `LOCALAPPDATA` 缓存目录和日志断言。
- 当前依赖 hash 扫描整个引擎和项目 Shader 来源树；引擎树只在启动时计算一次，项目树每个 generation 只计算一次。
- 当前磁盘文件为单目录平铺的 `.dxil`，已有 magic、格式版本、key、payload checksum、临时文件和原子 rename，但没有分片目录、容量淘汰、依赖清单和孤儿清理；旧平铺文件只能在命中对应 key 时删除。
- 当前 `ShaderCache::Impl` 持有一个 `ShaderCompiler`，其内部共享一个 `IDxcCompiler3` 和 `IDxcUtils`；`promise`/`shared_future` 只用于人工并发测试，生产中不存在多个线程同时请求。
- `OnProjectChanged` 先更新内存 generation，解锁后才更新 `ShaderDiskCache` 配置；配置对象没有同步保护。

### 术语

- **generation**：缓存上下文版本号。项目切换或显式调用源码刷新入口后递增。同一 generation 内，Shader 源文件视为不可变。
- **依赖清单（manifest）**：记录主 Shader 和本次编译实际 include 的虚拟路径、文件大小和内容 hash 的小文件。
- **产物（artifact）**：DXC 编译得到的 `.dxil` 字节码文件。
- **根请求指纹**：不依赖 include 闭包就能确定的请求身份，包含主文件路径、编译描述、选项、编译器版本和主文件内容 hash。
- **格式版本 2**：写入产物和清单文件头的内部格式编号。新布局直接使用现有 `ShaderCache` 根目录下的 `artifacts/` 和 `manifests/` 子目录，不再增加版本目录层；旧平铺文件不再读取，并由维护逻辑清理。
- **内容 hash**：按文件实际字节计算，不使用修改时间判断内容是否变化。

### 约束

- 保留现有损坏缓存回退、原子发布、项目隔离、统计、include 权限和既有未提交改动。
- 使用当前 CMake 和模块边界；不修改 ThirdParty。
- 不把 `ShaderErrorCode` 映射、`GetOrThrow` 语义和 pass 初始化错误传播并入本次改动。
- 不同时支持主线程调用和后台编译线程；未来引入 ShaderCompileWorker 时另立计划。

## 目标架构 (Target Architecture)

### 总体分层

目标架构保持现有模块边界，不新增独立的 Shader 框架。各层职责如下：

```text
┌──────────────────────────────────────────────────────────────┐
│ 渲染调用层：GraphicsRenderer / RenderPass                    │
│ 负责提出 ShaderCompileDesc，保存和使用 ShaderHandle           │
└───────────────────────────┬──────────────────────────────────┘
                            │ 调用 Get / GetByteCode
┌───────────────────────────▼──────────────────────────────────┐
│ Shader 服务层：ShaderCache                                   │
│ 固定请求上下文，管理内存条目，决定内存/磁盘/编译路径         │
├──────────────────────┬───────────────────────────────────────┤
│ 编译子系统            │ 磁盘子系统                            │
│ ShaderCompiler        │ ShaderDiskCache                       │
│ + DXC 接口            │ + artifacts                           │
│ + ShaderIncludeHandler│ + manifests                           │
│ + 实际依赖记录        │ + 容量与清理                          │
└──────────────────────┴───────────────────────────────────────┘
                            │ 返回 DXIL
┌───────────────────────────▼──────────────────────────────────┐
│ 图形 RHI 层：IDevice / D3D12::Device                         │
│ 将 DXIL 创建成 IShader；通过 ShaderHandle 共享引用            │
└──────────────────────────────────────────────────────────────┘
```

### 对象所有权总图

图中的 `◆` 表示独占组合并由父对象决定生命周期，`◇` 表示引用计数共享，`→` 表示只借用、不拥有。

```text
GraphicsRenderer
  ◆ std::unique_ptr<ShaderCache>
  ◆ RendererDX12
       ◆ D3D12::Device（实现 IDevice）

ShaderCache
  ◆ ShaderCache::Impl（Pimpl）
       ◆ ShaderCacheContext            当前项目与缓存路径快照
       ◆ ShaderCompiler                唯一的编译器实例
       │    ◇ RefPtr<IDxcUtils>
       │    ◇ RefPtr<IDxcCompiler3>
       ◆ ShaderDiskCache               无项目可变状态
       ◆ unordered_map<ShaderCompileKey, CacheEntry>
       │    ◆ ShaderByteCode
       │    ◇ ShaderHandle -> IShader
       ◆ unordered_map<ShaderRootRequestKey, ShaderCompileKey>
       ◆ ShaderCacheStats
       → IDevice                       非拥有指针，设备由 Renderer 持有

RenderPass（LitPass / GBufferPass / TaaPass 等）
  ◇ 多个 ShaderHandle -> IShader
  → GraphicsRenderer / ShaderCache   调用期间借用，不拥有缓存

D3D12::Device
  → 创建 IShader 实现对象
  → 通过 ◇ ShaderHandle 把所有权交给 ShaderCache 和 RenderPass
```

### 两类容易混淆的 Shader 对象

| 类型 | 所在位置 | 含义 | 是否参与 DXC 编译 |
| --- | --- | --- | --- |
| `DSM::Shader` | `RenderCore/Public/Shader/Shader.h` | 材质或资源引用的 Shader 文件身份，只保存路径 | 否；实际编译统一经 `ShaderCache` |
| `DSM::IShader` | `Graphics/Public/RHIShader.h` | 已创建的图形设备 Shader 接口，即 `ShaderHandle` 指向的对象 | 否；它接收 `ShaderByteCode` 后由 RHI 创建 |
| `DSM::D3D12::Shader` | D3D12 后端私有实现 | `IShader` 的 D3D12 具体对象，保存 `ShaderDesc` 和字节码副本 | 否；只表示编译完成的设备资源 |

### 核心类与组合关系

#### `GraphicsRenderer`：Shader 服务的所有者

- 不继承 Shader 相关基类。
- 通过 `std::unique_ptr<ShaderCache>` 独占持有唯一 Shader 缓存实例。
- 负责在构建 ShaderCache 时读取配置和当前 `ContentPaths`，并把设备引用交给缓存。
- 销毁顺序为先释放渲染管线和 pass，再释放 `ShaderCache`，最后释放图形设备，保证仍被 pass 持有的 `ShaderHandle` 不会晚于设备对象释放。

#### `ShaderCache`：主线程门面

- 不继承任何基类，继续使用 Pimpl：公开类只暴露 `Get`、`GetOrThrow`、`GetByteCode`、`InvalidateSources`、统计和生命周期接口，具体状态放在 `ShaderCache::Impl`。
- 独占持有 `ShaderCompiler`、`ShaderDiskCache`、当前 `ShaderCacheContext`、内存条目表和根请求解析表。
- 非拥有地借用 `IDevice*`。设备生命周期由 `GraphicsRenderer` 保证。
- 不直接解析 DXC 结构、不直接拼磁盘二进制格式；它负责编排上下文、内存、磁盘和编译路径。
- 目标中不再持有 `promise`、`shared_future`、`m_Mutex` 或 `m_InFlight`。

#### `ShaderCache::Impl`：请求状态和缓存状态容器

- 不继承基类，完全私有。
- 内存表直接以 `ShaderCompileKey` 为键；generation 隔离由当前请求上下文和上下文切换时清表保证，不再需要并发 merge 使用的 `ShaderMemoryKey` 语义。
- `CacheEntry` 以值或独占方式保存在内存表中，内部组合：

```text
CacheEntry
  ◆ ShaderCompileKey                 条目身份
  ◆ ShaderByteCode                   本次编译产出的 DXIL 与编译描述副本
  ◇ ShaderHandle                     可选；GetByteCode 路径不创建设备 Shader
```

- `PreparedRequest` 是请求级值对象，组合以下内容，调用期间不与其他请求共享：

```text
PreparedRequest
  → const ShaderCacheContext          当前 generation 的只读上下文
  ◆ ShaderCompileDesc                 规范化后的编译描述
  ◆ 已解析主文件路径和缓存路径
  ◆ ShaderRootRequestKey              不含 include 集合的根请求身份
```

#### `ShaderCacheContext`：项目与磁盘配置快照

- 值类型，不继承基类。
- 由 `ShaderCache::Impl` 独占持有；每次请求只读取当前完整快照。
- 包含项目 generation、内部源码 revision、项目根、引擎缓存根、项目 `Intermediate` 根和容量设置。
- 项目 generation 变化时整体替换并清空内存状态；不再让 `ShaderDiskCache` 持有并修改一份全局配置。

#### `ShaderCompiler`：编译过程的唯一拥有者

- 不继承基类，保留一个实例，只在主线程调用。
- 通过 `RefPtr` 维持两个 DXC COM 对象的引用计数：`IDxcUtils` 和 `IDxcCompiler3`。
- 提供普通 `Compile` 入口和仅供 `ShaderCache` 使用的受跟踪编译入口。
- 受跟踪编译入口组合一次编译所需的输入与输出：

```text
ShaderCompileInput
  ◆ ShaderCompileDesc
  ◆ ShaderCompilerOptions
  ◆ 主文件 canonical 虚拟路径
  ◆ 已读取的主文件字节与内容 hash

ShaderCompilationResult
  ◆ ShaderByteCode
  ◆ ShaderDependencySnapshot        本次实际主文件与 include 的路径、大小、hash
```

- 每次编译临时创建 `ShaderIncludeHandler`，编译结束后由 COM 引用计数释放，不保存在 ShaderCache 中。

#### `ShaderIncludeHandler`：DXC 的 include 插件

```text
IDxcIncludeHandler（DXC COM 接口）
          △ 实现
ShaderIncludeHandler（final）
  → IDxcUtils                      只借用，用于由已读字节创建 blob
  → 本次编译的 ShaderSourceSet     只借用，生命周期由编译调用持有
  → 当前 ContentPaths 解析规则
```

- 唯一需要继承外部接口的核心编译类。
- 负责解析、读取、计算内容 hash，并把原样字节返回给 DXC。
- 不负责 DXC 参数、编译产物选择或磁盘缓存。

#### `ShaderSourceSet`：一次编译的真实输入集合

- 请求级值对象，不继承基类，由 `ShaderCompilationResult` 或其调用过程独占。
- 主文件和每个 include 各保存一条 `ShaderDependencyEntry`，包含 canonical 虚拟路径、大小、内容 hash；编译期间还保留实际字节以创建 DXC blob。
- 按虚拟路径去重；同一路径在一次编译中出现不同内容时标记失败。
- 编译完成后只把轻量 `ShaderDependencySnapshot` 交给 key 和依赖清单，原始字节可随后释放。

#### `ShaderDiskCache`：无项目状态的磁盘服务

- 不继承基类，不再持有可变的 `m_Config`。
- 接受 `ShaderCacheContext` 或已解析路径和限制参数，负责：
  - 读取和校验格式版本 2 的产物。
  - 读取和校验依赖清单。
  - 写临时文件并原子发布产物。
  - 原子替换清单。
  - 维护容量、孤儿文件和过期临时文件。
- 不调用 DXC，不持有 `IDevice`，不决定内存命中，也不决定编译失败语义；它只返回 `expected` 结果，由 `ShaderCache` 决定回退。

#### Key、清单和依赖数据对象

这些对象全部是值类型，不继承基类，通过组合构成缓存身份：

```text
ShaderCompileDesc + ShaderCompilerOptions + 编译器版本
                         │
主文件内容 hash ─────────┼──> ShaderRootRequestKey
                         │          │
                         │          ├── 定位 ShaderDependencyManifest
                         │          │       ◆ vector<ShaderDependencyEntry>
                         │          │       ◆ CompileKeyHash
                         │          │
依赖集合的路径/大小/hash ┘──────────┴──> ShaderCompileKey
                                                │
                                                ├── artifacts/<hash>.dxil
                                                └── memory CacheEntry
```

- `ShaderRootRequestKey` 不包含 include 集合，因此可以在发现 include 前定位到上一次依赖清单。
- `ShaderDependencyManifest` 组合有序依赖条目列表和最终编译 key hash。
- `ShaderCompileKey` 组合编译描述、选项、编译器版本、依赖 hash 和格式版本 2。
- `ShaderCacheKey` 模块只负责计算和序列化身份，不持有设备、文件句柄或缓存对象。

### 继承关系汇总

目标系统中的继承主要用于隔离外部接口和图形后端，不复用缓存业务实现：

```text
IDxcIncludeHandler
└── ShaderIncludeHandler（实现 DXC include 回调）

RefCounter
└── IResource
    ├── IShader
    │   ├── D3D12::Shader
    │   └── D3D12::ShaderLibraryEntry（持有 ShaderLibraryHandle）
    └── IShaderLibrary
        └── D3D12::ShaderLibrary

IDevice
└── D3D12::Device（创建 D3D12::Shader 并返回 ShaderHandle）
```

- 除 `ShaderIncludeHandler` 实现外部 COM 接口外，`ShaderCache`、`ShaderCache::Impl`、`ShaderCompiler`、`ShaderDiskCache`、`ShaderSourceSet` 和所有 key/清单类型均不使用业务继承。
- `RefPtr<T>` 是引用指针包装器，不是 `IShader` 的基类。`ShaderHandle` 只是 `RefPtr<IShader>` 的别名。
- 渲染 pass 没有统一的 ShaderPass 基类。它们按功能实现 `IPostEffect`、`ISceneGeometryProvider`、`IMotionVectorProvider` 等无关接口，共同点只是都通过组合持有 `ShaderHandle` 并调用 `ShaderCache`。

### 组合、共享与非拥有关系

| 关系 | 典型对象 | 规则 |
| --- | --- | --- |
| 独占组合 | `GraphicsRenderer -> ShaderCache`；`ShaderCache -> ShaderCompiler / ShaderDiskCache / CacheEntry` | 父对象析构时子对象一并析构；缓存不能比设备活得久 |
| 请求内组合 | `PreparedRequest -> 快照/路径`；`ShaderCompilationResult -> ShaderDependencySnapshot` | 只属于一次调用，不跨 generation 保存 |
| 引用计数共享 | `ShaderCache` 和多个 RenderPass 同时持有同一个 `ShaderHandle` | 谁持有 `RefPtr` 谁保证 `IShader` 存活；移除缓存条目不会立即销毁仍被 pass 使用的设备 Shader |
| 只读借用 | `ShaderCache -> IDevice*`；`ShaderIncludeHandler -> IDxcUtils / ShaderSourceSet` | 借用者不释放目标，且调用期间目标必须存活 |
| 值包含 | `ShaderByteCode` 包含编译描述与字节；清单包含依赖条目 | 没有虚函数和多态生命周期，复制或移动语义清晰 |

### 一次请求的目标调用链

```text
Pass: ShaderCache::Get(desc)
  │
  ▼
ShaderCache::Impl
  ├─ 检查主线程与 ContentPaths generation
  ├─ 必要时重建 ShaderCacheContext，清空内存表
  ├─ 读取主文件字节和 hash，生成 ShaderRootRequestKey
  │
  ├─ 当前 generation 的根解析表已有映射？
  │      └─ 有：得到 ShaderCompileKey
  │
  ├─ 没有：ShaderDiskCache::LoadManifest(rootKey)
  │      ├─ 有清单：逐项校验依赖文件大小和内容 hash
  │      │      └─ 全部匹配：得到 ShaderCompileKey
  │      └─ 无清单或不匹配：转入受跟踪编译
  │
  ├─ 按 ShaderCompileKey 查内存 CacheEntry
  │      └─ 命中：返回已有 ShaderHandle（GetByteCode 直接返回字节）
  │
  ├─ 未命中：ShaderDiskCache::LoadArtifact(compileKey)
  │      └─ 命中：得到 ShaderByteCode
  │
  ├─ 仍未命中：ShaderCompiler::CompileTracked(...)
  │      ├─ ShaderIncludeHandler 记录实际依赖字节
  │      ├─ 得到 ShaderByteCode + ShaderDependencySnapshot
  │      └─ ShaderDiskCache 先发布产物，再替换清单
  │
  ├─ IDevice::CreateShader(byteCode) -> ShaderHandle
  ├─ 写入内存 CacheEntry 和根解析表
  └─ 返回 ShaderHandle
```

`GetByteCode` 复用同一条解析、内存和磁盘路径，只跳过 `IDevice::CreateShader`，返回 `ShaderByteCode`。

### 刷新与关闭关系

- `InvalidateSources()` 只清空 `ShaderCache` 内部的内存条目和根请求解析表，并递增源码 revision；不直接修改磁盘文件，也不主动销毁 pass 已持有的 `ShaderHandle`。
- 未来热重载入口在调用 `InvalidateSources()` 后，需要重新向 `ShaderCache` 请求 Shader 并替换 pass 中的旧 `ShaderHandle`；旧 handle 在最后一个持有者释放时自然销毁。
- 项目切换由下一次请求检测 `ContentPaths::GetProjectGeneration()`，更换上下文和路径后清空内存；项目旧产物留在原项目 `Intermediate`，引擎 DDC 产物可被新项目按内容复用。
- `GraphicsRenderer` 关闭时先销毁 pass/管线，再销毁 `ShaderCache`，最后销毁设备。这样缓存中的 `RefPtr` 和设备对象不会逆序释放。

### 架构边界

- 不新增统一 `ShaderCompilerBase`、`ShaderCacheBackend` 或通用 Shader 节点抽象；当前只有一个 DXC 编译器和一种格式版本 2 的磁盘布局，接口抽象没有实际替换需求。
- 不把磁盘格式解析塞进 `ShaderCache`，也不让 `ShaderDiskCache` 反向调用编译或设备创建。
- 不把项目切换、源码刷新或文件维护放进后台线程；整体仍由主线程按固定顺序调用。
- 依赖清单是缓存数据，不成为公共资产格式；外部项目只需要继续提交 Shader 源和 `ShaderCompileDesc`。

## 实施计划 (Implementation Plan)

### M0：基线复核与计划维护

1. 开始实现前重新读取当前工作树，确认 `ShaderCache`、`ShaderCompiler`、`ShaderDiskCache`、`ShaderCacheKey`、`ShaderIncludeHandler` 和配置入口的现有改动没有被覆盖。
2. 记录本次实施前 `git status`，只修改本计划直接涉及的 Shader 缓存、配置入口和测试文件。
3. 每个里程碑完成后同步更新本文件的「进展」「意外与发现」「决策记录」和顶部恢复摘要。

完成标准：相关源码、现有测试和验证入口均已在当前路径下核对，计划没有依赖旧的 Render/Shader 或 xmake 路径。

### M1：主线程契约、请求上下文和配置

1. 将 `ShaderCache::Get`、`GetByteCode`、统计读取、源码刷新和项目切换明确为只在主线程调用。更新头文件注释。
2. 删除 `std::promise`、`std::shared_future`、`InFlightCompile`、`m_InFlight`、`ShaderCache::Impl::m_Mutex` 和 `CacheEntry::shaderMutex`。保留一个 `ShaderCompiler`，不再设计编译器池。
3. `ShaderCache` 构造时记录线程 ID；调试构建在公开调用入口断言调用线程与创建线程一致，发布构建按调用方遵守主线程契约处理。
4. 新增 `void ShaderCache::InvalidateSources()`：清空内存 Shader 条目和根请求解析缓存，并递增内部源码 revision。它只使后续请求重新校验依赖内容，不立即扫描源码树。
5. 删除公开的 `ShaderCache::OnProjectChanged(uint64_t)`，避免 `ShaderCache` generation 与 `ContentPaths` generation 形成两套状态。请求入口读取 `ContentPaths::GetProjectGeneration()`，发现变化时重建上下文并清空内存状态。
6. 建立不可变 `ShaderCacheContext` 和每个请求固定使用的上下文快照，包含项目 generation、源码 revision、项目根、引擎 DDC 根、项目 `Intermediate` 根、预算和解析后的缓存路径。`PreparedRequest` 保存本次请求实际使用的磁盘路径，后续 Load/Store 不再重新读取全局配置。
7. 删除 `ShaderDiskCache::SetConfig` 和可变的 `ShaderDiskCache::m_Config`。`ResolvePath`、`Load`、`Store` 接收不可变上下文或已解析的路径参数。
8. 在 Core 暴露不含 JSON 实现细节的只读 `ShaderCacheSettings` 快照，由 `ShaderCache` 在构建上下文时读取当前分层配置。在 `Engine/Config/BaseEngine.json` 增加 `shaderCache.engineBudgetMiB`、`projectBudgetMiB` 和 `maxEntryMiB`；项目层可覆盖。
9. 默认值为引擎 512 MiB、项目 256 MiB、单条产物 64 MiB。缺失或非正数配置回退默认值并告警；单条上限不得超过所属缓存预算，超过时截断到该预算。

完成标准：并发相关代码和测试移除；重复请求在同一 generation 内只编译一次；项目 A/B 切换后内存缓存清空且磁盘路径分别指向 A/B；配置缺失、非法和项目覆盖均有确定行为。

### M2：实际依赖追踪、依赖清单和编译 key

1. 为 `ShaderCache` 增加受跟踪的 `ShaderCompiler` 编译入口。主文件只读取一次，保存原始字节和内容 hash；同一份字节直接交给 DXC，并作为主文件依赖。
2. include handler 读取 include 文件后，记录实际交给 DXC 的 canonical 虚拟路径、字节数、内容 hash，并原样返回该份字节。禁止在编译结束后重新读文件来补 hash。
3. 保留现有 include 规则：只允许 `/EngineShaders/` 和 `/GameShaders/`；引擎主 Shader 不能包含 `/GameShaders/`；继续拒绝 `.`/`..`、越界和不存在文件。记录虚拟路径，不把绝对物理路径写入依赖清单。
4. 在一次编译内，同一虚拟路径若读到不同内容，直接判定编译失败，不发布清单或产物。主文件和所有成功 include 组成排序、去重后的依赖集合。
5. 引入根请求指纹，包含根格式版本、主文件 canonical 虚拟路径、类型、模式、入口、defines、编译选项、编译器版本和主文件内容 hash。它不依赖 include 集合，用于定位依赖清单。
6. 编译 key 的 `formatVersion` 升级为 2。依赖 hash 对固定算法版本和排序后的 `canonical virtual path + 文件大小 + 内容 hash` 计算，不再扫描无关来源树。
7. 依赖清单记录 magic、格式版本、根请求指纹、最终编译 key hash，以及排序后的依赖条目。清单必须有 checksum 和显式长度上限；读取时先校验实际文件大小和字段边界，损坏时按 miss 处理。
8. 每个 generation 在内存中保存“根请求指纹 -> 已验证编译 key”的解析结果：
   - 首次访问先读取主文件并计算根请求指纹。
   - 找到清单后，只读取清单列出的依赖并比较大小和内容 hash；全部匹配时计算最终编译 key，再查询内存和磁盘产物。
   - 无清单、清单损坏或任一依赖不匹配时执行受跟踪编译，以本次实际依赖生成最终编译 key 和新清单。
   - 成功解析后把根请求映射保存在内存，同一 generation 内的后续请求直接命中内存，不重复读取依赖。
   - `InvalidateSources()` 或项目 generation 变化会清空该映射和 Shader 内存条目。
9. 发布顺序固定为：先写临时产物并原子发布内容寻址的 `.dxil`，成功或目标已存在后再原子替换根请求清单。产物不可覆盖；清单替换使用 Windows 原子替换语义。任何一步失败只告警，不丢弃已成功编译的内存结果。
10. 编译失败、include 缺失或路径非法时不写清单和产物，也不缓存负结果；下一次请求重新尝试。清单存在但产物缺失时重新编译并补写产物。

完成标准：修改无关 Shader 不触发重编；直接、传递和条件 include 均进入依赖；内容变化但大小和 mtime 不变时，显式刷新后能够失效；缺失或损坏清单、产物缺失和失败编译均有确定回退。

### M3：磁盘布局、容量与安全清理

1. 新缓存保持现有根目录不变，直接在根目录下使用分开的产物和清单子目录：

```text
<cacheRoot>/artifacts/<两位 hex>/<compileHash>.dxil
<cacheRoot>/manifests/<两位 hex>/<rootRequestHash>.manifest
<cacheRoot>/artifacts|manifests/<两位 hex>/.tmp-<pid>-<sequence>-<token>
```

2. 引擎 `cacheRoot` 为 `%LOCALAPPDATA%/DSMEngine/ShaderCache`，项目 `cacheRoot` 为 `<project>/Intermediate/ShaderCache`。根目录下原有的平铺 `.dxil` 和旧临时文件永不读取。缓存整体是可重新生成的派生数据，用户也可以直接删除整个 `ShaderCache` 目录；自动维护只删除可识别文件，不删除未知内容。
3. 产物和清单分别使用独立 magic、格式版本、key、payload size 和 checksum。读取前校验 `实际文件大小 == 固定头 + 声明长度`，再按上限分配；产物上限默认 64 MiB，清单上限固定 4 MiB。
4. 损坏文件通过已打开且带删除权限的 Windows 文件句柄校验并标记删除，确保删除的是实际读到失败内容的文件。无法取得删除权限时保留文件并按 miss 返回，不影响其他进程刚发布的新文件。
5. 成功磁盘命中时尽力更新产物和清单的 last-write time，作为近似最近使用时间。失败不阻断命中。
6. 在上下文首次使用、距上次维护超过 10 分钟或累计 64 次成功写入后的主线程请求中同步执行维护，不创建后台线程。
7. 维护只处理 `artifacts/`、`manifests/` 和缓存根目录中符合旧平铺缓存或临时文件命名规则的文件，不删除未知文件，不跟随越界目录。具体规则：
   - 删除超过 24 小时的 `.tmp-*`。
   - 解析有效清单，建立产物引用集合；删除超过 24 小时且不被引用的孤儿产物。
   - 删除引用的产物已不存在且自身超过 24 小时的清单。
   - 产物与清单总大小超过预算 90% 时，优先删除最近访问时间最旧的产物，再处理清单，直到降到 75%。
   - 删除失败、文件被其他进程打开或同时被删除都视为正常竞争，忽略并依赖 miss 重建。
8. 保留多进程读写安全：产物先写唯一临时文件再原子发布且不覆盖；清单使用原子替换，读者只能看到完整旧快照或新快照；清理不需要全局文件锁。

完成标准：损坏头部不会触发大分配；容量淘汰、孤儿清理和过期临时文件清理符合阈值；新临时文件和未知文件不被误删；并发替换路径时不会误删新有效文件；旧平铺文件被忽略并清理。

### M4：验证、文档和收口

1. 每个里程碑完成后立即执行对应的真实 Runtime 与磁盘场景验证，不把全部验证留到 M4。
2. 完成 Engine Debug/Release、RenderLab Debug/Release，执行 Shader include gate 和 RenderLab Runtime 冷启动/稳态验证。
3. 将实现期间的取舍、验证日志路径和结果写入本计划；完成后把本文件移到 `Docs/ExecPlans/Completed/`。
4. 更新 `Docs/ExecPlans/TechDebtTracker.md` 中对应条目：已由本计划解决的事项标记关闭；保留“未来多线程 ShaderCompileWorker 需重新设计 DXC 所有权和并发编译”的后续事项；补充本次有意延期的事项。

完成标准：验证章节中的命令全部执行并记录证据；没有未解释的失败或待办；技术债表和完成后的计划一致。

## 接口与边界变化

| 接口或文件 | 变化 |
| --- | --- |
| `ShaderCache::Get`、`GetByteCode` | 函数签名不变，明确只允许主线程调用；移除同 key 并发合并承诺 |
| `ShaderCache::InvalidateSources` | 新增；主线程显式声明同进程 Shader 源码已变化，使后续请求重新校验依赖内容 |
| `ShaderCache::OnProjectChanged` | 删除；项目变化统一由 `ContentPaths::GetProjectGeneration()` 检测 |
| `ShaderCache::GetOrThrow` | 保持现状，不改变失败返回语义 |
| `ShaderDiskCache::SetConfig` | 删除；不再持有可变全局配置 |
| `ShaderCache` 构造 | 改为只接收 `IDevice&`；引擎/项目缓存根和预算由 `ShaderCacheContext` 从 `ContentPaths` 与 `ShaderCacheSettings` 构建 |
| `ShaderCacheSettings` | Core 新增只读配置快照，解耦 JSON 实现与 Render 模块 |
| `ShaderCompiler` 与 `Shader/Detail` 头 | 全部收回 `Private/Shader`；`Public/Shader` 只保留 `ShaderCache.h`、`ShaderTypes.h` 和 `Shader.h` |
| `ShaderErrorCode` | 不新增、不重映射，缓存损坏和 IO 错误继续按 miss 或告警处理 |
| 外部项目模块、C ABI、pass 构造 | 不修改 |

## 验证 (Validation)

### 运行验证场景

- 空 DDC 冷启动：57 个编译请求完成，进程内 10 次内存命中，生成 57 个产物和 57 个依赖清单。
- 第二进程稳态：编译 0、内存命中 10、磁盘命中 57；清单校验后直接读取产物。
- 无关 Deferred Shader 修改：仍为编译 0、磁盘命中 57。
- `ToneMappingCommon.hlsli` 内容和同大小/同 mtime 变化：仅依赖它的 10 个请求重编，其余 47 个磁盘命中。
- 损坏清单和损坏产物：各自只导致对应请求重编，其余 56 个磁盘命中，坏文件被句柄级删除并重建。
- 低预算：40 个旧候选产物和超限缓存被淘汰到低水位；进程内继续写入时按估算占用再次维护。
- 旧平铺文件与临时文件：旧 `.dxil` 和超过 24 小时的旧 `.tmp-*` 被清理；年轻临时文件和未知文件保留。
- 项目缓存：临时项目 Shader 的 10 个产物与清单进入 `Projects/RenderLab/Intermediate/ShaderCache`，第二进程与原引擎缓存共同形成 57 次磁盘命中。
- Shader include gate 与全部引擎 Shader 实际 DXC 编译均通过。

### 命令与产物

工作目录为仓库根目录。实际执行的核心命令：

```powershell
cmake --preset engine
cmake --build --preset engine-debug
cmake --build --preset engine-release
cmake --preset renderlab
cmake --build --preset renderlab-debug
cmake --build --preset renderlab-release
.\Engine\Tools\CheckShaderIncludes.ps1
$env:LOCALAPPDATA = '<repo>\.tmp\verification\shader-cache-refactor\final-localappdata'
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --no-streamline --smoke-frames 1
.\Engine\Binaries\Release\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Release\RenderLab.runtime.json --no-streamline --smoke-frames 1
```

完整日志保存在 `.tmp/verification/shader-cache-refactor/`。各次运行输入与退出码记录在「进展」。

### 人工检查

- 检查缓存命中日志和统计：同一请求只编译一次，磁盘命中不重复编译，无关 Shader 修改不改变当前请求 key。
- 检查引擎 DDC 与项目 `Intermediate/ShaderCache` 下 `artifacts/`、`manifests/` 的实际文件分布、分片目录、清单和产物配对关系。
- 检查旧平铺文件在新代码运行后不再被读取；清理只影响可识别缓存文件。
- 检查缓存目录不可写、文件被占用和其他进程并发发布时仍能返回编译结果。

## 进展 (Progress)

- [x] 只读复核当前 ShaderCache、ShaderCompiler、ShaderDiskCache、ShaderCacheKey、ShaderIncludeHandler 和测试路径。
- [x] 确认当前生产没有渲染线程或后台编译线程，所有调用在主线程同步执行。
- [x] 锁定主线程单线程契约、显式 generation 刷新和默认容量配置。
- [x] 完成计划草案并写入本文件。
- [x] 补充目标 Shader 系统架构，明确分层、组合、共享、继承和请求调用链。
- [x] 2026-12-25：基线变更为已提交的模块化布局 `5c99222`；确认测试体系已按独立计划删除，改用真实 Runtime 和隔离缓存验证。
- [x] M0：完成基线复核、调用链核对和架构设计。
- [x] M1：完成主线程契约、请求上下文、`InvalidateSources()`、分层配置和预算字段。
- [x] M2：完成实际依赖追踪、`ShaderSourceSet`、依赖清单、根请求指纹和格式版本 2 编译 key。
- [x] M3：完成 `artifacts/`、`manifests/`、边界校验、句柄级删除、容量淘汰、孤儿/临时清理与旧平铺清理。
- [x] M4：完成 Debug/Release 构建矩阵、真实 Runtime 冷/热缓存验证、损坏与维护场景、include gate 和文档收口。
- [x] Engine Debug/Release 最终构建退出 0，日志：`.tmp/verification/shader-cache-refactor/engine-debug-final.log`、`engine-release.log`。
- [x] RenderLab Debug/Release 最终构建退出 0，日志：`.tmp/verification/shader-cache-refactor/renderlab-debug-final.log`、`renderlab-release.log`。
- [x] Debug 冷启动 `57/10/0`（编译/内存命中/磁盘命中），第二进程 `0/10/57`；Release 同样为 `57/10/0` 与 `0/10/57`。
- [x] 损坏清单与损坏产物分别恢复为 `1/10/56`；目标 include 变化为 `10/10/47`；无关 Shader 变化为 `0/10/57`。
- [x] 低预算维护将 40 个候选和超限旧条目清理到低水位，最终稳定占用低于 75%；旧平铺 `.dxil` 与过期临时文件被删除，年轻临时文件和未知文件保留。
- [x] 临时项目 Shader 验证生成 10 个项目产物和 10 个项目清单，第二进程与原引擎缓存合计磁盘命中 57；临时源码和描述符改动已恢复。
- [x] `CheckShaderIncludes.ps1` 通过。
- [x] Debug Runtime `--no-streamline --validate-runtime` 与 EditorHost `--headless --validate-project` 均退出 0，项目对象 484，Shader 编译 0、磁盘命中 57。
- [x] 将 `ShaderCompiler` 与 `Shader/Detail` 内部头全部收回到 `RenderCore/Private/Shader`；Debug/Release Runtime 重建通过，稳态仍为编译 0、磁盘命中 57。

## 意外与发现 (Surprises & Discoveries)

- 当前生产路径没有独立渲染线程，也没有后台 Shader 编译任务；现有 `promise`/`shared_future` 和多个锁只为并发测试服务，不能据此假设存在真实并发调用方。
- `OnProjectChanged` 在锁外更新磁盘配置，而 `ShaderDiskCache::ResolvePath` 读取同一可变配置，存在真实数据竞争；仅把配置放进请求上下文不足以覆盖 `ContentPaths` 和编译器解析路径，因此本计划先锁定单线程调用模型。
- `ContentPaths` 的项目根、generation 和挂载表仍是全局状态；当前编辑器真实项目切换尚未实现，缓存通过 generation 在下一次主线程请求时重建上下文。
- 新基线已把 `EngineConfig` 整理为 Public 类型化读取接口，因此预算配置直接增加 `ShaderCacheSettings` 读取入口，不暴露 JSON 实现。
- 旧 `kMaxPayloadSize` 允许根据损坏头部一次分配接近 1 GiB；新格式必须同时校验实际文件大小和显式上限。
- 离线基线变化时 `Engine/Tests` 已整体删除，不能恢复旧 `ShaderCacheTests` target；本轮改用真实 RenderLab Runtime、隔离 DDC 和文件系统断言完成闭环。
- 首次低预算验证发现仅靠每 64 次写入才维护会让小项目在本进程重新编译后再次超预算；现已让 `Maintain` 返回占用并在本地估算超过高水位时立即执行下一次维护。

## 决策记录 (Decision Log)

### D1：主线程单线程访问

决定：`ShaderCache`、源码刷新和项目切换只在主线程调用；删除并发合并、锁和 future，保留单个 `ShaderCompiler`。

原因：当前没有渲染线程或 ShaderCompileWorker，并发代码没有生产调用方且扩大竞态和维护成本。未来引入 worker 时重新设计批编译、DXC 实例所有权和项目切换屏障。

### D2：源码变化由显式 generation 驱动

决定：同一 generation 内源码视为不可变；通过 `InvalidateSources()` 显式刷新，项目切换使用 `ContentPaths` generation。新 generation 首次访问根请求时验证依赖内容 hash。

原因：不依赖 mtime，能发现内容变化；避免每次内存命中都读取所有文件；不引入文件监视线程和跨平台事件复杂度。

### D3：依赖来自 DXC 实际 include handler

决定：记录主文件和实际交给 DXC 的 include 字节、虚拟路径、大小及内容 hash；不使用正则扫描源码，也不增加额外预处理步骤。

原因：宏和条件 include 只能由预处理器确定；记录实际输入字节可保证 key 对应真正参与编译的内容。

### D4：依赖清单加内容寻址产物

决定：根请求指纹定位可替换的依赖清单，最终编译 key 定位不可覆盖的产物；同一 generation 内缓存二者解析结果。

原因：依赖 hash 在发现 include 之前不可知，需要独立于闭包的根请求身份；产物内容寻址后可安全并发读取和发布。

### D5：沿用缓存根目录与默认预算

决定：不增加 `ShaderCache/v2` 目录层；继续使用现有引擎 DDC 和项目 `Intermediate/ShaderCache` 根目录，在根目录下使用 `artifacts/` 与 `manifests/` 分开存放，文件头保留 `formatVersion = 2`。旧平铺文件不读取，由维护逻辑按可识别命名规则清理，用户也可以手动删除整个缓存目录。默认引擎 512 MiB、项目 256 MiB、单条 64 MiB，超过 90% 清到 75%，临时文件和孤儿宽限期为 24 小时。

原因：缓存是可重新生成的派生数据，直接删除旧文件即可，不需要为迁移额外增加目录版本；`artifacts/` 与 `manifests/` 已能隔离旧平铺文件，文件头格式版本负责拒绝不兼容内容。预算可配置且默认有上限，防止缓存无限增长。

### D6：安全删除与同步维护

决定：损坏文件使用 Windows 已打开句柄校验并标记删除；维护在主线程首次使用、定时或写入计数达到阈值时同步执行，不创建后台线程。

原因：按路径直接删除会与另一进程发布新文件产生 TOCTOU；句柄级删除保证操作对象一致。当前访问模型不需要额外后台线程。

### D7：错误 API 单独处理

决定：本次保持 `GetOrThrow`、`ShaderErrorCode` 和 pass 初始化失败传播现状，缓存维护失败只告警并按 miss 或内存结果继续。

原因：这些改动会扩大公共语义和 pass 调用点，与缓存正确性、依赖闭包和磁盘生命周期不是同一风险边界。

### D8：本地估算即时触发容量维护

决定：`ShaderDiskCache::Maintain` 返回维护后占用；`ShaderCache` 按成功写入的产物和清单字节增量估计占用，超过目标预算 90% 时立即再次维护，同时保留首次使用、10 分钟和 64 次写入周期。

原因：多进程只读扫描无法在每次写入准确统计全局占用，但单进程不能因为小项目不足 64 次写入而持续超出预算。估算偏大最多增加一次维护，优于写入结束后仍明显超限。

## 结果与复盘 (Outcomes & Retrospective)

已完成完整重构。

最终改动摘要：

- `ShaderCache` 收敛为主线程组件，删除 promise/shared_future、锁和 in-flight 表；请求上下文固定当前项目、路径和预算，`InvalidateSources()` 显式刷新同进程源码。
- `ShaderCompiler`、`ShaderIncludeHandler` 与 `ShaderSourceSet` 记录主文件和 DXC 实际读取的 include 字节、虚拟路径、大小与内容 hash；DXC 源名使用稳定虚拟路径。
- 根请求指纹定位依赖清单，格式版本 2 编译 key 定位内容寻址产物；清单先校验依赖内容再决定内存/磁盘命中或重编。
- 现有缓存根下使用 `artifacts/<两位 hex>/` 与 `manifests/<两位 hex>/`，保留文件头格式版本 2，不增加 `v2` 目录；旧平铺文件由维护清理。
- 默认预算引擎 512 MiB、项目 256 MiB、单条 64 MiB，项目层可覆盖；采用高/低水位淘汰、句柄级删除、过期临时文件和孤儿清理。
- 新增现有 RenderLab Runtime 验证证据，确认引擎 DDC 与项目 `Intermediate/ShaderCache` 隔离和复用均正确。
- 公开 Shader 接口只保留 `ShaderCache`、`ShaderTypes` 和资源身份 `Shader`；编译器、key、依赖、磁盘格式与 include 实现全部位于 `Private/Shader`。

剩余风险：

- 同步维护首次扫描大量缓存时可能造成一次主线程停顿；若实际规模证明成本明显，再单独评估增量扫描或后台维护。
- 多进程预算基于各进程看到的文件状态，允许短暂超过预算；下一次维护会收敛到低水位。
- 未来引入异步 Shader 编译时需要重新定义 `ShaderCache` 和 `ContentPaths` 的并发契约，不能直接恢复本次删除的 future 逻辑。
- `GetOrThrow`、错误码映射和 pass 初始化失败传播仍按决策记录留给独立计划。

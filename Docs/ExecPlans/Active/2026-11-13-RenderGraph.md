# RenderGraph V2 两部分实施计划

```text
状态：active | 最后更新：2026-12-19
当前里程碑：Part A/B 实现和自动验证已完成，计划因缺少正式固定机位画面对比记录而保持活跃。
下一步：记录同场景、分辨率、相机和 UI 状态下的 Forward/Deferred 截图，逐项检查画质并决定是否建立后续回归基线。
阻塞与待确认：无实现阻塞；缺少正式固定机位人工画面对比记录。
最近一次有效验证：RenderGraphCompilerTests、RenderGraphTests、TemporalAATests、Forward/Deferred 25 帧 Debug Layer smoke 和 RayTracing render validation 通过。
本轮需要先读的文件：`Docs/Architecture/RenderGraph.md`、本计划「进展 > 当前状态/下一步」及相关验证记录。
```

日期：2026-11-13 初版，2026-12-02 拆分为两部分
关联分析：[UE 5.7.4 RenderGraph（RDG）实现分析](../../Knowledge/UE/UE57RenderGraphImplementationAnalysis.md)

> 2026-12-06 更新：Pass 注册已统一为 `RenderGraph::AddPass(name, queue, flags, setup, execute)`
> 回调 API，`IRenderGraphPass` 和 `IRenderPass` 已删除。下文出现这两个历史接口的段落是
> 演进过程记录，以 [Lambda Pass API 计划](../Completed/2026-12-06-RenderGraphLambdaPassApi.md)
> 为准。

## 摘要 (Summary)

本计划分为两个顺序执行的交付部分：

1. **第一部分：RenderGraph 完整实现**
   - 在没有 Forward/Deferred 消费者约束的前提下完成 RenderGraph V2。
   - 实现 Texture/Buffer、Imported/Transient/Persistent/Extracted、资源版本、依赖剔除、
     生命周期、Framebuffer、Barrier、Command Batch、资源池和图输出。
   - 使用独立图测试证明核心正确，不要求当前 Forward/Deferred 管线已迁移。

2. **第二部分：基于 RenderGraph 改造 Forward/Deferred**
   - 以第一部分冻结的 API 为唯一资源与执行入口。
   - 重写公共 Pass、Forward 管线和 Deferred 管线。
   - 将最终颜色交给 Renderer/UI。
   - 删除 `CommonTextureSlot`、公共 Framebuffer、旧 Pass 路径和所有双轨制残留。

阶段门禁：

```text
Part A 完成并通过核心验收
  -> 冻结 RenderGraph V2 API
  -> Part B 开始
  -> 删除旧管线资源路径
  -> 全管线视觉和结构验收
```

Part A 不允许为了适配当前 Forward/Deferred 而保留资源设计缺陷。Part B 不允许绕开
RenderGraph 临时恢复公共纹理、公共 Framebuffer 或 Pass 自提交。

## 背景 (Context)

### 改造前状态（2026-12-02 审计）

当前 RenderGraph 已有三阶段外壳、读写声明、简单剔除、队列切换和 Debug Layer，但真实渲染
仍有第二套资源系统：

- `RenderResource::CommonTextureSlot` 持有 Color、Depth、GBuffer、SSAO、ShadowMap 等。
- Pass 通过 `RenderResource::GetCommonTexture` 直接取得纹理。
- Framebuffer 和 BindingSet 在 `OnResize` 中绑定旧资源。
- `ShadowsPass` 和 `PostEffectManager` 自己提交 Command List。
- Graph 只导入真实管线纹理，没有管理物理生命周期。
- 每个 Pass 独立提交 Command List。

2026-12-02 审计，范围为 `Engine/Source/Runtime/Render/Renderer/**/*.h,*.cpp`：

| 项目 | 数量 |
|---|---:|
| `GetCommonTexture` | 47 |
| `RenderResource::GetInstance` | 38 |
| `SetTextureState` | 21 |
| `UseGraphPath` | 2 |
| `SetExitState` | 1 |

### 拆分原因

如果把 RenderGraph 核心实现和两条管线改造混在同一阶段：

- 图 API 会被现有 Pass 形状和历史资源接口反向约束。
- Culling、生命周期和 Barrier 的错误会与 Pass 迁移错误混在一起。
- 无法判断失败来自图核心还是某个管线 Pass。
- 会出现长期双轨和大量临时兼容代码。

拆分后：

- Part A 可以用独立测试图验证完整能力。
- Part B 只消费已验证的图 API，并集中处理管线行为和画面回归。
- 旧 `CommonTextureSlot` 在 Part A 可以暂时存在，因为旧 Forward/Deferred 仍要运行；它必须在
  Part B 完成时删除。

### 允许的破坏性改动

- 删除 `CommonTextureSlot`。
- 删除 `RenderResource::GetCommonTexture` 和 `SetCommonTexture`。
- 删除 `RenderResource` 中公共纹理和公共 Framebuffer 的职责。
- 删除 `IRenderPass::Render` 和 Pass `OnResize` 的帧资源管理语义。
- 重写所有共享、Forward 和 Deferred Pass。
- 重写 Shadows 和 PostEffect 的提交契约。
- 重写 Renderer 与渲染管线之间的最终颜色交接。
- 将 `RenderResource` 重命名或拆分为 `SceneRenderResources`。
- 删除没有价值的旧 fallback。

### 明确不做

第一部分不做：

- Forward/Deferred Pass 改造。
- 删除 `CommonTextureSlot`。
- UI 最终颜色迁移。

第二部分暂时不做：

- `ID3D12Heap` 级 placed resource alias。
- Async Compute 自动 Fork/Join。
- 多线程并行录制。
- D3D12 Render Pass 自动合并。
- Vulkan 或跨后端抽象。

## 两部分交付边界

| 项目 | Part A：RenderGraph 完整实现 | Part B：Forward/Deferred 改造 |
|---|---|---|
| 主要目录 | `Render/RenderGraph/`、`Tests/` | `Render/Renderer/`、`CommonPass/`、Renderer 接口 |
| 输入契约 | FrameContext、D3D12 Device | Part A 冻结的图 API |
| 输出契约 | 独立图测试和 `FrameGraphOutput` | 两条真实管线画面 |
| 资源所有权 | Graph 核心具备完整资源调度能力 | 真实管线资源全部交给 Graph |
| Pass | 只实现测试 Pass | 重写共享、Forward、Deferred Pass |
| 旧资源系统 | 可暂时保留以运行旧管线 | 必须删除 |
| 验收 | 图编译、执行、输出、Debug Layer | 双管线画面、结构零残留 |

## 目标架构

### Part A：RenderGraph 核心

```text
RenderGraph
  -> RenderGraphResourceRegistry
  -> RenderGraphBuilder
  -> IRenderGraphPass
  -> RenderGraphCompiler
  -> RenderGraphExecutionPlan
  -> RenderGraphExecutor
  -> RenderGraphResourcePool
  -> FrameGraphOutput
```

建议目录：

```text
Engine/Source/Runtime/Render/RenderGraph/
  RenderGraphTypes.h
  RenderGraphResources.h/.cpp
  RenderGraphBuilder.h/.cpp
  RenderGraphPass.h/.cpp
  RenderGraphCompiler.h/.cpp
  RenderGraphExecutionPlan.h
  RenderGraphExecutor.h/.cpp
  RenderGraphResourcePool.h/.cpp
  RenderGraphOutput.h
```

职责：

| 类型 | 职责 |
|---|---|
| `RenderGraph` | 帧生命周期、注册资源、注册 Pass、Compile、Execute |
| `RenderGraphResources` | 图资源节点、版本、状态、物理句柄 |
| `RenderGraphBuilder` | 创建/导入资源、读写声明、Render Target 绑定 |
| `IRenderGraphPass` | 每帧参数、Setup、Execute |
| `RenderGraphCompiler` | 依赖、剔除、生命周期、Barrier、Batch |
| `RenderGraphExecutor` | 资源池、Framebuffer、Command List、队列等待 |
| `RenderGraphResourcePool` | 物理资源分配、复用、延迟回收 |
| `FrameGraphOutput` | 图外输出和物理资源存活边界 |

### Part B：图原生渲染管线

```text
RenderPipelineBase
  -> 创建并声明最终 Color 图输出
  -> 按依赖顺序注册生产 Pass
  -> Forward 或 Deferred 专属 Pass
  -> 消费 Pass 从生产 Pass 取得图句柄
  -> FrameGraphOutput
  -> Renderer/UI
```

职责：

| 类型 | 职责 |
|---|---|
| `RenderResource` | 只保留 GPUScene、Sampler、Bindless、BVH 等跨帧场景数据 |
| `RenderPipelineBase` | 图帧循环、最终 Color 输出声明、Pass 注册 |
| 生产 Pass | 在自己的 `Setup` 中创建或导入图资源，并暴露类型化句柄 |
| 消费 Pass | 从生产 Pass 的接口取得句柄，声明 Read/Write 并入图 |
| `RenderPassInterfaces` | 几何与运动向量等生产者之间的最小输出契约 |
| `ForwardRenderPipeline` | PreZ/Normal + Forward Lit |
| `DeferredRenderPipeline` | GBuffer + Deferred Lighting |
| `CommonPass` | MotionVector、SSAO、Light、Shadow、Skybox、TAA、PostEffect |
| `RendererDX12` | 使用 `FrameGraphOutput` 绘制最终 UI |

资源所有权与声明位置必须分开理解：

- `RenderGraph` 持有资源注册表、版本、状态、生命周期、物理资源和 Framebuffer。
- 生产 Pass 只负责在 `Setup` 中提交资源描述；物理资源仍由图统一分配。
- Pass 保存的是图句柄，不是物理 Texture/Buffer。
- 消费 Pass 通过生产 Pass 的类型化接口取句柄，不使用全帧资源表或字符串查找。
- Blackboard 只承载图作用域的非资源数据；不得再集中保存整帧 Texture/Buffer 句柄。

### 图资源模型

```cpp
enum class RGResourceKind : uint8_t
{
    Imported,
    Transient,
    Persistent,
    Extracted
};

struct RGTextureDesc
{
    TextureDesc texture{};
    const char* name = nullptr;
    RGResourceKind kind = RGResourceKind::Transient;
    ResourceStates initialState = ResourceStates::Unknown;
    ResourceStates finalState = ResourceStates::Unknown;
};

struct RGTextureResource
{
    RGTextureDesc descriptor{};
    TextureHandle physical{};
    uint32_t firstUse = UINT32_MAX;
    uint32_t lastUse = 0;
    uint32_t version = 0;
};

struct RGBufferResource
{
    BufferDesc descriptor{};
    BufferHandle physical{};
    ResourceStates initialState = ResourceStates::Unknown;
    ResourceStates finalState = ResourceStates::Unknown;
};
```

访问：

```cpp
enum class RGAccessType : uint8_t
{
    Read,
    Write,
    ReadWrite,
    CopySource,
    CopyDestination,
    ResolveSource,
    ResolveDestination
};

struct RGTextureAccess
{
    RGTextureHandle handle{};
    RGAccessType type = RGAccessType::Read;
    ResourceStates state = ResourceStates::Unknown;
    TextureSubresourceSet subresources = AllSubresources;
};
```

### Render Target 由图管理

```cpp
struct RGRenderTargetBinding
{
    RGTextureHandle texture{};
    TextureSubresourceSet subresources = AllSubresources;
    bool load = false;
    bool store = true;
};

struct RGRenderTargetInfo
{
    std::array<RGRenderTargetBinding, 8> color{};
    uint32_t colorCount = 0;
    RGTextureHandle depth{};
    bool depthReadOnly = false;
};

void SetRenderTargets(const RGRenderTargetInfo& targets);
```

Graph 在物理资源分配后创建或复用 Framebuffer。Pass 通过 Context 获取：

```cpp
IFramebuffer* GetFramebuffer() const;
```

禁止 Pass 自己长期持有全局 Framebuffer。

### Pass 参数

Pass 类持有 Shader、PSO、BindingLayout 和算法状态，不持有帧内 Texture 物理指针。

```cpp
class IRenderGraphPass
{
public:
    virtual ~IRenderGraphPass() = default;
    virtual const char* GetName() const noexcept = 0;
    virtual CommandQueueType GetQueueType() const noexcept = 0;
    virtual void Setup(RenderGraphBuilder& builder) = 0;
    virtual void Execute(RenderGraphContext& context) = 0;
};
```

### 资源由生产 Pass 声明

```cpp
void SSAOPass::Setup(RenderGraphBuilder& builder)
{
    m_Depth = m_Geometry.GetDepthHandle();
    m_Normal = m_Geometry.GetNormalHandle();
    m_SSAO = builder.CreateTexture({ ... });
    m_SSAOTemp = builder.CreateTexture({ ... });
    builder.Read(m_Depth, ResourceStates::Common);
    builder.Write(m_SSAO, ResourceStates::UnorderedAccess);
}
```

消费 Pass 不查找“整帧资源对象”，而是明确声明依赖：

```cpp
void LitPass::Setup(RenderGraphBuilder& builder)
{
    m_Color = builder.GetFinalOutput();
    m_Depth = m_Geometry.GetDepthHandle();
    m_SSAO = m_SSAOProducer.GetSSAOHandle();
    m_ShadowMap = m_ShadowProducer.GetDirectionalShadowHandle();
    m_TileInfo = m_LightingProducer.GetTileInfoHandle();

    builder.Read(m_SSAO, ResourceStates::ShaderResource);
    builder.Read(m_TileInfo, ResourceStates::ShaderResource);
}
```

这种形状把“资源在哪里定义”和“哪些 Pass 依赖它”同时写进编译期 C++ 代码，避免一个
`FrameGraphResources` 演变回上帝对象。

### 图输出

```cpp
struct FrameGraphOutput
{
    RGTextureHandle finalColor{};
    TextureHandle finalColorPhysical{};
    uint32_t viewportWidth = 0;
    uint32_t viewportHeight = 0;
};
```

约束：

- 最终颜色由 Graph 创建或提取。
- 输出物理资源至少存活到当前帧 Present 完成。
- UI 不再读取 `RenderResource::Color`。
- 输出边界在 Part A 定义并测试，Part B 接入 Renderer。

### 编译与执行

Compiler 输出：

- 资源版本。
- Producer/Consumer 边。
- Culling Root 和剔除名单。
- firstUse/lastUse。
- Barrier Plan。
- Framebuffer 绑定计划。
- Command Batch。

Executor 负责：

- 物理资源池分配。
- Framebuffer 缓存。
- Command List Open/Close/Submit。
- 跨队列 fence。
- 输出提取。
- GC。

Pass 只负责录制。

## 实施计划 (Implementation Plan)

### 第一部分：RenderGraph 完整实现 (Part A)

目标：独立完成图核心，不修改 Forward/Deferred 渲染行为。

#### RG-A0：冻结图 API 和测试矩阵

工作：

1. 定义 Part A 公共边界：
   - 资源句柄。
   - Builder 方法。
   - Pass 生命周期。
   - 生产 Pass 创建资源并暴露句柄的约定。
   - FrameGraphOutput。
2. 定义错误语义：
   - 未声明资源。
   - 首次读取无生产者。
   - Render Target 绑定与 Write 冲突。
   - 输出生命周期不足。
3. 定义测试矩阵。
4. 决定新测试目标名称和构建入口。

建议测试：

- `RenderGraphCompilerTests`：无 GPU，只测依赖、剔除和生命周期。
- `RenderGraphTests`：使用 Device 测资源池、Barrier、Batch 和输出。

主要文件：

- `Engine/Source/Runtime/Render/RenderGraph/*`
- `Tests/xmake.lua`
- `Tests/CMakeLists.txt`
- 新增 `Tests/RenderGraph/`

完成判据：

- API 草案自包含。
- 测试场景覆盖所有图核心能力。
- Part B 所需的资源句柄和输出契约已明确。

#### RG-A1：实现资源、句柄与 Builder

工作：

1. 实现 `RGTextureHandle`、`RGBufferHandle`、`RGPassHandle`。
2. 实现 Imported/Transient/Persistent/Extracted。
3. 实现资源版本、子资源范围和初始/最终状态。
4. 实现 `CreateTexture`、`ImportTexture`、`GetPersistentTexture`。
5. 实现 `CreateBuffer`、`ImportBuffer`、`GetPersistentBuffer`。
6. 实现 `Read`、`Write`、`ReadWrite`、Copy/Resolve 访问。
7. 实现 `SetRenderTargets`。
8. 实现资源名称仅用于调试，不用于查找。

主要文件：

- 重写 `RenderGraphTypes.h`
- 新增 `RenderGraphResources.h/.cpp`
- 重写 `RenderGraphBuilder.h/.cpp`
- 修改 `RenderGraph.h/.cpp`

完成判据：

- 图可以离线创建 Texture/Buffer 图。
- 图不依赖 `RenderResource` 或 `CommonTextureSlot`。
- 同一个物理资源可以被显式导入并跟踪状态。

#### RG-A2：实现图原生 Pass 框架

工作：

1. 实现 `IRenderGraphPass`。
2. 实现每帧 Pass 参数字段。
3. Setup 只允许声明。
4. Execute 只允许录制。
5. 禁止 Pass 内 Open/Close/Submit Command List。
6. 实现 Pass Flags：
   - Graphics/Compute。
   - NeverCull。
   - ExternalOutput。
   - 后续 AsyncCompute 预留。
7. 实现显式 Pass Dependency。

主要文件：

- 新增 `RenderGraphPass.h/.cpp`
- 修改 `RenderGraphContext.h`
- 修改 `RenderGraph.h/.cpp`

完成判据：

- 测试 Pass 无法绕过已声明资源访问物理 RHI 资源。
- Pass 参数不会跨帧污染。
- 图可以打印 Pass 资源和依赖。

#### RG-A3：实现 Compiler、Culling 和生命周期

工作：

1. 建立资源版本和 Producer/Consumer。
2. 支持：
   - Read-After-Write。
   - Write-After-Read。
   - Write-After-Write。
3. 标记 Culling Root：
   - Extracted。
   - Persistent 输出。
   - Imported 写。
   - NeverCull。
   - ExternalOutput。
4. 从根反向 DFS 剔除。
5. 计算 firstUse/lastUse。
6. 校验首次读取。
7. 输出资源生命周期和剔除名单。

主要文件：

- 新增 `RenderGraphCompiler.h/.cpp`
- 新增 `RenderGraphExecutionPlan.h`
- 新增 `Tests/RenderGraph/RenderGraphCompilerTests.cpp`

完成判据：

- 多写者和中间版本测试通过。
- 死 Pass 不分配资源。
- Persistent/Extracted 根行为正确。
- 没有 GPU 也能完整编译测试图。

#### RG-A4：实现资源池、Framebuffer 和 Executor

工作：

1. 实现 Transient Texture/Buffer 池。
2. 按 firstUse/lastUse 管理分配和释放。
3. 根据 GPU 完成情况延迟复用。
4. 实现 Persistent 管理和 Resize 重建。
5. 实现 Framebuffer 缓存：
   - Color 物理资源组合。
   - Depth 物理资源。
   - 格式和子资源。
6. 实现 Barrier Planner。
7. 实现 Command Batch：
   - 连续同队列 Pass 共享 Command List。
   - 队列切换 fence。
8. 实现 Pass 执行和异常清理。

主要文件：

- 新增 `RenderGraphResourcePool.h/.cpp`
- 新增 `RenderGraphExecutor.h/.cpp`
- 修改 `RenderGraphExecutionPlan.h`
- 修改 `RenderGraph.cpp`
- 必要时修改 Graphics Device 的 Frame Fence 查询
- 新增 `Tests/RenderGraph/RenderGraphTests.cpp`

完成判据：

- 测试图能真实创建和复用资源。
- Batch 数少于 Pass 数。
- Debug Layer 零 ERROR。
- Framebuffer 在物理资源变化后正确重建。

#### RG-A5：实现图输出、验证和诊断

工作：

1. 实现 `QueueTextureExtraction`。
2. 实现 `FrameGraphOutput`。
3. 校验输出物理资源生命周期。
4. 输出：
   - Pass 数。
   - Culled Pass。
   - 资源生命周期。
   - Barrier 数。
   - Command Batch 数。
   - 池命中率。
5. 增加失败断言和日志。
6. 增加 Immediate/Dump 选项，便于调试图。

主要文件：

- 新增 `RenderGraphOutput.h`
- 修改 `RenderGraphExecutor.h/.cpp`
- 修改测试入口和日志

完成判据：

- 测试图能稳定导出一张最终纹理。
- 输出在 Present 前有效。
- 日志能定位依赖、生命周期和 Barrier 错误。

#### RG-A6：Part A 验收和 API 冻结

工作：

1. 运行全部图核心测试。
2. 检查图核心不依赖 Forward/Deferred。
3. 检查图核心不依赖 `CommonTextureSlot`。
4. 冻结 Part B 所需 API。
5. 记录已知限制。

Gate A 完成判据：

- `RenderGraphCompilerTests` 通过。
- `RenderGraphTests` 通过。
- `xmake build DSMEngine` 通过。
- Debug Layer 零 ERROR。
- 独立图能完成 Import/Create、Compile、Cull、Barrier、Batch、Output。
- 图核心中无 `RenderResource::GetCommonTexture`。
- 图核心中无 Pass 自提交。
- API 冻结后，Part B 若需要修改核心接口，必须先补 Part A 测试。

Part A 不要求：

- Forward/Deferred 已迁移。
- `CommonTextureSlot` 已删除。
- UI 已使用新输出。

### 第二部分：Forward/Deferred 管线改造 (Part B)

目标：成为 RenderGraph V2 的第一批真实消费者，并删除旧资源路径。

Part B 只能在 Gate A 通过后开始。

#### RG-B0：冻结旧管线行为

工作：

1. 保存 Forward/Deferred 基线截图。
2. 固定场景、分辨率、相机和 UI 状态。
3. 记录每个 Pass 的资源和队列。
4. 记录当前 Command List、Transition、池和帧时间。
5. 标记所有需要保留的视觉效果。

主要文件：

- 本计划。
- `.tmp/rendergraph-v2/baseline/`
- 必要时更新 `Docs/Guides/VerificationWorkflows.md`

完成判据：

- 双管线基线可比较。
- 每个 Pass 的资源读写和最终输出明确。

#### RG-B1：拆分 RenderResource 与图输出接入

工作：

1. 清空 `RenderResource` 中的帧资源职责；重命名 `SceneRenderResources` 作为后续可选清理。
2. 只保留：
   - GPUScene Buffer。
   - Sampler。
   - Bindless 表。
   - BVH 和可见对象数据。
3. 删除公共 Texture 和 Framebuffer 字段。
4. `IRenderPipeline::Render` 返回 `FrameGraphOutput`。
5. `GraphicsRenderer` 保存本帧图输出。
6. `RendererDX12::RenderWindowUI` 使用图最终颜色。

主要文件：

- `RenderResource.h/.cpp`
- `RenderPipelineBase.h/.cpp`
- `GraphicsRenderer.h/.cpp`
- `RendererDX12.h/.cpp`

完成判据：

- Renderer 可以从图输出绘制 ImGui。
- 旧 Color 纹理不再由 RenderResource 提供。
- 输出在 Present 前有效。

#### RG-B2：建立图原生 Pass 基础设施

工作：

1. 新 Pass 使用 `IRenderGraphPass`。
2. 删除 `IRenderPass::Render`。
3. Pass `OnResize` 不再创建帧内 Texture/Framebuffer。
4. Pass 每帧参数化。
5. BindingSet 在物理句柄变化时重建。
6. PSO 在 Render Target 布局变化时重建。
7. 公共 Pass 注册表改成图注册。

主要文件：

- `RenderPipelineBase.h/.cpp`
- `ForwardRenderer/ForwardRenderPipeline.h`
- `DeferredRenderer/DeferredRenderPipeline.h`
- `Renderer/RenderPassInterfaces.h`
- `RenderGraphPass.h/.cpp`
- 必要的 PSO/Binding 辅助设施

完成判据：

- 新 Pass 只有一个录制路径。
- Pass 不自己提交 Command List。
- Pass 不直接访问公共纹理槽。

#### RG-B3：重写共享 Pass

工作：

1. MotionVector：
   - 读 Depth。
   - 写 MotionVector。
2. SSAO：
   - Graph 创建 SSAO/Temp。
   - 内部 Blur 乒乓。
3. LightCull：
   - 写 Light Buffer、Dir/Other Light Data、LightBounds。
4. Shadows：
   - 清除和绘制全部录入 Graph Command List。
   - 删除 self-submit。
5. Lighting：
   - 读 Depth/Shadow/Light。
   - 写 TileInfo。
6. Skybox：
   - 只导入长期 Cubemap。
7. TAA：
   - HistoryRead/Write 为 Persistent。
   - Current 为 Transient。
8. PostEffect：
   - 改为 Record。
   - Graph 管理 ping-pong。
9. 删除 FinalPass，GC 由 Executor 负责。

主要文件：

- `CommonPass/MotionVectorPass.h`
- `CommonPass/SSAOPass.h`
- `CommonPass/LightCullPass.h`
- `CommonPass/ShadowsPass.h`
- `CommonPass/Shadows.h/.cpp`
- `CommonPass/LightingPass.h`
- `CommonPass/SkyboxPass.h`
- `CommonPass/TaaPass.h`
- `CommonPass/PostEffect/PostEffectManager.h/.cpp`
- `CommonPass/PostEffect/*`

完成判据：

- 共享 Pass 中无 `GetCommonTexture`。
- Shadows/PostEffect 中无自提交。
- TAA History 不再在 `OnResize` 创建。

#### RG-B4：改造 Forward 管线

工作：

1. 声明 Depth、Normal、SSAO、MotionVector、Shadow、TAA 和最终颜色。
2. 注册 GeometryPass。
3. 注册共享 Head/Tail Pass。
4. 重写 LitOpaquePass 和 LitTransparentPass。
5. 设置 `FrameGraphOutput.finalColor`。
6. 删除 Forward 中所有公共纹理和 Framebuffer 访问。

主要文件：

- `ForwardRenderer/ForwardRenderPipeline.h`
- `ForwardRenderer/GeometryPass.h`
- `ForwardRenderer/LitPass.h`
- `RenderPipelineBase.h/.cpp`

完成判据：

- Forward 单独 smoke 通过。
- Debug Layer 零 ERROR。
- 固定机位画面与基线一致。

#### RG-B5：改造 Deferred 管线

工作：

1. 声明 GBuffer、Depth、SSAO、MotionVector、Shadow、TAA 和最终颜色。
2. 重写 GBufferPass。
3. 重写 DeferredLightingPass。
4. 注册共享 Head/Tail Pass。
5. 设置 `FrameGraphOutput.finalColor`。
6. 删除 Deferred 中所有公共纹理和 Framebuffer 访问。

主要文件：

- `DeferredRenderer/DeferredRenderPipeline.h`
- `DeferredRenderer/GBufferPass.h`
- `DeferredRenderer/DeferredLightingPass.h`
- `RenderPipelineBase.h/.cpp`

完成判据：

- Deferred 单独 smoke 通过。
- Debug Layer 零 ERROR。
- 固定机位画面与基线一致。

#### RG-B6：删除旧路径并完成 Part B 验收

删除：

- `CommonTextureSlot`
- `GetCommonTexture` / `SetCommonTexture`
- `RenderResource::m_CommonTextures`
- `RenderResource::m_Framebuffer`
- `RenderResource::m_GBufferFramebuffer`
- `FindTexture`
- `DeclareNamedTexture`
- `UseGraphPath`
- 普通 Pass 的 `SetExitState`
- `FinalPass`
- `IRenderPass::Render`
- Pass 内 `ExecuteCommandList`
- 旧 `RGTexturePool` 如已被 V2 池取代

结构检查：

```powershell
rg -n "CommonTextureSlot|GetCommonTexture|SetCommonTexture" Engine/Source/Runtime/Render -g "*.h" -g "*.cpp"
rg -n "FindTexture|DeclareNamedTexture" Engine/Source/Runtime/Render/RenderGraph -g "*.h" -g "*.cpp"
rg -n "UseGraphPath|SetExitState" Engine/Source/Runtime/Render/Renderer -g "*.h" -g "*.cpp"
rg -n "class FinalPass|FinalPass" Engine/Source/Runtime/Render/Renderer -g "*.h" -g "*.cpp"
rg -n "ExecuteCommandList" Engine/Source/Runtime/Render/Renderer -g "*.h" -g "*.cpp"
```

Gate B 完成判据：

- 所有结构搜索为零。
- Forward/Deferred 都使用 Graph。
- UI 使用 `FrameGraphOutput`。
- RenderLab/RayTracing 构建通过。
- Debug Layer 零 ERROR。
- 双管线画面不回退。

## 资源与 Pass 矩阵

下表由 Part B 实现，Part A 的测试图先验证相同语义。

| Pass | 队列 | 图内读 | 图内写 | Render Target | 备注 |
|---|---|---|---|---|---|
| GeometryPass | Graphics | 无 | Normal, Depth | Normal + Depth | Clear |
| GBufferPass | Graphics | 无 | Albedo, Normal, Material, Depth | 3 RT + Depth | Deferred |
| MotionVectorPass | Graphics | Depth | MotionVector | MotionVector | 全屏和物体 |
| SSAOPass | Compute | Normal, Depth, Noise | SSAO, SSAOTemp | 无 | Blur 乒乓 |
| LightCullPass | Compute | 无 | LightData, LightBounds | 无 | Buffer |
| ShadowPass | Graphics | 无 | DirShadow, OtherShadow | Shadow Depth | 多光源 |
| LightingPass | Compute | Depth, Shadow, LightBounds | TileInfo | 无 | Tiled Lighting |
| LitOpaquePass | Graphics | SSAO, Shadow, Light | Color, Depth | Color + Depth | Forward |
| DeferredLightingPass | Graphics | GBuffer, Depth, SSAO, Shadow, Light | Color | Color | Deferred |
| SkyboxPass | Graphics | SkyboxCubemap | Color, Depth | Color + Depth | |
| LitTransparentPass | Graphics | SSAO, Shadow, Light | Color, DepthRead | Color + Depth | |
| TaaPass | Graphics | Color, MotionVector, Depth, HistoryRead | Color, HistoryWrite, Current | Color | Persistent |
| PostEffectManager | Compute | Color, Temp | Color, Temp | 无 | Record only |
| OutputExtract | Graph | FinalColor | FinalColor output | 无 | 无 GPU Pass |

## 验证 (Validation)

默认工作目录：

```text
E:\Code\DSMEngine
```

### 文档验证

```powershell
git diff --check
Test-Path Docs\Knowledge\UE\UE57RenderGraphImplementationAnalysis.md
Test-Path Docs\ExecPlans\Active\2026-11-13-RenderGraph.md
```

检查：

- 两份文档 UTF-8 可读。
- 相对链接有效。
- ExecPlan 必填章节齐全。
- 两部分边界和 Gate 清晰。
- 不声明尚未执行的 C++ 验证。

### Part A 构建与测试

```powershell
xmake build DSMEngine
xmake build RenderGraphCompilerTests
xmake build RenderGraphTests
xmake run RenderGraphCompilerTests
xmake run RenderGraphTests
```

如果新增测试目标不在 glob 或现有构建规则内，需同步更新：

- `Tests/xmake.lua`
- `Tests/CMakeLists.txt`

Part A 测试至少覆盖：

1. 死 Pass 剔除。
2. 多写者版本。
3. Read-After-Write。
4. Write-After-Write。
5. Imported/Persistent/Extracted 根。
6. Transient 生命周期。
7. Render Target 绑定推导。
8. Framebuffer 复用。
9. Barrier Plan。
10. Command Batch 数少于 Pass 数。
11. 图输出寿命。

Part A 结构目标：

```powershell
rg -n "CommonTextureSlot|GetCommonTexture|SetCommonTexture" Engine/Source/Runtime/Render/RenderGraph Tests/RenderGraph -g "*.h" -g "*.cpp"
rg -n "ExecuteCommandList" Engine/Source/Runtime/Render/RenderGraph -g "*.h" -g "*.cpp"
```

期望：

- RenderGraph 核心不依赖 `CommonTextureSlot`。
- RenderGraph 核心只由 Executor 提交 Command List。

### Part B 构建与测试

```powershell
xmake build DSMEngine
xmake build RenderLab
xmake build RayTracing
xmake build TemporalAATests
xmake run TemporalAATests
```

smoke：

```powershell
xmake run RenderLab --smoke-frames 25 --debug-layer
xmake run RenderLab --smoke-frames 25 --deferred --debug-layer
```

运行 smoke 前备份可能被项目加载逻辑重写的场景：

```text
Projects/RenderLab/Content/Scenes/Untitled.dsmscene
Projects/RayTracing/Content/Scenes/Sponza.dsmscene
```

每轮记录：

- Pass 总数、存活数、剔除数。
- Command Batch 数。
- Command List 提交数。
- 跨队列等待数。
- Texture/Buffer Transition 数。
- 池申请、命中、释放和常驻字节。
- D3D12 ERROR/WARNING 数。

### 画面验证

固定：

- 项目：`Projects/RenderLab/RenderLab.dsmproj`
- 场景：`Projects/RenderLab/Content/Scenes/Untitled.dsmscene`
- 相同分辨率、相机位置和视角

检查：

- Depth/Normal。
- SSAO。
- 阴影。
- Forward 不透明和透明物体。
- Deferred GBuffer 和光照。
- Skybox。
- TAA 静止与移动。
- Bloom 和 Tone Mapping。
- ImGui 最终显示。

截图：

```text
.tmp/rendergraph-v2/
```

RenderDoc/PIX capture：

```text
build/verification/render-graph-v2/
```

### 调试顺序

1. Part A 图编译日志。
2. 资源版本和 Culled Pass。
3. Barrier Plan。
4. Command Batch。
5. Framebuffer 缓存。
6. FrameGraphOutput 寿命。
7. D3D12 Info Queue。
8. RenderDoc/PIX。

### 2026-12-03 执行记录

工作目录：

```text
E:\Code\DSMEngine
```

构建：

```powershell
xmake build RenderLab
xmake build RayTracing
xmake build RenderGraphCompilerTests
xmake build RenderGraphTests
xmake build TemporalAATests
```

结果：全部通过。

自动测试：

```powershell
xmake run RenderGraphCompilerTests
xmake run RenderGraphTests
xmake run TemporalAATests
```

关键输出：

```text
RenderGraphCompilerTests: PASS
RenderGraphTests: pass=1 batch=1 transitions=4 debugErrors=0
RenderGraphTests: PASS
TemporalAATests: PASS
d3d12-debug-layer: PASS
```

真实管线 smoke：

```powershell
xmake run RenderLab --smoke-frames 25 --debug-layer
xmake run RenderLab --smoke-frames 25 --deferred --debug-layer
xmake run RayTracing --validate-render
```

结果：

```text
Forward:  25 帧，D3D12 验证错误 0 条，GPU 已空闲
Deferred: 25 帧，D3D12 验证错误 0 条，GPU 已空闲
RayTracing --validate-render: exit code 0
```

Debug 配置额外执行：

```powershell
xmake f -m debug -y
xmake
xmake run RenderGraphCompilerTests
xmake run RenderGraphTests
xmake run TemporalAATests
xmake run RenderLab --smoke-frames 25 --debug-layer
xmake run RenderLab --smoke-frames 25 --deferred --debug-layer
xmake f -m release -y
xmake
```

结果：全部通过，最终配置已恢复为 Release。

性能回归验证：

```powershell
xmake run RenderLab --project Projects/RenderLab/RenderLab.dsmproj --smoke-frames 300 --smoke-timing
xmake run RenderLab --project Projects/RenderLab/RenderLab.dsmproj --deferred --smoke-frames 200 --smoke-timing
xmake run RenderLab --project Projects/RenderLab/RenderLab.dsmproj --low-shadows --smoke-frames 200 --smoke-timing
```

结果：

- Forward 300 帧稳态总帧时间：平均 5.79 ms，P50 4.92 ms，P90 9.76 ms。
- 缓存稳定窗口内 `Render Scene` P50 约 2.45 ms。
- Deferred 稳态 P50 约 5.5 ms。
- `--low-shadows` P50 约 4.1 ms。
- 图编译、剔除和 Barrier Plan 合计通常低于 0.1 ms。
- RenderLab 默认 profiler 曾在同一场景产生约 11.9 ms P50，现改为 `--profile` opt-in。

结构检查：

```powershell
rg -n "CommonTextureSlot|GetCommonTexture|SetCommonTexture|FrameGraphResources|FrameGraphResourceGroups" Engine/Source/Runtime/Render Projects Tests -g "*.h" -g "*.cpp"
rg -n "FindTexture|DeclareNamedTexture|UseGraphPath|SetExitState|FinalPass|IRenderPass::Render" Engine/Source/Runtime/Render Projects Tests -g "*.h" -g "*.cpp"
git diff --check
```

结果：旧资源接口与集中资源表结构搜索为零；`git diff --check` 无错误。

尚未执行：

- 迁移前/后固定机位截图对比。
- RenderDoc 或 PIX 逐 Pass 画面检查。
- CMake `engine` preset 配置。当前 CMake 无法识别项目声明的
  `Visual Studio 18 2026` generator，配置在 generator 阶段退出；Xmake
  Debug/Release 构建已覆盖同一代码路径。

## 进展 (Progress)

### 已完成

- [x] 读取项目规则、计划协议和验证协议。
- [x] 完成 UE 5.7.4 RDG 分析。
- [x] 完成当前 RenderGraph 审计。
- [x] 按“RenderGraph 完整实现”和“Forward/Deferred 改造”拆分计划。
- [x] 定义 Part A / Part B 的交付边界和阶段门禁。
- [x] Part A：实现资源注册、版本、生产者/消费者、剔除、生命周期、Barrier、
  Framebuffer、Command Batch、跨队列 fence、临时纹理池和图输出。
- [x] Part A：新增 `RenderGraphCompilerTests` 与 `RenderGraphTests`。
- [x] Part B：改造 Forward/Deferred、共享 Pass、TAA、Shadow、PostEffect 和最终 UI 交接。
- [x] 删除 `CommonTextureSlot`、公共 Framebuffer、`FinalPass`、字符串资源查找和 Pass 自提交。
- [x] 删除 `FrameGraphResources` 与 `FrameGraphResourceGroups`。
- [x] 将 Depth/Normal、MotionVector、SSAO、Shadow、Lighting、TAA、PostEffect 资源
  下移到各自生产 Pass 的 `Setup`，由 RenderGraph 统一分配物理资源。
- [x] Forward、Deferred、RayTracing 和 RenderGraph/TAA 测试构建通过。
- [x] Forward/Deferred 25 帧 Debug Layer smoke 零 ERROR。
- [x] 完成性能回归审查，记录见
  `Docs/Reviews/2026-12-03-RenderGraphPerformanceAndComplianceReview.md`。
- [x] 修复 3 帧资源池下 Framebuffer/BindingSet 每帧重建。
- [x] 新增 `RGBufferPool`，Transient Buffer 按 frames-in-flight 和 BufferDesc 复用。
- [x] 将 Texture/Buffer 池重构为 `RGResourcePool<Traits>` 共用实现，
  类型别名统一放在 `RGResourcePoolTraits.h`。
- [x] 收紧 Pool Traits：`LayoutEquals` 比较全部描述符复用语义，Virtual/Tiled/共享资源
  和 CPU 可见/Volatile Buffer 不进入普通帧槽池；Persistent 资源复用同一比较规则。
- [x] LightCull 和 PostEffect 改为 Graphics 队列，Command Batch 由 6 降为 3。
- [x] MotionVector 拆成全屏 SRV Pass 与对象 DSV Pass。
- [x] RenderLab profiling 改为显式 `--profile`，默认关闭 Instrumentor flush 开销。
- [x] 新增 `Docs/Architecture/RenderGraph.md`，记录当前实现组成、使用方法和限制。
- [x] 删除 `IRenderPass` / `IRenderGraphPass`，`RenderGraph::AddPass` 统一接收
  Setup/Execute lambda；复杂 Pass 类由管线 lambda 注册。

### 当前状态

- Part A：核心实现和自动验证完成。
- Part B：Forward/Deferred/RayTracing 接入和自动验证完成。
- 资源模型：`RenderGraph` 是资源所有权唯一真值；Blackboard 不再承载整帧资源句柄。
- 计划仍保持 `active`：已有相对迁移前的固定机位截图画廊不完整，缺少正式的肉眼逐项
  对比记录。当前 smoke 能证明启动、执行、资源状态和 Debug Layer 正常，不等同于像素级
  画面回退证明。

### 下一步

- [ ] 在同一场景、分辨率、相机和 UI 状态下分别记录 Forward/Deferred 截图。
- [ ] 逐项检查 Depth、Normal、SSAO、Shadow、Skybox、透明、TAA、Bloom 和 Tone Mapping。
- [ ] 决定是否把已去除帧资源职责的 `RenderResource` 重命名为 `SceneRenderResources`。
- [ ] 如需严格画面闭环，补充迁移前基线或采用当前画面作为后续回归基线。

### 当前阻塞

没有实现层阻塞。剩余工作是人工画面证据，而不是代码接入。

## 意外与发现 (Surprises & Discoveries)

1. 两部分不能按“先改一个 Pass，再补一点图”的方式混做，否则图 API 会被旧 Pass 反向塑形。
2. 迁移早期曾尝试用类型化资源组和 Blackboard 传递整帧句柄，但这仍然是集中资源表；
   最终改为生产 Pass 自己声明和暴露输出。
3. Framebuffer 必须由图管理；如果只迁移 Texture，Pass 仍会缓存旧 Framebuffer，无法形成完整资源闭环。
4. `Shadows` 和 `PostEffect` 的共同问题是自提交，不是单纯缺少 Read/Write 声明。
5. 最终颜色交接属于 Part B 的管线契约，但输出寿命规则必须在 Part A 先实现。
6. `OnResize` 是旧资源所有权接口。Part B 后，Pass 不应再通过 Resize 创建帧内资源。
7. 删除 `FrameGraphResources` 名称本身不够；只要管线仍在中心位置一次创建所有帧资源，
   就还是同一个上帝对象，只是换了名字。
8. 生产 Pass 持有图句柄并不等于拥有物理资源。句柄只是当前图内的稳定引用，物理资源
   仍由 `RenderGraph` 分配、转换、缓存和回收。

## 决策记录 (Decision Log)

### D1：计划拆成两个顺序交付部分

决定：

- Part A 完成 RenderGraph 核心。
- Part B 基于冻结 API 改造 Forward/Deferred。

原因：

- 图核心错误和管线迁移错误必须分开定位。
- Part A 可用独立测试图证明能力。
- Part B 只处理消费者行为和画面回归。

### D2：Gate A 通过后才能开始 Part B

决定：Part B 不提前接入未稳定的图 API。

例外：

- B0 的基线截图可以在 Gate A 前准备。
- 发现 API 缺陷时先回到 Part A 修复和补测试。

### D3：Part A 允许旧资源路径暂时存在

决定：Part A 允许旧 Forward/Deferred 继续使用旧资源系统。

原因：

- 保证两部分独立可构建。
- 图核心测试不依赖旧管线迁移进度。

约束：

- RenderGraph 核心目录不能依赖 `CommonTextureSlot`。
- Part B 完成时删除。最终实现已删除该路径；历史阶段门禁不再表示当前代码仍保留它。

### D4：Graph 拥有全部帧内资源

决定：Color、Depth、GBuffer、SSAO、MotionVector、ShadowMap、TileInfo 等由 Graph 创建。

### D5：Graph 管理 Render Target 和 Framebuffer

决定：Builder 通过 `SetRenderTargets` 声明绑定，Graph 创建或复用 Framebuffer。

### D6：Pass 只保存当前帧图句柄

决定：生产 Pass 在 `Setup` 中写入自己的输出图句柄，消费 Pass 在同帧 `Setup` 中读取。

约束：

- 句柄只在当前 `RenderGraph::NewFrame` 生命周期内有效。
- Pass 不保存物理 Texture/Buffer。
- 物理资源只能通过 `RenderGraphContext::GetTexture/GetBuffer` 解析。
- 不恢复全帧资源集合、字符串查找或隐式全局资源依赖。

### D7：Pass 只录制，不提交

决定：所有 GPU 命令由 Graph Command Batch 提交。

### D8：Buffer 是图一等资源

决定：RGBufferHandle 从第一版图核心开始支持。

### D9：第一版保持注册顺序

决定：不做自动拓扑重排，先完成依赖、剔除、生命周期和 Barrier。

### D10：最终输出由 Graph 返回

决定：UI 使用 `FrameGraphOutput`，不再读取 `RenderResource` Color。

### D11：保留 D3D12 State Tracker 作为后端

决定：迁移期保留自动状态跟踪；Graph 负责 Pass 间状态，Pass 内部操作在明确范围内使用自动状态。

约束：

- 自动状态不能长期掩盖声明缺失。
- Part B 完成后，Pass 不手写跨 Pass `SetTextureState`。

### D12：删除 FinalPass

决定：Device GC 和资源回收由 Graph Executor 处理。

### D13：第一阶段不做 placed alias、Async Compute 和并行录制

决定：这些能力作为后续技术债。

### D14：Pass 缓存按物理资源组合分代

决定：Framebuffer 和 BindingSet 不能只缓存“上一组”资源。

原因：

- 图使用多帧瞬态资源池，同一逻辑资源会按 frame-in-flight 轮换物理对象。
- 单缓存会让 Shadows、TAA、Lit、SSAO 和 PostEffect 在稳态下仍每帧重建。

约束：

- 缓存键至少包含实际物理资源组合。
- Resize、设备重建或拓扑长期变化时必须清理无效缓存。

### D15：Profiler 默认关闭

决定：RenderLab 仅在显式 `--profile` 时启动 Instrumentor session。

原因：

- Instrumentor 每个事件都会 flush JSON。
- 同一场景实测默认 profiling 可使 P50 从约 5 ms 膨胀到约 11.9 ms。

### D16：没有 Async 调度时不盲目合并所有队列

决定：保留 3 个 Command Batch，而不是把所有 Pass 强行放回一个队列。

原因：

- 单队列实验使帧时间恶化到 11-13 ms。
- 当前保留 Graphics → Compute → Graphics 三段，既能避免无意义队列往返，也保留
  后续 Async Compute 与 GPU 并行空间。

### D17：帧节点表与物理资源生命周期分离

决定：`NewFrame` 清理本帧节点和编译结果，但物理 Transient 资源由资源池跨帧复用。

- Texture 使用 `RGTexturePool`。
- Buffer 使用 `RGBufferPool`。
- 二者是 `RGResourcePool<Traits>` 的类型别名，比较和创建策略由 Traits 编译期选择。
- Persistent/Imported 由持久表或调用方持有。
- 节点容器使用 `clear()` 保留容量，避免每帧释放 CPU 侧 vector 存储。

## 风险

| 风险 | 影响 | 缓解 |
|---|---|---|
| Part A 过度迎合旧 Forward/Deferred | 新图保留旧设计缺陷 | Part A 使用独立测试图，不引用旧 Pass |
| Part B 在 Gate A 前开始 | 反复重写图 API | 明确阶段门禁 |
| 图核心测试不足 | Part B 才发现基础错误 | 编译测试和 GPU 图测试分离 |
| Graph Framebuffer 缓存错误 | 画面错误或崩溃 | 物理资源句柄和格式作为缓存键 |
| 图输出生命周期不足 | UI 采样已回收纹理 | Part A 先实现输出引用和寿命测试 |
| Shadows/PostEffect 重写语义变化 | 阴影/调色回归 | 固定场景前后截图 |
| TAA History 双缓冲错误 | 拖影、闪烁、首帧异常 | TemporalAATests 和静止/移动场景 |
| 旧接口删除遗漏 | 双轨制残留 | Gate B 结构搜索归零 |

## 结果与复盘 (Outcomes & Retrospective)

当前状态：代码实现与自动验证完成，计划因缺少正式固定机位画面对比记录而保持 `active`。

Part A 实际结果：

1. RenderGraph V2 已独立管理 Texture/Buffer 注册、版本、访问、生命周期、Framebuffer、
   临时纹理池、Barrier、Command Batch、跨队列等待和最终输出。
2. `RenderGraphCompilerTests` 与 `RenderGraphTests` 通过。
3. `RenderGraph` 核心不依赖 `CommonTextureSlot` 或 `RenderResource`。
4. Pass 内不再 Open/Close/Submit Command List，统一由 Executor 分段提交。

Part B 实际结果：

1. Forward/Deferred 全部由 RenderGraph V2 驱动。
2. UI 通过 `FrameGraphOutput` 获取最终颜色。
3. `CommonTextureSlot`、公共 Framebuffer、字符串查找和旧 Pass 路径全部删除。
4. Depth/Normal、GBuffer、MotionVector、SSAO、Shadow、Lighting、TAA 和 PostEffect
   资源均由生产 Pass 在图中声明。
5. 双管线 25 帧 Debug Layer smoke 均为零 ERROR，RayTracing render validation 通过。
6. 性能审查定位到资源池缓存抖动、无意义队列切换、MotionVector 混合状态和默认
   profiler 开销，并完成针对性修复。
7. Forward 300 帧总帧 P50 收敛到 4.92 ms；缓存稳定窗口内 `Render Scene`
   P50 约 2.45 ms。

剩余风险：

- 没有迁移前固定机位截图，因此无法给出严格像素级“画面不回退”结论。
- 临时纹理池已按实际 frames-in-flight 动态分槽，但物理资源轮换要求所有
  Framebuffer/BindingSet 缓存必须按资源组合保存，不能退化为单缓存。
- D3D12 State Tracker 仍负责 Pass 内部自动状态；跨 Pass 状态由图统一声明。
- Barrier 仍使用整纹理 `AllSubresources`，Buffer Barrier 尚未由图完整规划。
- 阴影质量和编辑器 UI 是当前剩余固定成本的重要来源。

后续方向：

- placed resource alias。
- 并行录制。
- Async Compute Fork/Join。
- D3D12 Render Pass 合并。
- SceneRenderResources 的 GPUScene 上传图化。

关闭计划前仍需补齐人工画面对比；在此之前不得把计划标记为 `completed` 或移入
`Docs/ExecPlans/Completed/`。

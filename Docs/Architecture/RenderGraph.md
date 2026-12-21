# DSMEngine RenderGraph 架构与使用指南

日期：2026-12-03

状态：当前实现说明

关联文档：

- [UE 5.7.4 RenderGraph 实现分析](../Knowledge/UE57RenderGraphImplementationAnalysis.md)
- [RenderGraph 性能与规范审查](../Reviews/2026-12-03-RenderGraphPerformanceAndComplianceReview.md)
- [RenderGraph 标准结构与功能符合度审查](../Reviews/2026-12-06-RenderGraphStandardComplianceReview.md)
- [RenderGraph V2 实施计划](../ExecPlans/Active/2026-11-13-RenderGraph.md)

## 1. 文档目标

本文说明当前 DSMEngine RenderGraph 的实际构成、运行流程、资源所有权、Pass 编写方式和
Forward/Deferred 接入方式。文档以当前源码为准，不描述尚未实现的 UE RDG 高级能力。

适用读者：

- 新增或修改渲染 Pass 的开发者。
- 修改 Forward/Deferred 管线编排的开发者。
- 排查资源生命周期、Barrier、Command Batch 或跨队列问题的开发者。
- 需要理解 RenderGraph 与旧 `RenderResource` 边界的人。

## 2. 设计不变量

当前实现遵循以下规则：

1. `RenderGraph` 是帧内 Texture/Buffer 资源和最终输出的唯一所有者。
2. Pass 只保存图句柄，不长期保存图内物理 RHI 指针。
3. Pass 在 `Setup` 中声明资源创建、读写和 Render Target。
4. Pass 在 `Execute` 中只能通过 `RenderGraphContext` 获取物理资源。
5. 连续同队列 Pass 合并为一个 Command Batch。
6. Command List 的 Open/Close/Submit 只能由 RenderGraph Executor 执行。
7. 最终颜色必须通过 `FrameGraphOutput` 交给 Renderer/UI。
8. Blackboard 只保存图作用域共享上下文，不作为整帧资源表。
9. Transient 物理 Texture/Buffer 按 `frames-in-flight` 分槽缓存。
10. Framebuffer/BindingSet 缓存必须按物理资源组合建立，不能只缓存上一帧。

## 3. 模块组成

源码目录：

```text
Engine/Source/Runtime/RenderCore/RenderGraph/
  RenderGraph.h/.cpp
  RenderGraphTypes.h
  RenderGraphBuilder.h
  RenderGraphContext.h
  RenderGraphPass.h
  RenderGraphBlackboard.h
  RGResourcePool.h
  RGResourcePoolTraits.h
```

| 类型 | 职责 |
|---|---|
| `RenderGraph` | 图生命周期、资源注册、Pass 注册、Compile、Execute、最终输出 |
| `RenderGraphTypes` | 句柄、访问描述、资源类型、RT 描述、编译结果和输出 |
| `RenderGraphBuilder` | Setup 阶段创建/导入资源、声明读写、RT 和显式依赖 |
| `RenderGraphContext` | Execute 阶段获取 CommandList、帧数据和物理资源 |
| `RGPassSetupFunction` | Setup 阶段的资源声明回调 |
| `RGPassExecuteFunction` | Execute 阶段的延迟命令录制回调 |
| `RenderGraphBlackboard` | 图作用域类型化共享数据 |
| `RGResourcePool<Traits>` | 通用 frames-in-flight 帧槽池实现 |
| `RGResourcePoolTraits` | Texture/Buffer 创建、匹配、可池化与字节估算策略 |
| `RGTexturePool` / `RGBufferPool` | 在 Traits 头中定义的类型别名，保持调用方稳定 |

管线层：

- `RenderPipelineBase`：公共帧循环和图输出声明。
- `ForwardRenderPipeline`：Forward Pass 拓扑。
- `DeferredRenderPipeline`：Deferred Pass 拓扑。
- `RenderPassInterfaces.h`：几何与运动向量生产者的最小输出契约。

## 4. 图对象模型

### 4.1 Handle

```cpp
RGTextureHandle
RGBufferHandle
RGPassHandle
```

句柄本质是当前帧节点数组中的索引，不包含物理 RHI 指针。

约束：

- 只在当前 `RenderGraph::NewFrame` 到下一次 `NewFrame` 之间有效。
- 必须通过 Builder 创建/导入，或从生产 Pass 的输出接口取得。
- Pass 不能把图句柄持久化后跨帧直接复用。

### 4.2 Resource Node

`TextureNode` 和 `BufferNode` 保存：

- 图资源描述。
- 当前物理句柄。
- 当前版本最后 Producer。
- 本帧状态和版本。
- 是否为图外输出或 Extraction。

### 4.3 Pass Node

`PassNode` 保存：

- 名称、队列和 Flags。
- 延迟执行的 Execute 回调。
- Texture/Buffer 访问声明。
- Render Target 描述。
- 显式依赖和资源推导出的 Producer。
- Culling 状态和外部输出状态。

### 4.4 Persistent 与 Framebuffer 缓存

`RenderGraph` 跨帧保留：

- `m_Persistent`：Persistent Texture。
- `m_PersistentBuffers`：Persistent Buffer。
- `m_FramebufferCache`：按物理附件组合缓存 Framebuffer。
- `m_TexturePool`：Transient/Extracted Texture 物理池。
- `m_BufferPool`：Transient Buffer 物理池。

两个池都由 `RGResourcePool<Traits>` 实现。公共池只负责帧槽、匹配、命中统计和延迟复用；
资源创建、Descriptor 比较、Buffer 可池化限制和显存估算由 Traits 在编译期选择。

`LayoutEquals` 表示“同一个 RHI 对象是否可直接复用”，并不是只比较宽高和格式的窄义
显存布局。比较包含 D3D12 创建标志、共享/虚拟/平铺状态，以及会被 `StateTracker`
读取的 `initialState` 和 `keepInitialState`。调试名和优化清除值不参与匹配。

普通帧槽池只接收独占的提交式资源：

- Texture 拒绝 `isVirtual`、`isTiled` 和非 `None` 的 `sharedResourceFlags`。
- Buffer 拒绝 `isVolatile`、CPU 可见、`isVirtual` 和非 `None` 的 `sharedResourceFlags`。

这些资源分别需要外部物理内存绑定、Tile 映射、CPU 映射或共享句柄生命周期，不能由普通
Transient 池在下一帧静默转交给不相关 Pass。

物理资源常驻字节数由资源的 MemoryRequirements 获取。D3D12 后端通过
`ID3D12Device::GetResourceAllocationInfo()` 返回实际分配大小，包含格式 plane、mip、
array、MSAA 和后端对齐，而不是手写逻辑内容大小。

`NewFrame` 会清理本帧节点、Pass、访问、编译结果和输出句柄，但不会清空上述物理缓存。

## 5. 资源分类

| Kind | 物理所有权 | 典型用途 |
|---|---|---|
| `Imported` | 调用方 | 噪声图、已有外部资源、旧管线纹理 |
| `Transient` | RenderGraph | Depth、Normal、SSAO、ShadowMap 等帧内资源 |
| `Persistent` | RenderGraph | TAA History、Light Buffer、TileInfo |
| `Extracted` | RenderGraph | 最终颜色或图外要使用的图内资源 |

`Extracted Texture` 当前也通过 Texture Pool 获取物理对象。调用方通过
`FrameGraphOutput` 或 `QueueTextureExtraction` 取得引用后，引用会保持到当前帧
Present 完成。

Transient Buffer 通过 `RGBufferPool` 复用。CPU 可见或 `isVolatile` 的 Buffer 不进入池。
Extracted Buffer 当前直接创建，避免被普通 Transient 池过早复用。

## 6. 访问模型

```cpp
Read()
Write()
ReadWrite()
Copy()
Resolve()
SetRenderTargets()
```

访问声明用于：

1. 计算 Producer/Consumer 依赖。
2. 判断首次读取是否有生产者。
3. 反向剔除无用 Pass。
4. 生成 Pass 边界 Texture Transition。
5. 计算跨队列状态转换。

### 6.1 Render Target

`SetRenderTargets` 会自动登记颜色和深度附件访问。

- 普通 RT：颜色声明为 Write。
- `load=true`：颜色声明为 ReadWrite，表示需要保留旧内容。
- `depthReadOnly=true`：深度声明为 Read，状态通常为 `DepthRead`。
- 混合、透明和叠加必须使用 `load=true`。

示例：

```cpp
RGRenderTargetInfo targets{};
targets.AddColor(
    RGRenderTargetBinding{}
        .SetTexture(color)
        .SetLoad(true));
targets.SetDepth(depth, AllSubresources, true);
builder.SetRenderTargets(targets);
```

### 6.2 同 Pass 多状态

同一 Pass 的多个只读状态会按位合并。例如 MotionVector 全屏阶段需要：

```cpp
DepthRead | ShaderResource
```

如果有写访问，图边界状态取写状态。Pass 内部更细的顺序仍由 D3D12 State Tracker
处理，但这类设计应尽量避免；MotionVector 已拆成 SRV 和 DSV 两个图节点。

## 7. 帧生命周期

### 7.1 典型调用

```cpp
FrameContext frame{};
frame.camera = &renderer.GetCamera();
frame.frameIndex = renderer.GetFrameIndex();
frame.framesInFlight = renderer.GetBackBufferCount();
frame.viewportWidth = width;
frame.viewportHeight = height;

RenderGraph graph{};
graph.NewFrame(device, frame);

// 1. 可选：先声明最终输出，供 Pass::Setup 查询
auto finalColor = graph.CreateTexture(finalColorDesc);
graph.SetFinalOutput(finalColor);

// 2. 按逻辑顺序注册 Pass
graph.AddPass(passA);
graph.AddPass(passB);

// 3. 编译
graph.Compile();

// 4. 分配、录制、提交和导出
FrameGraphOutput output = graph.Execute(renderer);
```

如果某个 Pass 在 `Setup` 中调用 `builder.GetFinalOutput()`，必须在注册该 Pass 之前调用
`graph.SetFinalOutput()`。

### 7.2 NewFrame

`NewFrame` 执行：

- 保存 `IDevice` 和 `FrameContext`。
- 清空 Blackboard。
- 清空本帧 Pass/Texture/Buffer/Extraction/FinalOutput。
- `clear()` 编译结果容器并保留容量。
- 推进 Texture/Buffer Pool 到当前 frame slot。

不会清空：

- Persistent Texture/Buffer。
- Texture/Buffer 物理池。
- Framebuffer 缓存。

### 7.3 AddPass

`AddPass` 会立即调用 Pass 的 `Setup`，收集本帧声明。

```cpp
graph.AddPass(pass);
```

因此：

- Pass 对象本身可以在管线构造期长期存在。
- 每帧 `Setup` 必须重新写入本帧句柄。
- `Setup` 中不能访问物理资源，只能通过 Builder 声明。

## 8. Compile 实现

`RenderGraph::Compile` 按顺序执行：

```text
BuildDependenciesAndCull()
  -> BuildBatchPlan()
  -> BuildBarrierPlan()
```

### 8.1 依赖与剔除

编译按注册顺序遍历 Pass：

- 读取资源：把当前 Producer 加入 `pass.producers`。
- 写入资源：更新资源 Producer，并增加资源版本。
- 显式依赖：直接加入 `pass.producers`。

剔除根包括：

- `NeverCull`。
- `SideEffect`。
- `ExternalOutput`。
- 写 Imported/Extracted 资源的 Pass。
- 写图外输出资源的 Pass。
- 当前 `FrameGraphOutput` 的生产者。
- `QueueTextureExtraction` 的生产者。

从所有根反向遍历 Producer，无法到达的 Pass 标记为 Culled。

这支持：

- Read-After-Write。
- Write-After-Read。
- Write-After-Write 覆盖。
- 中间资源消费。
- 无消费者的死 Pass 剔除。

### 8.2 Command Batch

编译器保持注册顺序，只合并连续同队列 Pass：

```text
Graphics Pass A
Graphics Pass B
Compute Pass C
Compute Pass D
Graphics Pass E

=> Batch0(Graphics: A,B)
=> Batch1(Compute: C,D)
=> Batch2(Graphics: E)
```

不会自动拓扑重排。Pass 注册顺序必须满足逻辑依赖。

### 8.3 Barrier Plan

当前 Barrier Plan 只处理 Texture：

- Imported/Persistent 从声明初始状态开始。
- Transient 从 Common 开始。
- Pass 内多个只读状态按位合并。
- 存在写访问时取写状态作为 Pass 边界状态。
- Pass 前生成 Prologue Transition。
- 资源下一次访问跨队列时，在当前 Pass 后生成到 Common 的 Epilogue Transition。
- 无后续访问时转换到 Extraction/Persistent/Common 等最终状态。

Buffer 依赖由图计算，但 Buffer 的具体状态转换仍主要由 D3D12 State Tracker 处理。

## 9. Execute 实现

`RenderGraph::Execute` 执行：

1. 资源分配。
2. 按 Batch 创建 CommandList。
3. 应用 Pass Prologue Transition。
4. 获取或创建 Framebuffer。
5. 调用 Pass `Execute`。
6. 应用 Pass Epilogue Transition。
7. Close 并提交 CommandList。
8. 队列切换时等待上一批 fence。
9. 如果最后是 Compute，插入 Compute→Graphics 收尾等待。
10. 写回 Extraction。
11. 生成 `FrameGraphOutput`。
12. 触发 Device 延迟回收。

### 9.1 资源分配

- Persistent Texture/Buffer：查持久表，描述变化时重建。
- Transient Texture：通过 `RGTexturePool` 获取。
- Extracted Texture：当前也通过 Texture Pool 获取。
- Transient Buffer：通过 `RGBufferPool` 获取。
- Imported：直接使用调用方句柄。
- Extracted Buffer：直接创建。

未被存活 Pass 使用的 Buffer 不会分配。

### 9.2 Framebuffer

Framebuffer 由 `SetRenderTargets` 的物理附件组合生成：

- 颜色附件顺序、格式、子资源。
- 深度附件、格式和只读状态。
- Shading Rate 附件预留。

相同组合复用缓存 Framebuffer。

## 10. Pass 接口

### 10.1 Lambda Pass

RenderGraph 的 Pass API 只接受 Setup 和 Execute 回调：

```cpp
struct MyPassData
{
    RGTextureHandle input{};
    RGTextureHandle output{};
};

auto data = std::make_shared<MyPassData>();
data->input = input;
graph.AddPass(
    "MyPass",
    CommandQueueType::Graphics,
    RGPassFlags::None,
    [data](RenderGraphBuilder& builder) {
        data->output = builder.CreateTexture({
            desc,
            "MyPass.Output",
            RGResourceKind::Transient,
            ResourceStates::RenderTarget,
            ResourceStates::Unknown
        });
        builder.Read(data->input, ResourceStates::ShaderResource);
        builder.Write(data->output, ResourceStates::RenderTarget);
    },
    [data](RenderGraphContext& context) {
        ICommandList& commandList = context.GetCommandList();
        TextureHandle inputTexture = context.GetTexture(data->input);
        TextureHandle outputTexture = context.GetTexture(data->output);

        // 只在这里录制命令，不 Open/Close/Submit CommandList。
    });
```

Execute lambda 会延迟到 `RenderGraph::Execute`，捕获对象必须至少存活到图执行完成。
简单 lambda 用共享 PassData 在 Setup 与 Execute 之间传递句柄；管线级复杂 Pass 通常捕获
长期存在的普通 Pass 对象，而不是捕获局部栈变量。

### 10.2 Builder 职责与提交流程

`RenderGraphBuilder` 是 Pass 作用域声明构建器，不是只转发 `passIndex` 的接口壳。

`Setup` 期间：

- Builder 持有当前 Pass 的 `RGPassDeclaration`。
- `Read/Write`、Render Target、显式依赖、外部输出、Extraction 和 `NeverCull` 都先写入
  Builder 的临时声明。
- Builder 对资源句柄、当前 Pass 索引和重复依赖做局部校验。
- `RenderGraph` 只登记全局 Texture/Buffer 节点，不直接编辑当前 Pass 的访问列表。

`AddPass` 在 `Setup` 返回后调用 Builder 的内部 `Finalize()`，把完整声明一次性移动到
`PassNode::declaration`。Builder 随后不能再次提交。

```text
RenderGraph::AddPass
  -> 创建 PassNode
  -> 创建 RenderGraphBuilder
  -> Setup 回调(builder)
  -> builder.Finalize()
  -> RenderGraph::CommitPassDeclaration(passIndex, declaration)
```

声明阶段数据和编译派生数据分离：

- `PassNode::declaration` 保存用户声明的访问、依赖、标志和输出请求。
- `PassNode::producers`、`PassNode::culled`、`PassNode::externalOutput` 属于编译派生状态。
- 编译可以重复清理派生状态，但不能清除 Builder 已提交的原始声明。

### 10.3 复杂 Pass 类

RenderGraph 不再要求 Pass 继承任何基类。Forward/Deferred 将复杂 Pass 保留为普通类：

```cpp
class MyPass
{
public:
    void Setup(RenderGraphBuilder& builder);
    void ExecutePass(RenderGraphContext& context);
    CommandQueueType GetQueueType() const noexcept;
    void OnResize(GraphicsRenderer&, uint32_t, uint32_t);
};
```

管线注册时使用 lambda 把普通类适配为图 Pass。`IRenderPass` 和 `IRenderGraphPass` 已删除。

`OnResize` 只能处理尺寸相关 CPU 缓存、PSO 和长期资源，不应创建帧图资源。

### 10.4 RGPassFlags

`RGPassFlags` 用位标志声明 Pass 是否必须作为剔除根保留。它不是队列类型、资源状态或
执行顺序参数，也不会改变依赖建立和 Barrier 生成。

| 标志 | 位值 | 含义 | 当前实现行为 |
|---|---:|---|---|
| `None` | `0` | 没有显式剔除根声明 | Pass 只有在资源依赖能够从其他根到达时才存活 |
| `NeverCull` | `1 << 0` | 无条件禁止编译期剔除该 Pass | 把 Pass 标记为根，并反向保留其所有 Producer |
| `ExternalOutput` | `1 << 1` | Pass 被声明为图外输出根 | 把 Pass 标记为根，并反向保留其所有 Producer |
| `SideEffect` | `1 << 2` | Pass 存在无法由普通 Texture/Buffer 读写表达的副作用 | 当前与 `NeverCull` 一样作为根处理 |

这些标志可以按位组合：

```cpp
graph.AddPass(
    "MySideEffectPass",
    CommandQueueType::Graphics,
    RGPassFlags::NeverCull | RGPassFlags::SideEffect,
    setupLambda,
    executeLambda);
```

#### None

`None` 是默认值，表示 Pass 没有额外声明为剔除根。

这不等于 Pass 一定不执行。例如一个普通写 Color 的 Pass 没有设置任何标志，但 Color 最终
通过 `SetFinalOutput` 或 `QueueTextureExtraction` 导出时，该 Pass 仍会被反向遍历保留。

#### NeverCull

`NeverCull` 表示“不允许 Culling 删除这个 Pass”。编译器会把 Pass 本身作为根，并保留它依赖
的所有上游 Producer。

适用于：

- Pass 修改图外状态，但该副作用无法由图资源访问表达。
- 调试、统计或诊断 Pass 必须无条件执行。
- 当前 Forward/Deferred 中没有普通消费关系、但必须产生结果的 Pass。

`NeverCull` 只影响剔除，不会取消资源声明、依赖关系或 Barrier。Pass 如果有资源访问，仍必须
在 `Setup` 中完整声明。

图原生 Pass 可以在 `Setup` 中调用：

```cpp
builder.NeverCull();
```

该调用会向 Pass 节点追加 `NeverCull` 位，并把 Pass 标记为已有声明。一个没有任何读写声明、
但仍必须执行的 Pass 需要使用这个入口，否则 `AddPass` 会因缺少声明而断言失败。

#### ExternalOutput

`ExternalOutput` 表示这个 Pass 本身是图外输出根。编译器会把 Pass 及其 Producer 保留下来，
但该标志不会自动执行资源导出，也不会自动修改最终资源状态。

具体的图外输出仍应优先使用以下接口：

- `RenderGraph::SetFinalOutput`：设置最终 Color 输出。
- `RenderGraphBuilder::QueueTextureExtraction`：把图内 Texture 导出给图外持有者。
- `RenderGraphBuilder::MarkExternalOutput`：显式把某个 Texture 标记为外部输出根。

这些接口会根据实际资源 Producer 建立根。`ExternalOutput` 标志主要适合图原生 Pass 在自身
执行契约中明确表示输出根的场景。只设置标志、不执行导出时，Pass 会存活，但资源不会自动
离开 RenderGraph。

#### SideEffect

`SideEffect` 表示 Pass 对图外或 GPU 全局状态产生了普通资源读写无法完整表达的副作用。
当前 Culling 实现把它和 `NeverCull` 完全等同：两者都会把 Pass 标记为根。

保留两个标志的目的是区分原因：

- `NeverCull`：强调“不要剔除这个 Pass”。
- `SideEffect`：强调“为什么不能剔除”，即 Pass 存在图外副作用。

如果副作用还会被其他 Pass 观察，仍然必须使用资源访问或显式依赖建立顺序关系。
`SideEffect` 只保证 Pass 存活，不会推导不存在的 Producer/Consumer 依赖。

Flags 直接作为 `AddPass` 参数传入。复杂 Pass 类如果没有固定 Flags，也可以在 Setup 中
调用 `builder.NeverCull()` 动态追加 `NeverCull`。

#### 使用原则

- 普通生产 Pass 使用 `None`，让输出和依赖决定是否存活。
- 有真实图外输出时优先使用 `SetFinalOutput`、`QueueTextureExtraction` 或
  `MarkExternalOutput`。
- 无资源输出但必须执行时使用 `builder.NeverCull()`。
- 有固定图外副作用时在 `AddPass` 的 Flags 参数中传入 `SideEffect`，并且完整声明已知依赖。
- 不要用这些标志替代资源读写声明、显式依赖或队列切换。

## 11. 生产 Pass 与消费 Pass

推荐做法是生产 Pass 暴露类型化句柄：

```cpp
class ISceneGeometryProvider
{
public:
    virtual RGTextureHandle GetDepthHandle() const noexcept = 0;
    virtual RGTextureHandle GetNormalHandle() const noexcept = 0;
};
```

消费 Pass 构造期依赖生产 Pass：

```cpp
SSAOPass(
    GraphicsRenderer& renderer,
    const ISceneGeometryProvider& geometry);
```

Setup 中取得当前帧输出：

```cpp
m_Depth = m_Geometry.GetDepthHandle();
m_Normal = m_Geometry.GetNormalHandle();
builder.Read(m_Depth, ResourceStates::Common);
builder.Read(m_Normal, ResourceStates::Common);
```

不要把整帧资源重新集中到 `FrameGraphResources` 或 Blackboard。资源应沿 Pass 依赖链传递。

## 12. 资源使用方式

### 12.1 创建 Transient Texture

```cpp
auto handle = builder.CreateTexture({
    TextureDesc()
        .SetWidth(width)
        .SetHeight(height)
        .SetFormat(Format::RGBA16_FLOAT)
        .SetIsRenderTarget(true)
        .SetInitialState(ResourceStates::RenderTarget),
    "Pass.Output",
    RGResourceKind::Transient,
    ResourceStates::RenderTarget,
    ResourceStates::Unknown
});
```

### 12.2 Import 外部资源

```cpp
auto handle = builder.ImportTexture(
    texture,
    "External.Texture",
    ResourceStates::Common,
    ResourceStates::Common);
```

### 12.3 Persistent 资源

```cpp
auto history = builder.GetPersistentTexture(
    "TAA.History0",
    TextureDesc(colorDesc).SetInitialState(ResourceStates::Common));
```

名称必须是跨帧稳定 key。描述变化时图会重建物理资源。

### 12.4 Buffer

```cpp
auto buffer = builder.CreateBuffer({
    BufferDesc()
        .SetByteSize(byteSize)
        .SetStructStride(stride)
        .SetCanHaveUAVs(true),
    "Pass.Buffer",
    RGResourceKind::Transient,
    ResourceStates::Common,
    ResourceStates::Unknown
});
```

### 12.5 最终输出

```cpp
auto finalColor = graph.CreateTexture({
    colorDesc,
    "Frame.Color",
    RGResourceKind::Extracted,
    ResourceStates::RenderTarget,
    ResourceStates::Common
});
graph.SetFinalOutput(finalColor);
```

Renderer 在 UI 和 Present 阶段使用：

```cpp
const FrameGraphOutput& output = renderer.GetFrameGraphOutput();
ITexture* color = output.finalColorPhysical;
```

## 13. 物理资源与缓存规则

### 13.1 图内资源访问

图内资源在 Pass `Execute` 中只能通过以下接口解析：

```cpp
context.GetTexture(handle)
context.GetBuffer(handle)
context.GetFramebuffer()
```

`GetTexture/GetBuffer` 会检查该句柄是否在同一个 Pass 的 `Setup` 中声明。

`RenderGraph::GetPhysicalTexture/GetPhysicalBuffer` 主要供图外、测试和调试使用，不应成为
普通 Pass 的取值路径。

场景级 Mesh/Material Buffer、Sampler 和 Bindless 表属于图外长期资源，目前仍由
`RenderResource` 直接提供。

### 13.2 多帧资源缓存

交换链默认多帧并行，Transient 资源按 frame slot 轮换。Pass 中的物理资源缓存必须使用
完整资源组合作为 key：

```cpp
struct BindingCacheEntry
{
    ITexture* color;
    ITexture* depth;
    ITexture* shadow;
    BindingSetHandle bindingSet;
};
```

不能只保存：

```cpp
ITexture* m_CachedColor;
```

否则会在 frame slot 轮换时每帧重建 BindingSet。

同样规则适用于 Framebuffer、PSO 的代表性 Framebuffer 和 Shadow 输出。

### 13.3 Persistent 和 Imported

- Persistent 由 RenderGraph 跨帧持有。
- Imported 的所有权仍在调用方。
- Imported 资源写操作是剔除根。
- Persistent 资源描述变化时按布局字段判断是否重建。

## 14. 当前 Forward/Deferred 拓扑

### 14.1 Forward

```text
Geometry(G)
MotionVector Fullscreen(G)
MotionVector Objects(G)
LightCull(G)
Shadows(G)
SSAO(C)
Lighting(C)
Lit Opaque(G)
Skybox(G)
Lit Transparent(G)
TAA(G)
PostEffect(G, 内部 Dispatch)
```

实际 Command Batch：

```text
Batch 0 Graphics
Batch 1 Compute
Batch 2 Graphics
```

### 14.2 Deferred

```text
GBuffer(G)
MotionVector Fullscreen(G)
MotionVector Objects(G)
LightCull(G)
Shadows(G)
SSAO(C)
Lighting(C)
DeferredLighting(G)
Skybox(G)
Lit Transparent(G)
TAA(G)
PostEffect(G, 内部 Dispatch)
```

Deferred 和 Forward 共享 MotionVector、SSAO、LightCull、Shadows、Lighting、TAA 和
PostEffect。

## 15. 调试与统计

### 15.1 图 Dump

PowerShell：

```powershell
$env:DSM_RG_DUMP='1'
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json --smoke-frames 2
Remove-Item Env:DSM_RG_DUMP
```

输出包括：

- Pass 存活和剔除。
- Command Batch 数。
- Texture Transition 数。
- 资源生命周期。
- Prologue/Epilogue Barrier Plan。
- Texture/Buffer Pool 统计可进一步通过 API 获取。

### 15.2 Profiling

当前 Runtime Host CLI 不提供 CPU trace 开关；Profiling 输出约定仍为：

输出位于：

```text
Projects/PBR/Saved/Profiling/PBR.json
```

性能对比不要和默认模式混用。

### 15.3 运行统计

```cpp
graph.GetCompileStats()
graph.GetTexturePoolStats()
graph.GetBufferPoolStats()
graph.GetAlivePassCount()
graph.GetCulledPassNames()
graph.GetLastCrossQueueWaitCount()
```

## 16. 测试

编译/无 GPU 测试：

```powershell
cmake --build build/cmake/engine --config Debug --target RenderGraphCompilerTests
.\build\verification\render-graph\Debug\RenderGraphCompilerTests.exe
```

覆盖：

- 死 Pass 剔除。
- RAW 依赖。
- 覆盖写剔除。
- Render Target 自动写。
- `load=true` 保留生产者。
- Imported Buffer 根。
- 多只读状态合并。
- Extraction/FinalOutput 根。
- Builder 无资源 `NeverCull` 声明。
- Builder `MarkExternalOutput` 剔除根。

GPU 测试：

```powershell
cmake --build build/cmake/engine --config Debug --target RenderGraphTests
.\build\verification\render-graph\Debug\RenderGraphTests.exe
```

覆盖：

- 物理资源分配。
- Framebuffer。
- Barrier。
- 图输出读回。
- Graphics/Compute 跨队列等待。
- Transient Buffer 池命中。
- Debug Layer 零错误。

TAA：

```powershell
cmake --build build/cmake/engine --config Debug --target TemporalAATests
.\build\verification\temporal-aa\Debug\TemporalAATests.exe
```

真实管线：

```powershell
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json --smoke-frames 25 --debug-layer
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json --deferred --smoke-frames 25 --debug-layer
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json --smoke-frames 300
```

## 17. 使用约束与反模式

禁止：

- Pass 内 Open/Close/Submit 帧内 CommandList。
- Pass 通过 `RenderResource::GetCommonTexture` 获取帧资源。
- 将所有帧资源句柄集中到一个“FrameGraphResources”。
- 把 Blackboard 当作全帧资源表。
- Setup 中访问物理 RHI 资源。
- Execute 中解析未在 Setup 声明的资源。
- 长期保存 Graph 创建资源的物理句柄。
- 只缓存一份 BindingSet 却面对多帧物理资源轮换。
- 使用 `load=false` 的纯 Write 声明透明或混合 Render Target。
- 在同一个 Pass 内频繁混用同一纹理的 SRV/UAV/DSV，而不显式处理状态。

推荐：

- 生产 Pass 创建并暴露类型化输出。
- 消费 Pass 构造函数显式依赖生产 Pass。
- Render Target 使用 `SetRenderTargets`。
- 最终颜色使用 `Extracted` + `SetFinalOutput`。
- 图外中间资源使用 `QueueTextureExtraction`。
- 有副作用的 Pass 使用 `NeverCull` 或 `SideEffect`。
- 多帧物理资源绑定使用物理组合缓存。
- Resize 时调用 `ResetResourcePools` 和 Pass `OnResize`。

## 18. 当前限制

当前实现不是完整 UE RDG，主要缺口：

1. Barrier 仍以整 Texture 为主，没有子资源 Barrier 编译。
2. Buffer 尚未生成图级 Barrier Plan。
3. 注册顺序仍是执行时间线，没有自动拓扑排序。
4. 没有并行 Setup、并行录制和 Async Compute Fork/Join。
5. 没有 placed resource alias。
6. 没有 D3D12 Render Pass 自动合并。
7. SSAO/PostEffect 内部仍存在单 Pass 多阶段录制。
8. BindingSet 缓存目前依赖 Resize 清理，长期动态拓扑需要代际或 LRU。
9. 场景级 Mesh/Material Buffer 尚未作为 Imported Resource 进入图。

这些限制不会阻止当前 Forward/Deferred 使用 RenderGraph，但在扩展大型渲染管线时应优先补齐
子资源 Barrier、Buffer Barrier 和更明确的资源视图。

## 19. 源码阅读顺序

1. `RenderGraphTypes.h`
2. `RenderGraph.h`
3. `RenderGraphBuilder.h`
4. `RenderGraphContext.h`
5. `RenderGraph.cpp::NewFrame`
6. `RenderGraph.cpp::BuildDependenciesAndCull`
7. `RenderGraph.cpp::BuildBatchPlan`
8. `RenderGraph.cpp::BuildBarrierPlan`
9. `RenderGraph.cpp::AllocateResources`
10. `RenderGraph.cpp::Execute`
11. `RGResourcePool.h` / `RGResourcePoolTraits.h`
12. `RenderPipelineBase.h`
13. `ForwardRenderPipeline.h` / `DeferredRenderPipeline.h`
14. `Engine/Tests/Unit/RenderGraph/`

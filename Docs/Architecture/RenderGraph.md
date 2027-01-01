# DSMEngine RenderGraph 架构与使用指南

状态：当前实现说明，以 `Engine/Source/Runtime/RenderCore/Public/RenderGraph/` 和
`Engine/Source/Runtime/RenderCore/Private/RenderGraph/RenderGraph.cpp` 为准。RenderGraph 的历次设计取舍保存在
`Docs/ExecPlans/`，那些是迭代记录，本文只描述当前源码事实。

## 1. 文档目标

本文说明当前 DSMEngine RenderGraph 的实际构成、运行流程、资源所有权、Pass 编写方式和
Forward/Deferred 接入方式。文档以当前源码为准，不描述尚未实现的 UE RDG 高级能力。

适用读者：

- 新增或修改渲染 Pass 的开发者。
- 修改 Forward/Deferred 管线编排的开发者。
- 排查资源生命周期、Barrier、Command Batch 或跨队列问题的开发者。
- 需要理解 RenderGraph 与 `RenderResource` 边界的人。

## 2. 设计不变量

当前实现遵循以下规则：

1. `RenderGraph` 是帧内 Texture/Buffer 资源和最终输出的唯一所有者。
2. Pass 只保存图句柄，不长期保存图内物理 RHI 指针。
3. Pass 在 `Setup` 中声明资源创建、读写和 Render Target。
4. Pass 在 `Execute` 中只能通过 `RenderGraphContext` 获取物理资源。
5. 连续同队列 Pass 合并为一个 Command Batch。
6. Command List 的 Open/Close/Execute 只能由 RenderGraph 执行阶段完成。
7. 最终颜色必须通过 `FrameGraphOutput` 交给 Renderer/UI。
8. Blackboard 只保存图作用域共享上下文，不作为整帧资源表。
9. Transient 物理 Texture/Buffer 按 `frames-in-flight` 分槽缓存。
10. Framebuffer/BindingSet 缓存必须按物理资源组合建立，不能只缓存上一帧。

## 3. 模块组成

源码目录：

```text
Engine/Source/Runtime/RenderCore/
  Public/FrameContext.h
  Public/RenderGraph/
    RenderGraph.h
    RenderGraphTypes.h
    RenderGraphBuilder.h
    RenderGraphContext.h
    RenderGraphPass.h
    RenderGraphBlackboard.h
    RGResourcePool.h
    RGResourcePoolTraits.h
  Private/RenderGraph/
    RenderGraph.cpp
```

| 类型 | 职责 |
|---|---|
| `RenderGraph` | 图生命周期、资源登记、Pass 注册、Compile、Execute、最终输出 |
| `RenderGraphTypes` | 句柄、访问描述、资源类型、RT 描述、Pass 声明、生命周期/转换/批次、编译结果和 `FrameGraphOutput` |
| `RenderGraphBuilder` | Setup 阶段创建/导入资源、声明读写、RT、显式依赖、外部输出和 Extraction |
| `RenderGraphContext` | Execute 阶段获取 CommandList、帧数据、Blackboard、Framebuffer 和物理资源 |
| `RGPassSetupFunction` | Setup 阶段的资源声明回调 `std::function<void(RenderGraphBuilder&)>` |
| `RGPassExecuteFunction` | Execute 阶段的延迟命令录制回调 `std::function<void(RenderGraphContext&)>` |
| `RenderGraphBlackboard` | 图作用域类型化共享数据（`Create`/`Get`/`GetChecked`/`Contains`/`Clear`） |
| `RGResourcePool<Traits>` | 通用 frames-in-flight 帧槽池实现 |
| `RGResourcePoolTraits` | `RGTexturePoolTraits`/`RGBufferPoolTraits`：创建、匹配、可池化与字节估算策略 |
| `RGTexturePool` / `RGBufferPool` | 在 Traits 头中定义的 `RGResourcePool<...>` 类型别名，保持调用方稳定 |
| `FrameContext` | 每帧渲染输入：`deltaTime`、`frameIndex`、`framesInFlight`、渲染/输出尺寸、`upscalerMode`、`historyReset` |

管线层（`Engine/Source/Runtime/Render/Public/Renderer/`）：

- `RenderPipelineBase`：公共帧循环、`DeclareFrameOutput`（声明 Scene/Temporal/Final 三个图输出）和 `AddPass<T>` 适配。
- `ForwardRenderPipeline`：Forward Pass 拓扑。
- `DeferredRenderPipeline`：Deferred Pass 拓扑。
- `RenderPassInterfaces.h`：`ISceneGeometryProvider`（深度/法线句柄）与 `IMotionVectorProvider`（运动向量句柄）。

## 4. 图对象模型

### 4.1 Handle

```cpp
RGTextureHandle
RGBufferHandle
RGPassHandle
```

三个句柄都只包装 `uint32_t id`，`UINT32_MAX` 表示无效（`Valid()` 为 false，另有
`RGInvalidTextureHandle`、`RGInvalidBufferHandle`、`RGInvalidPassHandle` 常量），不包含物理 RHI 指针。

约束：

- 只在当前 `RenderGraph::NewFrame` 到下一次 `NewFrame` 之间有效。
- 必须通过 Builder 创建/导入，或从生产 Pass 的输出接口取得。
- Pass 不能把图句柄持久化后跨帧直接复用。

### 4.2 Resource Node

`TextureNode` 保存：

- 图资源描述 `RGTextureResourceDesc`（`desc`、`name`、`kind`、`initialState`、`finalState`）。
- 当前物理句柄 `physical`。
- 当前版本最后 Producer（`producer`，-1 表示无）。
- 是否为外部输出（`externalOutput`）以及 `QueueTextureExtraction` 关联的输出指针和最终状态。

`BufferNode` 保存 `RGBufferResourceDesc`、物理句柄、当前 Producer 和 `externalOutput`。

### 4.3 Pass Node

`PassNode` 保存：

- 名称、队列和 `RGPassDeclaration declaration`（Flags、Texture/Buffer 访问、Render Target、显式依赖、
  外部输出 Texture、Extraction、`hasDeclaration`、`externalOutput`）。
- 延迟执行的 `execute` 回调。
- 编译派生状态：`producers`（上游 Pass 索引）、`culled`、`externalOutput`。

### 4.4 Persistent 与 Framebuffer 缓存

`RenderGraph` 跨帧保留：

- `m_Persistent`：Persistent Texture 表（按名称）。
- `m_PersistentBuffers`：Persistent Buffer 表（按名称）。
- `m_FramebufferCache`：按 `FramebufferDesc` 缓存 Framebuffer。
- `m_TexturePool`：Transient/Extracted Texture 物理池。
- `m_BufferPool`：Transient Buffer 物理池。

两个池都由 `RGResourcePool<Traits>` 实现。公共池只负责帧槽、匹配、命中统计和延迟复用；
资源创建、Descriptor 比较、Buffer 可池化限制和显存估算由 Traits 在编译期选择。

`LayoutEquals` 表示“同一个 RHI 对象是否可直接复用”，并不是只比较宽高和格式的窄义
显存布局。比较包含 D3D12 创建标志、共享/虚拟/平铺状态，以及会被 `StateTracker`
读取的 `initialState` 和 `keepInitialState`。调试名和优化清除值不参与匹配。

普通帧槽池只接收独占的提交式资源：

- Texture 拒绝 `isVirtual`、`isTiled` 和非 `None` 的 `sharedResourceFlags`。
- Buffer 拒绝 `isVolatile`、CPU 可见（`cpuAccess != CpuAccessMode::None`）、`isVirtual` 和非 `None` 的
  `sharedResourceFlags`。

这些资源分别需要外部物理内存绑定、Tile 映射、CPU 映射或共享句柄生命周期，不能由普通
Transient 池在下一帧静默转交给不相关 Pass。

物理资源常驻字节数由资源的 MemoryRequirements 获取（`IDevice::GetTextureMemoryRequirements` /
`GetBufferMemoryRequirements`）。D3D12 后端通过 `ID3D12Device::GetResourceAllocationInfo()` 返回实际分配
大小，包含格式 plane、mip、array、MSAA 和后端对齐，而不是手写逻辑内容大小。

`NewFrame` 会清理本帧节点、Pass、命名纹理表、Blackboard、Extraction、最终输出句柄 `m_FinalOutput`
和编译结果（`clear()` 保留容量），重置等待计数并推进两个资源池到当前 frame slot；不会清空上述物理缓存、
Persistent 表或 Framebuffer 缓存。Scene/Temporal 输出句柄不复位，由管线每帧通过 `SetSceneOutput`/
`SetTemporalOutput` 重新声明覆盖。

## 5. 资源分类

| Kind | 物理所有权 | 典型用途 |
|---|---|---|
| `Imported` | 调用方 | 噪声图、已有外部资源（如 Skybox 引擎纹理） |
| `Transient` | RenderGraph | Depth、Normal、SSAO、ShadowMap 等帧内资源 |
| `Persistent` | RenderGraph | TAA History（`TAA.History0/1`）以及 LightCull/Lighting/Shadows/SSAO 的跨帧常量与数据 Buffer |
| `Extracted` | RenderGraph | 最终颜色或图外要使用的图内资源 |

`Extracted Texture` 当前也通过 Texture Pool 获取物理对象，分配时初始状态重置为 `Common`。调用方通过
`FrameGraphOutput` 或 `QueueTextureExtraction` 取得引用后，引用会保持到当前帧 Present 完成。

Transient Buffer 通过 `RGBufferPool` 复用。CPU 可见或 `isVolatile` 的 Buffer 不进入池。
Extracted Buffer 当前直接创建，避免被普通 Transient 池过早复用。Persistent Buffer 与 Persistent Texture
一样存入跨帧持久表，描述不匹配（`LayoutEquals`）时重建。

## 6. 访问模型

```cpp
Read()
Write()
ReadWrite()
Copy()
Resolve()
SetRenderTargets()
AddDependency()
MarkExternalOutput()
QueueTextureExtraction()
NeverCull()
```

Texture 访问可携带 `TextureSubresourceSet`（默认 `AllSubresources`），Buffer 访问只带状态。访问声明用于：

1. 计算 Producer/Consumer 依赖。
2. 判断首次读取是否有生产者。
3. 反向剔除无用 Pass。
4. 生成 Pass 边界 Texture Transition。
5. 计算跨队列状态转换。

### 6.1 Render Target

`SetRenderTargets` 会自动登记颜色和深度附件访问：

- 颜色附件：`readOnly=true` 声明为 `Read`；`load=true` 声明为 `ReadWrite`（保留旧内容）；否则为 `Write`，
  状态统一为 `ResourceStates::RenderTarget`。
- 深度附件：`depthReadOnly=true` 声明为 `Read`（状态 `DepthRead`）；否则为 `Write`（状态 `DepthWrite`）。
- 混合、透明和叠加必须使用 `load=true`；纯 `Write` 会让剔除阶段把上游颜色生产者当成无用 Pass 移除。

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

同一 Pass 的多个只读状态必须能通过 `CanCombineResourceStates` 检查，然后按位合并（否则断言
`同一 Pass 的纹理只读状态无法组合`）。例如 MotionVector 全屏阶段需要：

```cpp
DepthRead | ShaderResource
```

一旦存在写访问，图边界状态取写状态；同一 Pass 内不同写状态会触发
`同一 Pass 的纹理写状态冲突` 断言。Pass 内部更细的读写顺序仍由 D3D12 State Tracker
处理，但这类设计应尽量避免；MotionVector 已拆成 SRV 和只读 DSV 两个图节点。

## 7. 帧生命周期

### 7.1 典型调用

`RenderPipelineBase::Render` 的实际流程如下（`DeclareFrameOutput` 在注册 Pass 之前声明三个帧输出）：

```cpp
FrameContext frame{};
frame.deltaTime = deltaTime;
frame.frameIndex = renderer.GetFrameIndex();
frame.framesInFlight = renderer.GetBackBufferCount();
const RenderExtent renderExtent = renderer.GetRenderExtent();
const RenderExtent outputExtent = renderer.GetOutputExtent();
frame.renderWidth = renderExtent.width;
frame.renderHeight = renderExtent.height;
frame.outputWidth = outputExtent.width;
frame.outputHeight = outputExtent.height;
frame.upscalerMode = renderer.GetUpscalerMode();
frame.historyReset = ...; // 首帧、场景/尺寸/投影变化或显式相机跳变

RenderGraph graph{};
graph.NewFrame(renderer.GetDevice(), frame);

// 1. 声明场景色、时间滤波输出和最终颜色（RenderPipelineBase 负责；此处省略 ClearValue 与调试名）
TextureDesc sceneDesc = TextureDesc()
                            .SetWidth(frame.renderWidth)
                            .SetHeight(frame.renderHeight)
                            .SetFormat(Format::RGBA16_FLOAT)
                            .SetInitialState(ResourceStates::RenderTarget)
                            .SetIsRenderTarget(true);
TextureDesc temporalDesc = TextureDesc()
                               .SetWidth(frame.outputWidth)
                               .SetHeight(frame.outputHeight)
                               .SetFormat(Format::RGBA16_FLOAT)
                               .SetInitialState(ResourceStates::UnorderedAccess)
                               .SetIsRenderTarget(true)
                               .SetIsUAV(true);
TextureDesc colorDesc = TextureDesc()
                            .SetWidth(frame.outputWidth)
                            .SetHeight(frame.outputHeight)
                            .SetFormat(Format::RGBA8_UNORM)
                            .SetInitialState(ResourceStates::RenderTarget)
                            .SetIsRenderTarget(true)
                            .SetIsUAV(true);
RGTextureHandle sceneColor = graph.CreateTexture(
    {sceneDesc, "Frame.SceneColor", RGResourceKind::Transient, ResourceStates::RenderTarget,
     ResourceStates::Unknown});
RGTextureHandle temporalColor = graph.CreateTexture(
    {temporalDesc, "Frame.TemporalColor", RGResourceKind::Transient,
     ResourceStates::UnorderedAccess, ResourceStates::Unknown});
RGTextureHandle finalColor = graph.CreateTexture(
    {colorDesc, "Frame.Color", RGResourceKind::Extracted, ResourceStates::RenderTarget,
     ResourceStates::Common});
graph.SetSceneOutput(sceneColor);
graph.SetTemporalOutput(temporalColor);
graph.SetFinalOutput(finalColor);

// 2. 按逻辑顺序注册 Pass（管线内部通过 RenderPipelineBase::AddPass<T> 完成）
graph.AddPass("PassA", CommandQueueType::Graphics, RGPassFlags::None, setupA, executeA);
graph.AddPass("PassB", CommandQueueType::Graphics, RGPassFlags::None, setupB, executeB);

// 3. 编译
graph.Compile();

// 4. 分配、录制、提交和导出
FrameGraphOutput output = graph.Execute(renderer);
```

如果某个 Pass 在 `Setup` 中调用 `builder.GetSceneOutput()`、`builder.GetTemporalOutput()` 或
`builder.GetFinalOutput()`，必须在注册该 Pass 之前调用对应的
`graph.SetSceneOutput()`、`graph.SetTemporalOutput()`、`graph.SetFinalOutput()`。

### 7.2 NewFrame

`NewFrame` 执行：

- 保存 `IDevice` 与 `FrameContext`。
- 清空 Blackboard、本帧 Pass/Texture/Buffer、命名纹理表、Extraction、最终输出句柄 `m_FinalOutput`
  和 `m_LastWaitCount`。
- 清空编译结果容器并保留容量（`ClearCompiledGraph`），统计归零，`m_Compiled = false`。
- 调用 `m_TexturePool.BeginFrame(frame.frameIndex, frame.framesInFlight)` 与
  `m_BufferPool.BeginFrame(...)` 推进帧槽。

不会清空：

- `m_Persistent` / `m_PersistentBuffers`。
- Texture/Buffer 物理池内的空闲资源。
- Framebuffer 缓存。

### 7.3 AddPass

`AddPass` 有两个重载：

```cpp
void AddPass(std::string name, RGPassSetupFunction setup, RGPassExecuteFunction execute = {});
void AddPass(std::string name, CommandQueueType queue, RGPassFlags flags,
             RGPassSetupFunction setup, RGPassExecuteFunction execute = {});
```

第一个重载等价于 Graphics 队列 + `RGPassFlags::None`。`AddPass` 会立即调用 `Setup`，随后由 Builder 的
`Finalize()` 提交声明；没有任何声明的 Pass 会触发
`RenderGraph: Pass Setup 必须通过 Builder 声明至少一个资源或副作用` 断言。

因此：

- Pass 对象本身可以在管线构造期长期存在，每帧由管线用 lambda 适配成图 Pass。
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

- 显式依赖（`AddDependency`）直接加入 `pass.producers`。
- 读取 Texture/Buffer：把当前 Producer 加入 `pass.producers`；纯读取且当前没有 Producer 的 Transient/
  Extracted 资源会记录 `首次访问 transient texture/buffer 时没有生产者` 错误（Imported/Persistent 允许无生产者）。
- 写入 Texture/Buffer：把资源 Producer 更新为当前 Pass。读取方由此建立 RAW 依赖；后写的 Pass 覆盖
  Producer，旧版本的结果只有在其他仍被需要的路径上才会保留（WAW 覆盖）。代码没有为写操作额外建立
  WAR 依赖边，同队列内的执行顺序由注册顺序决定。

剔除根包括：

- 带 `RGPassFlags::NeverCull`、`SideEffect`、`ExternalOutput` 标志或调用过 `MarkExternalOutput` 的 Pass。
- 写 Imported/Extracted 资源、`SetFinalOutput` 指定的最终输出资源、被 `QueueTextureExtraction` 或
  `MarkExternalOutput` 标记的 Texture 的 Pass。
- 写 Imported/Extracted Buffer 的 Pass。
- `QueueTextureExtraction` 目标资源的当前 Producer。

从所有根反向遍历 Producer，无法到达的 Pass 标记为 Culled。这支持：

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

- Imported/Persistent 从声明的 `initialState` 开始（为 `Unknown` 时按 `Common` 处理）；Transient/Extracted
  从 `Common` 开始。
- Pass 内多个只读状态按位合并；存在写访问时取写状态作为 Pass 边界状态。
- 状态发生变化时在 Pass 前生成 Prologue Transition（记录 `before -> after`，子资源为 `AllSubresources`）。
- 资源下一次被存活 Pass 访问且队列类型不同时，在当前 Pass 后生成到 `Common` 的 Epilogue Transition。
- 没有后续访问时转换到最终状态：Extraction 指定的 `finalState`（缺省 `Common`），否则资源自身的
  `finalState`；仍未指定时非 Imported 资源回到 `Common`，Imported 资源不生成转换。
- 同时记录每个 Texture 的 `firstPass`/`lastPass`/`firstBatch`/`lastBatch` 和整体统计
  （`passCount`、`alivePassCount`、`commandBatchCount`、`textureTransitionCount`）。

Buffer 依赖由图计算，但 Buffer 的具体状态转换仍由 D3D12 State Tracker 处理。

## 9. Execute 实现

`RenderGraph::Execute` 执行（未编译时会先调用 `Compile()`）：

1. 资源分配 `AllocateResources(renderer)`。
2. 逐 Batch 创建 CommandList：若与上一批队列不同且上一批已有 fence，先执行
   `device->QueueWaitForCommandList(batch.queue, previousQueue, lastFence)`，并累加 `m_LastWaitCount`。
3. 为 Batch 创建并 `Open()` 一条 CommandList（调试名 `RenderGraph Batch N`）。
4. 逐 Pass：应用 Prologue Transition；获取或创建 Framebuffer；构造 `RenderGraphContext`；
   `BeginEvent(pass.name)`；调用 `pass.execute(context)`；应用 Epilogue Transition；`EndEvent()`。
5. `Close()` 并 `device->ExecuteCommandList(commandList)` 提交，记录本批 fence。
6. 全部 Batch 结束后，若最后一批不是 Graphics 且 fence 非零，插入 Graphics 队列等待，确保图输出和
   ImGui 回到 Graphics 队列。
7. 写回 Extraction：图执行完成后才把物理句柄写入调用方提供的 `TextureHandle*`。
8. 构造 `FrameGraphOutput`：`finalColor`/`finalColorPhysical` 来自 `SetFinalOutput`；未设置时退回最后一次
   Extraction。`viewportWidth/viewportHeight` 取 `FrameContext` 的 `outputWidth/outputHeight`。
9. 调用 `device->RunGarbageCollection()` 回收达到 fence 的资源。
10. `m_DumpCompileInfo` 开启时输出 Texture/Buffer Pool 统计日志。

### 9.1 资源分配

- Persistent Texture/Buffer：查持久表，描述不满足 `LayoutEquals` 时重建。
- Transient Texture 与 Extracted Texture：通过 `RGTexturePool` 获取（初始状态重置为 `Common`）。
- Transient Buffer：通过 `RGBufferPool` 获取（初始状态重置为 `Common`）。
- Imported：直接使用调用方句柄。
- Extracted Buffer：每次直接 `CreateBuffer`。

未被存活 Pass 访问的 Texture/Buffer 不会分配。

### 9.2 Framebuffer

Framebuffer 由 `SetRenderTargets` 的物理附件组合生成，缓存键 `FramebufferDesc` 包含：

- 颜色附件的顺序、物理纹理、子资源、格式和只读标志。
- 深度附件的物理纹理、子资源、格式和只读状态。
- `shadingRateAttachment` 字段参与比较，但 `RGRenderTargetInfo` 目前不提供对应输入，属于预留。

相同组合复用缓存 Framebuffer；由于键包含物理附件，资源池切换帧槽后会自然命中不同缓存项。
`ResetResourcePools()` 同时清空 Texture/Buffer 池与 Framebuffer 缓存。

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
        const FrameContext& frame = builder.GetFrame();
        const TextureDesc desc = TextureDesc()
                                     .SetWidth(frame.renderWidth)
                                     .SetHeight(frame.renderHeight)
                                     .SetFormat(Format::RGBA16_FLOAT)
                                     .SetIsRenderTarget(true)
                                     .SetIsUAV(true);
        data->output = builder.CreateTexture(
            {desc, "MyPass.Output", RGResourceKind::Transient, ResourceStates::RenderTarget,
             ResourceStates::Unknown});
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
长期存在的普通 Pass 对象，而不是捕获局部栈变量。`graph.AddPass(name, setup, execute)` 是 Graphics 队列 +
`RGPassFlags::None` 的简写。

### 10.2 Builder 职责与提交流程

`RenderGraphBuilder` 是 Pass 作用域声明构建器，不是只转发 `passIndex` 的接口壳。它提供
`GetBlackboard`、`GetFrame`、`GetPassHandle`、`GetSceneOutput`、`GetTemporalOutput`、`GetFinalOutput`、
`GetTextureDesc`，以及资源创建、导入、访问声明、`SetRenderTargets`、`AddDependency`、`MarkExternalOutput`、
`QueueTextureExtraction` 和 `NeverCull`。

`Setup` 期间：

- Builder 持有当前 Pass 的 `RGPassDeclaration`。
- `Read/Write`、Render Target、显式依赖、外部输出、Extraction 和 `NeverCull` 都先写入
  Builder 的 `m_Declaration`，并标记 `hasDeclaration`。
- Builder 对资源句柄有效性、状态合法性和重复依赖做局部校验。
- `RenderGraph` 只登记全局 Texture/Buffer 节点，不直接编辑当前 Pass 的访问列表。

`AddPassImpl` 在 `Setup` 返回后调用 Builder 的 `Finalize()`，把完整声明一次性移动给
`CommitPassDeclaration`（同时把 Extraction 移入 `m_Extractions`）。Builder 随后不能再次提交。

```text
RenderGraph::AddPassImpl
  -> 创建 PassNode
  -> 创建 RenderGraphBuilder
  -> setup 回调(builder)
  -> builder.Finalize()
  -> RenderGraph::CommitPassDeclaration(passIndex, declaration)
  -> 保存 execute 回调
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

`RenderPipelineBase::AddPass<T>` 构造 Pass 对象，用 `typeid(T).name()` 去掉命名空间部分作为 Pass 名，
通过 `requires` 表达式探测 `GetQueueType()`（缺省 Graphics）和 `OnResize(renderer, width, height)`，
然后在每帧注册时用 lambda 调用 `pass->Setup(builder)` 与 `pass->ExecutePass(context)`，Flags 固定为
`RGPassFlags::None`。`IRenderPass` 和 `IRenderGraphPass` 已删除。

`OnResize` 只能处理尺寸相关 CPU 缓存、PSO 和长期资源，不应创建帧图资源。`OnResizeRenderTexture` 先
调用 `m_RenderGraph.ResetResourcePools()`，再依次调用各 Pass 的 `OnResize`。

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
的所有上游 Producer。当前 `LightCullPass` 与 `LightingPass` 在 `Setup` 中调用 `builder.NeverCull()`。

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

该调用会向 Pass 声明追加 `NeverCull` 位，并把 Pass 标记为已有声明。一个没有任何读写声明、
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

生产 Pass 通过 `RenderPassInterfaces.h` 中的最小契约暴露类型化句柄：

```cpp
class ISceneGeometryProvider
{
public:
    virtual RGTextureHandle GetDepthHandle() const noexcept = 0;
    virtual RGTextureHandle GetNormalHandle() const noexcept = 0;
};

class IMotionVectorProvider
{
public:
    virtual RGTextureHandle GetMotionVectorHandle() const noexcept = 0;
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

`RGTextureResourceDesc` 是聚合体 `{desc, name, kind, initialState, finalState}`；名称留空时图会生成
`TextureN`。`RGBufferResourceDesc` 结构相同。

### 12.2 Import 外部资源

```cpp
auto handle = builder.ImportTexture(
    texture,
    "External.Texture",
    ResourceStates::Common,
    ResourceStates::Common);
```

`initialState` 传 `Unknown` 时取 `texture->GetDesc().initialState`。Buffer 使用 `ImportBuffer`。

### 12.3 Persistent 资源

```cpp
auto history = builder.GetPersistentTexture(
    "TAA.History0",
    TextureDesc(colorDesc).SetInitialState(ResourceStates::Common));

auto tileInfo = builder.GetPersistentBuffer("Lighting.TileInfo", bufferDesc);
```

名称必须是跨帧稳定 key。描述变化时图会按 `LayoutEquals` 重建物理资源。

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

`RenderPipelineBase::DeclareFrameOutput` 每帧一次性声明三个输出：

| 输出 | 句柄名 | 格式与分辨率 | 设置接口 |
|---|---|---|---|
| 场景色 | `Frame.SceneColor` | `RGBA16_FLOAT`，渲染分辨率，Transient | `SetSceneOutput` / `builder.GetSceneOutput()` |
| 时间滤波输出 | `Frame.TemporalColor` | `RGBA16_FLOAT`，显示分辨率，Transient | `SetTemporalOutput` / `builder.GetTemporalOutput()` |
| 最终颜色 | `Frame.Color` | `RGBA8_UNORM`，显示分辨率，Extracted | `SetFinalOutput` / `builder.GetFinalOutput()` |

Renderer 在 UI 和 Present 阶段使用：

```cpp
const FrameGraphOutput& output = renderer.GetFrameGraphOutput();
TextureHandle color = output.finalColorPhysical; // output.Valid() 判断非空
```

## 13. 物理资源与缓存规则

### 13.1 图内资源访问

图内资源在 Pass `Execute` 中只能通过以下接口解析：

```cpp
context.GetTexture(handle)
context.GetBuffer(handle)
context.GetFramebuffer()
```

`GetTexture/GetBuffer` 会断言该句柄在同一个 Pass 的 `Setup` 中声明过；解析未声明句柄会触发
`RenderGraph: Execute 解析了 Setup 未声明的纹理/Buffer 句柄`。

`RenderGraph::GetPhysicalTexture/GetPhysicalBuffer` 主要供图外、测试和调试使用，不应成为
普通 Pass 的取值路径。`GetTextureDesc/GetBufferDesc` 可查询图资源描述。

场景级 Mesh/Material Buffer、Sampler 和 Bindless 表属于图外长期资源，目前仍由
`RenderResource` 直接提供；帧内 Color/Depth/GBuffer 等资源必须由图创建和持有。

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

两个管线都通过 `RenderPipelineBase::AddPass<T>` 按下列顺序注册，所有 Pass 的 Flags 为 `None`；
其中 `LightCullPass` 与 `LightingPass` 在 Setup 中调用 `builder.NeverCull()`。

### 14.1 Forward

```text
GeometryPass(G)
MotionVectorPass(G)            // 全屏速度：读取 Depth SRV
MotionVectorObjectPass(G)      // 对象速度：只读 DSV
LightCullPass(G)
ShadowsPass(G)
SSAOPass(C)
LightingPass(C)
LitPass(opaque, G)
SkyboxPass(G)
LitPass(transparent, G)
TaaPass(G)
PostEffectManager(G，内部 Dispatch)
```

实际 Command Batch：

```text
Batch 0 Graphics：Geometry .. Shadows
Batch 1 Compute：SSAO、Lighting
Batch 2 Graphics：Lit Opaque .. PostEffect
```

### 14.2 Deferred

```text
GBufferPass(G)
MotionVectorPass(G)
MotionVectorObjectPass(G)
LightCullPass(G)
ShadowsPass(G)
SSAOPass(C)
LightingPass(C)
DeferredLightingPass(G)
SkyboxPass(G)
LitPass(transparent, G)
TaaPass(G)
PostEffectManager(G)
```

Batch 划分与 Forward 相同。Deferred 和 Forward 共享 MotionVector、LightCull、Shadows、SSAO、Lighting、
TAA 和 PostEffect；`PostEffectManager` 固定使用 Graphics 队列并返回 Graphics，避免一次无收益的 Compute Join。

## 15. 调试与统计

### 15.1 图 Dump

`RenderPipelineBase::Render` 在环境变量 `DSM_RG_DUMP` 存在时调用 `graph.SetDumpCompileInfo(true)`：

```powershell
$env:DSM_RG_DUMP='1'
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --smoke-frames 2
Remove-Item Env:DSM_RG_DUMP
```

日志包括：

- Pass 存活和剔除（剔除摘要只在变化时输出）。
- 每个 Texture 的生命周期：id、名称、kind、pass 区间和 batch 区间（`DumpLifetimes`）。
- Compile 统计：passes、alive、batches、transitions。
- 每个存活 Pass 的 Prologue/Epilogue Transition。
- Execute 结束后的 Texture/Buffer Pool 统计（hits、misses、acquires、resident 数量与字节）。

代码里也可以直接调用 `graph.SetDumpCompileInfo(true)` 或 `graph.DumpLifetimes()`。

### 15.2 Profiling

当前 Engine 与 Runtime Host 没有开启 CPU trace：`Engine/Source/Runtime/Core/Public/InstrumentorTimer.h`
和 `InstrumentorMacro.h` 提供 `Instrumentor::BeginSession/EndSession` 以及 `PROFILE_SCOPE`/
`InstrumentationTimer` 宏，但没有任何调用点调用 `BeginSession`，因此运行不会生成 profiling JSON。
文件注释约定启用 session 时输出归属项目 `<项目>/Saved/Profiling/`。

### 15.3 运行统计

```cpp
graph.GetCompileStats();
graph.GetTexturePoolStats();
graph.GetBufferPoolStats();
graph.GetPassCount();
graph.GetAlivePassCount();
graph.GetCulledPassNames();
graph.GetLastCrossQueueWaitCount();
graph.GetCompiledGraph();
graph.DumpLifetimes();
```

## 16. 验证

RenderGraph、TAA 与真实管线改动通过项目构建、Host 验证和运行 smoke 检查：

```powershell
cmake --preset renderlab
cmake --build --preset renderlab-debug
python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --smoke-frames 25 --debug-layer
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --deferred --smoke-frames 25 --debug-layer
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --smoke-frames 300
```

## 17. 使用约束与反模式

禁止：

- Pass 内 Open/Close/Submit 帧内 CommandList。
- Pass 通过 `RenderResource` 的成员缓冲区或自行创建的 RHI 纹理绕过图来创建帧内 Color/Depth/GBuffer。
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

1. Barrier 仍以整 Texture 为主，没有子资源 Barrier 编译（转换固定使用 `AllSubresources`）。
2. Buffer 尚未生成图级 Barrier Plan。
3. 注册顺序仍是执行时间线，没有自动拓扑排序。
4. 没有并行 Setup、并行录制和 Async Compute Fork/Join。
5. 没有 placed resource alias。
6. 没有 D3D12 Render Pass 自动合并。
7. SSAO/PostEffect 内部仍存在单 Pass 多阶段录制。
8. BindingSet 缓存按物理资源组合查找；多数几何/光照/SSAO/TAA Pass 在 `OnResize` 中清空缓存，
   `BloomPass`、`ToneMappingPass` 等后处理 Pass 没有代际或 LRU 失效机制，长期动态拓扑仍需补齐清理策略。
9. 场景级 Mesh/Material Buffer 尚未作为 Imported Resource 进入图。

这些限制不会阻止当前 Forward/Deferred 使用 RenderGraph，但在扩展大型渲染管线时应优先补齐
子资源 Barrier、Buffer Barrier 和更明确的资源视图。

## 19. 源码阅读顺序

1. `RenderGraphTypes.h`
2. `RenderGraph.h`
3. `RenderGraphBuilder.h`、`RenderGraphContext.h`、`RenderGraphPass.h`
4. `RenderGraph.cpp::NewFrame`、`RenderGraph.cpp::AddPassImpl`
5. `RenderGraph.cpp::BuildDependenciesAndCull`
6. `RenderGraph.cpp::BuildBatchPlan`
7. `RenderGraph.cpp::BuildBarrierPlan`
8. `RenderGraph.cpp::AllocateResources`、`RenderGraph.cpp::Execute`
9. `RGResourcePool.h` / `RGResourcePoolTraits.h`
10. `FrameContext.h`、`Render/Renderer/RenderPipelineBase.h`、`Render/Renderer/RenderPassInterfaces.h`
11. `Render/Public/Renderer/ForwardRenderer/ForwardRenderPipeline.h` / `DeferredRenderer/DeferredRenderPipeline.h`

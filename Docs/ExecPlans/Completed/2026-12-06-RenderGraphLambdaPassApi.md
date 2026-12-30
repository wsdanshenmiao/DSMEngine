# RenderGraph Lambda Pass API 重构

日期：2026-12-06
状态：completed

## 摘要 (Summary)

将 RenderGraph 的 Pass 注册 API 统一为延迟执行回调：

- Setup 使用 `void(RenderGraphBuilder&)` 回调立即声明资源。
- Execute 使用 `void(RenderGraphContext&)` 回调在图执行阶段录制命令。
- 删除 `IRenderPass` 和 `IRenderGraphPass` 两套虚接口。
- 现有复杂 Pass 保留为普通类，由 Forward/Deferred 管线通过 lambda 注册。

用户可见结果：

- `RenderGraph::AddPass` 只保留回调版本。
- 管线不再依赖 `IRenderPass` 才能注册 Pass。
- Pass 的声明和执行代码可以继续集中在现有 Pass 类中，也可以直接写成 lambda。

## 背景 (Context)

当前 RenderGraph 同时提供：

- `AddPass(IRenderGraphPass&)`
- `AddPass(IRenderPass&)`

两套接口的 Setup/Execute 契约几乎相同，但 PassNode 同时保存 `graphPass` 和 `legacyPass`，
增加分支、生命周期和迁移成本。

Unreal RDG 使用 `FRDGBuilder::AddPass` 接收参数结构和延迟执行 lambda；Unity RenderGraph
使用 Pass Builder 声明资源并通过 render function 延迟执行。两者都将“资源声明”和
“命令录制”分开，但不会要求渲染管线长期持有一套旧 Pass 基类。

参考：

- Unreal RDG 官方文档：
  `https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine`
- Unity RenderGraph 系统文档：
  `https://docs.unity3d.com/Packages/com.unity.render-pipelines.core@17.0/manual/render-graph-system.html`
- Unity RenderGraph fundamentals：
  `https://docs.unity3d.com/Packages/com.unity.render-pipelines.core@17.0/manual/render-graph-fundamentals.html`
- 本地 UE 源码：
  `E:\Unreal\UnrealEngine\Engine\Source\Runtime\RenderCore\Public\RenderGraphBuilder.h`
- 本地 Unity 源码：
  `E:\Unity\Unity Project\DSMRenderPipeline\Library\PackageCache\com.unity.render-pipelines.core@38fdc9b96878\Runtime\RenderGraph`

相关本地文件：

- `Engine/Source/Runtime/Render/RenderGraph/RenderGraph.h`
- `Engine/Source/Runtime/Render/RenderGraph/RenderGraph.cpp`
- `Engine/Source/Runtime/Render/RenderGraph/RenderGraphPass.h`
- `Engine/Source/Runtime/Render/Renderer/IRenderPass.h`
- `Engine/Source/Runtime/Render/Renderer/RenderPipelineBase.h`
- `Engine/Source/Runtime/Render/Renderer/CommonPass/`
- `Engine/Source/Runtime/Render/Renderer/ForwardRenderer/`
- `Engine/Source/Runtime/Render/Renderer/DeferredRenderer/`
- `Tests/RenderGraph/`
- `Tests/TemporalAA/TemporalAATests.cpp`
- `Projects/RenderLab/Source/RenderLab/RenderLab.cpp`

明确不做：

- 不实现多个队列并行录制。
- 不实现 Async Compute 自动 Fork/Join。
- 不实现子资源级 Barrier。
- 不实现 Transient Memory Aliasing。
- 不实现 Render Pass 自动合并。

## 实施计划 (Implementation Plan)

### 里程碑 1：统一 RenderGraph AddPass API

- 在 `RenderGraphPass.h` 定义 Setup/Execute 回调类型。
- `RenderGraph::AddPass` 接收名称、队列、Flags、Setup 回调和 Execute 回调。
- Setup 回调立即执行并提交 `RGPassDeclaration`。
- Execute 回调存入 `PassNode`，仅在 Graph Execute 阶段调用。
- 删除 PassNode 中的 `IRenderGraphPass*`、`IRenderPass*` 和双分支执行逻辑。

完成判据：

- RenderGraph 不再包含两个 Pass 接口类型。
- 编译测试可以只用 lambda 注册 Pass。

### 里程碑 2：RenderPipeline 和真实 Pass 迁移

- `RenderPipelineBase::AddPass<T>` 改为创建普通 Pass 对象，并保存 registrar/resize 回调。
- Forward/Deferred 管线通过 lambda 把 Pass 的 `Setup/ExecutePass` 注册给 RenderGraph。
- 所有实际 Pass 移除 `IRenderPass` 继承和对应 `override`。
- 删除 `IRenderPass.h`。

完成判据：

- Forward、Deferred、RenderLab、TAA 测试和 RayTracing 构建通过。
- 实际 Pass 不再依赖任何 Renderer Pass 基类即可注册。

### 里程碑 3：测试、文档和运行验证

- RenderGraphCompilerTests、RenderGraphTests、TemporalAA 测试改用 lambda API。
- 更新 RenderGraph 架构文档和标准符合度说明。
- 运行 Forward/Deferred Debug Layer smoke 和性能 smoke。

完成判据：

- 自动测试全部通过。
- Forward/Deferred 渲染无黑屏，Debug Layer 零错误。
- P50 不明显高于重构前约 5 ms。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

```powershell
xmake build RenderGraphCompilerTests
xmake run RenderGraphCompilerTests
xmake build RenderGraphTests
xmake run RenderGraphTests
xmake build TemporalAATests
xmake run TemporalAATests
xmake build RenderLab
xmake build RayTracing
xmake run RenderLab --project Projects\RenderLab\RenderLab.dsmproj --smoke-frames 3 --debug-layer
xmake run RenderLab --project Projects\RenderLab\RenderLab.dsmproj --deferred --smoke-frames 3 --debug-layer
xmake run RenderLab --project Projects\RenderLab\RenderLab.dsmproj --smoke-frames 300 --smoke-timing
git diff --check
```

## 进展 (Progress)

- [x] 读取项目规则、ExecPlan 协议和现有 RenderGraph 文档。
- [x] 完成 UE/Unity 官方资料与本地源码对照。
- [x] 确认使用统一回调 API，保留复杂 Pass 普通类，不移入管线文件。
- [x] 里程碑 1：统一 RenderGraph AddPass API。
- [x] 里程碑 2：RenderPipeline 和真实 Pass 迁移。
- [x] 里程碑 3：测试、文档和运行验证。

验证结果：

- `RenderGraphCompilerTests`：PASS
- `RenderGraphTests`：PASS，Debug Layer 0 错误
- `TemporalAATests`：PASS，Debug Layer 0 错误
- RenderLab Forward/Deferred 3 帧 Debug Layer：0 错误
- `xmake build RenderLab`：PASS
- `xmake build RayTracing`：PASS
- Forward 300 帧：P50 约 3.06 ms
- Deferred 200 帧：P50 约 3.13 ms

## 意外与发现 (Surprises & Discoveries)

1. 当前 `IRenderGraphPass` 和 `IRenderPass` 契约几乎相同，双接口没有提供额外能力。
2. 当前 RenderGraph 已符合标准三阶段结构，但不是完整 RDG。
3. 普通 Pass 类仍可保留，只需由管线用 lambda 适配，不需要恢复 Renderer Pass 基类。

## 决策记录 (Decision Log)

1. 不把复杂 Pass 全部改写成管线内的大 lambda。
   原因：Shadows、SSAO、TAA 等 Pass 内部状态和录制逻辑较多，保留普通类更可维护。

2. RenderGraph 只认回调，不认 Pass 基类。
   原因：图核心不应依赖 Renderer Pass 的继承层级。

3. 管线注册 lambda 捕获 Pass 对象的生命周期由 RenderPipelineBase 管理。
   原因：Graph 延迟执行时 Pass 对象必须持续有效。

## 结果与复盘 (Outcomes & Retrospective)

完成结果：

- RenderGraph 只暴露回调式 `AddPass`。
- `IRenderPass` 和 `IRenderGraphPass` 已删除。
- Forward/Deferred 复杂 Pass 保留为普通类，由 `RenderPipelineBase` 用 lambda 注册。
- 测试、RenderLab 和 RayTracing 已完成迁移。
- 标准符合度审查写入 `Docs/Reviews/2026-12-06-RenderGraphStandardComplianceReview.md`。

剩余能力：

- 子资源 Barrier 和 Buffer Barrier Plan。
- Transient Memory Aliasing。
- 并行 CommandList 和 Async Compute 自动 Fork/Join。
- Render Pass/Subpass 自动合并。
- 完整访问冲突、版本分支和 Barrier Validation。

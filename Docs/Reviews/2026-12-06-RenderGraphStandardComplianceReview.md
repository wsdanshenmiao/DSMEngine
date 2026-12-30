# RenderGraph 标准结构与功能符合度审查

日期：2026-12-06

范围：

- `Engine/Source/Runtime/Render/RenderGraph/`
- `Engine/Source/Runtime/Render/Renderer/`
- Forward/Deferred/RayTracing 管线
- RenderGraph/TAA/RenderLab 测试

参考资料：

- [Unreal Engine Render Dependency Graph](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine)
- [Unity RenderGraph system](https://docs.unity3d.com/Packages/com.unity.render-pipelines.core@17.0/manual/render-graph-system.html)
- [Unity RenderGraph fundamentals](https://docs.unity3d.com/Packages/com.unity.render-pipelines.core@17.0/manual/render-graph-fundamentals.html)
- [Unity Writing a render pipeline](https://docs.unity3d.com/Packages/com.unity.render-pipelines.core@17.0/manual/render-graph-writing-a-render-pipeline.html)
- 本地 UE 源码：`E:\Unreal\UnrealEngine\Engine\Source\Runtime\RenderCore`
- 本地 Unity 源码：
  `E:\Unity\Unity Project\DSMRenderPipeline\Library\PackageCache\com.unity.render-pipelines.core@38fdc9b96878\Runtime\RenderGraph`

## 标准 RenderGraph 的核心要求

综合 UE、Unity 和当前 FrameGraph/RDG 实践，标准 RenderGraph 至少应具备：

1. 资源由句柄描述，不能提前通过句柄直接取得 RHI 对象。
2. Pass 必须显式声明读取、写入和附件访问。
3. 图执行拆分为 Setup、Compile 和 Execute。
4. 编译器负责依赖、生命周期、无用 Pass 剔除和同步计划。
5. 图内 Transient 资源由 Graph 分配、池化或别名。
6. Imported 资源由外部持有，Persistent/Extracted 资源有明确边界。
7. Pass 执行阶段由 Graph 提供 CommandList 和物理资源。
8. 具有资源访问、Barrier、队列和输出验证能力。
9. Pass 命令录制是延迟的，推荐使用 lambda 或等价回调。

高级 RDG 还会提供：

- 子资源级 Barrier 和 Split Barrier。
- Transient Resource Aliasing。
- Render Pass/Subpass 自动合并。
- 并行 CommandList 录制。
- Async Compute Fork/Join。
- Compilation Cache、Trace、统计和图形化调试。

## 当前实现符合度

| 能力 | 当前 DSMEngine | 结论 |
|---|---|---|
| 图资源句柄 | `RGTextureHandle` / `RGBufferHandle` | 符合 |
| 延迟资源实现 | Setup 只登记描述，Execute 前分配 | 符合 |
| 显式资源访问 | Builder Read/Write/RT/依赖声明 | 符合 |
| Setup/Compile/Execute | 三阶段完整 | 符合 |
| Pass 剔除 | Producer 图和输出根反向遍历 | 符合 |
| Transient 生命周期 | first/last use + frames-in-flight 池 | 部分符合 |
| Imported/Persistent/Extracted | 四类资源边界完整 | 符合 |
| Framebuffer 缓存 | 按物理附件组合缓存 | 符合 |
| Texture Barrier | 资源级 Prologue/Epilogue Transition | 部分符合 |
| Buffer Barrier | 依赖由图管理，Barrier 主要依赖 State Tracker | 部分符合 |
| 队列批处理 | 连续同队列合并 + Fence | 符合基础要求 |
| 并行录制 | 无 | 缺失高级能力 |
| Async Compute 重叠 | 无自动 Fork/Join | 缺失高级能力 |
| Render Pass 合并 | 无 | 缺失高级能力 |
| Subresource Barrier | 声明结构保留子资源字段，计划仍按整资源 | 缺失 |
| Transient Memory Aliasing | 无 | 缺失 |
| 用户验证 | Handle、首次读日志、Debug Layer、图测试 | 部分符合 |
| Lambda Pass | `RenderGraph::AddPass` 回调 API | 符合 |

## 结论

当前实现是**结构完整的最小 RenderGraph**：

- 完成了资源声明、依赖、剔除、生命周期、池化、同步和执行闭环。
- 已满足 Unity 文档描述的三阶段执行和 UE RDG 的基础资源管理原则。
- 不再是“给 Renderer 套一层图 API”的外壳。

但它仍不是 UE RDG 这种完整生产级系统，主要缺少：

1. 子资源和 Buffer 的完整 Barrier Plan。
2. 图内 Transient Memory Aliasing。
3. 并行录制和 Async Compute 自动调度。
4. Render Pass/Subpass 自动合并。
5. 完整的资源版本分支、访问冲突和 Barrier 验证。
6. 图编译缓存和 Trace/Viewer。

这些问题不影响 Forward/Deferred 当前运行，但决定未来大型渲染管线扩展的上限。

## Pass API 重构

旧实现同时存在：

- `IRenderGraphPass`
- `IRenderPass`

两者契约几乎相同，没有提供额外能力，只造成双分支和适配层。

重构后：

- RenderGraph 只接受 Setup/Execute 回调。
- Setup 立即执行并提交资源声明。
- Execute 延迟到图执行阶段录制命令。
- Forward/Deferred 的复杂 Pass 保留为普通类，由管线使用 lambda 注册。
- `IRenderPass` 和 `IRenderGraphPass` 已删除。

推荐用法：

```cpp
graph.AddPass(
    "MyPass",
    CommandQueueType::Graphics,
    RGPassFlags::None,
    [&](RenderGraphBuilder& builder) {
        builder.Read(input, ResourceStates::ShaderResource);
        builder.Write(output, ResourceStates::RenderTarget);
    },
    [&](RenderGraphContext& context) {
        ICommandList& commandList = context.GetCommandList();
        // 录制命令
    });
```

## 验证

- `RenderGraphCompilerTests`：PASS
- `RenderGraphTests`：PASS，Debug Layer 0 错误
- `TemporalAATests`：PASS
- RenderLab Forward/Deferred 3 帧 Debug Layer：0 错误
- RenderLab Forward 300 帧：P50 约 3.06 ms
- RenderLab Deferred 200 帧：P50 约 3.13 ms
- RenderLab、RayTracing 构建通过

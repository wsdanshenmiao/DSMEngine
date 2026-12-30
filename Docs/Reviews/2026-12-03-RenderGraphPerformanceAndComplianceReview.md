# RenderGraph 性能与规范审查

日期：2026-12-03

范围：

- `Engine/Source/Runtime/Render/RenderGraph/`
- `Engine/Source/Runtime/Render/Renderer/`
- RenderLab 的 Forward/Deferred 管线
- `Projects/RenderLab/Source/RenderLab/RenderLab.cpp` 的 smoke 和 profiling 入口

## 结论

RenderGraph 编译和剔除本身不是主要开销。优化前测量到的图编译、剔除和 Barrier Plan
通常合计不到 0.1 ms。帧时间升高的主要原因来自图资源池与旧式 Pass 缓存方式不匹配：

1. 交换链默认 3 帧并行，Graph 会轮换 3 组瞬态物理资源。
2. Pass 只缓存上一组 Framebuffer/BindingSet。
3. 因此 Shadows、TAA、Lit、DeferredLighting、SSAO、Bloom 和 ToneMapping
   会在第 4 帧开始持续重建缓存，形成固定 CPU 开销。

另一个干扰因素是 RenderLab 打开项目后默认启动 Instrumentor。Instrumentor 每个事件都会
flush JSON；同一场景下，profiling 版本 P50 可达到无 profiling 版本的两倍以上。

## 已修复问题

| 级别 | 问题 | 结果 |
|---|---|---|
| P0 | Editor Viewport 仍绑定旧 `Renderer::ColorTexture` | 改读 `FrameGraphOutput.finalColorPhysical` |
| P0 | 3 帧资源池轮换，但 Pass 只缓存一组 Framebuffer/BindingSet | 改为按物理资源组合缓存 |
| P1 | Shadow Framebuffer 每帧重建 | 按 ShadowMap 物理句柄缓存 |
| P1 | Compute 结束时没有 Join 回 Graphics | 图尾自动插入 Compute→Graphics fence |
| P1 | 临时纹理池固定 2 槽，交换链默认 3 帧 | 改为根据 `FrameContext.framesInFlight` 动态分配槽位 |
| P1 | Transient Buffer 每帧直接 `CreateBuffer` | 新增 `RGBufferPool`，按 frames-in-flight 和描述复用 |
| P1 | LightCull 没有 Dispatch，却强制切换 Compute 队列 | 改为 Graphics，与 Shadows 同批 |
| P1 | PostEffect 依赖 TAA 最终颜色，却没有并行机会 | PostEffect Dispatch 放回 Graphics，减少一个批次 |
| P1 | MotionVector 同 Pass 混用 Depth SRV 和 DSV | 拆成全屏 SRV Pass 与对象 DSV Pass |
| P1 | RenderLab 默认开启 Instrumentor | 改为显式 `--profile` 才启用 |
| P2 | Render Target `load` 被声明成纯 Write | `load=true` 改为 ReadWrite |
| P2 | Imported/Extracted Buffer 写入不作为 Cull Root | 已补齐根判定 |
| P2 | 同一 Pass 多个只读状态被覆盖 | 只读状态按位合并 |

## 性能数据

环境：RTX 4060 Laptop，Release，RenderLab 项目，300 帧，排除前 20 帧。

优化前：

- Forward 总帧 P50：约 6.7-7.7 ms，受系统负载影响明显。
- `Render Scene` 曾达到 P50 约 5.88 ms。
- 图执行包含 6 个 Command Batch。

缓存和队列优化后：

- Forward 300 帧最终测量：平均 5.79 ms，P50 4.92 ms，P90 9.76 ms。
- Deferred 200 帧最终测量：P50 约 5.53 ms。
- 一次稳定缓存命中窗口内，`Render Scene` P50 约 2.45 ms。
- Forward 和 Deferred 的 Command Batch 降为 3 个。
- 图编译、剔除和 Barrier Plan 仍低于 0.1 ms。

功能开关对照：

| 配置 | 稳态 P50 |
|---|---:|
| Forward 默认 | P50 约 4.92 ms |
| Forward + `--low-shadows` | 约 4.1 ms |
| Forward + `--no-taa --no-post-effects` | 约 5.0 ms |
| Forward 默认 profiling | 实测可到约 11.9 ms |

`--low-shadows` 将方向光从 4 Cascade/2048 降为 1 Cascade/512，说明剩余成本中阴影质量
仍然占重要比例，但不应为了让数字接近 2 ms 而默认牺牲阴影质量。

## NewFrame 与资源缓存

`RenderGraph::NewFrame` 清理的是本帧资源节点、Pass 和编译结果，不是所有物理资源：

- Texture 节点每帧重建，但物理 Texture 由 `RGTexturePool` 跨帧复用。
- Transient Buffer 现在由 `RGBufferPool` 跨帧复用。
- 两个池是 `RGResourcePool<Traits>` 的类型别名，共用帧槽、匹配和回收实现。
- Persistent 和 Imported 资源分别由持久表或调用方持有。
- `m_Textures`、`m_Buffers`、`m_CompiledGraph` 使用 `clear()` 保留容器容量。

因此节点表重建属于预期行为，不能直接理解为 GPU 资源每帧重新分配。

## 当前耗时组成

优化后的 Instrumentor 采样中，主要 CPU 成本为：

1. Shadows：约 1.2-2.0 ms，主要来自 4 个 Cascade 的对象遍历和绘制录制。
2. Editor UI Build/Render：约 0.6-1.7 ms。
3. `RenderResource::UpdateRenderResource`：约 0.4-0.9 ms。
4. TAA 和 PostEffect：缓存命中后通常低于 0.1 ms 的单 Pass CPU 录制。
5. Graph Build/Compile/Allocate：单项通常几十微秒。

因此“每帧 7 ms”不能归因于图编译；更接近多个固定成本叠加。

## RenderGraph 规范符合度

| 约束 | 状态 |
|---|---|
| Graph 持有资源注册、物理资源、生命周期 | 符合 |
| Pass 通过 Builder 声明资源 | 符合 |
| Pass 执行时通过 Context 解析物理资源 | 基本符合 |
| Read/Write/RenderTarget 驱动依赖和剔除 | 符合 |
| Transient/Persistent/Imported/Extracted | 符合 |
| Framebuffer 缓存 | 符合 |
| Command Batch 和跨队列 fence | 符合 |
| 最终输出显式从 Graph 返回 | 符合 |
| Pass 自提交帧内 Command List | 已删除 |

## 仍存在的限制

1. Barrier 仍以整个 Texture 为粒度，`AllSubresources` 没有真正按访问子资源生成。
2. Buffer 状态主要依赖 D3D12 State Tracker，图尚未生成完整 Buffer Barrier Plan。
3. 编译器保留注册顺序，没有自动拓扑排序。
4. Async Compute Fork/Join 尚未实现；当前 Compute Batch 是串行分段，不是真正重叠。
5. SSAO 和 PostEffect 内部的 Blur 乒乓仍在单 Pass 内手动切状态，没有拆成子图节点。
6. BindingSet 缓存已按物理资源组合修复，但缓存条目目前依赖 Resize 清理，长期动态拓扑
   需要增加引用代际或 LRU 裁剪。
7. 场景级 Mesh/Material Buffer 仍作为外部长期资源直接绑定，没有作为 Imported Resource
   进入图。

## 建议

1. 默认保持 profiler 关闭；只在需要采集时使用 `--profile`。
2. 为阴影增加质量档位和静态相机缓存，避免编辑器中静态场景每帧重录全部 Cascade。
3. Async Compute 真正可用后，再让 SSAO 与 Shadow Pass 重叠，而不是继续增加队列切换。
4. 将 SSAO Blur、Bloom Blur/Composite 拆成图节点，换取更精确的 Barrier 和生命周期。
5. 下一阶段实现子资源 Barrier 与 Buffer Barrier Plan。

## 2026-12-05 RenderGraphBuilder 重构后复核

复核目标：确认 `RGPassDeclaration` 和 Pass-scoped Builder 改造是否导致帧时间从约 5 ms
上升到约 10 ms。

### 测量结果

`--profile` 的 CPU 分段结果：

| 阶段 | P50 |
|---|---:|
| `RG NewFrame` | 约 0.01 ms |
| `RG Add Passes` | 约 0.03-0.05 ms |
| `RG Compile` | 约 0.02-0.03 ms |
| `RG Execute` | 约 2.9-3.2 ms |
| `ShadowsPass` | 约 1.8-2.0 ms |
| `Present` | 约 0.2-0.5 ms |

由此可确认：

- Builder 持有临时声明、Finalize 和一次性提交的总成本低于 0.1 ms。
- Culling、Barrier Plan 和资源分配计划合计仍低于 0.1 ms。
- 帧时间主要位于 Shadows Pass、命令录制/提交、Editor UI 和 Present。

资源池在 `DSM_RG_DUMP=1` 下的统计：

- 前 3 帧按 frames-in-flight 建立三组物理纹理。
- 第 3 帧后 Texture Pool 达到稳定命中，每帧 11 次 Acquire 全部命中。
- resident Texture 固定为 33，常驻约 125 MB，不再继续增长。
- 后续没有发现每帧重新创建 Transient Texture 或 Framebuffer 的迹象。

### 根因与修复

`InstrumentationTimer` 之前即使没有调用 `Instrumentor::BeginSession`，仍会在每个作用域：

- 读取高精度时钟。
- 计算线程 ID。
- 获取全局 mutex。
- 向未打开的 ofstream 写入并 flush。

因此 `--profile` 未开启只代表不创建 trace 文件，并不代表 profiling 开销真正关闭。RenderLab
一帧会创建多个计时事件，这些无效写入叠加后台负载后会把实测帧时间显著放大。

修复位于 `Engine/Source/Runtime/Core/InstrumentorTimer.h`：

- Session 状态改为原子变量。
- 未开启 Session 时，`InstrumentationTimer` 构造阶段直接进入 stopped 状态。
- `WriteProfile` 在无 Session 时直接返回，不再加锁或写文件流。
- 开启 `--profile` 时仍正常记录事件。

修复后 Release 300 帧 Forward 测量：

- 平均 `5.86 ms`。
- P50 `4.97 ms`。
- P90 `9.46 ms`。

Deferred 200 帧测量：

- 平均 `6.20 ms`。
- P50 `5.09 ms`。
- P90 `11.04 ms`。

10 帧 `--profile` 冒烟确认 `Begin Frame`、`Render Scene`、`Update Render Resource`、
`Render Directional Shadows` 和 `Present` 仍各记录 10 次，profile 功能未被破坏。

### 波动因素

修复前，相同的 Release、相同场景、关闭 profiler 的 300 帧测试在不同时段得到过约
6.4 ms、7.3 ms 和 12 ms 的 P50。一次关闭 TAA/PostEffect 的测试在后台负载较高时
仍达到约 10.4 ms。说明本机环境方差会放大 inactive profiling 和 GPU 调度成本。

可观察到的干扰因素：

- 多个后台 CPU/GPU 进程同时运行。
- GPU 时钟、温度和功耗状态。
- D3D12 SwapChain/GPU 调度造成的 Present 与 fence 等待。
- 首帧 PSO、描述符和 3 帧资源槽预热。

### 结论

本次 `RenderGraphBuilder` 职责重构没有形成可测量的 CPU 回归，不支持回退
`RGPassDeclaration` 或重新把所有 Pass 声明接口塞回 `RenderGraph`。

本次实际修复的是 inactive profiling 仍执行计时和文件写入的问题。修复后 Forward 和
Deferred 的 P50 均回到约 5 ms。

后续性能对比必须满足：

1. Release 构建。
2. 关闭 `--profile`。
3. 固定场景、分辨率、相机和后台负载。
4. 至少 300 帧，并使用 P50/P90，而不是单帧或首 20 帧平均。
5. 同时记录 `ShadowsPass`、`RG Execute`、`Update Render Resource` 和 `Present`。

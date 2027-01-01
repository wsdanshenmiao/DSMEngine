# DSMEngine DLSS 接入、调优与验证分析

本文记录当前 DSMEngine 光栅化 DLSS 接入的稳定设计、参数语义、历史验证结论和性能边界。引擎内自动化验证模块已移除，具体调查过程与原始数据索引见
[`2026-12-11-DlssValidationAndTuning.md`](../ExecPlans/Completed/2026-12-11-DlssValidationAndTuning.md)。

## 范围与结论

- 当前只接入 Streamline `2.14.16` 的 `sl.dlss`，用于 Forward 与 Deferred 的 DLSS Super Resolution 和 DLAA；不包含 Frame Generation、Ray Reconstruction、DLSS 5 或其他 NGX 直接调用路径。`slInit` 的 `featuresToLoad` 同时声明了 `kFeatureDLSS` 与 `kFeaturePCL`（部署 `sl.pcl.dll`、`NvLowLatencyVk.dll`），但引擎没有调用任何 PCL 标记接口。
- 默认模式保持 TAA。模式不支持、初始化失败、过小输出或首帧评估失败时回退 TAA。
- DLSS 输入是渲染分辨率的线性 HDR 颜色、渲染深度和无 jitter UV MotionVector；DLSS 输出显示分辨率 HDR 颜色。Bloom 等后处理继续使用 HDR 临时纹理，ToneMapping 在 DLSS 后写入最终 `Frame.Color`（`RGBA8_UNORM`），UI 只在最终颜色之后叠加。
- 正确性修复优先于参数调优。修复 MotionVector/jitter 契约、历史重置、Options 重复设置、失败状态清理、LUID、析构顺序和最小尺寸保护后，验证矩阵稳定满足每帧一次 Evaluate、Options 稳态每帧 0 次、VRAM 告警 0 次。
- 性能结论依赖工作负载。在当前简化验证场景和 4K 压力下，TAA 的光栅化成本低于 DLSS 固定 ML 开销，因此 TAA 更快；在复杂 PBR 的 Sponza 中，部分 DLSS 档能够摊薄开销。不能把“DLSS 必然更快”或“当前场景 TAA 更快”外推到所有项目内容。
- RTX 4060 Laptop 8 GB 上未观察到显存不足。1600×1024 的 `slDLSSGetState()` 特性估算显存约 72–92 MB，4K 约 323–456 MB；DXGI Local 峰值分别约 0.98 GB 和 2.60 GB，均低于约 7.02 GB 预算。

## 模块边界与调用链

| 层 | 职责 | 主要文件 |
| --- | --- | --- |
| Graphics | D3D12 设备、队列、资源、命令列表 | `Engine/Source/Runtime/Graphics/` |
| Render | Renderer、Forward/Deferred 管线、TAA/DLAA/DLSS 与后处理 Pass、Streamline 接入 | `Engine/Source/Runtime/Render/` |
| RenderCore | Shader/DXC、RenderGraph、FrameContext 等渲染基础契约 | `Engine/Source/Runtime/RenderCore/` |
| RenderLab 项目 | 验证场景、透明材质、运动 Behaviour 与项目组件 | `Projects/RenderLab/Source/RenderLabDlssValidationScripts.cpp`、`RenderLabValidationComponent.cpp` |

依赖方向保持 `Render -> Graphics`，Graphics 不反向依赖 Streamline 或 Upscaler。`UpscalerContext` 位于 Render，集中管理 Streamline 生命周期、DLSS Options、资源标签与 Geometry/Constants。RenderLab 侧通过公开的 `Behaviour` 基类与 `World::RegisterBehaviour<T>` 挂载验证运动行为（`MovingBehaviour`、`TransparentMovingBehaviour`）；曾用于自动运行的 EngineRuntime 验证驱动和专用统计接口已经删除。

## 初始化和帧时序

1. 创建 D3D12 设备前执行 `slInit`，启用 `eUseFrameBasedResourceTagging` 与 `eUseDXGIFactoryProxy`。
2. DXGI Factory、Device、SwapChain 经 interposer/proxy 接口创建；设备创建后调用 `slSetD3DDevice`，适配器 LUID 直接取 `ID3D12Device::GetAdapterLuid()`。
3. 每帧 `GraphicsRenderer::Render()` 在 `BeginFrame()` 成功后、渲染管线之前调用 `UpscalerContext::BeginFrame(frameIndex)` 获取 Streamline FrameToken；失败时回退 TAA。
4. 场景几何、Depth、MotionVector 后，`TaaPass` 根据模式执行：
   - TAA：全分辨率时间滤波；
   - DLSS Quality/Balanced/Performance/Ultra：渲染分辨率输入，显示分辨率输出；
   - DLAA：原生渲染分辨率输入，经 `kFeatureDLSS` 做抗锯齿，不降采样。
5. `UpscalerContext::Evaluate()` 每帧只调用一次 `slSetTagForFrame`、一次 `slSetConstants` 和一次 `slEvaluateFeature(kFeatureDLSS)`。`slDLSSSetOptions` 只在模式、输出尺寸或资源重建变化后调用。
6. Evaluate 前提交 RenderGraph 合并 barrier；进入 Streamline 前使用 RAII guard，所有成功/失败退出路径都会清理 RHI 命令列表状态。
7. 后处理显式读取 `Frame.TemporalColor`，Bloom 使用 HDR 临时纹理；ToneMapping 写 `Frame.Color`；独立 Runtime 将最终颜色复制到 SwapChain，UI 在显示通道最后叠加。
8. 退出时先销毁 Renderer/RenderPipeline 并 `WaitForIdle()`，再释放 DLSS 资源，随后销毁 RHI，最后 `slShutdown`。

UI 中的模式切换发生在 ImGui 绘制帧内，不能立即清空当前帧 `FrameGraphOutput`。切换操作只释放 DLSS SDK 资源并准备下一帧渲染尺寸；当前帧最终颜色继续用于 UI 绘制与 Present，待下一帧 Render 开始时再释放旧输出。

## 资源与时间契约

| 输入/输出 | 格式与分辨率 | 关键约定 |
| --- | --- | --- |
| `Frame.SceneColor` | `RGBA16_FLOAT`，渲染分辨率 | 线性 HDR，未 ToneMapping、未 sRGB 编码 |
| `Geometry.Depth` | 渲染深度，渲染分辨率 | 与光栅化使用同一深度；正确传递 reversed-Z |
| `MotionVector` | `RG16_FLOAT`，渲染分辨率 | 无 jitter 的当前帧到上一帧 UV 位移；`mvecScale={1,1}` |
| `Frame.TemporalColor` | `RGBA16_FLOAT`，显示分辨率 | TAA 或 DLSS/DLAA 输出 |
| `PostEffect.Temp0/1` | `RGBA16_FLOAT` HDR 临时纹理 | 后处理读取 `Frame.TemporalColor` |
| `Frame.Color` | `RGBA8_UNORM`，显示分辨率 | ToneMapping 后写入，UI 不进入 DLSS；交换链目标格式为 `SRGBA8_UNORM` |

### Jitter 与 MotionVector

- TAA 与 DLSS 消费同一份 16 帧 Halton jitter；隐藏的 jitter 来自当前帧索引。
- MotionVector 输出无 jitter 的当前帧到上一帧位移。深度重建使用带 jitter 的当前投影，但最终 UV 位移不再包含 jitter。
- Streamline 常量设置 `motionVectorsJittered=false`、`motionVectors3D=false`、`motionVectorsDilated=false`、`cameraMotionIncluded=true`。
- TAA shader 单独补偿当前 jitter，因为 MotionVector 已按无 jitter 契约输出。
- `clipToPrevClip` 使用 `inverse(currentVP) * previousVP`；历史首帧或重置帧将当前矩阵作为上一矩阵，避免跨不连续帧生成错误速度。

### 历史重置

以下事件通过帧级 `historyReset` 同时清理 TAA、DLSS 与 MotionVector 上一帧矩阵：

- 首帧；
- 切换 TAA/DLSS/DLAA 或切换 DLSS 质量档；
- 输出尺寸、渲染尺寸或窗口尺寸变化；
- 投影参数变化，包括 FOV、aspect、near/far、reversed-Z；
- 场景更换或重载；
- 显式相机跳变/传送通知；
- 资源重建及 `UpscalerContext` 重新初始化。

历史不重置时，模式切换、相机传送或 resize 会把旧分辨率/旧投影的样本带入新帧，表现为拖影、双重重影或边缘闪烁。

## 模式、Preset 与参数语义

| 模式 | 渲染分辨率 | 用途 | 当前 Preset |
| --- | --- | --- | --- |
| TAA | 输出分辨率 | 默认时间抗锯齿，成本最低 | 不适用 |
| DLSS Quality | 约 66.7% 线性尺寸 | 质量优先的上采样 | K |
| DLSS Balanced | 约 58% 线性尺寸 | 质量/性能折中 | K |
| DLSS Performance | 约 50% 线性尺寸 | 性能优先 | M |
| DLSS Ultra Performance | 约 33% 线性尺寸 | 最高上采样倍率 | L |
| DLAA | 100% 输出分辨率 | 原生分辨率下的 DLSS 抗锯齿 | K |

实际渲染尺寸由 `slDLSSGetOptimalSettings()` 返回，不在引擎里硬编码比例。引擎检查 optimal 为正、不超过输出尺寸，并位于 SDK 返回的 min/max 范围内。

### 为什么 DLSS SR 与 DLAA 不能同时开

两者共用同一条 `kFeatureDLSS` 路径和同一个输出颜色目标，是互斥模式：

- DLSS SR 从较低内部渲染分辨率恢复显示分辨率颜色；
- DLAA 在原生分辨率输入上只做 DLSS 时间抗锯齿。

同一帧对同一输出调用两次 DLSS 会引入重复时间处理、额外显存与不必要的两次 ML 推理，因此 `UpscalerMode` 在二者之间单选。当前每帧恰好一次 Evaluate。

### Preset、Mip Bias 和透明提示的取舍

- Preset 保持 Streamline `2.14.16` 头文件推荐值：Quality/Balanced/DLAA=K，Performance=M，Ultra Performance=L。没有同场景 A/B 证明其他 Preset 能稳定改善画质或性能，因此不盲目替换。
- 未添加负 Mip Bias。Mip Bias 会同时改变纹理细节、闪烁和材质表现，需要与资产 Mip 生成策略一起做 A/B；当前证据不足以安全调整默认值。
- 未增加 DLSS Reactive/Transparency Mask。当前透明面板验证未发现必须使用 mask 才能消除的重影，增加 mask 需要额外全屏 Pass、资源生命周期与每帧成本。
- `alphaUpscalingEnabled=false`。当前颜色链路不承诺超分辨率 Alpha/HUD 通道；UI 在 DLSS 之后叠加。
- `motionVectorsDilated=false`。MotionVector 本身按未膨胀的精确 UV 位移生成；随意设为 `true` 会让 Streamline 按不同语义解释同一纹理。

### DLSS Options 与最优尺寸查询

- 所有字段由单一 `BuildDlssOptions()` 构造，避免 optimal 查询、Options 设置和 Evaluate 使用不同配置。
- Options 缓存键为“模式 + 输出宽 + 输出高”；稳态每帧不再重复 `slDLSSSetOptions`。
- `slDLSSGetOptimalSettings()` 决定渲染尺寸与 optimal/min/max 边界；当前实现不再调用 `slDLSSGetState()`，上文和基线表中的特性显存估算来自已移除的验证驱动。
- `eWarnOutOfVRAM` 被视为可继续但需要记录的告警；其他 Evaluate 失败会回退 TAA 并清理状态。

### `applicationId` 与 `projectId`

`streamline.applicationId` 是 Streamline/NGX 的应用标识，`streamline.projectId` 是开发期项目标识。当前默认 `applicationId=0`、`projectId` 为有效 GUID，用于本地开发和验证阶段的适配器/特性识别。正式发布应换成 NVIDIA 分配的 `applicationId`；`projectId` 仍保留为项目身份，不应使用非法 GUID 或空值。

## 低分辨率与边界行为

- `slDLSSGetOptimalSettings()` 在极小输出下不一定暴露硬件首帧失败：16×16 会返回 optimal 11×11、min 8×8，但首次 Evaluate 返回 error 15（`eErrorNGXFailed`）。
- 引擎统一设置保守门槛：DLSS/DLAA 输出至少 64×36；TAA 不受此门槛限制。
- 32×32 及 16×16 的 DLSS 请求都会在首帧前回退 TAA，Evaluate=0，不产生 NGX 首帧错误或闪帧。
- 64×36 下 Quality/Balanced/Performance/Ultra Performance/DLAA 均可执行。
- 最小化或隐藏窗口产生的 0×0 resize 被忽略，输出不会钳为 1×1 后触发 DLSS 错误。

## 本次修复的问题及其影响

| 问题 | 原影响 | 当前处理 |
| --- | --- | --- |
| MotionVector 使用 jitter 投影却上报无 jitter | 相机/物体运动时边缘重影、历史错位 | 输出无 jitter UV 位移，TAA 单独补 jitter |
| 历史重置不覆盖模式、投影、场景和相机跳变 | 切档/resize/重载后污染或闪烁 | 帧级 `historyReset` 统一清理双方历史 |
| `slDLSSSetOptions` 每帧调用 | 每帧额外 SDK 状态更新 | 缓存模式与输出尺寸，仅变化时设置 |
| Evaluate 失败分支未清理状态 | 后续命令状态污染 | RAII guard 覆盖所有退出路径 |
| 用 `IDXGIDevice` 取 LUID 可能得到空值 | DLSS 支持检查异常 | 使用 `ID3D12Device::GetAdapterLuid()` |
| Renderer 先释放 Streamline 再等 GPU | 析构期间可能仍有待执行命令 | 先销毁 Pipeline 并等待设备 |
| 独立 Runtime 无 UI 时未复制最终颜色 | 窗口黑屏 | 最终颜色复制到后备缓冲并 Present |
| 场景重载后 BVH 仍持旧对象状态 | `.at()` 越界或崩溃 | `RemoveNode()` 不依赖旧场景句柄有效性 |
| GLTF/MTL 透明材质读取丢弃 opacity | 透明验证无法真实进入 Alpha Blend | 保留并应用 opacity |
| 极小输出只在首帧 Evaluate 失败 | 闪现错误并回退 | engine 层前置 64×36 门槛 |
| UI 帧内切档清空当前 `FrameGraphOutput` | `RenderWindowUI` 提前返回，ImGui 缺少 `Render()`，下一帧触发 FrameCount 断言 | 帧内保留当前输出；overlay 每帧 Begin/Render 严格配对 |

## 验证场景与行为

- 场景：`Projects/RenderLab/Content/Scenes/DlssValidation.dsmscene`，包含地面、背景、彩色条、移动立方体、透明面板、方向光和冷暖点光。
- 资源：`Projects/RenderLab/Content/Models/DlssValidation/`，全部为最小可分发 OBJ/MTL fixture。
- 运动行为：稳定类型名 `renderlab.dlss-validation.motion` 与 `renderlab.dlss-validation.transparent-motion`（owner `renderlab.runtime`），由 RenderLab 模块在 `registerModule` 中调用 `World::RegisterBehaviour<T>` 注册；`OnUpdate` 按帧计数以固定 60 Hz 步进，用正弦函数更新 `LocalTransformData.position`。
- 场景以 `behaviours` 数组保存 `{"type": "<稳定类型名>", "enabled": bool}`；加载、复制和重载时由 `World::AddBehaviour(entity, stableTypeName)` 通过注册工厂创建实例。`RenderLabModule` 在 `shutdown` 调用 `DSM::Runtime::UnloadProjectModule("renderlab.runtime")`，清理该 owner 在各 World 中的 Behaviour 实例、类型注册与组件存储，避免留下指向已卸载 DLL 的虚表；组件 schema 目录由 Host 在调用 `shutdown` 之前通过 `RemoveComponentOwner` 撤销。
- 场景中的 `DlssValidationMotionData`（localName `DlssValidation.Motion`）是定义在 RenderLab 模块内的项目组件，通过 `DSM_REGISTER_COMPONENT` 登记，`ValidateDlssValidationComponent()` 会读取它的字段并驱动行为验证场景往返序列化。
- 原验证 harness 负责相机正弦平移/旋转、事件序列、截屏、逐帧 CSV 和统计 JSON；该 harness 已移除，RenderLab 场景、项目组件和运动行为作为项目内容保留。

## 历史验证方法

以下数据由已移除的临时验证驱动采集。工具删除后，当前构建不再提供 `--dlss-validation` 或 `dsm validate-dlss`。

### 测量口径

- 基准必须使用 `--no-vsync`，并在每个样帧 `engine.Update()` 后调用 `IDevice::WaitForIdle()`。
- 若不等待 GPU，`Update()` 只测 CPU 提交，D3D12 队列会把 GPU 成本表现为周期性阻塞：曾出现 P50 2.46 ms、P90 36.27 ms 的假象。
- 若保留 VSync，`Present(1)` 会引入 16.7 ms 节拍，遮蔽渲染成本。
- 当前 summary 的 `frameTimeMethod=cpu-submit-and-device-idle` 表示串行化的 CPU+提交+GPU 完整帧成本；它偏保守，不是理想多帧流水线 FPS。如需真实流水线吞吐，应增加 GPU timestamp 或 Present 间隔采样。

### 历史自动证据

- 逐帧记录模式、渲染/输出尺寸、帧时间、DLSS 估算显存、DXGI Local usage/budget、工作集/私有字节、Debug Layer 错误、Evaluate/失败/Options/VRAM 告警；
- 生命周期场景覆盖 resize/restore、相机 teleport/restore、FOV change/restore、六档切换和场景重载；
- Nsight Graphics 2026.4.1 捕获验证每帧一次 `NVSDK_NGX_D3D12_EvaluateFeature`，确认资源对象与 DLSS 后处理顺序；
- 连续 6 帧 PNG 计算全图/透明面板时间 MAE、Laplacian 方差和相对 TAA 差异。

### 历史自动证据不能证明的内容

- MAE/Laplacian 只能证明局部时间稳定、像素变化幅度和清晰度差异，不能代替人工判断“看起来是否自然”；
- 透明材质高频细节、粒子、反射、细长几何边缘和真实内容中的长期稳定性仍需要人工目视或更多专用场景；
- 运行间 GPU 频率、系统负载和驱动行为会导致 Sponza 等静态场景出现漂移，单次档位快慢不能当作普遍加速比。

## RTX 4060 Laptop 8 GB 历史基线

以下数据均在 Release、RTX 4060 Laptop GPU、7957 MB、无 VSync、每帧等待设备下获得，代表移除验证模块前的结果。

### 验证场景：1600×1024，1000 帧，60 预热

| 管线 | 模式 | Mean/ms | P50/ms | P90/ms | P99/ms | Max/ms | >33.3ms | DLSS 估算 VRAM/MB | DXGI 峰值/GB |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Forward | TAA | 3.57 | 3.31 | 5.11 | 7.40 | 17.92 | 0 | 0 | 0.92 |
| Forward | DLSS Quality | 3.62 | 3.61 | 4.00 | 4.90 | 7.88 | 0 | 72.4 | 0.90 |
| Forward | DLSS Balanced | 3.76 | 3.69 | 4.20 | 5.67 | 8.27 | 0 | 72.4 | 0.88 |
| Forward | DLSS Performance | 3.89 | 3.78 | 4.34 | 5.09 | 6.06 | 0 | 92.5 | 0.89 |
| Forward | DLSS Ultra | 3.77 | 3.74 | 4.24 | 5.18 | 6.13 | 0 | 83.2 | 0.87 |
| Forward | DLAA | 4.15 | 4.09 | 4.66 | 5.88 | 12.34 | 0 | 72.4 | 0.95 |
| Deferred | TAA | 3.17 | 3.11 | 3.67 | 4.50 | 7.47 | 0 | 0 | 0.96 |
| Deferred | DLSS Quality | 3.95 | 3.78 | 4.56 | 5.80 | 12.00 | 0 | 72.4 | 0.91 |
| Deferred | DLSS Balanced | 4.62 | 4.52 | 5.42 | 6.46 | 8.07 | 0 | 72.4 | 0.90 |
| Deferred | DLSS Performance | 4.24 | 4.17 | 4.78 | 6.13 | 10.21 | 0 | 92.5 | 0.90 |
| Deferred | DLSS Ultra | 3.93 | 3.88 | 4.41 | 5.26 | 6.33 | 0 | 83.2 | 0.88 |
| Deferred | DLAA | 4.56 | 4.44 | 5.26 | 6.55 | 8.21 | 0 | 72.4 | 0.98 |

全 12 组合：Evaluate=1000、失败=0、稳态 Options 重设=0、VRAM 告警=0、长帧=0；DXGI 预算约 7.02 GB，进程私有字节峰值约 1.70 GB。

### Sponza100Lights：1600×1024，300 帧

| 管线 | TAA P50 | Quality | Balanced | Performance | Ultra | DLAA |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Forward | 10.26 | 9.51 | 8.95 | 11.92 | 8.90 | 12.49 |
| Deferred | 12.22 | 12.62 | 8.25 | 9.77 | 14.06 | 10.34 |

单位 ms。所有 DLSS 模式 Evaluate=300、失败=0、VRAM 告警=0；TAA 与 Deferred Ultra 各出现 1 个孤立 >33.3 ms 帧。该静态场景存在跨进程频率漂移，表中结果用于展示工作负载差异，不直接作为跨模式稳定加速比。

### 4K 3840×2160：300 帧

| 管线 | TAA P50 | Quality | Balanced | Performance | Ultra | DLAA |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Forward | 11.51 | 17.60 | 15.40 | 18.71 | 17.25 | 17.67 |
| Deferred | 11.90 | 17.04 | 16.68 | 20.06 | 17.44 | 19.79 |

单位 ms。4K 估算 DLSS 特性显存：Quality/Balanced/DLAA≈323.2 MB、Performance≈456.0 MB、Ultra≈408.6 MB；DXGI 使用峰值最高 2.60 GB、进程私有字节峰值 3.27 GB，VRAM 告警=0。仅 Forward Quality 有 1 个 63.99 ms 孤立长帧。

这组结果表明：简化场景的完整帧成本中，DLSS 的固定推理与同步开销大于降低分辨率节省的着色成本，所以在 4K 也不自动快于 TAA。真实项目若像素着色/材质开销更高，画质与性能档位选择应基于项目自己的同分辨率、同 VSync 口径 A/B。

## 画质自动指标

验证场景 6 帧连续截图（1600×1024）：

- 透明面板区域时间 MAE：TAA≈0.67，DLSS 四档≈0.70–0.85，DLAA≈0.66；
- Laplacian 方差：TAA≈6.7–7.1，Quality≈12.1–13.1，Balanced≈11.6–12.3，Performance≈13.7–14.2，Ultra≈12.0–12.5，DLAA≈15.9–16.1。

人工查看 Forward/Deferred 截图和透明面板裁切可见轮廓稳定、透明区域无明显粗重双影或块状历史污染；DLSS/DLAA 比 TAA 更锐，Ultra 最软。该结论只针对当前验证 fixture 与截图帧，不能替代其他内容的视觉验收。

## 已知问题与后续调优方向

- RenderDoc 1.47 注入与 Streamline DLSS 的适配器/代理路径冲突，支持查询得到 `NoSupportedAdapterFound`；本机验证改用 Nsight Graphics 2026.4.1。若未来必须使用 RenderDoc，需要单独验证 interposer 与调试器注入兼容性。
- Sponza 静态场景出现运行间 GPU 频率/调度漂移。需要稳定的项目级性能报告时，应在同一进程内交替运行各模式和 TAA 多轮，并记录 GPU 时钟、温度、电源状态。
- 当前串行化帧时间偏保守；若需要与外部 FPS 工具对齐，应增加 GPU timestamp query 或统计 Present 间隔。
- Preset、Mip Bias、Reactive/Transparency Mask 仍需真实复杂场景 A/B 后再调整；任何新 Hint 纹理都必须接入 RenderGraph 完整读写生命周期，不能只加 Streamline Tag。
- 粒子、细线、透明叠加、反射和移动光源等更困难内容应建立额外验证场景；本 fixture 主要证明基础时序、透明面板和稳定运动路径。
- 透过多半透面板看到的“淡蓝色描边”并非 TAA/DLSS 历史伪影。固定管线公式为 `out = alpha * glassColor + (1 - alpha) * opaqueColor`，不会在背景轮廓周围产生超调；关闭透明层与压薄后方不透明长方体的对照测试可确认，该条淡色边来自彩色柱和背板自己的侧面/顶面受光后被蓝色透明层染色。若验证场景需要纯平面背景，应使用单面 Quad/Plane，或降低后方物体厚度、透明材质饱和度与 Alpha；保留有厚度的柱子时，该边缘是正常的三维着色与透明合成结果。

## 手工复测

```powershell
# 手工运行
python Engine\Tools\dsm.py run Projects\RenderLab\RenderLab.dsmproj

# 手工打开 Editor
python Engine\Tools\dsm.py editor Projects\RenderLab\RenderLab.dsmproj
```

运行时仍可通过 `--upscaler=...`、`--resolution=WxH`、`--no-vsync`、`--debug-layer` 等常规参数启动；需要外部性能或 GPU 证据时，使用 Nsight Graphics、FrameView 或新增独立的开发验证工具。原自动验证的原始证据保存在 `.tmp/verification/dlss-validation/`，这些是忽略的临时产物，文档只保存路径和摘要。

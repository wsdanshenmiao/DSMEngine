状态：completed | 最后更新：2026-12-11
当前里程碑：M4 完成
下一步：无
阻塞与待确认：无
最近一次有效验证：RTX 4060 Laptop 8 GB 上完成验证场景 1000 帧、Sponza 300 帧、4K 300 帧、生命周期 Debug Layer、Nsight GPU capture、连续截图差分、Debug/Release 构建及 Editor UI 切档修复后的 Debug 构建与 headless 验证
本轮需要先读的文件：`Docs/Architecture/ModuleGraph.md`、`Engine/Source/Runtime/Render/Public/Upscaler/UpscalerContext.h`、`Engine/Source/Runtime/EngineRuntime/Private/DlssValidation.cpp`、`Projects/RenderLab/Source/RenderLabDlssValidationScripts.cpp`、`Engine/Tools/ValidateDlss.ps1`

# DLSS 画面验证、参数调优与性能显存评估

## 摘要 (Summary)

为 Forward 和 Deferred 光栅化管线建立可重复的 DLSS 验证入口，覆盖相机平移/旋转、脚本驱动物体运动、透明面板、尺寸变化、相机跳变、FOV 变化、模式切换和场景重载。修复 MotionVector 抖动契约、TAA/DLSS 历史重置、Streamline 状态清理、Options 重复设置、资源析构顺序、独立 Runtime Present 和场景重载 BVH 残留等问题。

验证驱动保留在 `EngineRuntime`，因为 D3D12 读回、DXGI 显存查询、Debug Layer 计数和 Streamline 运行时统计属于引擎诊断能力。RenderLab 项目通过公开的 `NativeScript`/`NativeScriptComponent` 契约注册验证运动脚本，负责动态物体和透明面板；验证场景与最小 OBJ/MTL fixture 位于 RenderLab 内容目录，默认启动场景未改。

长期分析文档：[`Docs/Knowledge/DlssIntegrationAndValidation.md`](../../Knowledge/DlssIntegrationAndValidation.md)。

## 背景 (Context)

- 测试硬件：NVIDIA GeForce RTX 4060 Laptop GPU，7957 MB 可用显存；分辨率覆盖 16×16、32×32、64×36、1600×1024 与 3840×2160。
- 目标管线：Forward、Deferred；模式：TAA、DLSS Quality/Balanced/Performance/Ultra Performance、DLAA。
- 核心实现：`Engine/Source/Runtime/Render/Public|Private/Upscaler`、`Render/Public|Private/Renderer`、`Render/Public/Renderer/CommonPass/{MotionVectorPass,TaaPass}`。
- `sl.dlss` 经 Streamline 2.14.16 调用；DLSS 接收线性 HDR、渲染分辨率 SceneColor、Depth 和无 jitter UV MotionVector，ToneMapping 在 DLSS 后执行，UI 不进入 DLSS 输入。
- 项目模块 SDK 不暴露 Render/RHI/Streamline 内部；验证 harness 保留在 EngineRuntime，RenderLab 侧只承载项目脚本和场景资源。
- 本机 RenderDoc 1.47 注入会令 Streamline DLSS 支持查询返回 `support=6`（`NoSupportedAdapterFound`），因此使用可脚本化的 Nsight Graphics 2026.4.1 作为等价 GPU capture 工具。

## 实施计划 (Implementation Plan)

### M1 核心时序与生命周期

- 在 `UpscalerContext` 中统一构造 `DLSSOptions`，仅在模式、输出尺寸或资源重建后设置，稳态每帧 0 次。
- 校验 `slDLSSGetOptimalSettings()` 的 optimal/min/max，增加输出低于 64×36 时的前置回退，避免 NGX 首帧错误 15。
- 所有 Evaluate 退出路径通过 guard 清理命令列表状态，并统计评估次数、失败、Options 设置、VRAM 告警、状态查询和估算显存。
- MotionVector 改为无 jitter 当前帧到上一帧 UV 位移；TAA 补偿当前 jitter；场景、投影、相机跳变和尺寸变化统一触发历史重置。
- 修正 Renderer 析构顺序、最小化窗口尺寸、独立 Runtime Present 与场景重载时 BVH 叶节点残留。

### M2 场景与脚本

- 新增 `Projects/RenderLab/Content/Scenes/DlssValidation.dsmscene` 与 `Content/Models/DlssValidation/` 最小网格/透明材质。
- 公开 `NativeScript` 生命周期接口及脚本类型注册/绑定 API；`NativeScriptComponent` 序列化 `scriptType`，场景加载、复制和重载时重新绑定工厂实例。
- RenderLab 模块注册 `renderlab.dlss-validation.motion` 与 `renderlab.dlss-validation.transparent-motion`，以固定 60 Hz 步进按正弦函数更新 Transform。
- 新增 `Engine/Tools/ValidateDlss.ps1`、`DlssValidation` CLI、逐帧 CSV/统计 JSON、无损 PNG 和 Nsight capture 自动化。
- 验证帧时间使用 `--no-vsync` 加 `WaitForIdle()`，记录 `frameTimeMethod=cpu-submit-and-device-idle`，避免把队列积压或 60 Hz VSync 误测成渲染成本。

### M3 画质与参数

- 连续 6 帧截图覆盖移动相机、移动立方体和透明面板，计算全图/面板时间 MAE、Laplacian 方差及相对 TAA 差异。
- 检查 Preset、Mip Bias、`motionVectorsDilated`、Reactive/Transparency Hint 的必要性；无 A/B 收益证据时不新增资源 Pass 或改变默认。
- 通过 Nsight metadata、函数序列和对象列表确认每帧一次 `NVSDK_NGX_D3D12_EvaluateFeature`，并在 DLSS 后执行后处理、ToneMapping、UI/最终拷贝。

### M4 性能、显存与收口

- 验证场景 1000 帧、Sponza100Lights 300 帧、4K 300 帧覆盖 Forward/Deferred 全部六种模式。
- 统计 mean/P50/P90/P99/max、长帧、`eWarnOutOfVRAM`、`slDLSSGetState()` 估算显存、DXGI Local usage/budget、进程工作集与私有字节。
- 执行 Debug Layer 生命周期事件、Debug/Release 构建、Shader include 检查和 `git diff --check`。

## 验证 (Validation)

默认工作目录：仓库根目录。

```powershell
cmake --build build/cmake/renderlab --config Debug --target RenderLabModule DSMEngineHost --parallel 8
cmake --build build/cmake/renderlab --config Release --target RenderLabModule DSMEngineHost --parallel 8
.\Engine\Tools\ValidateDlss.ps1 -Configuration Release -Frames 1000 -Warmup 60 -Screenshots -ScreenshotFrames 6 -OutputDirectory .tmp/verification/dlss-validation/final-fixture-1000-synced
.\Engine\Tools\ValidateDlss.ps1 -Configuration Release -Scene /Game/Scenes/Sponza100Lights.dsmscene -Frames 300 -Warmup 60 -OutputDirectory .tmp/verification/dlss-validation/final-sponza-300-synced
.\Engine\Tools\ValidateDlss.ps1 -Configuration Release -Resolution 3840x2160 -Frames 300 -Warmup 60 -OutputDirectory .tmp/verification/dlss-validation/final-4k-300-synced
.\Engine\Tools\ValidateDlss.ps1 -Configuration Release -Frames 30 -Warmup 10 -Screenshots -NsightCapture -OutputDirectory .tmp/verification/dlss-validation/final-capture
.\Engine\Tools\ValidateDlss.ps1 -Configuration Debug -Scenario events -Pipelines forward -Modes taa -Frames 240 -DebugLayer -OutputDirectory .tmp/verification/dlss-validation/final-events-forward-debug-layer
.\Engine\Tools\ValidateDlss.ps1 -Configuration Debug -Scenario events -Pipelines deferred -Modes taa -Frames 240 -DebugLayer -OutputDirectory .tmp/verification/dlss-validation/final-events-deferred-debug-layer
.\Engine\Tools\CheckShaderIncludes.ps1
git diff --check
```

主要证据：

- 1000 帧矩阵与截图：`.tmp/verification/dlss-validation/final-fixture-1000-synced/`
- 截图像素统计：`.tmp/verification/dlss-validation/final-fixture-1000-synced/image-metrics.json`
- Sponza 矩阵：`.tmp/verification/dlss-validation/final-sponza-300-synced/`
- 4K 矩阵：`.tmp/verification/dlss-validation/final-4k-300-synced/`
- Nsight capture 与 metadata：`.tmp/verification/dlss-validation/final-capture/captures/`
- Debug Layer 事件矩阵：`.tmp/verification/dlss-validation/final-events-{forward,deferred}-debug-layer/`
- 低分辨率边界：`.tmp/verification/dlss-validation/lowres-final-{16x16,32x32,64x36}/`

## 进展 (Progress)

- [x] M1 核心时序、低分辨率保护与生命周期修复。
- [x] M2 验证场景、RenderLab 原生脚本、CLI 与自动化脚本。
- [x] M3 GPU capture、连续截图、像素指标与参数取舍。
- [x] M4 1000/300/4K 性能显存矩阵、Debug Layer、文档和技术债收口。
- [x] 后续修复：UI 帧内切档不再清空当前帧 `FrameGraphOutput`，并保证 RuntimeOverlay 的 BeginFrame/Render 配对。

## 意外与发现 (Surprises & Discoveries)

- 初始逐帧计时只包住 CPU 提交，D3D12 队列会把 GPU 成本变成周期性 CPU 长帧，P50 可低至 2.46 ms 而 P90 达 36 ms。改为无 VSync、每样帧 `WaitForIdle()` 后分布稳定；这是保守的串行帧成本，不等同于理想流水线吞吐。
- 16×16 时 `slDLSSGetOptimalSettings()` 返回成功，但首帧 `slEvaluateFeature` 返回 error 15。引擎层统一要求输出至少 64×36，16×16 与 32×32 均在首帧前回退 TAA 且 Evaluate=0，64×36 六档均可用。
- RenderDoc 1.47 注入与 Streamline 的 DXGI/NGX 路径冲突；Nsight Graphics 2026.4.1 能稳定生成 capture，并为 metadata 移除包含本机环境变量的 `process_environment` 字段。
- Nsight 个别运行在 capture 文件写完后不退出；`ValidateDlss.ps1` 增加 watchdog，在文件大小稳定后回收挂起的 `ngfx.exe`。
- 简化验证场景的光栅工作量很小，DLSS/DLAA 固定 ML 开销远大于 TAA，TAA 更快是合理结果；Sponza 中部分 DLSS 档可摊薄开销，但静态场景运行间频率存在漂移。
- 项目模块可注册脚本工厂，但脚本对象虚表位于项目 DLL；模块关闭时必须先解绑活动场景脚本再反注册并卸载模块。RenderLab `ShutdownModule` 已按此处理。
- 在 Editor 的 ImGui 绘制阶段切到 DLSS 时，原 `SetUpscalerMode()` 立即清空 `m_FrameGraphOutput`，使 `RenderWindowUI()` 以空颜色提前返回并跳过 `ImGui::Render()`，下一帧触发 `g.FrameCountEnded == g.FrameCount` 断言。现改为当前帧输出保留到下一帧 Render 前，并为 overlay 增加显式帧生命周期配对。
- 验证场景中透过蓝色透明面板看到的淡蓝描边经无玻璃/压薄不透明体对照确认，来源是后方彩色柱和背板自身的侧面/顶面受光后被透明层染色，而非 TAA/DLSS 或 MotionVector 历史残影；固定 Alpha Blend 在静态边缘没有颜色超调。

## 决策记录 (Decision Log)

- 保留 `UpscalerMode` 和 `DSMProjectModuleApiV2` C ABI 不变；新增的是 Scene 公共 C++ 脚本注册/绑定接口。
- 将 D3D12 读回、DXGI、Streamline 统计与相机验收保留在 EngineRuntime；将物体/透明面板运动和场景内容放入 RenderLab。
- 保留 Streamline 2.14.16 推荐 Preset：Quality/Balanced/DLAA=K、Performance=M、Ultra Performance=L；未添加 Mip Bias 或 Reactive/Transparency Mask。
- `motionVectorsDilated=false` 与当前明确的无 dilation UV 位移一致；没有证据表明透明面板需要额外 mask Pass，避免无依据增加 RenderGraph 资源和全屏 Pass。
- 性能入口默认禁用 VSync，并串行等待设备完成；`-VSync` 可保留垂直同步路径但不再作为跨模式原始成本对比基线。

## 结果与复盘 (Outcomes & Retrospective)

### 最终性能与显存

验证场景 1600×1024，1000 帧、60 预热、无 VSync、每帧等待设备：

- Forward P50/ms：TAA 3.31，Quality 3.61，Balanced 3.69，Performance 3.78，Ultra 3.74，DLAA 4.09。
- Deferred P50/ms：TAA 3.11，Quality 3.78，Balanced 4.52，Performance 4.17，Ultra 3.88，DLAA 4.44。
- 全矩阵 DLSS Evaluate=1000、失败=0、稳态 Options 重设=0、VRAM 告警=0、>33.3 ms 长帧=0。
- `slDLSSGetState()` 估算 DLSS Feature 显存约 72.4 MB（Quality/Balanced/DLAA）、92.5 MB（Performance）、83.2 MB（Ultra）；DXGI Local 使用峰值最高 0.98 GB，预算约 7.02 GB；进程私有字节峰值约 1.70 GB。

Sponza100Lights 1600×1024，300 帧：

- Forward P50/ms：TAA 10.26，Quality 9.51，Balanced 8.95，Performance 11.92，Ultra 8.90，DLAA 12.49。
- Deferred P50/ms：TAA 12.22，Quality 12.62，Balanced 8.25，Performance 9.77，Ultra 14.06，DLAA 10.34。
- 所有 DLSS 模式 Evaluate=300、失败=0、VRAM 告警=0；TAA 与 Deferred Ultra 各有 1 个 >33.3 ms 孤立长帧，其余为 0。静态场景跨进程频率波动较明显，不把单次档位差异宣称为普遍加速比。

4K 3840×2160，300 帧：

- Forward P50/ms：TAA 11.51，Quality 17.60，Balanced 15.40，Performance 18.71，Ultra 17.25，DLAA 17.67。
- Deferred P50/ms：TAA 11.90，Quality 17.04，Balanced 16.68，Performance 20.06，Ultra 17.44，DLAA 19.79。
- 估算 DLSS Feature 显存：323.2 MB（Quality/Balanced/DLAA）、456.0 MB（Performance）、408.6 MB（Ultra）。
- DXGI Local 峰值最高 2.60 GB，进程私有字节峰值 3.27 GB，VRAM 告警=0；仅 Forward Quality 出现 1 个 63.99 ms 孤立长帧，其余未超 33.3 ms。
- 同一 4K 分辨率下 RTX 4060 Laptop 上 DLSS 帧时间高于 TAA 约 4–8 ms，说明当前简化场景中固定 DLSS ML 开销超过降分辨率节省的着色成本；这不是显存不足或调用失败。

### 画质证据

- 连续 6 帧透明面板区域时间 MAE：TAA≈0.67，DLSS 四档≈0.70–0.85，DLAA≈0.66；没有出现单档异常跳变或历史残留。
- Laplacian 方差：TAA≈6.7–7.1，Quality≈12.1–13.1，Balanced≈11.6–12.3，Performance≈13.7–14.2，Ultra≈12.0–12.5，DLAA≈15.9–16.1；DLAA/DLSS 比 TAA 更锐，Ultra 最软。
- 人工查看 Forward/Deferred 最终截图及透明面板裁切：轮廓稳定，无明显重影、块状历史污染或透明边缘撕裂。该结论不等同于所有高频内容、粒子或长期人工观感均已验收。
- Nsight capture 中 Forward/Deferred 均为捕获帧 18、1600×1024、`NVSDK_NGX_D3D12_EvaluateFeature` 恰好 1 次；对象列表包含 `Frame.SceneColor`、`Frame.TemporalColor`、`Frame.Color`、`Geometry.Depth`、`MotionVector`、`PostEffect.Temp0/1`，DLSS 后接后处理与 ToneMapping。

### Debug Layer 与剩余风险

- Forward/Deferred 240 帧生命周期事件均包含 resize/restore、相机 teleport/restore、FOV 变化、六档切换和场景重载，Debug Layer `errorsDelta=0`。事件帧中的长耗时来自同步等待初始化/Pipeline 重建，不作为性能数据。
- RenderDoc 因与 Streamline 代理冲突未完成 capture，使用 Nsight Graphics 2026.4.1 替代；metadata 已确认无 `process_environment`。
- 当前帧时间测量采用串行设备等待，偏保守；若需真实流水线 FPS，应另加 GPU timestamp 或 Present 间隔分析。
- Sponza 静态场景存在 GPU 频率/调度漂移；若需要稳定加速比结论，应在同进程交替采样多轮并隔离电源状态。
- 透明材质高频细节、粒子、复杂真实项目场景仍需人工目视补充；自动 MAE/Laplacian 只能证明局部时间稳定与清晰度变化，不能替代主观画质验收。

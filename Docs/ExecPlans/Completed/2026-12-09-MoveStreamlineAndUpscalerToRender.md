# 将 Streamline 与 Upscaler 收敛到 Render 层

状态：completed

## 摘要 (Summary)

把 Streamline 生命周期、DLSS 评估、时间 jitter 和超分设置统一放到 Render 层，移除 Graphics 对 Streamline 和 Upscaler 的所有依赖。重构后依赖方向必须严格保持 `Render -> Graphics`，Graphics 只暴露设备、命令列表、纹理和通用状态跟踪能力。

## 背景 (Context)

- 当前 `StreamlineContext` 位于 `Runtime/Graphics`，但其接口包含相机矩阵、jitter、UpscalerMode 和 DLSS 语义。
- `D3D12-Device.cpp` 直接调用 `StreamlineContext::SetDevice()`，形成 Graphics 对上层超分实现的反向概念依赖。
- `UpscalerSettings` 位于 Graphics，但只被 Render 和项目入口使用。
- `TemporalJitter` 已在 Render，位置正确。
- RendererDX12 同时位于 Render 层，能够在 D3D12 Device 创建后、SwapChain 创建前绑定 Streamline。

## 实施计划 (Implementation Plan)

1. 将 `StreamlineContext.h/.cpp` 移动到 `Runtime/Render/Upscaler`，并重命名为 `UpscalerContext`。
2. 将 `UpscalerSettings.h` 移动到 `Runtime/Render/Upscaler`。
3. 从 `D3D12::Device` 删除 Streamline include 和 `SetDevice` 调用。
4. 在 `RendererDX12` 创建 D3D12 设备后立即通过 `IDevice::GetNativeObject()` 绑定 Streamline。
5. 更新 DSMEngine、GraphicsRenderer、FrameContext、TaaPass 和项目的 include 路径。
6. Graphics 不得出现 Streamline、DLSS、Upscaler 或 Render 头文件依赖。
7. 用 include 扫描验证 `Engine/Source/Runtime/Graphics` 不再引用 `Runtime/Render` 或 Streamline。

## 验证 (Validation)

- `xmake build RenderLab`
- `xmake build RayTracing`
- `.\Tools\CheckShaderIncludes.ps1`
- `rg -n "Runtime/Render|Streamline|Upscaler|DLSS" Engine/Source/Runtime/Graphics -g "*.h" -g "*.cpp"` 应无结果。
- `xmake run RenderLab --project Projects\RenderLab\RenderLab.dsmproj --smoke-frames 10 --upscaler=taa`
- `xmake run RenderLab --project Projects\RenderLab\RenderLab.dsmproj --smoke-frames 10 --upscaler=dlss-quality`
- Deferred DLSS smoke。
- 检查应用关闭无 Streamline 访问冲突。

## 进展 (Progress)

- [x] 完成依赖方向分析并创建计划。
- [x] 移动文件并更新 include。
- [x] 上移 D3D12 设备绑定。
- [x] 完成依赖扫描和运行验证。

## 意外与发现 (Surprises & Discoveries)

- `StreamlineContext` 同时暴露 TAA/DLSS 共用状态和 DLSS 专用方法，直接保留原名会继续制造概念混乱。
- 最终将公共名称收敛为 `UpscalerContext`，采用中性的 `UpscalerEvaluateDesc`、`GetRenderExtent`、`Evaluate`、`ResetHistory` 和 `ReleaseResources`。

## 决策记录 (Decision Log)

- Streamline 属于渲染特性编排，不属于 RHI。
- RendererDX12 位于 Render 层，负责设备创建后的 Streamline 绑定。
- Graphics 可以暴露原生对象和通用状态同步接口，但不能知道具体超分 SDK。
- 公共抽象使用 `UpscalerContext`，Streamline 仅作为实现细节留在 `.cpp` 和资源部署中。

## 结果与复盘 (Outcomes & Retrospective)

- 新目录为 `Runtime/Render/Upscaler`，包含 `UpscalerContext`、`UpscalerSettings` 和 `TemporalJitter`。
- Graphics 扫描无 `Runtime/Render`、Streamline、Upscaler 或 DLSS 引用；Render 中保留 28 处对 Graphics 的合法依赖。
- `xmake build RenderLab` 与 `xmake build RayTracing` 通过。
- Forward TAA、Forward DLSS Quality、Deferred DLSS Quality 均完成 10 帧 `--debug-layer` smoke，D3D12 验证错误为 0。
- 删除临时 `AssumeTextureState()` 接口；依赖显式 `CommitBarriers()` 和 `ClearState()` 的路径完成 300 帧 DLSS 回归，无状态或 barrier 错误。

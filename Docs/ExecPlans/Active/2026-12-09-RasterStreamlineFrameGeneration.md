# 光栅化管线接入 2x DLSS Frame Generation

```text
状态：draft | 最后更新：2026-12-19
当前里程碑：计划草案完成，尚未进入实现。
下一步：确认前置 DLSS SR/DLAA 交付条件，随后从 Streamline 依赖与接口接入开始实施。
阻塞与待确认：需确认依赖计划落地状态及启用 HAGS 的 RTX 4060 验证环境。
最近一次有效验证：尚未执行运行验证，仅完成草案。
本轮需要先读的文件：本计划「实施计划」「验证」、`Docs/ExecPlans/Completed/2026-12-09-RasterStreamlineDlssSrDlaa.md`。
```

## 摘要 (Summary)

在光栅化 DLSS SR/DLAA 计划完成后，为 Forward 和 Deferred 增加 2x DLSS Frame Generation 和 Reflex。只覆盖主窗口，不实现 Multi Frame Generation，不修改 RayTracing 项目。

## 背景 (Context)

- 本计划依赖 `2026-12-09-RasterStreamlineDlssSrDlaa.md` 已建立 Streamline、代理 SwapChain、线性 HDR、Depth 和 MotionVector。
- 当前 UI 直接绘制到交换链后备缓冲，尚没有 HUD-less Color 和 UI Color/Alpha 资源。
- 当前机器为 RTX 4060 Laptop，可验证 2x Frame Generation，不能验证 RTX 50 专属 Multi Frame Generation。

## 实施计划 (Implementation Plan)

1. 加入 `sl.dlss_g`、`sl.reflex` 和 `nvngx_dlssg.dll`，在 Streamline 初始化中加载 `kFeatureDLSS_G` 与 `kFeatureReflex`。
2. 增加 `FrameGenerationSettings` 与 `GraphicsRenderer::SetFrameGenerationEnabled()`，只暴露 2x 模式。
3. 将 ToneMapping 输出定义为 HUD-less Color；UI 渲染到全分辨率透明 UI Color/Alpha 纹理并以预乘 Alpha 合成。
4. 每帧标记 Depth、MotionVector、HUD-less Color 和 UI Color/Alpha，使用统一 FrameToken、ViewportHandle 和帧序号。
5. 只设置一次 CommonConstants；接入 Reflex 模拟/渲染标记和 `slReflexSleep`。
6. Frame Generation 切换、窗口缩放、暂停、加载、菜单、全屏切换和 Alt-Tab 时关闭生成并正确重建代理 SwapChain。
7. 不支持 HAGS、插件缺失、驱动不满足或状态异常时永久回退到不生成帧模式并记录原因。

## 验证 (Validation)

- 在启用 HAGS 的 RTX 4060 上验证 Forward/Deferred 的开启、关闭和重复切换。
- `slDLSSGGetState` 返回 OK，外部 FPS/FrameView 显示 2x 生成帧生效。
- 验证 UI、透明边缘、窗口缩放和 HUD 无重影或错位。
- 验证暂停、Alt-Tab、分辨率切换和 SwapChain 重建无死锁或设备错误。
- 模拟 HAGS 关闭、插件缺失和硬件不支持，确认自动回退。
- 确认不存在 Multi Frame Generation 路径。

## 进展 (Progress)

- [x] 完成 draft 计划。
- [ ] 等待 DLSS SR/DLAA 计划完成。

## 意外与发现 (Surprises & Discoveries)

待实施过程中补充。

## 决策记录 (Decision Log)

- 仅实现 2x Frame Generation，不实现 Multi Frame Generation。
- 使用 Streamline 和 Reflex，不直接调用 NGX Frame Generation。
- Frame Generation 只应用于主窗口；额外 ImGui 平台窗口保持原生。

## 结果与复盘 (Outcomes & Retrospective)

待完成。

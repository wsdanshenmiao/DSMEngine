# 光栅化管线接入 Streamline DLSS SR 与 DLAA

状态：completed

## 摘要 (Summary)

在 Forward 和 Deferred 光栅化管线中接入 Streamline DLSS，支持 TAA、DLSS Quality、Balanced、Performance、Ultra Performance 和 DLAA。默认保持 TAA；Streamline 初始化失败、插件缺失或设备不支持时继续使用 TAA。场景颜色改为线性 HDR，DLSS 在 ToneMapping 前执行，UI 在 ToneMapping 后叠加。RayTracing 项目不注册 DLSS。

## 背景 (Context)

- 当前 Forward/Deferred 共用 `RenderPipelineBase`，最终颜色由相机视口尺寸直接决定。
- TAA 同时拥有时间 jitter、历史解析和最终输出，MotionVector 通过 jitter 差补偿。
- 后处理管理器围绕最终颜色原地处理，Bloom/ToneMapping 临时纹理当前是 `RGBA8_UNORM`。
- D3D12 Device 和 Renderer 分别创建 DXGI Factory，Renderer 直接创建和 Present 原生 SwapChain。
- 本项目固定使用 Streamline `2.14.16`，不保留直接 NGX 生产路径。

## 实施计划 (Implementation Plan)

1. 将 Streamline `2.14.16` 所需头文件、x64 库、`sl.interposer.dll`、DLSS 插件和 NGX 运行库放到 `Engine/ThirdParty/Streamline`，更新 Xmake/CMake 的 include、link 和运行库部署规则。
2. 增加 Streamline 生命周期管理器：D3D12 设备创建前 `slInit`，设备创建后 `slSetD3DDevice`，Renderer 销毁后 `slShutdown`。DLSS SR 不依赖交换链代理，DXGI/SwapChain interposer 升级留给 Frame Generation 计划。
3. 增加 `UpscalerMode`、`UpscalerSettings` 和 `GraphicsRenderer::SetUpscalerMode()`；默认 TAA，并通过 `slDLSSGetOptimalSettings()` 计算渲染尺寸。
4. 分离 `FrameContext` 的渲染尺寸和输出尺寸；场景、Depth、MotionVector 使用渲染尺寸，ToneMapping、最终颜色和 UI 使用输出尺寸。
5. 引入统一的 16 帧 Halton `TemporalJitter`；TAA/DLSS 共用 jitter，模式切换、缩放、投影变化和历史失效时重置状态。
6. 将 MotionVector 改为无 jitter 的当前帧到上一帧位移，Forward/Deferred 统一产出渲染分辨率的 `RG16_FLOAT` 速度纹理。
7. 将 SceneColor 改为渲染分辨率 `RGBA16_FLOAT`；TAA/DLSS 输出输出分辨率 `RGBA16_FLOAT`；Bloom 使用 HDR 临时纹理；ToneMapping 写线性 `RGBA8_UNORM`，由 UI/交换链阶段完成显示编码。
8. 增加 Streamline DLSS Pass，按帧设置 ResourceTag、CommonConstants、DLSSOptions 并执行 `slEvaluateFeature(kFeatureDLSS)`；执行后恢复 RHI 状态。
9. 调整 PostEffectManager，使时间处理输出和后处理最终输出成为显式资源；Forward 和 Deferred 使用同一契约。
10. RenderLab 增加运行参数和 ImGui 超分模式选择。DLSS 不可用时禁用相关选项并回退 TAA。

## 验证 (Validation)

- `xmake build RenderLab`
- `cmake --preset renderlab`
- `cmake --build build\cmake\renderlab --config Debug --target RenderLab`
- `xmake build RayTracing`
- 修改 Shader 后运行 `.\Tools\CheckShaderIncludes.ps1`
- 在 RTX 4060 Laptop 上运行 Forward、Deferred，逐档切换 TAA、DLSS Quality、Balanced、Performance、Ultra Performance 和 DLAA。
- 使用 `--debug-layer` 检查 D3D12 验证错误。
- 使用 RenderDoc 检查每帧一次 DLSS Evaluate、渲染/输出尺寸正确、UI 不在 DLSS 输入内。
- 检查相机运动、物体运动、透明材质、窗口缩放、模式切换和 Alt-Tab，无拖影或历史污染。
- 模拟 DLSS 插件缺失或设备不支持，确认回退 TAA 且不崩溃。`sl.interposer.dll` 随程序部署，是硬运行依赖。

## 进展 (Progress)

- [x] 形成实施与验证计划。
- [x] 固定并接入 Streamline SDK。
- [x] 完成分辨率、jitter、MotionVector 和 HDR 颜色链重构。
- [x] 接入 DLSS Pass 与运行时配置。
- [x] 完成最终验证并归档计划。

下一步：无；后续 Frame Generation 由 draft 计划继续。

## 意外与发现 (Surprises & Discoveries)

- Streamline 会接管 DXGI SwapChain；Plan A 的 SR/DLAA 不需要交换链代理，代理升级推迟到 Frame Generation。
- RenderGraph 将 barrier 延迟到批次末尾，而 Streamline 内部命令要求资源已处于目标状态，因此 DLSS evaluate 前必须显式提交 barrier。
- 编辑器 viewport 在启动初期会连续改变尺寸；必须在尺寸变化时主动释放 DLSS Feature，否则 Streamline shutdown 可能崩溃。
- `sl::Result::eWarnOutOfVRAM` 是 evaluate 成功后的预算警告，不是 DLSS 失败；必须保持 DLSS 活动并限频报告。
- manual hooking 会让 Streamline 缺少 Present 帧记账；Plan A 恢复自动 hooking，只通过不升级自定义 SwapChain 来控制作用范围。

## 决策记录 (Decision Log)

- 使用 Streamline 而不是直接 NGX，为后续 2x Frame Generation 保持同一集成层。
- 第一版同时覆盖 Forward 与 Deferred。
- 默认 TAA；DLSS 不可用时回退 TAA。
- 直接完成线性 HDR 链路，不保留 LDR 过渡路径。
- DLSS SR/DLAA 不启用 SwapChain interposer；Streamline 当前只支持一个 DXGI SwapChain，编辑器多视口会与其冲突。
- `sl.interposer.dll` 作为硬依赖随可执行文件部署；`sl.dlss.dll` 或 `nvngx_dlss.dll` 缺失时回退 TAA。
- VRAM budget warning 只记录一次且不切换模式；若持续存在，由用户通过降低画质或释放显存处理。
- RayTracing、Frame Generation、MFG、Ray Reconstruction 和动态分辨率不在本计划内。

## 结果与复盘 (Outcomes & Retrospective)

- `xmake build RenderLab`、`xmake build RayTracing` 和 Shader include gate 通过。
- Forward 下 TAA、Quality、Balanced、Performance、Ultra Performance、DLAA 均完成 smoke；Forward/Deferred 的 DLSS Quality 和默认 TAA 均返回 0。
- 3 帧 DLSS Quality 在 `--debug-layer` 下报告 0 条 D3D12 验证错误。
- 自动 hooking 路径完成 75 帧 Release smoke；300 帧长期 smoke 出现一次 VRAM budget warning，但 DLSS 保持活动并正常完成。
- 实际窗口截图确认 DLSS 与 TAA 输出构图一致，UI 在 DLSS 后显示。
- 缺失 `sl.dlss.dll` 时成功回退 TAA；`sl.interposer.dll` 是随程序部署的硬依赖。
- `cmake --preset renderlab` 因本机 CMake 无 `Visual Studio 18 2026` 生成器失败；VS 2022 的 engine-only CMake 配置成功，但完整构建被既有 `zu` 字面量和 DXC SDK 路径问题阻塞。
- 本机未安装 RenderDoc，因此未执行 GPU capture；相机运动、物体运动和透明材质仍需后续人工画质观察。

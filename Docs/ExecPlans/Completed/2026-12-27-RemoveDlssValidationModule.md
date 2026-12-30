# 移除引擎内 DLSS 验证模块

状态：completed | 最后更新：2026-12-27
当前里程碑：M3 验证完成
下一步：无
阻塞与待确认：无
最近一次有效验证：Debug/Release 构建、`dsm check`、Runtime/Editor Host 验证、Forward/Deferred DLSS smoke 和 `git diff --check` 通过
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、`Engine/Source/Runtime/EngineRuntime/Public/DlssValidation.h`、`Engine/Source/Runtime/Launch/main.cpp`、`Engine/Tools/dsm/cli.py`

## 恢复摘要 (Resume)

- 任务范围：删除不参与产品运行的 DLSS 验证驱动，移除对应 CLI、Python 验证命令和仅为其存在的运行时统计/窗口接口。
- 明确不做：不删除 DLSS/Streamline 运行时代码，不修改 Forward/Deferred、TAA/DLAA/DLSS、历史重置、低分辨率回退和 Editor UI 修复；不删除 RenderLab 的场景、材质和运动脚本。
- 完成结果：产品 `DSMEngineRuntime` 不再编译/导出 `DlssValidation`，`DSMEngine` 与 `dsm` CLI 不再暴露 `--dlss-validation` 或 `validate-dlss`。

## 摘要 (Summary)

将仅用于自动化验证的 `DlssValidation.h/.cpp` 从 EngineRuntime 移除，同时清理入口、依赖和失效统计接口。DLSS 运行时能力保持不变，RenderLab 验证场景保留为项目内容。

## 背景 (Context)

- `DlssValidation` 需要访问 D3D12、DXGI、Renderer、UpscalerContext 和 Debug Layer，此前放在 EngineRuntime。
- EngineRuntime 目前通过目录 glob 无条件编译验证驱动，并因 `stb_image_write` 增加私有 include。
- `--dlss-validation` 由 `Launch/main.cpp` 解析并调用 `RunDlssValidation()`。
- Python CLI `dsm validate-dlss` 依赖上述启动参数和 JSON/CSV 输出。
- `UpscalerRuntimeStats`、`GetRuntimeStats()`、`Window::SetSize()` 只被验证驱动使用。

## 实施计划 (Implementation Plan)

### M1 删除验证驱动与入口

- 删除 `EngineRuntime/Public/DlssValidation.h` 与 `EngineRuntime/Private/DlssValidation.cpp`。
- 从 `EngineRuntime/CMakeLists.txt` 移除 `glfw/deps` 私有 include。
- 从 `Launch/main.cpp` 删除验证参数、状态变量、校验分支和调用。

### M2 清理验证专用接口与工具

- 从 `UpscalerContext` 移除 `UpscalerRuntimeStats`、`GetRuntimeStats()`、统计计数器和每帧 `slDLSSGetState` 查询。
- 从 `Window` 移除仅验证使用的 `SetSize()`。
- 删除 `Engine/Tools/dsm/dlss.py`，从 `cli.py` 和工具 README 删除 `validate-dlss`。
- 更新 DLSS 知识文档，说明自动化验证模块已移除而分析结论保留。

### M3 验证

- 构建 Debug/Release `DSMEngineHost`、`DSMEditorHost`、`RenderLabModule`。
- 运行项目检查、Runtime 验证、Editor headless 验证。
- 搜索确认不存在 `DlssValidation`、`RunDlssValidation`、`--dlss-validation`、`validate-dlss` 和 `UpscalerRuntimeStats` 残留引用。
- 运行 `git diff --check`。

## 验证 (Validation)

默认工作目录：仓库根目录。

```powershell
cmake --preset renderlab
cmake --build build/cmake/renderlab --config Debug --target DSMEngineHost DSMEditorHost RenderLabModule
cmake --build build/cmake/renderlab --config Release --target DSMEngineHost DSMEditorHost RenderLabModule
python Engine\Tools\dsm.py check Projects\RenderLab\RenderLab.dsmproj
python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj
.\\Engine\\Binaries\\Debug\\DSMEngine.exe --project Projects\\RenderLab\\RenderLab.dsmproj --runtime-manifest Projects\\RenderLab\\Binaries\\Debug\\RenderLab.runtime.json --validate-runtime
.\\Engine\\Binaries\\Debug\\DSMEditorHost.exe --headless --validate-project Projects\\RenderLab\\RenderLab.dsmproj --runtime-manifest Projects\\RenderLab\\Binaries\\Debug\\RenderLab.runtime.json
git diff --check
```

## 进展 (Progress)

- [x] 核对当前工作树和引用范围。
- [x] M1 删除 EngineRuntime 验证驱动与 Launch 参数。
- [x] M2 清理统计、窗口接口和 Python CLI。
- [x] M3 完成 Debug/Release 构建与项目验证。

## 意外与发现 (Surprises & Discoveries)

- 当前验证工具已从 PowerShell 迁到 `Engine/Tools/dsm/dlss.py` 与 `dsm validate-dlss`，需要同步清理，不能只删除 C++ 文件。
- RenderLab 的 `startupScene` 当前指向 `DlssValidation.dsmscene`，因此保留该项目场景和运动脚本，避免破坏用户项目入口。

## 决策记录 (Decision Log)

- 删除产品 Runtime 内的验证模块，不将其迁入项目 SDK 或其他长期公共 API。
- 保留 DLSS 核心运行时与 RenderLab 示例场景；只移除自动化验证编排和专用诊断接口。
- `UpscalerRuntimeStats` 属于仅验证使用的公共 C++ 接口，允许随清理移除。

## 结果与复盘 (Outcomes & Retrospective)

- `DSMEngineRuntime` 不再编译或导出 `DlssValidation`、`UpscalerRuntimeStats`；`slDLSSGetState` 每帧查询已移除。
- `Launch/main.cpp` 不再解析 `--dlss-validation` 或任何 `--validation-*` 参数；`--scene`/`--deferred` 仍由项目模块从原始 argv 解析。
- `Engine/Tools/dsm/dlss.py` 和 `dsm validate-dlss` 子命令已删除，工具 README 与知识文档同步更新。
- RenderLab 的 `DlssValidation.dsmscene`、材质和运动脚本作为项目内容保留。
- Debug/Release `DSMEngineHost`、`DSMEditorHost`、`RenderLabModule` 构建通过；Runtime 与 Editor 直接验证退出码均为 0；Forward/Deferred DLSS Quality 冒烟正常；`git diff --check` 通过。

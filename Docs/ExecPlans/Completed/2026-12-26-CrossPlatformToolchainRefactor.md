# 2026-12-26 跨平台工具链重构

状态：completed | 最后更新：2026-12-26
当前里程碑：M4 已完成
下一步：无
阻塞与待确认：无
最近一次有效验证：Engine/RenderLab 的 Debug、Release、Capture 矩阵，Python unittest 9 项、`DSMTool self-test` 5 组、产物基线对比、CLI/Host/SDK/DLSS smoke 均通过
本轮需要先读的文件：无需恢复；复查时先读 `Engine/Tools/README.md`、`Engine/BuildSystem/Root.cmake`、`Engine/BuildSystem/DSMProjects.cmake`

## 摘要 (Summary)

工具链已重构为三层：

- CMake 负责构建图、目标依赖、编译链接、简单复制和调用 Host 工具。
- C++ Host 工具 `DSMTool` 负责模块图校验、Runtime closure、SDK、插件和 runtime manifest。
- Python 3 标准库 CLI `Engine/Tools/dsm.py` 负责 configure/build/run/editor/validate/check/plugin、DXC 安装、验证 gate、DLSS 验证和仓库检查。

按用户最终要求，`Engine/Tools/` 下原有的 13 个 `.ps1` 脚本已全部删除，不保留 PowerShell 业务实现、薄包装或构建期 fallback。CMake 后置动作直接调用 `DSMTool`，开发与 CI 入口使用 Python CLI。

当前 Windows/MSVC Debug、Release、Debug-Capture、Release-Capture 的目录、DXC/Streamline 开关、runtime/plugin/SDK 布局和 closure 字段均与迁移前基线兼容。

## 背景 (Context)

迁移前 `Engine/Tools/` 有 13 个 PowerShell 脚本。CMake 关键路径直接依赖：

- `StageRuntimeClosure.ps1`：Host 和项目工具闭包；
- `StagePluginArtifact.ps1`：Engine/项目插件部署；
- `GenerateRuntimeManifest.ps1`：项目模块 runtime manifest。

其余脚本承担 SDK staging、DXC 安装、项目 CLI、模块图/schema 校验、SDK 样例、DLSS 验证、验证 gate、仓库大文件门禁与 Git hooks。

迁移分类与最终对应关系：

| 原职责 | 最终实现 |
| --- | --- |
| `StageRuntimeClosure.ps1` | `DSMTool stage-runtime`，CMake 直接调用 |
| `StagePluginArtifact.ps1` | `DSMTool stage-plugin`，CMake 直接调用 |
| `GenerateRuntimeManifest.ps1` | `DSMTool generate-runtime-manifest`，CMake 直接调用 |
| `StageSdk.ps1` | `DSMTool stage-sdk`，`dsm.py stage-sdk` 编排 |
| `VerifyModuleGraph.ps1` | `DSMTool validate-module-graph`，`dsm.py verify-module-graph` 编排 |
| `InstallDxc.ps1` | `dsm.py install-dxc` |
| `dsm.ps1` | `dsm.py configure/check/build/run/editor/validate/plugin` |
| `Verify.ps1` | `dsm.py verify` |
| `VerifySdkSample.ps1` | `dsm.py verify-sdk-sample`，通过 CMake 构建样例并调用 `DSMTool` |
| `ValidateDlss.ps1` | `dsm.py validate-dlss` |
| `CheckRepositoryHygiene.ps1` | `dsm.py check-repository` |
| `CheckShaderIncludes.ps1` | `dsm.py check-shader-includes` |
| `InstallGitHooks.ps1` | `dsm.py install-git-hooks` |

迁移前 closure、runtime manifest、插件部署 manifest 和 SDK 清单保存在 `.tmp/verification/toolchain-refactor/baseline/`，用于迁移后对比。

## 实施计划 (Implementation Plan)

### M1：C++ Host 工具

- [x] 新增 `Engine/Tools/DSMTools/`、`DSMToolCore` 静态库与 `DSMTool` 可执行 target。
- [x] 工具仅使用 C++23 标准库、`std::filesystem` 和 `Engine/Source/ThirdParty/json/include`，不链接 Runtime/Editor/D3D12/EnTT。
- [x] 实现 `stage-runtime`、`stage-sdk`、`stage-plugin`、`generate-runtime-manifest`、`validate-module-graph` 和 `self-test`。
- [x] 安全校验覆盖 manifest schema、重复模块、缺失依赖、循环依赖、非法文件名、绝对路径和越界相对路径。
- [x] `self-test` 覆盖依赖遍历、缺失/重复/循环/越界、可选 PDB、DXC 与 Streamline 开关、runtime manifest 合并、插件哈希和清理、SDK 布局与哈希、模块图校验。

### M2：Python 开发者 CLI

- [x] 新增 `Engine/Tools/dsm.py`、`Engine/Tools/dsm/` 包和标准库 `unittest` 测试。
- [x] 实现 `configure/check/build/run/editor/validate/plugin`。
- [x] 实现 `install-dxc/stage-sdk/verify-module-graph/verify-sdk-sample/verify/validate-dlss`。
- [x] 实现 `check-repository/check-shader-includes/install-git-hooks`。
- [x] 保持 DXC 1.8.2405 URL、SHA-256、缓存、幂等和 `dxc.json` 语义。
- [x] 保持 `verify` 的 `0/1/2` 退出码、日志目录和 `status.raw.json` 协议。
- [x] 删除全部旧 `.ps1`，不保留包装或兼容子命令。
- [x] 删除重复别名 `check-module-graph` 与 `check-repository-hygiene`，只保留规范命令名。

### M3：CMake、CI 与交叉编译策略

- [x] `DSMTool` 输出到 `${CMAKE_BINARY_DIR}/tools/$<CONFIG>/`。
- [x] `Root.cmake` 与 `DSMProjects.cmake` 使用 `$<TARGET_FILE:DSMTool>` 或显式 `DSM_HOST_TOOL`，并添加 target 依赖。
- [x] 移除 `DSM_PWSH_EXECUTABLE` 与全部构建期 PowerShell 调用。
- [x] 交叉编译必须使用 `DSM_BUILD_HOST_TOOLS=OFF` 和存在的原生 `DSM_HOST_TOOL`；缺失配置直接在配置期失败。
- [x] CI 改为调用 Python CLI；DXC 安装、模块图校验和仓库卫生均不依赖 `.ps1`。

### M4：验证、文档与归档

- [x] 完成四配置构建与 stage 产物对比。
- [x] 完成 C++ self-test、Python unittest、CLI 实际命令、SDK 样例、Host 验证和 DLSS smoke。
- [x] 更新根 README、AGENTS、工具 README/AGENTS、Verification、Guides、Knowledge 和 Architecture 中的活动命令入口。
- [x] 保持历史 Review、已完成计划和另一个无关 Active 计划不变。
- [x] 将本计划归档到 `Docs/ExecPlans/Completed/`。

## 验证 (Validation)

所有日志位于 `.tmp/verification/toolchain-refactor/`。

### 构建与后置动作

- `cmake --preset engine`：退出 0，日志 `configure-engine.log`。
- `cmake --build --preset engine-debug`：退出 0，日志 `build-engine-debug.log`；Host 后置动作调用 `DSMTool stage-runtime`。
- `cmake --preset renderlab`：退出 0，日志 `configure-renderlab.log`。
- `cmake --preset renderlab-capture`：退出 0，日志 `configure-renderlab-capture.log`。
- `cmake --build --preset renderlab-debug`：退出 0，日志 `build-renderlab-debug.log`。
- `cmake --build --preset renderlab-capture-debug`：退出 0，日志 `build-renderlab-capture-debug.log`。
- `cmake --build --preset renderlab-release`：退出 0，日志 `build-renderlab-release.log`。
- `cmake --build --preset renderlab-capture-release`：退出 0，日志 `build-renderlab-capture-release.log`。
- Python `configure --preset engine`：退出 0，日志 `cli-configure-engine.log`。

生成工程检查：

- `DSMEngineHost`、`DSMEditorHost`、`RenderLabModule`、`RenderLabTools`、`DSMSamplePlugin` 的后置命令均指向 `DSMTool.exe`。
- CMake cache 中不存在 `DSM_PWSH_EXECUTABLE`。
- CMake/BuildSystem 源码中无 PowerShell、`pwsh` 或 `.ps1` 引用。
- `Engine/Tools/` 中 `.ps1` 数量为 0。

交叉编译入口验证：

- `DSM_BUILD_HOST_TOOLS=OFF` 且无 `DSM_HOST_TOOL` 时配置按预期失败，日志 `cmake-host-policy-missing.log`。
- 提供已有原生 `DSMTool.exe` 后配置成功，生成的后置命令使用该绝对路径且目标 solution 不包含 `DSMTool` target，日志 `cmake-host-policy-explicit.log`。

### C++ 工具

- `DSMTool.exe self-test`：退出 0，`DSMTool self-test passed: 5 groups`，日志 `dsmtool-selftest-final.log`。
- `DSMTool stage-runtime --target X` 参数不足：退出 2，输出所需参数与应用，日志 `dsmtool-cli-error.log`。
- `ValidateModuleGraph` 在真实 RenderLab 图上返回 `moduleCount=15, projectCount=1, pluginCount=2, errors=[]`，日志 `verify-module-graph-json.log`。

### Python CLI 与测试

- `python -m compileall -q Engine/Tools/dsm Engine/Tools/dsm.py`：退出 0。
- `python -m unittest discover -s Engine/Tools/dsm/tests -v`：9 项通过，日志 `python-unittest-final.log`。
- `python Engine/Tools/dsm.py check Projects/RenderLab/RenderLab.dsmproj`：退出 0，日志 `cli-check-project.log`。
- `python Engine/Tools/dsm.py build Projects/RenderLab/RenderLab.dsmproj`：退出 0，日志 `cli-build-project.log`。
- `python Engine/Tools/dsm.py validate Projects/RenderLab/RenderLab.dsmproj` 通过 `verify --gate project-validate` 获得正式退出码 0，status 位于 `.tmp/verification/toolchain-refactor/project-validate-renderlab/20261226-194933-0f3140f1/status.raw.json`。
- `run -- --validate-runtime`、`editor --headless -- --validate-project`、`plugin --plugin-id renderlab.editor-tools`：均退出 0，日志 `cli-run-validate.log`、`cli-editor-validate.log`、`cli-plugin-validate.log`。
- `install-dxc`：已有安装返回就绪并退出 0，日志 `cli-install-dxc.log`；单元测试覆盖缓存归档解压、哈希失败、幂等和未知版本。
- `check-repository --staged`：退出 0，日志 `cli-check-repository.log`；单元测试覆盖提醒与阻断阈值。
- `stage-sdk --configuration Debug/Release` 与 `Debug --capture`：退出 0，日志 `stage-sdk-debug.log`、`stage-sdk-release.log`、`stage-sdk-debug-capture.log`。
- `verify-sdk-sample --configuration Debug` 与 `Debug --capture`：退出 0，日志 `cli-verify-sdk-sample.log`、`cli-verify-sdk-sample-capture.log`；样例不依赖 Runtime/Editor/ImGui 且由 EditorHost 加载。
- `validate-dlss --configuration Debug --pipeline forward --mode taa --frames 6 --warmup 1`：退出 0，汇总位于 `.tmp/verification/toolchain-refactor/dlss-smoke-final/`，日志 `cli-validate-dlss-smoke-final.log`。
- `verify --gate docs/shader-includes/module-graph/cmake-build/sdk-sample`：均退出 0，各自生成日志与 `status.raw.json`。
- 重复别名清理：`check-module-graph` 与 `check-repository-hygiene` 返回退出码 2，规范命令 `verify-module-graph` 与 `check-repository` 返回 0，日志 `cli-alias-cleanup.log`。
- `python -m dsm --help` 可从 `Engine/Tools/` 运行。

### 产物兼容对比

- Debug 与 Debug-Capture：两个 Host closure、RenderLab runtime manifest 和 RenderLabTools 部署 manifest（除随 DLL 重算的 `sha256`，并验证其等于实际 DLL 哈希）与基线逐字段相等。
- Release 与 Release-Capture：同上逐字段相等。
- Capture 四个 Host closure 均满足 `streamline=false`、`externalSystems` 仅含 DXC、文件列表不含 Streamline DLL。
- SDK：`sdk.json` schema、字段顺序、`configuration`、3 个导入库和全部 66 个 include 路径/哈希通过实际文件校验；基线中的路径 0 缺失，差异为当前源码已有的 3 个新增公共头和 5 个内容更新公共头，非 staging 行为变化。日志 `compare-sdk-semantic.log`。

### 静态检查

- `git diff --check`：退出 0，仅有仓库既有 CRLF 转换提示。
- 新文件 trailing whitespace 与末尾换行检查：20 个新文件通过，日志 `whitespace-untracked.log`。
- 构建关键路径静态搜索无 `DSM_PWSH_EXECUTABLE`、`powershell`、`pwsh` 或 `.ps1`。

## 进展 (Progress)

- [x] M0：完成脚本/CMake 审计与迁移前基线。
- [x] M1：完成 C++ `DSMTool` 与 self-test。
- [x] M2：完成 Python CLI、标准库测试，并删除全部 PowerShell 实现。
- [x] M3：完成 CMake/CI 切换与交叉编译策略。
- [x] M4：完成四配置验证、产物对比、文档更新和归档。

无未完成项。

## 意外与发现 (Surprises & Discoveries)

- `sdk.json` 的 include 路径相对 `Sdk/`，因此保留 `Include/...`、`Schema/...`、`Samples/...` 前缀。
- 迁移前保存的 Debug SDK 清单早于当前源码中的 3 个公共头和 5 个头文件更新；新 `stage-sdk` 正确反映当前源码，且未丢失任何基线路径。
- 旧 `VerifyModuleGraph.ps1` 同时校验项目/插件 schema 与 runtime manifest，不只是模块图，因此该职责必须进入 C++ Host 工具而不是在 Python 中重写。
- SDK 样例由多配置 generator 构建时，仅设置通用 `RUNTIME_OUTPUT_DIRECTORY` 会被追加配置子目录；迁移为显式 `_DEBUG`/`_RELEASE` 输出属性后保持原布局。
- 旧工作树已有 `Engine/Source/ThirdParty/imgui` 子模块改动和另一个 Active ExecPlan，全程未修改或回退。

## 决策记录 (Decision Log)

- 决策：所有强类型/引擎相关校验与 staging 集中到一个多子命令 `DSMTool`，共享路径安全、JSON 和 SHA-256 实现。
- 决策：Python CLI 只做参数、进程和日志编排，不复制模块图、schema、staging 或 manifest 业务规则。
- 决策：按用户最终要求删除 PowerShell 脚本，不保留薄包装或 Python 低层兼容入口。
- 决策：交叉编译采用 `DSM_BUILD_HOST_TOOLS` + `DSM_HOST_TOOL` 显式策略，配置阶段拒绝缺失或错误组合。
- 决策：Python 样例验证使用临时 CMake 工程构建 staged SDK 样例，避免依赖 PowerShell Developer Shell；`dumpbin` 通过 `PATH` 或 `vswhere` 定位。

## 结果与复盘 (Outcomes & Retrospective)

重构已完成并归档。工具链不再依赖 PowerShell，CMake 后置 staging 全部由独立 C++ Host 工具完成，Python CLI 覆盖现有开发者、验证和 CI 编排入口。

剩余风险很低：

- 当前 Engine 本身仍只支持 Windows/MSVC；Host 工具实现使用可移植标准库，并已提供交叉编译显式入口，但非 Windows 目标构建不属于本次验证范围。
- Nsight Graphics 专用 capture 分支因当前任务不操作桌面且不需要 GPU capture，只完成代码迁移与普通 DLSS/TAA smoke，未执行 Nsight capture 路径。
- 历史 Review 与已完成 ExecPlan 保留当时命令记录，不作为当前入口。

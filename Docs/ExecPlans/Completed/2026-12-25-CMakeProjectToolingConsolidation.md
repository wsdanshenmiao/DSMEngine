# 收敛 CMake 项目目标解析并整理构建工具

## 恢复摘要 (Resume)

状态：completed | 最后更新：2026-12-25
当前里程碑：M4 完成并归档
下一步：无
阻塞与待确认：无
最近一次有效验证：Engine/RenderLab/project 配置与 Debug 构建、RenderLab build/validate、外部项目、SDK 样例和工具测试全部通过
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、`Docs/Verification.md`、`Engine/BuildSystem/DSMProjects.cmake`、`CMakePresets.json`、`Engine/Tools/dsm.ps1`、`Engine/Source/Editor/Launch/main.cpp`

## 摘要 (Summary)

把 `.dsmproj` 与插件 manifest 的构建目标解析统一到 CMake：

- CMake 自动创建 `DSMProjectTargets` 聚合构建目标，以及 `DSMProjectTests` 测试聚合目标。
- RenderLab 与通用 project preset 不再硬编码项目模块和插件目标。
- `dsm.ps1` 只解析路径和命令参数，选择 `project` preset，调用 CMake/Host，不再读取项目 JSON 或扫描插件。
- EditorHost 在 headless 验证时验证已加载的 Editor 插件面板和命令，替代 CLI 重复枚举项目插件。
- 合并仅由 `StagePluginArtifact.ps1` 调用的 `GeneratePluginManifest.ps1`。
- 将最低 CMake 版本统一为 3.25，匹配 presets v6。

不在范围内：移除 Visual Studio preset、改变模块内部静态结构、处理技术债清单、重构 Editor 模块边界。

## 背景 (Context)

当前项目构建信息在 `DSMProjects.cmake`、`dsm.ps1`、`VerifyModuleGraph.ps1` 和 C++ Host 中分别处理；
`CMakePresets.json` 又硬编码 `RenderLabModule` 与 `RenderLabTools`。这使同一项目目标需要多处同步。

## 实施计划 (Implementation Plan)

- M0：在 `DSMProjects.cmake` 创建项目聚合目标；模块、插件和工具归入 `DSMProjectTargets`，项目测试归入 `DSMProjectTests`。所有结果目标均加入聚合目标。
- M1：更新 `CMakePresets.json`，RenderLab 与通用 `project` 构建预设只构建 Host 和 `DSMProjectTargets`；把根 CMake 最低版本改为 3.25。
- M2：重写 `dsm.ps1` 的项目上下文逻辑，仅保留路径解析、统一使用 `project` configure preset、构建预设调用、Host 调用和验证脚本调用。
- M3：把 `GeneratePluginManifest.ps1` 的部署 manifest 生成逻辑并入 `StagePluginArtifact.ps1` 并删除旧脚本；同步 `Engine/Tools/README.md` 与相关验证文档。
- M4：运行 Engine/RenderLab 配置、RenderLab Debug 构建、`dsm.ps1 check/build/validate`、外部项目验证与 SDK 样例，记录结果并归档。

## 验证 (Validation)

默认工作目录为仓库根目录。

- `.\Engine\Tools\VerifyModuleGraph.ps1 -ProjectFile Projects\RenderLab\RenderLab.dsmproj`
- `cmake --preset engine`
- `cmake --preset renderlab`
- `cmake --build --preset renderlab-debug`
- `.\Engine\Tools\dsm.ps1 check Projects\RenderLab\RenderLab.dsmproj`
- `.\Engine\Tools\dsm.ps1 build Projects\RenderLab\RenderLab.dsmproj`
- `.\Engine\Tools\dsm.ps1 validate Projects\RenderLab\RenderLab.dsmproj`
- `.\Engine\Tests\Integration\VerifyExternalProject.ps1 -Configuration Debug`
- `.\Engine\Tools\StageSdk.ps1 -Configuration Debug`
- `.\Engine\Tools\VerifySdkSample.ps1 -Configuration Debug`
- PowerShell 语法检查、JSON 解析与 `git diff --check`

完成标准：项目模块、Runtime/Editor 插件、工具目标均由 CMake 直接关联到聚合目标；`dsm.ps1` 中不存在 `ConvertFrom-Json` 或 `.dsmplugin.json` 扫描；所有验证命令退出 0。

## 进展 (Progress)

- [x] 已读取仓库规则、验证入口和工具脚本调用关系。
- [x] 已确认没有可删除的孤立脚本；`GeneratePluginManifest.ps1` 已并入唯一调用者。
- [x] M0：增加 `DSMProjectTargets`、`DSMProjectTests`；项目模块、插件、工具与测试自动加入对应聚合目标。
- [x] M1：更新 RenderLab/project 构建预设和 CMake 最低版本 3.25。
- [x] M2：`dsm.ps1` 移除项目 JSON 解析、插件扫描和目标推导，统一调用通用 `project` preset；脚本由 353 行缩减到 222 行。
- [x] M3：EditorHost headless 验证自动执行已加载插件回调；删除 `GeneratePluginManifest.ps1` 并同步工具文档。
- [x] M4：完成 Engine/RenderLab/project 构建、项目 CLI、外部项目、SDK 和独立插件验证。

## 意外与发现 (Surprises & Discoveries)

- 项目聚合目标之外，Host 目标也建立对当前项目模块和适用插件的构建依赖，因此直接构建 `DSMEngineHost` 或 `DSMEditorHost` 不会遗漏对应项目产物。
- 移除 CLI 的逐插件枚举后，验证能力改由 `DSMEditorHost --headless --validate-project` 对所有已加载插件执行面板与命令回调，RenderLabTools、SamplePlugin 和外部双 Host 插件均实际执行。
- 工具目录中没有其他无调用者脚本；`GeneratePluginManifest.ps1` 是唯一可安全合并的重复职责。

## 决策记录 (Decision Log)

- 决策：`dsm.ps1` 统一使用通用 `project` configure preset，并在命令中传入 `DSM_PROJECT_FILE`。
  - 原因：仓库内项目和仓库外项目走同一套 CMake 图，CLI 不再按项目名寻找专属 preset。
- 决策：项目测试单独归入 `DSMProjectTests`，不进入默认 `DSMProjectTargets`。
  - 原因：普通项目构建只生成运行所需模块、插件和工具；测试按验证需要单独构建。
- 决策：最低 CMake 版本提高到 3.25。
  - 原因：仓库已使用 `CMakePresets.json` schema v6，提升最低版本比降级已有 preset 更简单。

## 结果与复盘 (Outcomes & Retrospective)

本计划已完成：

- `.dsmproj` 与插件 manifest 的构建目标只由 CMake 推导；`DSMProjectTargets` 和 `DSMProjectTests` 成为通用聚合目标。
- [CMakePresets.json](E:/Code/DSMEngine/CMakePresets.json) 不再硬编码 `RenderLabModule`、`RenderLabTools`；新增通用 `project-debug`、`project-release`。
- [Engine/Tools/dsm.ps1](E:/Code/DSMEngine/Engine/Tools/dsm.ps1) 只处理路径、配置、CMake 和 Host，不再包含 `ConvertFrom-Json` 或插件扫描。
- `GeneratePluginManifest.ps1` 已删除，其逻辑并入 `StagePluginArtifact.ps1`；其余工具均有独立调用者，保留。
- 最低 CMake 版本与 presets v6 对齐为 3.25。

验证结果：

- `cmake --preset engine`、`cmake --preset renderlab`、`cmake --build --preset engine-debug`、`cmake --build --preset renderlab-debug` 通过。
- `.\Engine\Tools\dsm.ps1 check/build/validate Projects\RenderLab\RenderLab.dsmproj` 通过。
- `.\Engine\Tests\Integration\VerifyExternalProject.ps1 -Configuration Debug` 通过，并在 `DSMProjectTests` 中验证外部隔离测试。
- `StageSdk.ps1`、`VerifySdkSample.ps1`、`dsm.ps1 plugin -PluginId renderlab.editor-tools -PluginRoot ...` 和 `TestVerify.ps1` 通过。
- PowerShell 语法、JSON、旧工具引用、preset 硬编码目标与 `git diff --check` 检查通过。

剩余风险：本次未重复执行 Release/Capture 全矩阵；Debug Engine、RenderLab、通用 project 和外部项目路径已覆盖。

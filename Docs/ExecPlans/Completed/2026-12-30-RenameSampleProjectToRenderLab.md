# 示例项目 PBR 更名为 RenderLab

状态：completed | 最后更新：2026-12-30
当前里程碑：已完成
下一步：无
阻塞与待确认：无
最近一次有效验证：renderlab / renderlab-capture 配置、Debug/Release/Capture 构建、通用 CLI 构建、模块图、Debug/Release/Capture 双 Host 验证与最终旧身份扫描全部通过；旧缓存清理核对完成（2026-12-30）
本轮需要先读的文件：AGENTS.md、PLANS.md、CMakePresets.json、Projects/RenderLab/RenderLab.dsmproj、Docs/ExecPlans/Completed/2026-12-30-RenameSampleProjectToRenderLab.md

## 摘要 (Summary)

将仓库内默认示例项目从 `PBR` 整体更名为 `RenderLab`，使目录、项目描述、项目身份、Runtime 模块 ID、CMake target/产物、脚本与组件语义名、preset、生成路径、CI、工具说明、运行示例、架构文档和知识文档统一使用 `RenderLab` / `renderlab`。

本次不改 PBR 渲染技术本身。Sponza 的 `/Game/Models/Sponza/pbr/` 资源路径、PBR 材质模型、PBR Shader、IBL/PBR 渲染能力、通用材质算法和以 PBR 描述渲染技术的文字均保留原名。完成后应得到可配置、可构建、可检查、可由 `DSMEngine.exe` 与 `DSMEditorHost.exe` 双 Host 验证的 `RenderLab` 示例项目，且不再存在旧项目身份别名或兼容层。

## 背景 (Context)

- 示例项目当前位于 `Projects/PBR/`，描述文件为 `Projects/PBR/PBR.dsmproj`，包含 `projectId=pbr`、`displayName=PBR`、Runtime 模块 `id=pbr.runtime`、`target=PBRModule`。
- `Engine/BuildSystem/DSMProjects.cmake` 从 `.dsmproj` 读取项目身份和模块 target，并把模块 DLL 与 `<project_base>.runtime.json` 输出到 `Projects/<Project>/Binaries/<Config>/`；因此目录、描述文件名、模块 target 和内部模块 ID 必须同步修改。
- `Engine/Source/Runtime/Project/Public/Project.h` 与 `Engine/Source/Runtime/Project/Private/Serializer/Serializer.h` 仍把旧 `PBR` 项目身份作为默认值，应改为新的默认项目身份。
- `Projects/PBR/Source/` 中验证脚本、组件和 namespace 使用 `Pbr` 前缀；DLSS 验证场景保存了 `pbr.runtime`、`pbr.dlss-validation.motion` 与 `pbr.dlss-validation.transparent-motion`，这些均与示例项目身份绑定。
- `CMakePresets.json` 当前提供 `pbr`、`pbr-capture`、`pbr-debug`、`pbr-release`、`pbr-capture-debug`、`pbr-capture-release`，CI、README、AGENTS、验证说明和知识文档引用这些 preset 与旧项目路径。
- 已确认必须保留的技术名称包括：`Projects/PBR/Content/Models/Sponza/pbr/` 下的 PBR 贴图与 glTF 资源、场景中的 `/Game/Models/Sponza/pbr/...` 虚拟路径、Engine 内 PBR Shader/材质/IBL/RenderGraph 能力，以及文档中说明 PBR 材质或渲染技术的术语。
- 任务开始时 `git status --short --branch` 显示工作树干净；后续实施仍必须保留任何新出现的用户改动，不提交、不推送、不覆盖无关文件。

## 实施计划 (Implementation Plan)

### M1 盘点与边界确认

- 完成全仓 `pbr` / `PBR` 引用盘点，区分项目身份与 PBR 渲染技术。
- 确认构建系统如何由 `.dsmproj` 推导 target、输出 DLL、runtime manifest 和模块图。
- 成功判据：形成明确的代码、场景、preset、CI、文档改动清单，并列出必须保留的技术引用。

### M2 项目目录、描述与模块身份改名

- 将 `Projects/PBR/` 移动到 `Projects/RenderLab/`，同步移动全部内容、配置和源文件。
- 将 `PBR.dsmproj` 重命名为 `RenderLab.dsmproj`，修改 `projectId`、`displayName`、Runtime 模块 ID 与 target。
- 将 `PBRModule.cpp` 重命名为 `RenderLabModule.cpp`，模块内部卸载 ID/API ID 改为 `renderlab.runtime`。
- 重新命名与项目身份绑定的验证源文件：`PbrDlssValidationScripts.*` 改为 `RenderLabDlssValidationScripts.*`，`PbrValidationComponent.*` 改为 `RenderLabValidationComponent.*`；同步更新 namespace、include 和组件注册名。
- 将脚本类型改为 `renderlab.dlss-validation.motion` 与 `renderlab.dlss-validation.transparent-motion`，更新 `DlssValidation.dsmscene` 的 type/ownerModuleId，以及窗口标题和项目内容文档中的项目路径。
- 成功判据：用 `rg` 检查不再存在旧项目路径、旧模块 target/ID、旧脚本类型和旧 `PbrValidation` 命名；技术性 `pbr` 路径和术语保持不动。

### M3 构建、预设、CI 与 Engine 默认值

- 将 CMake configure/build preset 全部改为 `renderlab` / `renderlab-capture` 及对应 debug/release 名称，并更新 `DSM_PROJECT_FILE`、binaryDir 推导结果和相关文档命令。
- 更新 `.github/workflows/ci.yml`、`.gitignore`、Engine Project 默认值和构建/验证文档中的示例项目路径。
- 不保留旧 preset、旧 target 别名或转发兼容层。
- 成功判据：CMake preset JSON 可解析，`renderlab` 与 `renderlab-capture` 配置成功，生成树只使用 `RenderLabModule` 和 `RenderLab.runtime.json`。

### M4 文档与示例命令统一

- 更新 `README.md`、`AGENTS.md`、`Docs/Verification.md`、`Docs/Guides/`、`Docs/Architecture/`、`Docs/Knowledge/`、`Engine/Tools/README.md`、局部 `AGENTS.md`、Review 与 ExecPlan 中表示示例项目身份的文字、路径和命令。
- 仅替换项目身份语义；PBR 材质、Shader、IBL、算法和 Sponza `/pbr/` 资源路径保持原样。
- 成功判据：全部示例命令指向 `Projects/RenderLab/RenderLab.dsmproj` 与 `renderlab*` preset，文档链接和路径不再引用已删除项目。

### M5 验证与归档

- 执行项目检查、模块图验证、`renderlab` 配置与 Debug/Release 关键构建、Capture preset 配置/构建、双 Host 运行验证和最终旧身份扫描。
- 记录日志路径、退出码和关键结果；更新本计划后移入 `Docs/ExecPlans/Completed/`。
- 成功判据：验证矩阵通过，或对无法执行项记录明确原因和剩余风险；`git diff --check` 通过且没有旧项目身份残留。

## 验证 (Validation)

以下命令均从仓库根目录 `E:\Code\DSMEngine` 执行，完整输出优先通过 `Engine\Tools\dsm.py verify` 或重定向到 `.tmp/verification/renderlab-rename/`。

1. 项目描述与模块图：
   - `python Engine\Tools\dsm.py check Projects\RenderLab\RenderLab.dsmproj`
   - `python Engine\Tools\dsm.py verify-module-graph --project-file Projects\RenderLab\RenderLab.dsmproj`
2. 配置与构建：
   - `cmake --preset renderlab`
   - `cmake --build --preset renderlab-debug`
   - `cmake --build --preset renderlab-release`
   - `cmake --preset renderlab-capture`
   - `cmake --build --preset renderlab-capture-debug`
3. 项目 CLI 与 Host：
   - `python Engine\Tools\dsm.py build Projects\RenderLab\RenderLab.dsmproj`
   - `python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj`
   - `.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --validate-runtime`
   - `.\Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json`
4. 产物与残留检查：
   - 确认 `Projects\RenderLab\Binaries\Debug\RenderLabModule.dll`、`RenderLab.runtime.json` 等新命名产物存在。
   - 对已跟踪文本做旧身份定向扫描：`Projects/PBR`、`PBR.dsmproj`、`PBRModule`、`PbrDlssValidation`、`PbrValidation`、`pbr.runtime`、`pbr.dlss-validation`、旧 preset 名。
   - 抽查 Sponza `/pbr/` 资源路径及 PBR 渲染技术名称仍保留。
   - `git diff --check` 与 `git status --short` 核对改动范围和未提交状态。

人工检查：审阅最终 diff 中的 rename 检测结果、`.dsmproj`、场景引用、CMake preset、CI 和关键文档示例命令，确认没有把 PBR 技术名误改为 RenderLab。

## 进展 (Progress)

- [x] 阅读 `AGENTS.md`、`PLANS.md`、`Docs/Verification.md`、局部 `AGENTS.md` 与 `Engine/BuildSystem/DSMProjects.cmake`。
- [x] 记录初始工作树状态：clean，位于 `main`。
- [x] 完成首次全仓引用盘点并确认身份/技术边界。
- [x] M2：移动项目目录并重命名项目身份与模块源文件。
- [x] M3：更新 preset、CI、忽略规则与 Engine 默认值。
- [x] M4：更新文档和示例命令，并保持 PBR 渲染技术与 Sponza `/pbr/` 资源路径不变。
- [x] M5：执行构建、双 Host 验证与残留扫描，归档计划。

## 意外与发现 (Surprises & Discoveries)

- `git grep -i pbr` 的大量命中来自 Sponza 的 PBR 贴图目录和场景虚拟路径，属于 PBR 渲染技术资产，不是示例项目身份，不能机械全局替换。
- `Engine/Source/Runtime/Project/` 内仍有 `PBR` 默认项目名、`pbr.runtime` 默认模块 ID 和 `PBRModule` 默认 target，需要在本次更名中同步更新。
- 任务说明提到工作树已有大量未提交改动，但执行环境初始 `git status` 显示 clean；本计划仍按保留他人改动、禁止提交推送的约束执行。
- `git mv Projects/PBR Projects/RenderLab` 会连同被忽略的旧 `Binaries/` 一起移动。首次模块图验证因此读到旧 `PBR.runtime.json` 并失败；已确认 `Binaries/` 只含 5 个旧 PBR 生成物后，将整个目录隔离到 `.tmp/verification/renderlab-rename/stale-pbr-binaries/`，未删除且未触碰 `Saved/`，复验模块图通过。
- 通用 `dsm.py build` 的组件 schema 生成步骤会顺手重排 `ComponentSchemaInstaller.cpp` 中的一行。该改动与本次更名无关，已恢复为任务开始时格式，最终该文件无 diff。

## 决策记录 (Decision Log)

- 决策：以语义而非大小写做定向替换。理由：仓库同时存在 PBR 材质/渲染技术和名为 PBR 的示例项目，全局替换会破坏 Sponza 资源路径与渲染术语。
- 决策：不保留 `pbr` preset、`PBRModule` target、`pbr.runtime` 模块 ID 或旧路径别名。理由：用户明确要求不保留无价值兼容层，且构建系统完全由新 `.dsmproj` 驱动。
- 决策：项目验证组件的 namespace 和文件名使用 `RenderLab` / `RenderLabValidation` 语义。理由：这些类型完全属于示例项目模块，不是通用 PBR 渲染能力。
- 决策：历史 Review 与已完成 ExecPlan 中表示示例项目身份的文字也统一改为 `RenderLab`，但保留 PBR 材质、Shader、BRDF、光照和 Sponza `/pbr/` 等技术语义。理由：用户要求文档、路径和示例命令统一，同时不得误改真正的 PBR 技术名称。
- 决策：旧生成目录采用隔离而非删除。理由：在满足清理旧身份产物要求的同时保留可恢复副本，避免对生成目录中的既有数据做不可逆操作。
- 决策：验证阶段暂不删除本机原有、被忽略的 `build/cmake/pbr/` 构建缓存；后续用户明确授权整理后，已定向删除 `build/cmake/pbr/` 与 `.tmp/verification/renderlab-rename/stale-pbr-binaries/`，仅保留新的 `renderlab*` 构建树与验证日志。

### 当前验证结果

- `git diff HEAD --check`：退出 0（仅有仓库既有 CRLF 提示）。
- `python Engine\Tools\dsm.py check Projects\RenderLab\RenderLab.dsmproj`：退出 0，模块图 15 个 Engine 模块、1 个项目，项目检查通过。
- `cmake --preset renderlab`：退出 0，日志 `.tmp/verification/renderlab-rename/configure-renderlab.log`。
- `cmake --build --preset renderlab-debug`：退出 0，生成 `Projects/RenderLab/Binaries/Debug/RenderLabModule.dll` 与 `RenderLab.runtime.json`，日志 `.tmp/verification/renderlab-rename/build-renderlab-debug.log`。
- `python Engine\Tools\dsm.py verify --gate module-graph --project-file Projects\RenderLab\RenderLab.dsmproj --preset renderlab --configuration Debug --task renderlab-rename`：退出 0，最新状态位于 `.tmp/verification/renderlab-rename/module-graph/20261230-182839-45ef8651/status.raw.json`。
- `python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj`：退出 0，Runtime Host 与 EditorHost 均通过，日志 `.tmp/verification/renderlab-rename/validate-renderlab.log`。
- 直接双 Host 验证：`DSMEngine.exe --validate-runtime` 与 `DSMEditorHost.exe --headless --validate-project` 均退出 0，日志 `.tmp/verification/renderlab-rename/host-runtime-debug.log`、`.tmp/verification/renderlab-rename/host-editor-debug.log`。
- `cmake --build --preset renderlab-release`：退出 0，生成 Release `RenderLabModule.dll` 与 `RenderLab.runtime.json`，日志 `.tmp/verification/renderlab-rename/build-renderlab-release.log`；Release 模块图与 `python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj --configuration Release` 均退出 0。
- `cmake --preset renderlab-capture` 与 `cmake --build --preset renderlab-capture-debug`：退出 0，生成 `Binaries/Debug-Capture/RenderLabModule.dll` 与 manifest，日志 `.tmp/verification/renderlab-rename/configure-renderlab-capture.log`、`.tmp/verification/renderlab-rename/build-renderlab-capture-debug.log`。
- Capture 模块图检查退出 0，日志 `.tmp/verification/renderlab-rename/module-graph-renderlab-capture.log`；`python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj --capture` 退出 0，日志确认 Streamline 已禁用且两个 Host 均通过，记录于 `.tmp/verification/renderlab-rename/validate-renderlab-capture.log`。
- `python Engine\Tools\dsm.py build Projects\RenderLab\RenderLab.dsmproj`：退出 0，通过通用 `project` preset 完整构建 Host 与 `RenderLabModule`，日志 `.tmp/verification/renderlab-rename/cli-build-renderlab.log`。
- 最终旧身份定向扫描（排除本计划对旧名称的必要说明）无命中；剩余 `PBR` 文本仅为 Gaussian Splatting 与 DLSS 知识文档中的渲染技术语义，Sponza `/Game/Models/Sponza/pbr/` 路径和 `Content/Models/Sponza/pbr/` 目录均保留。
- 产物核对：Debug、Release、Debug-Capture 均存在 `RenderLabModule.dll` 与 `RenderLab.runtime.json`，`Projects/RenderLab/Binaries/` 中旧 PBR 产物数量为 0。

## 结果与复盘 (Outcomes & Retrospective)

已完成示例项目从 PBR 到 RenderLab 的整体改名。目录、`.dsmproj`、项目身份、Runtime 模块 ID/target、模块源文件、验证脚本/组件 namespace、脚本类型、场景 owner、Engine Project 默认值、CMake preset、CI、忽略规则、工具说明、README、AGENTS、验证/知识/架构文档、Review 和历史 ExecPlan 中的项目身份引用均已统一为 `RenderLab` / `renderlab`。PBR 材质、Shader、IBL、BRDF、光照说明和 Sponza `/pbr/` 资源路径保持不变。

最终验证覆盖 `renderlab` 与 `renderlab-capture` 配置，Debug/Release/Capture 构建，通用 `dsm.py build`，Debug/Release/Capture 模块图与双 Host 验证，项目检查、JSON/场景解析、diff 空白检查和旧身份扫描。所有执行项均退出 0。初始 module-graph 的唯一失败来自随目录移动的旧忽略产物，隔离后已闭环。

后续整理：用户明确授权删除旧缓存后，已使用定向 `git clean -ndx` 核验并执行清理；`build/cmake/pbr/` 与 `.tmp/verification/renderlab-rename/stale-pbr-binaries/` 均已删除，新的 `build/cmake/renderlab/`、`build/cmake/renderlab-capture/` 与 `.tmp/verification/renderlab-rename/` 验证日志保持完整。当前无旧构建缓存残留。本次未提交、未推送。

归档位置：`Docs/ExecPlans/Completed/2026-12-30-RenameSampleProjectToRenderLab.md`。

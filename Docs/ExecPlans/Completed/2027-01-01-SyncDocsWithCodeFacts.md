# 按当前代码事实修正活文档

状态：completed | 最后更新：2027-01-01
当前里程碑：M3 验证与归档已完成
下一步：无
阻塞与待确认：无
最近一次有效验证：`python Engine\Tools\dsm.py verify --gate docs --task docs-sync` PASS（exit=0，`.tmp/verification/docs-sync/docs/20270101-120247-55f00321/status.raw.json`）
本轮需要先读的文件：无（已归档）

## 摘要 (Summary)

用户请求：当前项目经过多次修改，项目内的许多文档已不适用；基于当前代码事实修正所有文档，`Docs/ExecPlans/` 下的计划作为 AI 迭代记录不修正。

已完成：

- 修正根目录 `README.md`、`AGENTS.md` 中已经失实的项目事实。
- 修正 `Docs/` 下除 `ExecPlans/` 外的活文档：`Docs/README.md`、`Docs/Verification.md`、`Docs/Architecture/*`、`Docs/Guides/*`、`Docs/Knowledge/*`、`Docs/Examples/VRS_DX12_Example.cpp` 注释。
- 修正 `.agents/skills/README.md` 与 `Projects/RenderLab/Content/External/SOURCES.md`。
- 复核 `Engine/Tools/README.md`、`Engine/Tools/AGENTS.md`、`Engine/Shaders/AGENTS.md`、`Engine/Source/Runtime/Render/Public/AGENTS.md`、`PLANS.md`，内容与当前代码一致，未改动。

明确不做：

- 未修改 `Docs/ExecPlans/` 下任何既有计划与 `TechDebtTracker.md`。
- 未修改源码、第三方 Skill 正文、`skills-lock.json`、CI YAML。
- 未触碰工作区中已有的未提交源码改动和另一份活动计划 `2027-01-01-PassParametersAndShaderReflection.md`。

## 背景 (Context)

2026-12-21 至 2026-12-31 的提交完成了以下重构，而活文档大多停留在重构前：

- `DSMScene` 由 `DSMFramework` 取代；`Scene`/`Component` 句柄与 `NativeScript` 改为 `World`/`GameObject`/`Behaviour` 与聚合组件 + `DSM_REGISTER_COMPONENT`。
- 项目插件系统与 `Docs/Reviews/`、`Docs/Knowledge/UE/UE57RenderGraphImplementationAnalysis.md` 已删除。
- RenderGraph 改为 Lambda Pass API，新增 Scene/Temporal/Final 输出与 `GetPersistentBuffer` 等接口。
- 示例项目更名为 RenderLab，DSMTool 与 dsm.py 命令面变化。

## 实施计划 (Implementation Plan)

- M1 事实核对：读取构建规则、契约头、CLI 与 RenderGraph 实现，列出文档与代码的差异。
- M2 文档修正：按根文档、Architecture、Knowledge、Guides、Tools/AGENTS/SOURCES 顺序修改。
- M3 验证与归档：检查失效引用、`git diff --check`、确认未触碰计划与源码改动，归档本计划。

## 验证 (Validation)

- `python Engine\Tools\dsm.py verify --gate docs --task docs-sync`：PASS，exit=0。日志见
  `.tmp/verification/docs-sync/docs/20270101-120247-55f00321/`。
- 只读检查脚本核对：范围内的 Markdown 文档中，反引号标注的仓库相对路径除生成产物、历史验证路径与 UE 源码路径外全部存在；Markdown 相对链接全部可解析；重写文档的表格列数与行内代码配对检查通过。
- 扫描 `NativeScript`、`SceneRenderSnapshot`、`ComponentSerializationRegistry`、`DSM_EDITOR_API`、`Docs/Reviews` 等过时术语：仅在历史说明、UE 源码分析或“已移除”语境中保留。
- `git status` 确认本次只改动文档与新增本计划，用户原有未提交源码改动保持原样。
- 文档改动不触发构建。

## 进展 (Progress)

- [x] 事实核对：模块表、契约头、Schema、dsm.py、DSMTool、RenderGraph、Renderer、ShaderCache、DLSS 接入、Editor。
- [x] 根文档 `README.md`、`AGENTS.md`。
- [x] `Docs/Architecture/`：`README.md`、`ModuleGraph.md`、`ProjectModuleContract.md`、`StaticRegistrationInventory.md`、`RenderGraph.md`（重写）。
- [x] `Docs/Knowledge/`：`DynamicLinking.md`（重写）、`DlssIntegrationAndValidation.md`、`ShaderIncludeConvention.md`、`RepositoryHygiene.md`、`README.md`，以及 ReSTIR/UE 分析的基线说明。
- [x] `Docs/Guides/`、`Docs/Examples/VRS_DX12_Example.cpp`、`Docs/Verification.md`、`Docs/README.md`、`SOURCES.md`、`.agents/skills/README.md`。
- [x] 验证并归档。

## 意外与发现 (Surprises & Discoveries)

- `Docs/Reviews/` 与 UE RenderGraph 分析文档已在 c6c8d40 删除，`RenderGraph.md`、`Knowledge/README.md`、`Docs/README.md`、`AGENTS.md`、`Verification.md` 仍有死链。
- `DSM_REGISTER_COMPONENT` 仍存在，但已改为注册到 `ComponentSchemaCatalog` 并配合 Boost.PFR 反射；场景格式为 `schemaVersion: 3`，组件键是 `{ownerModuleId, localName}`。
- 最终颜色 `Frame.Color` 实际格式为 `RGBA8_UNORM`，交换链才使用 `SRGBA8_UNORM`。
- Shader 磁盘缓存超过高水位后按文件写入时间从旧到新淘汰，不是最近访问时间。
- Runtime Host 当前没有任何代码调用 `Instrumentor::BeginSession`，不会生成 profiling JSON。
- `DSMEditor.dll` 的导出宏实际名为 `DSMEDITOR_API`，不是 `DSM_EDITOR_API`。
- 项目 SDK `DSMEngineProjectSdk` 已聚合全部 Runtime 模块的公共头，不再是“只暴露部分模块”的白名单。

## 决策记录 (Decision Log)

- 计划类文档视为历史记录，只读不改；历史分析文档保留原文，仅在顶部补充基线说明。
- 架构文档以源码与 CMake 为最终权威，删除“以某份计划为准”的表述。
- 被删除文档（Reviews、UE RenderGraph 分析）只清理引用，不重建目录或文件。
- VRS 示例注释中的脆弱行号改为符号名，路径改为 `Graphics/Private/D3D12/`。

## 结果与复盘 (Outcomes & Retrospective)

全部活文档已与 2027-01-01 的代码事实对齐。剩余风险是文档仍会随代码演进漂移：后续改动涉及模块列表、CLI、RenderGraph API、组件注册或场景格式时，应同步更新对应活文档并以源码为准。本次未运行构建或运行态验证，符合文档改动的验证强度。

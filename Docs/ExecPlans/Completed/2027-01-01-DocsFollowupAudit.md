# 活文档第二轮复核与修正

状态：completed | 最后更新：2027-01-01
当前里程碑：复核与修正已完成
下一步：无
阻塞与待确认：无
最近一次有效验证：`python Engine\Tools\dsm.py verify --gate docs --task docs-followup`（见 `.tmp/verification/docs-followup/docs/` 下最新记录）
本轮需要先读的文件：无（已归档）

## 摘要 (Summary)

用户请求：再次审查当前项目文档，检查是否还有未更新或错误表述并修正。

范围：与上一份 `2027-01-01-SyncDocsWithCodeFacts.md` 相同的活文档集合，不修改既有计划与源码。

## 背景 (Context)

第一轮修订后，工作区新增了 `Docs/Knowledge/RenderingTechniques/` 外部资料；本轮对构建规则、CLI、契约头、
RenderGraph 实现与各文档逐条复核，发现若干上一轮表述不够精确的地方。

## 实施计划 (Implementation Plan)

- 复核 README、AGENTS、Architecture、Guides、Knowledge、Tools README、AGENTS 与 SOURCES。
- 依据源码修正不精确表述并补充新资料索引。
- 运行文档门禁与只读检查并记录结果。

## 验证 (Validation)

- `python Engine\Tools\dsm.py verify --gate docs --task docs-followup`：PASS。
- `python -m unittest discover -s Engine\Tools\dsm\tests -v`：11 个测试全部通过（验证 Engine/Tools/README.md 记录的测试命令）。
- 只读脚本复核相对链接、仓库路径引用、表格列数与行内代码配对。

## 进展 (Progress)

- [x] 逐条对照源码复核并修正。
- [x] 运行验证。

## 意外与发现 (Surprises & Discoveries)

- `DSMImGui.def` 只列出 ImGui/ImGuizmo 修饰符号，`DSMImGui_*` C 入口由 `DSM_IMGUI_API`（`DSM_IMGUI_BUILD` 下的 `dllexport`）导出。
- CMake 后置动作只调用 `stage-runtime` 与 `generate-runtime-manifest`；SDK 由 `python Engine\Tools\dsm.py stage-sdk` 手动生成。
- `Project::LoadProject` 会按 `runtime.startupScene` 自动反序列化启动场景，加载失败则返回 false；`validate-module-graph` 也校验该场景存在。
- RenderGraph 写入操作只覆盖 Producer，不额外建立 WAR 依赖边；BindingSet 缓存清理由各 Pass 自己完成，`BloomPass`/`ToneMappingPass` 没有失效机制。
- `UpscalerContext` 的 `featuresToLoad` 同时声明 `kFeatureDLSS` 与 `kFeaturePCL`，但引擎没有调用 PCL 标记接口。
- `InvalidateExtractionIdentity()` 清空活动 World 身份，由下一次 `UpdateRenderResource` 递增提取代次。

## 决策记录 (Decision Log)

- 对精确性不足的句子做最小改写，不改变文档结构。
- 为新增的 `Docs/Knowledge/RenderingTechniques/` 在 `Docs/Knowledge/README.md` 补充索引条目。

## 结果与复盘 (Outcomes & Retrospective)

修正了 README、AGENTS.md、ModuleGraph.md、ProjectModuleContract.md、RenderGraph.md、DynamicLinking.md、
StaticRegistrationInventory.md、DlssIntegrationAndValidation.md、Docs/Verification.md、Engine/Tools/README.md
与 Docs/Knowledge/README.md 中的剩余不精确表述。文档仍以源码为准，后续改动涉及这些边界时需同步维护。

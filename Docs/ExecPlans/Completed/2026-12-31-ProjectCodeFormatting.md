# 项目自有 C/C++ 行为不变格式化

状态：completed | 最后更新：2026-12-31
当前里程碑：已完成
下一步：无
阻塞与待确认：无
最近一次有效验证：M10 格式化与静态检查通过，最终构建和 DSMTool 自检已由用户确认完成
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、`.clang-format`、`Docs/Verification.md`、本计划

## 摘要 (Summary)

使用仓库根 `.clang-format` 和现有 `clang-format 21.1.4`，分批格式化 DSMEngine 项目自有
C/C++，并补充少量说明不变量、生命周期、并发或 ABI 边界的中文注释。只改变空白、换行、
缩进、注释和格式器允许的非语义排版；不改变程序行为、接口、数据格式或构建逻辑。
用户后续明确授权的根 `.clang-format` 与全局 `AGENTS.md` 规则同步也已完成。

格式范围为以下受版本控制的 C/C++ 文件（`.h`、`.hpp`、`.cpp`）：

- `Engine/Source/**`，但严格排除 `Engine/Source/ThirdParty/**`。
- `Engine/Tools/DSMTools/**`。
- `Projects/RenderLab/Source/**`。

明确不处理：

- `Engine/Source/ThirdParty/**` 及任何 vendor 文件。
- `build/**`、`Engine/Binaries/**`、`Projects/*/Binaries/**`、
  `Projects/*/Intermediate/**`、`Saved/**`、`.tmp/**`。
- 生成代码、CMake 生成文件和任何非 C/C++ 文件。
- 本任务不修复格式化过程中发现的潜在真实问题，不提交、不推送、不创建 PR。
- 后续用户明确授权修改根 `.clang-format` 并同步全局 `AGENTS.md`；这两份规则文件按最终
  指令处理，不在最初“仅格式化 C/C++”的自动扫描范围内。

## 背景 (Context)

- 开始任务时 `git status --short --untracked-files=all` 为空，与委派说明中的“大量未提交
  改动”不一致；实施时以实时工作树为准，并在每个批次前后检查目标路径，防止覆盖并发修改。
- 基线扫描得到 309 个项目自有 C/C++ 文件：225 个使用 CRLF，84 个使用 LF，均无 UTF-8
  BOM；297 个存在 `clang-format` 替换项，12 个已符合当前规则。
- `.clang-format` 固定了仓库格式规则且不显式改写换行风格；格式器替换 XML 显示 CRLF 文件
  保持 CRLF。初始约束不修改 `.clang-format`，后续规则调整按用户明确授权执行。
- 仓库规则要求复杂、跨模块改动使用 ExecPlan；用户明确要求全量格式化自有代码，因此本计划
  覆盖全部自有模块，同时以模块批次控制改动和复核范围。

## 实施计划 (Implementation Plan)

### M0：基线与保护边界

- 保存 309 个目标文件在 `.tmp/verification/project-code-format/` 下的路径、哈希、换行和
  格式替换统计。
- 固定目标文件清单；每批处理前确认目标文件没有未预期的既有差异。
- 成功标准：基线清单完成，保护路径集合明确，源文件尚未改变。

### M1：基础层批次

- 范围：`Engine/Source/Contracts/DSM/**`、`Engine/Source/Runtime/Core/**`、
  `Engine/Source/Runtime/Math/**`、`Engine/Source/Runtime/Platform/**`。
- 使用根 `.clang-format` 逐个显式文件运行 `clang-format -i`，不递归扫目录。
- 成功标准：仅目标文件出现格式 diff，批次日志退出码为 0。

### M2：资产与框架批次

- 范围：`Engine/Source/Runtime/Assets/**`、`Engine/Source/Runtime/Framework/**`。
- 重点保护 ECS、反射、序列化 codec 和生命周期相关 token 顺序不变。
- 成功标准：仅目标文件出现格式 diff，批次日志退出码为 0。

### M3：图形 RHI 批次

- 范围：`Engine/Source/Runtime/Graphics/**`。
- 重点观察 D3D12 资源、描述符、命令列表和导入导出声明，仅允许格式变化。
- 成功标准：仅目标文件出现格式 diff，批次日志退出码为 0。

### M4：运行时、项目模型与 RenderCore 批次

- 范围：`Engine/Source/Runtime/EngineRuntime/**`、
  `Engine/Source/Runtime/Launch/**`、`Engine/Source/Runtime/Project/**`、
  `Engine/Source/Runtime/RenderCore/**`。
- 重点观察模块 ABI、Runtime 生命周期、Serializer、RenderGraph 和 Shader 缓存边界。
- 成功标准：仅目标文件出现格式 diff，批次日志退出码为 0。

### M5：渲染管线批次

- 范围：`Engine/Source/Runtime/Render/**`。
- 重点观察 RenderGraph Pass 声明、帧资源生命周期、TAA/运动向量及 Upscaler 状态。
- 成功标准：仅目标文件出现格式 diff，批次日志退出码为 0。

### M6：Editor 批次

- 范围：`Engine/Source/Editor/**`。
- 重点观察编辑命令的延迟执行边界及 UI 状态生命周期。
- 成功标准：仅目标文件出现格式 diff，批次日志退出码为 0。

### M7：工具与项目模块批次

- 范围：`Engine/Tools/DSMTools/**`、`Projects/RenderLab/Source/**`。
- 成功标准：仅目标文件出现格式 diff，批次日志退出码为 0。

### M8：中文注释补充

- 从格式化后的代码中挑选少量已有复杂契约但缺少说明的位置，优先覆盖：
  - 生命周期或延迟销毁不变量。
  - GPU 资源回收、Descriptor/Binding 生命周期边界。
  - 多线程锁顺序、队列关闭或并发可见性。
  - ABI/模块边界或序列化前置条件。
- 只写“为什么”、不变量或前置条件；不复述逐行逻辑，不添加装饰性注释。
- 编辑前核对候选文件哈希仍等于本次格式化后的记录；修改后仅重跑受影响文件的
  `clang-format -i`。
- 成功标准：新增注释数量克制、中文、信息密度高，且不引入代码 token 变化。

### M9：收口检查与验证

- 对 309 个目标文件再次检查 `clang-format --output-replacements-xml` 无替换项。
- 检查 `git diff --name-only` 与 `git status --short`，断言没有 ThirdParty、生成目录、
  vendor 或范围外文件。
- 运行 `git diff --check`。
- 运行受影响构建和工具自检，完整日志保存在 `.tmp/verification/project-code-format/`。
- 将计划移入 `Docs/ExecPlans/Completed/`，写清结果与剩余风险。

### M10：模板声明强制换行

- 用户明确要求将 `BreakTemplateDeclarations` 从继承的 `MultiLine` 收紧为 `Yes`。
- 统计全部 309 个目标文件的替换项，按 M1-M7 同一模块边界重排受影响文件。
- 抽查 `template <typename Traits>`、`class RGResourcePool` 等模板头，确认模板头与声明分行。
- 重新执行全量幂等、边界检查、Engine/RenderLab Debug 构建与 `DSMTool self-test`。

## 验证 (Validation)

所有命令都从仓库根目录 `E:\Code\DSMEngine` 执行，完整日志写入
`.tmp/verification/project-code-format/`，终端只保留退出码、摘要和关键错误。

1. 格式幂等检查：

   ```powershell
   # 对基线清单中的每个文件检查 <replacement> 数量必须为 0
   clang-format --style=file --assume-filename=<file> --output-replacements-xml <file>
   ```

2. 差异与边界检查：

   ```powershell
   git diff --check
   git diff --name-only
   git status --short --untracked-files=all
   ```

3. C++ 构建验证：

   ```powershell
   cmake --preset engine
   cmake --build --preset engine-debug
   cmake --preset renderlab
   cmake --build --preset renderlab-debug
   ```

   若已有构建目录和配置可直接复用，则记录并复用，不无目的重复配置；失败时先读日志。

4. Host 工具验证：

   ```powershell
   .\Engine\Binaries\Debug\DSMTool.exe self-test
   ```

5. 人工 diff 检查：抽查各批次中的声明、宏、模板、lambda、预处理和字符串字面量，确认没有
   程序 token、接口、数据格式或构建逻辑变化。

成功标准：格式幂等检查全为 0 替换；`git diff --check` 通过；除范围内的自有 C/C++、
计划文件和用户授权修改的根 `.clang-format` 外无仓库改动；Engine 与 RenderLab Debug 构建
及 `DSMTool self-test` 通过，或记录明确的环境阻塞和新增证据。

## 进展 (Progress)

- 已读取全局 `AGENTS.md`、仓库 `AGENTS.md`、`Engine/Tools/AGENTS.md`、
  `Engine/Source/Runtime/Render/Public/AGENTS.md`、`PLANS.md`、`.clang-format`、
  `Docs/Verification.md`、`Docs/Guides/VerificationWorkflows.md` 和
  `Docs/Architecture/RenderGraph.md`。
- 已完成范围盘点、工具版本确认、换行/编码统计与真实格式替换统计。
- 已完成 M0 基线清单：309 个目标文件、297 个待格式化文件、62,050 个替换项，记录在
  `.tmp/verification/project-code-format/20261231-020114/`。
- 已完成 M1：Contracts、Core、Math、Platform 共 59 个文件，56 个产生 diff；批次日志
  `batch-m1.log`，幂等与边界复检日志 `check-m1.log` 均通过。
- 已完成 M2：Assets、Framework 共 71 个文件，64 个产生 diff；批次日志 `batch-m2.log`，
  幂等、换行与边界复检日志 `check-m2.log` 均通过。
- 已完成 M3：Graphics 共 45 个文件，44 个产生 diff；批次日志 `batch-m3.log`，幂等、
  换行与边界复检日志 `check-m3.log` 均通过。
- 已完成 M4：EngineRuntime、Launch、Project、RenderCore 共 48 个文件，全部产生 diff；
  批次日志 `batch-m4.log`，幂等、换行与边界复检日志 `check-m4.log` 均通过。
- 已完成 M5：Render 共 41 个文件，全部产生 diff；批次日志 `batch-m5.log`，幂等、
  换行与边界复检日志 `check-m5.log` 均通过。
- 已完成 M6：Editor 共 33 个文件，32 个产生 diff；批次日志 `batch-m6.log`，幂等、
  换行与边界复检日志 `check-m6.log` 均通过。
- 已完成 M7：DSMTools 7 个、RenderLab 5 个文件，全部产生 diff；批次日志
  `batch-m7.log`。
- 已完成首轮全量检查：309 个目标中 297 个产生预期 diff，0 个待替换项、0 个换行漂移、
  0 个范围外或禁区改动；记录在 `check-all-after-format-fixed.log`。
- 已完成 M8：在 8 个文件补充中文注释（ABI 演进、队列锁序、GPU 页退役、Placed 资源释放、
  Shader 缓存原子发布、实体延迟销毁、固定步追帧上限、VFS 越界检查）；哈希对比确认仅这
  8 个文件变化，全量格式幂等与换行检查仍通过。
- 用户进一步明确要求指针和引用符号靠左，并将根 `.clang-format` 更新为
  `DerivePointerAlignment: false`、`PointerAlignment: Left`、
  `ReferenceAlignment: Left`。该配置改动由用户保留，本任务不得回退或混入提交。
- 已终止旧配置下已失效的 Engine 构建，并按 M1-M7 同一模块边界对全部 309 个目标文件
  重新运行 `clang-format`；261 个文件更新，48 个原本已符合，日志为
  `left-format-m1.log` 至 `left-format-m7.log`。
- 左对齐后全量检查：0 个待替换项、0 个换行漂移；配置哈希为
  `C21DA324277FE68D7E40FD3F148A458AFF9814C226572A2A330D6A1C9585F3EB`。
- 用户随后将根配置增加 `IndentWrappedFunctionNames: true`；按相同 M1-M7 边界重跑全部目标，
  38 个文件更新（各批 5、10、4、18、0、1、0），日志为
  `wrapped-fn-m1.log` 至 `wrapped-fn-m7.log`。
- 用户再将根配置增加 `AlignAfterOpenBracket: DontAlign`；按相同边界重跑全部目标，178 个
  文件更新（各批 24、35、31、33、31、16、8），日志为 `dontalign-m1.log` 至
  `dontalign-m7.log`。
- 参数每项一行规则下按相同边界再次重跑，180 个文件更新（各批 24、37、31、33、31、16、
  8），日志为 `onepar-m1.log` 至 `onepar-m7.log`。
- 用户确认 `ImGui_ImplWin32_WndProcHandler` 当前输出符合预期后，又明确授权将根
  `.clang-format` 的 `BeforeElse`、`BeforeCatch` 改为 `true`，并同步全局
  `C:\Users\wsdsm\.codex\AGENTS.md` 的规则；最终保留 `catch (...) {` 左花括号同行。
- 在 `BeforeElse/BeforeCatch = true` 配置下按 M1-M7 边界重排全部目标，58 个文件更新（各批
  1、10、13、11、10、7、6），日志为 `before-catch-m1.log` 至 `before-catch-m7.log`。
- 当前最终配置 SHA256 为
  `B9D57DA8FAC620972F1FCDA9EEA2F3FB9DCA0E6C8F729A5BDDE145C18E6B6727`；全量幂等与换行
  检查通过，所有 309 个文件均为 0 个待替换项。
- 最终 `BeforeElse/BeforeCatch` 配置下重新运行 `engine-debug`、`renderlab-debug` 与
  `DSMTool self-test`，三项均退出码 0；日志为 `build-engine-debug-final-config-resume.log`、
  `build-renderlab-debug-final-config-resume.log` 和 `dsmtool-self-test-final-config.log`。
- 最终静态门禁通过：`git diff --check` 退出码 0，ThirdParty 无差异，生成目录无差异，
  无范围外状态项；记录在 `completion-static-check.log` 与 `completion-format-check.log`。
- 收口后用户复核模板声明，明确要求将根配置改为 `BreakTemplateDeclarations: Yes`；已恢复
  ExecPlan 进入 M10。
- M10 预检为 47 个文件、223 处替换；按 M1-M7 边界重排完成，各批更新 18、14、7、5、1、2、
  0 个文件，日志为 `m10-batch-m1.log` 至 `m10-batch-m7.log`。
- `RGResourcePool` 等模板声明已拆成模板头与声明两行；全量幂等与换行漂移均为 0，记录在
  `m10-format-check.log` 与 `m10-static-check.log`。
- M10 最终 Engine/RenderLab Debug 构建与 `DSMTool self-test` 已由用户确认完成；计划归档。

## 意外与发现 (Surprises & Discoveries)

- 任务开始工作树为空；若实施期间出现非本任务改动，必须停止覆盖相关文件并重新划界。
- 309 个目标文件中 297 个尚不符合根 `.clang-format`，说明此次格式 diff 体量较大；必须按
  批次审查路径与 diff 摘要，不能一次性无界写入。
- 仓库源文件混用 CRLF 与 LF；保护原有逐文件换行风格，避免无关行尾 churn。
- 首次格式化完成后用户补充左对齐要求并更新根 `.clang-format`；最终收口必须以该最新配置
  重新格式化并检查所有自有 C/C++，同时保留用户的 `.clang-format` 工作树改动。
- 用户进一步补充换行函数名缩进规则并更新根 `.clang-format`；左对齐后的构建虽通过，但
  最终验证必须基于追加 `IndentWrappedFunctionNames: true` 后的排版重新执行。
- 用户继续补充参数换行规则并加入 `AlignAfterOpenBracket: DontAlign`；最终验证以该最新
  配置下重新格式化后的工作树为准。
- 用户将根配置更新为 `AlignAfterOpenBracket: AlwaysBreak`、
  `BinPackParameters: OnePerLine`、`BinPackArguments: false`、
  `AllowAllParametersOfDeclarationOnNextLine: false`、
  `AllowAllArgumentsOnNextLine: false`，并设置 `BreakAfterReturnType: None`；本任务按该
  配置重新格式化；后续对 `BeforeElse/BeforeCatch` 的授权修改见下条。
- `ImGui_ImplWin32_WndProcHandler` 的当前输出经用户确认符合预期，以根配置和格式器结果
  为准，不做手工特例。
- 用户进一步决定 `else` 与 `catch` 都要另起一行，并明确授权修改根 `.clang-format` 与
  全局 `AGENTS.md`；最终结构为右花括号后另起一行 `else` 或 `catch`，且捕获块左花括号仍与
  `catch` 同行。

## 决策记录 (Decision Log)

- 包含 `Engine/Tools/DSMTools` 与 `Projects/RenderLab/Source`：它们均为项目自有 C/C++，
  且用户要求“只处理项目代码，第三方代码不要动”。
- 不包含 `Engine/Source/ThirdParty`：即使其中存在受版本控制源文件，也属于第三方代码。
- 注释在格式化完成后基于实际最终排版选择，并只补充到少量高价值边界，避免为了注释而注释。
- 初始阶段不修改 `.clang-format`；后续按用户明确授权仅将 `BeforeElse`、`BeforeCatch` 改为
  `true`，不连带修改其他规则。
- 全局 `AGENTS.md` 按用户要求同步为“`else`、`catch` 另起一行”，并保留其中已存在的指针、
  参数与函数名换行规则。
- 模板声明采用 `BreakTemplateDeclarations: Yes`，不再允许模板头与声明在可放入一行时合并。

## 结果与复盘 (Outcomes & Retrospective)

M0-M9 已完成。扫描并格式化 309 个项目自有 C/C++ 文件，其中相对 `HEAD` 有 297 个文件发生变化，
12 个保持原内容；源码合计新增 45,565 行、删除 44,756 行。8 条必要中文注释分布在 ABI
布局、线程队列锁序、GPU 页退役与释放前置条件、Shader 原子发布、实体延迟销毁、固定步上限和
VFS 路径边界位置。

根 `.clang-format` 按用户最终授权保留靠左指针/引用、参数每项一行、换行函数名缩进及
`BeforeElse: true`、`BeforeCatch: true`；全局 `C:\Users\wsdsm\.codex\AGENTS.md` 已同步
`else`、`catch` 另起一行的规则。该全局文件位于仓库外，不进入 Git diff。

最终验证全部通过：`completion-format-check.log` 显示 309 个文件 0 个待替换项、0 个换行
漂移；`completion-static-check.log` 显示 0 个范围外改动、0 个受保护路径改动、
`git diff --check` 退出码 0；最终 Engine Debug、RenderLab Debug 和 `DSMTool self-test`
退出码均为 0。所有完整日志保存在
`.tmp/verification/project-code-format/20261231-020114/`。

剩余风险较低：未执行 Release 构建或图形运行态目视验证，因为本任务未改变程序行为、接口、
数据格式、着色器或构建逻辑，且最终 Debug 矩阵、格式化幂等和静态边界检查均已通过。

M10 已完成：47 个项目的自有 C/C++ 文件按 `BreakTemplateDeclarations: Yes` 重新排版，
全量格式幂等与静态边界检查通过；最终 Engine/RenderLab Debug 构建和 `DSMTool self-test`
已由用户确认完成。任务满足归档条件。

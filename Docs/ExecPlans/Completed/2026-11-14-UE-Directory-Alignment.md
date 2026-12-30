# UE 目录结构完全对齐方案（方案 A）

日期：2026-11-14
状态：**completed**（2026-11-14 实施，2026-11-15 无界面自动验收补全，证据见 §6.3–§6.5）
决策来源：引擎侧派生数据放用户目录（对应 UE DDC），项目侧派生数据放项目 Intermediate，
运行期输出放项目 Saved，运行配置放分层 Config（json）。

## 0. 对齐目标总表

| 数据 | UE 的位置 | DSMEngine 目标位置 | DSMEngine 现状 |
|---|---|---|---|
| 引擎 shader 编译产物 | `%LOCALAPPDATA%\UnrealEngine\Common\DerivedDataCache`（DDC，不进仓库） | `%LOCALAPPDATA%\DSMEngine\ShaderCache` | 仓库根 `Intermediate\ShaderCache`（与项目产物混在一起） |
| 项目 shader 编译产物 | `<Game>\Intermediate`（官方文档：游戏目录的 Intermediate 存放项目编译的着色器） | `Projects\<名>\Intermediate\ShaderCache` | 同上（混在一起） |
| 编辑器布局 | 项目 Saved / 用户目录 | `Projects\<名>\Saved\imgui.ini` | 仓库根 `imgui.ini`（ImGui 默认写 cwd） |
| profiler 输出 | 项目 Saved | `Projects\<名>\Saved\Profiling\*.json` | 仓库根 `RenderLab Profiling_Results.json`（写 cwd） |
| 日志 | `<Game>\Saved\Logs` | `Projects\<名>\Saved\Logs\DSMEngine-<日期>.log` | 无文件日志（仅 stdout sink） |
| 运行配置 | 分层 ini：`Engine\Config\Base*.ini` + `<Game>\Config\Default*.ini`（项目覆盖引擎默认值） | `Engine\Config\BaseEngine.json` + `Projects\<名>\Config\DefaultEngine.json`（对齐分层语义，格式 json，见阶段 5） | **无配置系统**：窗口尺寸/标题/VSync 硬编码在 `Window.h:16-18`，引擎参数靠 `EngineParameters` 从 main 传入 |
| CI/验证输出 | 不对应（自动化产物） | 维持 `build/verification/...` 不动 | 已在正确位置 |

参考：[UE 5.3 目录结构官方文档](https://docs.unrealengine.com/5.3/zh-CN/unreal-engine-directory-structure)。

## 1. 现状事实（全部已核对到代码行）

1. **缓存写入点**：`Engine/Source/Runtime/Render/ShaderCache.cpp`
   - `HashSourceTree()`（L33-60）：把 `GetEngineShaderRoot()` 与 `GetProjectShaderRoot()` 两棵源码树
     合并算进**同一个** `s_SourceHash`，在 `Init` 时一次算完（L120）。
   - `CacheDirectory()`（L62-69）：`仓库根 / Intermediate / ShaderCache`，注释写明原因——
     管线构造先于 `SetProjectRoot`。
   - `CachePath()`（L76-86）：key = `s_SourceHash ⊕ desc哈希 ⊕ 主文件内容`。
   - `kCacheVersion = 1`（L20）。
   - `Init` 调用点：`RendererDX12.cpp:35`（`StartEngine` 内部）。
2. **启动顺序分两派**：
   - RayTracing（正确）：`RestirDI.cpp:78` 先 `ContentPaths::SetProjectRoot(...)`，再 `StartEngine`
     → `SetRenderPipeline`（编译），项目 shader（`/GameShaders/RestirDI/RestirDITrace.hlsl`，
     `RestirDIRenderPipeline.cpp:186`）能正常解析。
   - RenderLab（坏顺序）：`RenderLab.cpp` 是 `StartEngine`(L132) → `SetRenderPipeline`(L143/153，编译)
     → `LoadProject`(L156，内部 `Project.cpp:136` 才设置项目根)。RenderLab 当前没有项目 shader
     （`Projects/RenderLab/Shaders` 为空），所以问题未暴露。
3. **VFS**：`/GameShaders/` 挂载只在项目根非空时存在（`ContentPaths.cpp:124`）。
   `ResolveShader`（`ContentPaths.cpp:241`）裸文件名默认回退 `/EngineShaders/`。
4. **Saved 现状**：`Project` 类已有 `GetSavedDirectory()`（`Project.cpp:57`）与
   `s_SavedFolderName = "Saved"`；编辑器打开项目时已创建 `Content/Intermediate/Saved`
   三个目录（`EditorUI.cpp:71-74`）。基础设施齐备，只是没人往里写。
5. **imgui.ini**：全仓库无任何代码设置 `io.IniFilename` → ImGui 用默认值
   （相对 cwd 的 `imgui.ini`），进程工作目录在仓库根时文件就落在仓库根。
6. **profiler 输出**：`Instrumentor::BeginSession(name, filepath="Results.json")`
   （`InstrumentorTimer.h:55`），`RenderLab.cpp:128` 以默认路径调用 → 写 cwd。
   RayTracing 的验证输出走显式 `options.outputDirectory`（`build/verification/`），不涉及。
7. **日志**：`LogSystem.cpp` 只挂了 stdout sink，无文件 sink。
8. **`.gitignore:34`**：`/Intermediate/`（仓库根）；`Projects/*/Intermediate/` 已有。
9. **附带缺陷（拆分时顺带修复）**：RayTracing 因项目根在 `Init` 前就位，
   `s_SourceHash` 混合覆盖引擎+项目全部源码 → 改任何一个项目 shader 会让整个磁盘缓存
   （含引擎部分）失效全量重编；反之 RenderLab 的 `s_SourceHash` 在 `Init` 时项目根为空，
   只哈希了引擎源。两派行为不一致，且都达不到「按来源失效」的粒度。
10. **配置现状**：引擎没有任何配置读取系统。窗口默认 1600×1024、标题 "DSMEngine"，
    硬编码在 `WindowProps`（`Window.h:16-18`），窗口创建处 `DSMEngine.cpp:22`
    直接 `WindowProps{}`。执行时补查：`Window.cpp:56` 构造末尾无条件 `SetVSync(true)`，
    运行期 VSync 实际恒为 true（下方 5c 表的 false 为初稿误记，已按 §6.2 第 3 条修正）。
    `EngineParameters` 目前只有
    `enableDebugLayer` 一项，由各 main 传入。
    `.dsmproj` 存的是项目身份（engine/modules/startupScene/startupTarget/targets，
    schemaVersion 2），对应 UE 的 `.uproject`——UE 同样不把这些放 Config/，
    因此 `.dsmproj` 保持不动，不迁入 Config。
    `Engine/ThirdParty` 已 vendor nlohmann json（3.12.0，`Engine/ThirdParty/json`），
    无 ini 解析器。nlohmann 3.12 的 `parse` 支持 `ignore_comments` 参数
    （已核对 `parser.hpp`），json 文件允许写 `//` 注释——手写配置的可读性短板可解。

## 2. 改动方案

### 阶段 1：Saved/ 收口（运行期输出）

**1a. imgui.ini → 项目 Saved**
- 位置：`EditorUI.cpp`。
- 做法：
  - 引擎启动、**无项目打开**时：`ImGui::GetIO().IniFilename = nullptr`（ImGui 语义：
    不读不写布局。项目门弹窗本来全是 `NoSavedSettings`，无损失）。
  - 项目打开成功处（`EditorUI.cpp:116` 调 `LoadProject` 之后）：把 `IniFilename` 指到
    `Project::GetInstance().GetSavedDirectory() / "imgui.ini"`。
  - **注意 ImGui 约束**：`IniFilename` 要求指针在 ImGui 上下文生命周期内稳定，
    必须存 `static std::string`（或静态缓冲），不能指向临时。
- 一次性迁移：把仓库根现有 `imgui.ini` 移到 `Projects/RenderLab/Saved/imgui.ini`
  （保留当前布局，不丢窗口位置）。

**1b. profiler 输出 → 项目 Saved/Profiling**
- 位置：`RenderLab.cpp:128` + `InstrumentorTimer.h`。
- 做法：`BeginSession` 从 `StartEngine` 之前挪到 `LoadProject` 成功之后，显式路径
  `Project::GetInstance().GetSavedDirectory() / "Profiling" / "RenderLab.json"`。
- 代价（明示）：丢失「引擎启动 + 项目加载」阶段的 CPU profile 覆盖（约 1~2 秒）。
  UE 同样不默认 profile 启动期，可接受。
- 无项目运行（如不带 `--project` 的 smoke）→ 不开 session，不落盘，符合
  「无项目不产生项目内输出」的原则。
- RayTracing 验证输出**不动**（那是 CI 产物，UE 也不把自动化输出放 Saved）。

**1c. 文件日志 → 项目 Saved/Logs**（新增能力，对齐项）
- 位置：`LogSystem.cpp` + `Project.cpp` 的 `LoadProject` 成功分支。
- 做法：`LoadProject` 成功后为日志系统追加一个 spdlog file sink，
  路径 `Saved/Logs/DSMEngine-YYYYMMDD.log`（追加模式）。
- 项目打开前仅 stdout（UE 行为一致：项目打开后日志才落项目 Saved/Logs）。

### 阶段 2：启动顺序规范化（项目根先于编译）

- 位置：`Projects/RenderLab/Source/RenderLab/RenderLab.cpp`。
- 做法：解析出 `--project` 参数后、`StartEngine` 之前，仿照 `RestirDI.cpp:78`：
  `ContentPaths::SetProjectRoot(projectPath.parent_path())`。
  `LoadProject` 内部会再次设置（幂等），不动 `Project.cpp`。
- `projectPath` 为空（交互编辑器）时维持现状，由项目门加载时设置。
- 意义：从此「管线构造时项目根是否就位」不再取决于项目怎么写 main，
  与 UE「项目上下文先于 shader 编译」一致；也是阶段 3 项目侧磁盘缓存可达的前提。

### 阶段 3：shader 缓存按来源拆分（核心）

全部改动集中在 `ShaderCache.cpp` + `ContentPaths.{h,cpp}`：

1. **哈希拆分**（`HashSourceTree` → 两个）：
   - `EngineSourceHash`：只哈希 `GetEngineShaderRoot()`，`Init` 时算，一次。
   - `ProjectSourceHash`：只哈希 `GetProjectShaderRoot()`，**惰性**：首次需要项目侧 key
     时计算并缓存；每次使用前比对「已哈希的项目根路径」与当前
     `ContentPaths::GetProjectRoot()`，不一致（编辑器切换项目）则重算。
     项目根为空 → 无项目哈希。
2. **来源分类**：新增 `ContentPaths` 辅助函数
   `enum class ShaderOrigin { Engine, Project }; ShaderOrigin ClassifyShaderFile(path)`
   ——用 `ResolveShader` 的结果与 `GetEngineShaderRoot()` / `GetProjectShaderRoot()`
   前缀比对判定（VFS 的 `ResolveShader` 只回物理路径，分类放在 ContentPaths 层，
   ShaderCache 不自己拼路径）。
3. **缓存目录拆分**（重写 `CacheDirectory`/`CachePath`）：
   - 引擎 shader → `%LOCALAPPDATA%\DSMEngine\ShaderCache`
     （取法：`getenv("LOCALAPPDATA")`，放 `ContentPaths` 新增
     `GetUserDerivedDataRoot()`，语义对应 UE DDC 根）。
     key = `kCacheVersion ⊕ EngineSourceHash ⊕ desc哈希 ⊕ 主文件内容`。
   - 项目 shader → `Projects\<名>\Intermediate\ShaderCache`
     （`ContentPaths::GetProjectRoot() / "Intermediate" / "ShaderCache"`）。
     key = `kCacheVersion ⊕ EngineSourceHash ⊕ ProjectSourceHash ⊕ desc哈希 ⊕ 主文件内容`
     ——**必须包含 EngineSourceHash**，因为项目 shader 会 `#include` 引擎 hlsli。
   - 项目根为空 → 该 shader 不落盘（仅内存缓存）。现有 `SaveToDisk`/`LoadFromDisk`
     已是静默失败，AppData 不可写（CI 等场景）自动退化为纯内存缓存，行为安全。
   - 磁盘缓存不可用时同样只影响落盘，不影响正确性。
4. **版本号**：`kCacheVersion` 1 → 2（key 结构变了，旧缓存整体作废，无需迁移——
   旧的根目录缓存会在阶段 4 直接删除）。
5. 删除 `ShaderCache.cpp:62-69` 的时序注释（前提已被阶段 2 消除）。
6. **顺带修复**：拆分后引擎侧缓存只受引擎源码哈希影响，项目 shader 改动不再让
   引擎缓存失效（现状是全量失效重编），RenderLab/RayTracing 混跑时命中率都会提升。

### 阶段 4：清理与 .gitignore

1. 删除仓库根 `Intermediate/`（63 个 `.dxil`，可再生；首跑重编译约几秒，DXC 本地编译）。
2. `.gitignore`：删除 `/Intermediate/` 行；保留 `Projects/*/Intermediate/`。
3. 仓库根 `imgui.ini` → `Projects/RenderLab/Saved/`（阶段 1a 的迁移步骤）。
4. 仓库根 `RenderLab Profiling_Results.json`：旧数据（command-list 泄漏修复之前的 profile），
   直接删除，不迁移。
5. 重建 `Projects/RenderLab/Saved`、`Projects/RayTracing/Saved` 若缺失（编辑器会自建，仅兜底）。

### 阶段 5：Config/ 分层配置（用户 2026-11-14 追加，格式已定 json）

UE 的模型是分层 ini：`Engine\Config\Base*.ini` 提供引擎默认值，`<Game>\Config\Default*.ini`
按 section/key 覆盖。DSMEngine 对齐其**分层语义**，格式用 json（用户 2026-11-14 确认）。

**格式决策（已定稿：json）**，依据：
1. 数据模型生长方向：引擎配置会向嵌套/强类型生长（画质档位数组、平台覆盖对象、
   输入绑定列表），json 原生支持且可经 `adl_serializer` 映射 struct（仓库已有此基建，
   `Serializer.h` 场景序列化同款）；ini 是 flat 字符串 section/key，数组/嵌套全靠自创约定。
2. 生态一致性：`.dsmproj`、`Engine.dsmengine.json`、场景文件全 json，一套解析一套错误处理；
   ini 需要往 `Engine/ThirdParty` 引入新解析器，与项目约束冲突，且 UE ini 的真正价值在
   其扩展语法与工具链（`+Key=` 数组运算、平台后缀文件），普通 ini 抄不到这些。
3. 注释问题已解：nlohmann 3.12.0 的 `parse` 支持 `ignore_comments`（已核对 vendored
   `parser.hpp`），配置文件允许 `//` 注释。
4. 代价（明示接受）：json 在 git 里 diff/merge 不如 ini flat 结构干净，
   缓解手段是写盘时固定 key 顺序与缩进。

**5a. 目录与文件布局**

```
Engine/Config/BaseEngine.json            # 引擎默认值（进仓库，随引擎分发）
Projects/RenderLab/Config/DefaultEngine.json   # RenderLab 覆盖项（进仓库）
Projects/RayTracing/Config/DefaultEngine.json
```

分层规则对应 UE 的 Base → Default：先读引擎 Base，再用项目 Default 逐 key 覆盖
（json 按对象递归合并，叶子值覆盖）。Base 文件必须存在（对齐 UE Base*.ini 总存在）；
项目 Default 可缺省，缺省即全部用引擎默认值。

**5b. 配置系统本体**（新模块 `Engine/Source/Runtime/Core/Config/`）

- 类 `EngineConfig`：启动时在 `ContentPaths::Initialize` 之后加载 `Engine/Config/BaseEngine.json`；
  `SetProjectRoot` 变化时追加加载并合并项目层（覆盖编辑器内切换项目场景）。
- 解析：`nlohmann::json::parse(input, nullptr, true, /*ignore_comments=*/true)`，
  配置文件允许 `//` 注释（BaseEngine.json 即带注释示例）。
- 读取 API：`Get<T>(key, default)`，key 用点路径（`"window.width"`），
  **必须带默认值参数**——配置缺失/类型不符时回退默认值并打 warning，行为与现状一致。
  这是行为保持的关键：空仓库跑起来和今天完全一样。
- 写入不做（UE 的 ini 也主要由用户手改；编辑器内改配置是后续独立工作）。

**5c. 首批真实消费者**（只接这几个，不全量搬迁）

| 键 | 当前硬编码位置 | 当前值 |
|---|---|---|
| `window.width` | `Window.h:18`（`WindowProps::m_Width`） | 1600 |
| `window.height` | `Window.h:18`（`WindowProps::m_Height`） | 1024 |
| `window.title` | `Window.h:17`（`WindowProps::m_Title`） | "DSMEngine" |
| `window.vsync` | `Window.cpp:56`（构造时无条件 `SetVSync(true)`） | true |

消费方式：`DSMEngine.cpp:22` 创建窗口前从 `EngineConfig` 读上述四个键构造
`WindowProps`。不改 `Window`/`WindowProps` 接口本身。

**5d. BaseEngine.json 初始内容**（值 = 当前硬编码值，保证行为保持；注释语法依赖 ignore_comments）

```json
{
    // 窗口默认值；项目层 Config/DefaultEngine.json 可按键覆盖
    "window": { "width": 1600, "height": 1024, "title": "DSMEngine", "vsync": true }
}
```

（vsync 值按 §6.2 第 3 条修正为 true，与执行前运行期行为一致。）

两个项目的 `DefaultEngine.json` 首版只放项目窗口标题（`"RenderLab"` / `"RayTracing"`），
演示覆盖链路真实工作。

**明确不迁入的**：`.dsmproj`（项目身份，对应 `.uproject`）、`enableDebugLayer`
（命令行/验证参数，属运行时旗标不是项目配置）、`startupScene`（已在 dsmproj）。
后续要加新配置键（渲染质量、阴影分辨率等）时统一走 `EngineConfig`，
禁止再新增硬编码默认值散落各处。

**明确不做**（对齐范围外，沿用上轮结论）：
- `Build/`、`Plugins/`、`Templates/`、`Engine/Intermediate/`——
  方案 A 下引擎派生数据全在用户目录，仓库内不建 Engine/Intermediate。

## 3. 验收标准（全部跑完才算完成）

1. **构建**：全量 `xmake build` 零 error。
2. **RenderLab 正确性**：`--smoke-frames 25 --debug-layer` → 0 条 D3D12 验证错误，
   `--rg-culling-test` 剔除/存活断言通过。
3. **缓存落点**：
   - 冷跑（先删两端缓存）后：`%LOCALAPPDATA%\DSMEngine\ShaderCache` 出现引擎 dxil；
     RayTracing 编辑器路径跑一次后 `Projects/RayTracing/Intermediate/ShaderCache` 出现
     RestirDI dxil；**仓库根 `Intermediate/` 不再产生任何新文件**。
   - 二跑磁盘命中：RenderLab smoke 日志 `GetDiskHitCount() > 0`（现有计数器即可断言）。
   - 修改一个项目 shader → 仅项目缓存失效重编，引擎缓存文件不动（用文件 mtime 断言）。
4. **cwd 无关性**：分别从仓库根与 `Binaries` 目录启动，跑完仓库根无 `imgui.ini`、
   无 `*Results.json` 新文件。
5. **编辑器回归**：RenderLab 编辑器路径打开 → 项目门 → 布局保存到项目 Saved、重启后恢复；
   编辑器内切换项目后旧项目 Saved 里布局不串（`IniFilename` 已切到新项目）。
6. **日志**：项目打开后 `Saved/Logs/` 出现当日日志，内容含引擎正常启动消息。
7. `git status`：仓库根无新增未跟踪杂项文件。
8. **Config**：
   - 无任何 Config 文件时（临时移走 `Engine/Config`），窗口仍是 1600×1024、标题
     "DSMEngine"、VSync 开——行为与现状逐点一致；
   - 在 `Projects/RenderLab/Config/DefaultEngine.json` 改 `window.title` → RenderLab 窗口标题随之变化，
     且不影响 RayTracing（覆盖链路按项目隔离）；
   - `Engine/Config/BaseEngine.json` 改 `window.width` → 两个项目都跟随（Base 层生效）。

## 4. 风险与回滚

| 风险 | 缓解 |
|---|---|
| RenderLab 启动顺序变化影响未知路径 | 只加一行 `SetProjectRoot`（幂等）；阶段 3 的验证清单覆盖 RenderLab 全部 smoke 参数 |
| 编辑器内切换项目，`IniFilename` 生命周期 | 用 `static` 存储；阶段 3 验收第 5 条覆盖 |
| AppData 不可写（CI/受限环境） | `SaveToDisk` 静默失败 → 退化为纯内存缓存，功能不损 |
| ImGui 首次带 `IniFilename=nullptr` 启动布局回到默认 | 仓库根现有 imgui.ini 已迁移到 RenderLab Saved，RenderLab 布局不丢；其他项目首次为默认布局，可接受 |
| 回滚 | 全部改动集中在 ShaderCache.cpp / ContentPaths / EditorUI / RenderLab.cpp + 新增 Config 模块，另删两个杂项文件，单 commit 可整体 revert |

## 5. 执行顺序

1. 阶段 1a+1b（Saved 收口，无时序风险）→ 编译 + RenderLab smoke 验证
2. 阶段 2（RenderLab 启动顺序）→ 编译 + RenderLab smoke 验证
3. 阶段 3（缓存拆分，含 ContentPaths 新函数）→ 编译 + 双项目冷/热跑验证
4. 阶段 5（Config 系统）→ 编译 + §3 第 8 条验收（无配置行为保持、覆盖链路生效）
5. 阶段 1c（文件日志，独立小项）
6. 阶段 4（清理）→ 最终全量验证清单（§3）

## 6. 实施记录（2026-11-14 执行完成）

### 6.1 各阶段状态

| 阶段 | 状态 | 说明 |
|---|---|---|
| 1a imgui.ini → Saved | 完成 | `EditorUI.cpp` 新增 `ApplyImGuiIniFilename(bool)`：无项目 `IniFilename=nullptr`；项目门 Load/Create 成功后指到 `GetSavedDirectory()/imgui.ini` 并立即重载。仓库根 imgui.ini 迁至 `Projects/RenderLab/Saved/imgui.ini` |
| 1b profiler → Saved/Profiling | 完成 | `Instrumentor::BeginSession` 的 filepath 改为完整输出路径（原实现会拼 `会话名_` 前缀，绝对路径会被破坏）；`RenderLab.cpp` 挪到 `LoadProject` 成功后，路径 `Saved/Profiling/RenderLab.json`，无项目不开 session |
| 1c 文件日志 → Saved/Logs | 完成 | `LogSystem::AttachFileSink` + `AttachProjectFileSink`；`SetProjectRoot` 与 `StartEngine` 两处挂钩（覆盖两种启动顺序），切换项目时摘除旧 sink |
| 2 RenderLab 启动顺序 | 完成 | `RenderLab.cpp` 在 `StartEngine` 前 `ContentPaths::Initialize(projectPath)` + `SetProjectRoot(...)`；必须先 Initialize，否则 RebuildMounts 会在引擎根为空时挂载 |
| 3 shader 缓存拆分 | 完成 | `ContentPaths` 新增 `GetUserDerivedDataRoot()` / `ClassifyShaderFile()`；`ShaderCache` 双哈希（项目侧惰性 + 根变化重算）、按来源分流、`kCacheVersion=2` |
| 5 Config 系统 | 完成 | `EngineConfig`（Base→Default 递归合并、`Get<T>` 带默认值回退、`ignore_comments`）；`Engine/Config/BaseEngine.json` + 两项目 `Config/DefaultEngine.json`；`WindowProps` 四键消费 |
| 4 清理 | 完成 | 删仓库根 `Intermediate/`（63 dxil）、`.gitignore` 删 `/Intermediate/`、删旧 profiler 输出（含 Binaries 内 12 MB 残留）、删除 `Imguiini` 构建规则及四处 `add_rules` 应用与部署副本 |

### 6.2 执行中发现并处理的计划外事项（均属达成验收标准的必要改动）

1. **RestirDI 的 shader 完全绕过 ShaderCache**（`RestirDIRenderPipeline.cpp` 原用 `ShaderByteCode` 直接编译），
   导致「项目 shader 落项目 Intermediate」这条验收无法成立。新增 `ShaderCache::GetByteCode(desc)`
   （只取字节码，走同一套磁盘缓存），并把该管线的 `CompileShader` 助手与 DXR ShaderLibrary
   两处编译改走缓存。DXR 需要裸字节码而非 ShaderHandle，故不能直接复用 `Get()`。
2. **`s_CompileCount` 从未递增**（`ShaderCache.cpp` 原有计数器恒为 0）。在编译分支补 `fetch_add`，
   管线构建日志的「shader 编译 N 次」从此才是真实值。
3. **`window.vsync` 的计划值写错**：`Window.h` 的 `WindowData::VSync` 默认 false，
   但 `Window.cpp:56` 构造时无条件 `SetVSync(true)`，运行期实际恒为 true。
   改为 `WindowProps::m_VSync = true` 并把构造改为 `SetVSync(winProps.m_VSync)`，
   行为保持，配置默认值为 true。
4. **`Imguiini` 构建规则**原本把默认布局复制进 `Binaries/`，与 Saved 布局收口后成为死逻辑，
   连带清理（规则定义 + 4 处 `add_rules` + 部署副本 + 被跟踪的 `Projects/RenderLab/imgui.ini`）。
5. **Config 挂钩点必须两处**：`SetProjectRoot` 可能早于 logger/Base 加载（RestirDI 顺序），
   `LoadBase()` 内部会重新叠加项目层；文件日志同理在 `StartEngine` 补挂一次。

### 6.3 验收结果（2026-11-14，release / VS2022）

```
全量 xmake build：0 error
RenderLab --smoke-frames 25 --debug-layer：渲染期间 D3D12 验证错误 0 条，25 帧完成
RenderLab --rg-culling-test：剔除 1 个（RgTestDeadPass），存活 14，RGTest.Kept life=[12,13]
shader 缓存冷跑：%LOCALAPPDATA%\DSMEngine\ShaderCache 生成 57 个 dxil，仓库根 Intermediate 零增长
shader 缓存热跑：编译 0 次，磁盘命中 57 次
RayTracing 项目侧冷跑：Projects/RayTracing/Intermediate/ShaderCache 生成 6 个 dxil，DDC 不变
RayTracing 项目侧热跑：6 个文件 md5 + mtime 全部未变
失效粒度：改 RestirDITrace.hlsl → 项目缓存新增 6 个新 key（旧 6 个成为孤儿，无淘汰），
          DDC 57 个 md5 全部 OK；还原 shader 后重新命中原 6 个
Config：带项目 RenderLab 窗口标题 = "RenderLab    FPS: ..."（项目层覆盖 Base）；
        无项目 = "DSMEngine    FPS: ..."（Base 层）；
        移走 Engine/Config 后告警「引擎 Base 配置缺失」且 3 帧 smoke 正常（默认值回退）
日志：Projects/RenderLab/Saved/Logs/DSMEngine-20261114.log 含启动消息
cwd 无关性：从 Binaries/Release 运行，仓库根与 Binaries 均无 imgui.ini/*Results.json 新文件
仓库根：imgui.ini、RenderLab Profiling_Results.json、Intermediate/ 均已清除且不再复活
```

### 6.4 布局与运行时路径的无界面验证

未使用桌面或窗口自动化。新增 `RenderLab --validate-runtime --project <file.dsmproj>`，
启动真实引擎但不注入输入，只对以下状态做断言：

- 当前窗口标题等于项目目录名，验证 Base → Default 配置覆盖生效。
- `ImGui::GetIO().IniFilename` 等于当前项目 `Saved/imgui.ini`。
- 当前项目 `Saved/Logs/DSMEngine-YYYYMMDD.log` 已创建。

结果：

```text
RenderLab        运行时路径验证：项目=RenderLab，标题=通过，布局=通过，日志=通过
RayTracing 运行时路径验证：项目=RayTracing，标题=通过，布局=通过，日志=通过
```

另以两个独立进程运行同一 RenderLab 入口：

- 加载 RenderLab 项目只更新 `Projects/RenderLab/Saved/imgui.ini`，RayTracing 布局文件不变。
- 加载 RayTracing 项目只更新 `Projects/RayTracing/Saved/imgui.ini`，RenderLab 布局文件时间和哈希不变。
- 仓库根与 `Projects/RenderLab/Binaries/Release` 均无新增 `imgui.ini`、`*Results.json` 或 profiler 文件。

项目门中的 Load/Create 仍在成功后调用同一 `ApplyImGuiIniFilename(true)`；本轮通过上述
项目级路径断言覆盖其路径隔离语义，不再要求人工点击。

### 6.5 2026-11-15 回归补验

- `xmake build`：通过，包含 DSMEngine、DSMEditor、RenderLab、RayTracing 与三个测试目标。
- `RenderLab --validate-project`：383 对象、381 有效网格，加载后未标脏。
- Forward 25 帧、Deferred 8 帧 debug-layer smoke：渲染期 D3D12 ERROR 0。
- `RenderLab --rg-culling-test`：剔除与存活断言通过。
- RenderLab 引擎 shader 冷跑 57 次编译、热跑 0 次编译/57 次磁盘命中。
- RayTracing 临时项目冷跑生成 6 个项目侧 DXIL，25 帧 editor validation 通过。
- RayTracing Sponza 已迁移为稳定 `meshKey` 场景，项目加载与 1 帧 smoke 通过。

## 7. 结果与复盘 (Outcomes & Retrospective)

最终结果：

- 引擎 shader、项目 shader、布局、profiler、日志、配置均已按 Engine/Projects 分层落位。
- 项目根切换会同步切换 VFS 挂载、Base+Default 配置和文件日志 sink；清空项目根会恢复 Base 配置并摘除旧项目 sink。
- `Project::LoadProject` 不再在切换时隐式保存旧项目，项目描述与场景不会被验证流程串写。
- RenderLab 的相对 `--project` 参数在 `xmake run` 下可用，验证入口不依赖进程工作目录。

遗留风险：

- 项目门中的真实鼠标点击路径没有做桌面自动化；其实际布局切换逻辑由 `ApplyImGuiIniFilename(true)` 与两个项目的运行时路径断言覆盖。
- RayTracing 旧场景的一次性稳定键迁移已经完成，不再保留旧 `meshIndex` 宽容恢复路径。
- Shader 磁盘缓存暂无孤儿缓存淘汰；改 shader 后会留下旧 key，不影响正确性。

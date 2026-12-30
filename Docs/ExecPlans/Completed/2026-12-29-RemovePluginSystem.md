# 删除 Engine 与项目插件系统

状态：completed | 最后更新：2026-12-29
当前里程碑：已完成
下一步：无
阻塞与待确认：无
最近一次有效验证：Debug/Release 构建、双配置 DSMTool self-test、双配置双 Host 项目验证与 SDK staging 全部通过
本轮需要先读的文件：`Docs/ExecPlans/Completed/2026-12-29-RemovePluginSystem.md`、`Engine/BuildSystem/DSMProjects.cmake`、`Engine/Source/Runtime/Launch/main.cpp`、`Engine/Source/Editor/Launch/main.cpp`

## 摘要 (Summary)

当前需要删除 DSMEngine 的通用插件平台，包括 Engine 自带插件、项目插件、插件
ABI 与加载器、构建和部署规则、Runtime/Editor Host 加载逻辑、DSMTool 与 Python
CLI 插件入口、插件 Schema、测试和当前架构文档。

完成后：

- `DSMEngine.exe` 不再扫描或加载 Runtime 插件。
- `DSMEditorHost.exe` 不再扫描或加载 Editor 插件。
- `.dsmproj` 不再声明或校验 `runtime.plugins` / `editor.plugins`。
- 不再生成 `Engine/Plugins/**` 或 `Projects/*/Plugins/**` 产物。
- `SamplePlugin`、`RenderLabTools` 及其 UI 面板、命令和 capability 全部删除。
- 项目 Runtime 模块 `<Project>Module.dll` 与 runtime manifest 保留，不改变现有项目
  模块生命周期和 ABI 2。

明确不做：

- 不替换新的项目 Editor 扩展 DLL。
- 不保留插件命令、面板、capability 或服务表的兼容层。
- 不改写 `Docs/ExecPlans/Completed/` 中的历史记录。
- 不修改 `Engine/Source/ThirdParty/` 中第三方自带的 plugin 代码。

## 背景 (Context)

仓库当前只有两个插件源码 manifest：

- `Engine/Plugins/SamplePlugin/SamplePlugin.dsmplugin.json`
- `Projects/RenderLab/Plugins/RenderLabTools/RenderLabTools.dsmplugin.json`

两者都只声明 `editor` Host，没有真实 Runtime 插件。`RenderLabTools` 仅提供静态文本面板、
计数器按钮、命令日志和一个无消费者的 capability，不具备必须独立成 DLL 的业务
价值。为这两个内部演示/工具保留通用插件 ABI、服务发现、部署 manifest、哈希、
回滚和多加载根目录，显著增加构建、运行和调试复杂度。

项目 Runtime 模块不同：`RenderLabModule.dll` 负责选择渲染管线、加载项目和注册项目
脚本，是固定 Host 运行不同项目所需的核心边界，因此本轮只删除插件系统，保留
项目模块机制。

工作树中已有另一组 Framework/ECS 重构改动，且涉及 `DSMEngineTargets.cmake`、
`EngineRuntime`、`Editor`、`Project`、`RenderLabModule.cpp` 等文件。实施时必须保留这些
已有改动，只在插件相关位置做最小删除，不撤销、不覆盖、不整体格式化。

## 实施计划 (Implementation Plan)

### M1：删除插件源码、ABI 与 Schema

- 删除 `Engine/Plugins/SamplePlugin/`。
- 删除 `Projects/RenderLab/Plugins/RenderLabTools/`。
- 删除 `Engine/Source/Runtime/EngineRuntime/Public/DSMPluginManager.h`。
- 删除 `Engine/Source/Runtime/EngineRuntime/Private/PluginManager.cpp`。
- 删除 `Engine/Source/Contracts/DSM/PluginApi/DSMPluginApi.h`。
- 删除 `Engine/Source/Contracts/DSM/Schema/dsmplugin.schema.json` 与
  `plugin-deployment.schema.json`。

成功标准：Engine/Project 源码树和 Contracts 中不再存在插件入口或插件 manifest。

### M2：删除构建、部署和工具入口

- `Engine/BuildSystem/DSMProjects.cmake`
  - 删除 `dsm_add_manifest_plugin`。
  - 不再扫描 `Engine/Plugins/*.dsmplugin.json` 或 `Projects/*/Plugins`。
  - 不再解析、校验或部署 `runtime.plugins` / `editor.plugins`。
  - 保留项目模块、runtime manifest、`DSMProjectTargets` 和项目 Tools。
- `Engine/Tools/DSMTools`
  - 删除 `stage-plugin` 命令和实现。
  - 删除模块图中的插件 manifest、插件声明确认和插件 staging 校验。
  - 删除 SDK sample 中与插件构建/验证相关的逻辑。
- `Engine/Tools/dsm.py`
  - 删除 `plugin` 命令及其参数解析。
  - 删除 `verify-sdk-sample`/`sdk-sample` 验证入口和插件相关测试预期。
- 保留 `stage-sdk` 中仍被项目模块 SDK 使用的公共头、Schema 和 ImportLibs；只移除
  插件示例与插件契约。

成功标准：CMake 配置不再创建插件 target；DSMTool 帮助和 CLI 命令列表不再出现
`stage-plugin`、`plugin` 或 `verify-sdk-sample`。

### M3：拆除 Runtime、Editor 和项目描述中的插件链路

- `Engine/Source/Runtime/Launch`
  - 删除 Runtime 插件根目录扫描、`DSMPluginManager` 使用和声明 ID 校验。
  - 删除 `RuntimeHostSupport` 对 `runtime.plugins` 的读取与保存。
- `Engine/Source/Editor`
  - 删除 Editor 插件根目录扫描、`DSMPluginManager` 成员和 `SetPluginManager`。
  - 删除 Editor UI 的插件面板/命令查询路径。
  - `DSMEditorHost.exe --headless --validate-project` 只保留项目模块校验和 Editor
    验证帧。
  - 删除独立的 `--validate-plugin` / `--plugin-root` 模式。
- `Projects/RenderLab/RenderLab.dsmproj`
  - 删除 `editor.plugins` 与空的 `build` 段（若不再需要）。
  - 保留 `runtime.modules`、`contentRoot` 和 `startupScene`。
- 删除构建器、读取器、Schema 中所有插件 ID/路径校验。

成功标准：Host 只加载 `RenderLabModule.dll`；Runtime 与 Editor 项目验证继续通过。

### M4：更新项目规则与当前架构文档

- 更新 `AGENTS.md`、`README.md`、`Engine/Tools/README.md`。
- 更新 `Docs/Architecture/ModuleGraph.md`、
  `Docs/Architecture/ProjectModuleContract.md`、
  `Docs/Knowledge/DynamicLinking.md` 和 `Docs/Verification.md`。
- 删除 `Docs/Architecture/PluginAbi.md`。
- 保留 `Docs/ExecPlans/Completed/` 历史记录，不改写过去决策。

成功标准：当前规则和架构文档不再把插件 DLL、插件 ABI 或插件服务表描述为现存
能力；项目模块和 runtime manifest 文档保持准确。

### M5：全仓检索与构建验证

- 对 Engine、Projects、Tools、Docs 非历史目录做插件关键词检索，确认没有生产
  代码引用。
- 配置并构建 RenderLab Debug；确认 `DSMEngineHost`、`DSMEditorHost`、
  `DSMProjectTargets` 可构建，不再生成 `SamplePlugin`、`RenderLabTools`。
- 运行 Runtime 和 Editor 项目验证，确认 `RenderLabModule.dll` 正常加载。
- 运行相关 Python 单元测试与 `DSMTool self-test`。
- 检查 Debug、Release 默认完整矩阵；如受并发 Framework/ECS 改动阻塞，保留完整
  日志并区分本任务引入的问题。
- 执行 `git diff --check` 并核对最终 diff 只包含插件系统删除和文档同步。

## 验证 (Validation)

默认工作目录：仓库根目录 `E:\Code\DSMEngine`。日志写入
`.tmp/verification/remove-plugin-system/`。

```powershell
rg -n -i "DSMPlugin|PluginManager|dsmplugin|stage-plugin|EditorPlugins|runtime\.plugins|editor\.plugins|SamplePlugin|RenderLabTools|verify-sdk-sample" Engine Projects Docs/Architecture Docs/Knowledge Docs/Verification.md README.md AGENTS.md -g '!Engine/Source/ThirdParty/**' -g '!Engine/Binaries/**' -g '!Projects/*/Binaries/**'
cmake --preset renderlab
cmake --build --preset renderlab-debug
cmake --build --preset renderlab-release
python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj
python Engine\Tools\dsm.py check Projects\RenderLab\RenderLab.dsmproj
python -m unittest discover -s Engine\Tools\dsm\tests -p "test_*.py"
build\cmake\renderlab\tools\Debug\DSMTool.exe self-test
git diff --check
```

人工检查：

- `Engine/Binaries/<Config>/EditorPlugins/` 不再由构建生成。
- `Projects/RenderLab/Binaries/<Config>/EditorPlugins/` 不再由构建生成。
- `DSMEngine.exe` 与 `DSMEditorHost.exe` 的日志中没有插件扫描/加载记录。
- `RenderLabModule.dll` 仍由 runtime manifest 加载并完成项目验证。

## 进展 (Progress)

- [x] M0：完成插件引用清点并创建 ExecPlan。
- [x] M1：删除插件源码、ABI、Schema 和现有插件目录。
- [x] M2：删除构建、部署与工具入口。
- [x] M3：拆除 Runtime、Editor 和项目描述链路。
- [x] M4：更新当前规则与架构文档。
- [x] M5：执行检索、构建和运行验证。

## 意外与发现 (Surprises & Discoveries)

- 当前只有两个插件 manifest，均面向 Editor；Runtime 插件路径没有实际消费者。
- 工作树存在未完成的 Framework/ECS 重构改动，多个需要修改的文件同时被其触及，
  必须基于当前内容做局部删除。
- Visual Studio 生成目录不会自动删除已移除 target 的历史 `.vcxproj` 文件，本轮手动清理了
  旧插件工程文件。
- `stage-sdk` 仍有项目模块用途，因此保留，但已移除插件公共头、插件样例以及
  `DSMEditor.lib`/`DSMImGui.lib`；现在只输出项目模块头、Schema 与
  `DSMEngineRuntime.lib`。

## 决策记录 (Decision Log)

- 保留 `<Project>Module.dll` 与 runtime manifest：它们解决固定 Host 运行不同项目
  的核心问题，不属于本轮要删除的通用插件平台。
- 不为 RenderLabTools 保留替代 Editor DLL：其现有功能仅为演示面板、按钮和日志，用户
  明确表示这部分 UI 暂时不需要。
- 删除通用插件契约而非保留空接口或兼容层：避免继续维护无消费者的 ABI。
- 删除 `dsm.py plugin`、`DSMTool stage-plugin`、`verify-sdk-sample` 和
  `sdk-sample` gate；不保留兼容别名。
- 保留 `stage-sdk` 但收缩为项目 Runtime 模块 SDK：外部项目模块仍需要公共头、
  Schema 与 Runtime 导入库。
- 历史 ExecPlan 保持原样：归档记录描述当时决策，不代表当前能力。

## 结果与复盘 (Outcomes & Retrospective)

已完成插件系统整体删除：

- 删除 `SamplePlugin`、`RenderLabTools`、插件 ABI、插件加载器、插件 Schema、插件架构文档。
- CMake 不再扫描或生成 Engine/项目插件 target、部署 manifest 或插件加载目录。
- RuntimeHost 与 EditorHost 只保留项目 Runtime 模块加载；Editor 不再显示插件菜单或面板。
- `.dsmproj` 不再包含 `runtime.plugins` / `editor.plugins`，项目保存逻辑同步删除对应字段。
- DSMTool、Python CLI、测试、自测和现行文档同步清理。

验证结果：

- `renderlab-debug` 与 `renderlab-release` 完整构建退出码均为 `0`。
- Debug/Release `DSMTool self-test` 均通过 5 组测试。
- Python 单元测试 11 项全部通过。
- `project-check`、Debug/Release `project-validate` 均通过，`RenderLabModule.dll` 正常加载，
  场景验证为 14 个对象。
- SDK staging 只包含 `DSMEngineRuntimeApi.h`、`ModuleExport.h`、
  `DSMProjectModuleApi.h`、`dsmproj/runtime` Schema 和 `DSMEngineRuntime.lib`。
- 当前源码、构建规则与现行文档中的插件关键词检索结果为 0。
- 旧插件二进制、部署 manifest、`plugin-import-libs` 和生成目录中的旧 `.vcxproj`
  均已清理。

日志目录：`.tmp/verification/remove-plugin-system/`。

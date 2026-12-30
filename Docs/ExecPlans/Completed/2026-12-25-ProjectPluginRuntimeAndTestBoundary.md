# 项目 Runtime 插件与项目测试链接边界修复

## 恢复摘要 (Resume)

状态：completed | 最后更新：2026-12-25
当前里程碑：M4 完成并归档
下一步：无
阻塞与待确认：无
最近一次有效验证：CMake RenderLab Debug 定向构建、RenderLab validate、SDK 样例、插件契约和仓库外项目 Debug 验证全部通过
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、`Docs/Verification.md`、`Engine/BuildSystem/DSMProjects.cmake`、`Engine/Tools/VerifyModuleGraph.ps1`、`Engine/Tools/dsm.ps1`、`Engine/Source/Runtime/Launch/main.cpp`、`Engine/Source/Editor/Launch/main.cpp`

## 摘要 (Summary)

修复审查发现的三项插件与项目构建边界问题：

- 项目测试声明 `testedModules` 时只链接被测内部静态模块闭包，不再链接包含 `DSMEngineRuntime.dll` 导入库的 `DSMEngineProjectSdk`。
- 删除无调用者的旧脚本 `Engine/Tools/GenerateStaticLibraryExportDef.ps1`。
- 补齐项目 Runtime 插件链路：`.dsmproj` 可声明 `runtime.plugins`，项目插件可按 manifest 的 `hosts` 构建为 Runtime、Editor 或双 Host 插件，Runtime Host 扫描项目 `Binaries/<Config>/Plugins/` 并校验声明插件已加载。

## 背景 (Context)

当前项目构建由 `Engine/BuildSystem/DSMProjects.cmake` 直接读取 `.dsmproj` 和插件 manifest。已有问题：

- 所有项目测试无条件链接 `DSMEngineProjectSdk`，它通过 `DSMEngineRuntime` 导入库链接 Runtime DLL；随后 `testedModules` 又链接内部静态模块，违反隔离测试规则。
- `.dsmproj` 只有 `editor.plugins`，CMake 也要求每个项目插件都必须声明 Editor Host，因此项目 Runtime 插件没有明确声明和加载路径。
- Runtime Host 只扫描 `Engine/Binaries/<Config>/Plugins/`，不扫描当前项目的 `Binaries/<Config>/Plugins/`。
- `GenerateStaticLibraryExportDef.ps1` 已无仓库引用。

## 实施计划 (Implementation Plan)

- M0：冻结契约。`runtime.plugins` 声明项目的 Runtime 插件，`editor.plugins` 声明项目的 Editor 插件；双 Host 插件在两处声明。每个 host 声明都必须与 manifest `hosts` 对应，所有项目插件 manifest 都必须被至少一个命名空间声明。
- M1：修改 `DSMProjects.cmake`。`build.tests` 按是否存在 `testedModules` 分流：有则配置 `DSM_RUNTIME_BUILD`、加入被测静态模块及其 Public/Private include；无则继续链接 `DSMEngineProjectSdk`。项目插件按 `runtime.plugins` 与 `editor.plugins` 双重校验后生成 target，并让对应 Host 构建依赖插件 target。
- M2：修改 Host 与 CLI。`RuntimeHostSupport` 解析 `runtimePluginIds`；Runtime Host 同时扫描 Engine 与当前项目的 Runtime 插件目录，并验证项目声明的 Runtime 插件全部加载。`dsm.ps1` 区分 Runtime/Editor 插件声明并构建全部目标。
- M3：同步 Schema、模块图校验与架构文档；删除 `Engine/Tools/GenerateStaticLibraryExportDef.ps1`。
- M4：为仓库外 fixture 增加项目 Runtime 插件与 `testedModules` 项目测试，执行定向配置、构建和 Host 验证。

## 验证 (Validation)

默认工作目录为仓库根目录。验证产物写入 `.tmp/verification/project-plugin-runtime/`。

- `.\Engine\Tools\VerifyModuleGraph.ps1 -ProjectFile Projects\RenderLab\RenderLab.dsmproj`
- `cmake --preset renderlab`
- 定向构建 `DSMEngineHost`、`DSMEditorHost`、`RenderLabModule`、`RenderLabTools`
- `.\Engine\Tools\dsm.ps1 validate Projects\RenderLab\RenderLab.dsmproj`
- `.\Engine\Tests\Integration\VerifyExternalProject.ps1 -Configuration Debug`，其中外部 fixture 同时包含 Runtime 项目插件和声明 `testedModules` 的项目测试
- `.\Engine\Tools\VerifySdkSample.ps1`
- `git diff --check` 及新文件行尾检查

完成标准：上述命令全部通过；外部 fixture 的 Runtime 插件被 Runtime Host 实际加载，Editor 插件被 Editor Host 实际加载；声明 `testedModules` 的项目测试不链接 Runtime DLL，可执行并返回 0。

## 进展 (Progress)

- [x] 已读取仓库规则和验证入口。
- [x] 已确认三项问题的当前代码位置。
- [x] M0：冻结 `runtime.plugins` / `editor.plugins` 声明与双 Host 插件规则。
- [x] M1：项目测试按 `testedModules` 分流链接；项目插件按两个声明列表校验并加入对应 Host 构建依赖。
- [x] M2：Runtime Host 解析并校验 `runtime.plugins`，扫描当前项目 `Binaries/<Config>/Plugins/`；CLI 区分 Runtime/Editor 插件。
- [x] M3：Schema、模块图校验和架构文档已同步；`GenerateStaticLibraryExportDef.ps1` 已删除。
- [x] M4：仓库外 fixture 增加双 Host 项目插件与 `testedModules` 项目测试并完成验证。

## 意外与发现 (Surprises & Discoveries)

- `StagePluginArtifact.ps1` 原先把 `-OutputDirectories` 当字符串数组接收；CMake `add_custom_command` 经 `pwsh -File` 传入两个目录时，第二个目录会被当成位置参数。现由 CMake 传入单个分号分隔列表，脚本同时兼容进程内数组和命令行列表。
- 外部 fixture 编译出的隔离测试经 `dumpbin /dependents` 明确确认不包含 `DSMEngineRuntime.dll`。

## 决策记录 (Decision Log)

- 决策：项目 Runtime 与 Editor 插件分别通过 `.dsmproj` 的 `runtime.plugins` 和 `editor.plugins` 声明，双 Host 插件在两处声明。
  - 原因：声明语义与 manifest `hosts` 一一对应，避免插件在某个 Host 目录中生成后被静默忽略。
- 决策：项目测试以 `testedModules` 是否非空决定链接模型。
  - 原因：隔离测试不能同时引入 Runtime DLL 和内部静态模块；普通项目测试可继续使用稳定项目 SDK。

## 结果与复盘 (Outcomes & Retrospective)

三项问题均已修复：

- 声明 `testedModules` 的项目测试只链接被测内部静态模块及其 include，并定义 `DSM_RUNTIME_BUILD`；未声明 `testedModules` 的普通项目测试继续链接 `DSMEngineProjectSdk`。
- 项目插件支持 `runtime`、`editor` 和双 Host 三种形态。`.dsmproj` 通过 `runtime.plugins` 与 `editor.plugins` 分别声明，CMake 校验 manifest `hosts` 与声明一致；Runtime Host 扫描当前项目 `Binaries/<Config>/Plugins/` 并要求声明插件全部加载。
- 无调用者的 `Engine/Tools/GenerateStaticLibraryExportDef.ps1` 已删除。

验证结果（默认目录 `E:\Code\DSMEngine`）：

- `cmake --preset renderlab` 通过；`cmake --build build/cmake/renderlab --config Debug --target DSMEngineHost DSMEditorHost RenderLabModule RenderLabTools --parallel 8` 通过。
- `.\Engine\Tools\VerifyModuleGraph.ps1 -ProjectFile Projects\RenderLab\RenderLab.dsmproj` 通过。
- `.\Engine\Tools\dsm.ps1 validate Projects\RenderLab\RenderLab.dsmproj` 通过，Runtime Host、Editor Host 和 RenderLabTools 验证均为 0。
- `.\Engine\Tests\Integration\VerifyExternalProject.ps1 -Configuration Debug` 通过：双 Host 项目插件在两个 Host 中均启动，`ExternalSdkFixtureInternalTests` 构建并执行成功，且通过 `dumpbin` 确认不依赖 `DSMEngineRuntime.dll`。
- `.\Engine\Tools\VerifySdkSample.ps1` 与 `PluginContractTests.exe` 通过。

剩余风险：本次只复跑 Debug 定向构建与验证，未重新执行 Release/Capture 全矩阵。

# 清理无消费者的模块、项目与插件接口

## 恢复摘要 (Resume)

状态：completed | 最后更新：2026-12-24
当前里程碑：清理、验证与归档完成
下一步：无；本计划已归档
阻塞与待确认：无
最近一次有效验证：Engine Debug、插件契约、ImGui、外部项目、SDK 样例和 RenderLab validate 全部通过；Runtime 导出 279 个且无已删除函数
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、`Docs/Verification.md`、`Engine/Source/Contracts/DSM/PluginApi/DSMPluginApi.h`、`Engine/Source/Contracts/DSM/ProjectModuleApi/DSMProjectModuleApi.h`、`Engine/Source/Runtime/EngineRuntime/Public/ProjectRuntime.h`

## 摘要 (Summary)

删除模块化重构中实现但没有真实消费者、或只剩测试诊断用途的接口，减少 Contracts、Runtime 导出和插件/项目模块 ABI 的表面。

明确保留：Scene/组件常用门面、EditorRuntimeApi、插件能力服务、项目渲染管线注册/选择/注销、插件 Host 隔离与令牌机制。

## 背景 (Context)

此前审计确认下列项目当前无调用者或字段消费者：

- 8 个空的 `DSM_*_Initialize()` 模块锚点与 `DSM_InitializeRuntimeModules()`。
- `DSM_GetRuntimeApiVersion()`。
- `Runtime::HasLoadedProject()`、`Runtime::HasLoadedScene()`。
- `Runtime::GetRenderPipelineCount()`、`GetSelectedRenderPipelineId()`（仅外部 fixture 诊断使用）。
- `DSMPluginManager::IsLoaded()`。
- `DSMHostServiceTableV2` 的 `context`、`runtimeManifest`、`validationFlags`、`log`。
- `DSMPluginContextV2.hostMask`。
- `DSMPluginPanelInfoV2` / `DSMPluginCommandInfoV2` 的 `id`、`pluginId`。
- 插件 UI 服务中无人调用的 `checkbox` 回调。

模块锚点来自静态库 + `/WHOLEARCHIVE` 阶段；当前 Runtime 已直接吸收 OBJECT 目标，不再需要这些空引用来阻止裁剪。

## 实施计划 (Implementation Plan)

- 删除模块锚点、初始化头、Runtime API 声明/定义以及 Host/测试调用。
- 精简 ProjectRuntime、插件管理器和 Contracts。
- 同步 RenderLab/Sample/PluginFixture、Editor UI 和外部项目 fixture。
- 更新项目模块与插件 ABI 文档，执行引擎构建、插件契约测试、外部项目和 SDK 样例。

## 验证 (Validation)

- `cmake --preset engine`、`cmake --build --preset engine-debug`
- `cmake --preset renderlab`、`cmake --build --preset renderlab-debug`
- `PluginContractTests`、`ImGuiInputTests`
- `VerifyExternalProject.ps1 -Configuration Debug -Capture`
- `VerifySdkSample.ps1`
- `dsm.ps1 validate Projects\RenderLab\RenderLab.dsmproj -Configuration Debug`
- `dumpbin /exports` 检查 Runtime 不再导出已删除函数

## 进展 (Progress)

- [x] 删除 8 个空模块锚点、`RuntimeModuleInit.h`、`EngineModule.cpp`、`DSM_InitializeRuntimeModules()` 和 `DSM_GetRuntimeApiVersion()`。
- [x] 删除 `HasLoadedProject/HasLoadedScene`、管线数量/选中 ID 查询和 `DSMPluginManager::IsLoaded()`。
- [x] 精简 Host 服务表、插件上下文、面板/命令信息和 UI checkbox 回调。
- [x] 同步 Engine/RenderLab/Sample/PluginFixture、Editor UI、外部项目脚本和架构文档。
- [x] 完成定向构建与运行验证并归档。

## 意外与发现 (Surprises & Discoveries)

- Runtime Facade 改为直接吸收 OBJECT 目标后，CMake 允许创建 `SHARED` 目标后再由 `target_sources` 加入全部对象，不需要保留空源文件。
- 插件结构体布局变化后，已有 `DSMSamplePlugin.dll` 必须重建；只重建 `PluginContractTests` 会读取旧二进制并失败。
- Runtime 导出表从 286 降到 279，确认 7 个公开符号已消失且没有误删其他导出。

## 决策记录 (Decision Log)

- 决策：只删除明确无消费者或仅测试诊断接口；Scene 常用组件方法和计划中的能力服务暂保留。
- 决策：删除空模块初始化链而不是保留占位函数。
  - 原因：当前 Runtime 直接吸收 OBJECT 目标，不存在静态库裁剪问题；空函数没有初始化语义，只会扩大维护面。
- 决策：保留项目渲染管线注册、选择、注销及插件能力服务。
  - 原因：它们分别支撑已批准的项目渲染扩展和插件能力模型，外部 fixture/契约测试是实际验收消费者。

## 结果与复盘 (Outcomes & Retrospective)

Contracts 和 Runtime 只保留当前有实际用途的接口。Host 服务表现在只传递项目路径与命令行；插件上下文和 UI/面板/命令结构移除了无消费者字段。Scene、EditorRuntimeApi、项目渲染管线扩展和插件核心 ABI 均未削弱。

验证覆盖 Engine Debug 构建、`PluginContractTests`、`ImGuiInputTests`、仓库外项目双 Host、SDK SamplePlugin 和 RenderLab Runtime/Editor/RenderLabTools validate。未执行额外 Release/LTO 矩阵，因为本次只收缩接口且 Debug、外部项目和 SDK 已覆盖二进制布局与加载闭环。

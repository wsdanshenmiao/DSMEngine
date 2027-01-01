# DSMEngine 项目模块契约

本文定义 `.dsmproj`、runtime manifest、项目 Runtime 模块加载和失败回滚。源码依据：
`Engine/Source/Contracts/DSM/ProjectModuleApi/DSMProjectModuleApi.h`、
`Engine/Source/Contracts/DSM/Engine/DSMEngineRuntimeApi.h`、
`Engine/Source/Contracts/DSM/Schema/dsmproj.schema.json`、`runtime.schema.json`、
`Engine/BuildSystem/DSMProjects.cmake`、`Engine/Source/Runtime/Launch/RuntimeHostSupport.cpp` 和
`Engine/Source/Runtime/EngineRuntime/Private/ProjectRuntime.cpp`。

## 文件职责

### `.dsmproj`

项目作者维护的单一项目描述，按命名空间分段；`Engine/Source/Contracts/DSM/Schema/dsmproj.schema.json`
禁止额外属性：

```json
{
  "schemaVersion": 1,
  "projectId": "renderlab",
  "displayName": "RenderLab",
  "runtime": {
    "contentRoot": "Content",
    "startupScene": "/Game/Scenes/DlssValidation.dsmscene",
    "modules": [{ "id": "renderlab.runtime", "target": "RenderLabModule" }]
  },
  "build": {
    "tools": []
  }
}
```

- 必填字段：`schemaVersion`（固定为 1）、`projectId`、`displayName`、`runtime.contentRoot`、
  `runtime.modules`（至少一项，每项含 `id` 和 `target`）。
- 可选字段：`runtime.startupScene`（必须匹配 `^/Game/.+\.dsmscene$`）和 `build.tools`
  （每项含 `id`、`target`、`source`）。`DSMProjects.cmake` 还显式拒绝顶层出现 `modules` 或 `tools`。
  `Project::LoadProject` 读取 `startupScene` 后按 `/Game/` 虚拟路径反序列化该场景（未指定时清空 World，
  指定但加载失败时 `LoadProject` 返回 false）；`DSMTool validate-module-graph` 同时校验该场景存在于项目
  `Content/` 下且不越界。
- Runtime Host 读取公共身份和 `runtime`；BuildSystem 读取 `runtime` 与 `build`。
- `runtime.modules[].target` 是项目 Runtime 目标名。单 Runtime 模块项目直接编译 `Source/` 顶层
  `*.cpp`；多个 Runtime 模块使用 `Source/<Target>/` 子目录递归收集 `*.cpp`。
- `build.tools[].source` 是项目根内相对目录，递归收集 `*.cpp` 生成可执行文件，输出到
  `<Project>/Binaries/<Config>[-Capture]/Tools/<Target>/`。
- 源码真源是 `.dsmproj`；CMake 在配置阶段直接消费它生成项目模块和工具目标，不再维护中间项目构建描述。
- 所有项目可部署目标自动汇总到 `DSMProjectTargets`；Python CLI 和 preset 只调用聚合目标，不自行解析
  schema。
- 项目根目录不要求位于 Engine 仓库内；仓库外项目通过 CMake 的 `DSM_PROJECT_FILE` 或
  `python Engine/Tools/dsm.py` 的显式项目路径构建，Host 运行时同样接收显式 `.dsmproj` 和 runtime
  manifest 路径。设置 `DSM_PROJECT_FILE` 时 CMake 只加载该指定项目。

### `<Project>.runtime.json`

由项目模块构建后的 `DSMTool generate-runtime-manifest` 动作生成并合并，schema 见
`Engine/Source/Contracts/DSM/Schema/runtime.schema.json`：

- 顶层：`schemaVersion`（1）、`projectId`、`target{os, architecture}`（当前固定 `windows`/`x64`）、
  `engineApi`（等于 `DSM_RUNTIME_API_MAJOR`，当前为 1）、`engineBuildId`（开发构建为 `development`）、
  `modules`。
- `modules[]`：`id`、`path`（相对 manifest 所在目录）、可选的 `entry`（默认
  `DSM_ProjectModule_GetApi`）、`abiMajor`（2）、`abiMinor`（0）。
- 多个模块目标合并进同一份 `<Project>.runtime.json`，条目按 `.dsmproj` 的 `runtime.modules` 顺序输出；
  模块 DLL 必须位于 manifest 所在目录或其子目录。不得包含项目设置、绝对路径或依赖当前工作目录的推断。

## 导出 ABI

项目 Runtime DLL 只固定导出查询函数（`DSM_PROJECT_MODULE_API` 在项目模块编译时为 `dllexport`）：

```cpp
extern "C" DSM_PROJECT_MODULE_API const DSMProjectModuleApiV2* DSM_ProjectModule_GetApi(
    uint32_t hostAbiVersion);
```

Host 传入的 `hostAbiVersion` 为 `(DSM_PROJECT_MODULE_ABI_MAJOR << 16) | DSM_PROJECT_MODULE_ABI_MINOR`；
查询函数必须无副作用。当前 `DSM_PROJECT_MODULE_ABI_MAJOR = 2`、`DSM_PROJECT_MODULE_ABI_MINOR = 0`。

`DSMProjectModuleApiV2` 字段：

- `structSize`、`abiMajor`、`abiMinor`、`id`、`engineBuildId`；
- `registerModule(hostServices, outState)`、`startup(state)`、`shutdown(state)`；
- `validateProject(state)`：允许为空指针，Host 在验证阶段跳过空槽位。

`DSMHostServiceTableV2` 只读提供 `structSize`、`abiMajor`、`abiMinor`、`projectFile`、`argc`、`argv`，
不再向项目暴露内部 `engine` 指针、runtime manifest 路径或验证状态。已发布版本内只能追加字段并递增
minor，禁止重排或改变既有槽位语义。

项目通过 `DSMEngineProjectSdk` 的头文件访问 `DSMEngineRuntime.dll`：

- `DSM::Runtime`（`Engine/Source/Runtime/EngineRuntime/Public/ProjectRuntime.h`）：`LoadProject`、`LoadScene`、
  `ValidateLoadedProject`、`SelectBuiltInRenderPipeline`、`RegisterRenderPipeline`、
  `UnregisterRenderPipeline`、`SelectRenderPipeline`、`GetActiveWorld`、`NewScene`、`SaveProject`、`SaveScene`、
  `UnloadProjectModule`、`VerifySceneRoundTrip`；
- `World`、`GameObject`、`Behaviour` 与组件门面（`Framework/Public/Gameplay`、`Framework/Public/Ecs`、
  `Framework/Public/Common`）；
- `ComponentRuntimeLifecycle.h`：`ActivateComponentOwner`、`RemoveComponentOwner`（由 Host 调用）。

跨 DLL 参数只使用 C ABI、固定宽度整数、不透明句柄和调用方拥有内存。模块内部可使用 C++，但不得跨边界
抛异常或传递拥有所有权的 STL/第三方对象。所有字符串与数组所有权归 Host，并在进程生命周期内有效；
`registerModule` 可复制这些值供 `startup`/验证阶段使用，但不得在 `shutdown` 之后继续引用。

## 加载与回滚

Host 行为由 `RuntimeHostSupport.cpp` 的 `ProjectModuleSession` 与两个 Host 的 `main.cpp` 定义：

1. 解析显式 `--project` 与 `--runtime-manifest`；读取项目描述（`schemaVersion=1`、`projectId`、
   `displayName`、非空且不重复的 `runtime.modules[].id`）和 runtime manifest（`schemaVersion=1`、
   `projectId` 一致、目标为 `windows`/`x64`、`engineApi` 与 `engineBuildId` 匹配、模块 ABI major 一致且
   minor 不超过 Host、模块集合与项目声明一致、模块路径不越出 manifest 目录）。
2. `ProjectModuleSession::Load` 逐个 `LoadLibraryW` 并通过 `GetProcAddress(entry)` 取得查询函数；
   校验 `structSize`、`abiMajor`、`id`、`engineBuildId` 与 manifest 一致，且 `registerModule`、`startup`、
   `shutdown` 非空。任一失败即卸载已加载 DLL。
3. `ProjectModuleSession::Start` 第一轮按 manifest 顺序处理每个模块：先调用
   `DSM::Runtime::ActivateComponentOwner(module.id)` 把该 owner 的组件 schema 安装进全部活动 World，
   再调用 `registerModule(&services, &state)`。全部模块注册成功后，第二轮按顺序调用 `startup(state)`。
4. RuntimeHost 打印已加载模块 ID；`--validate-runtime` 或 `--validate-project` 时逆序调用各模块的
   `validateProject`，否则进入帧循环（`--smoke-frames N` 只执行 N 次 `Update`）。EditorHost 复用同一个
   `Start`；`--headless` 或 `--validate-project` 时创建 Editor、执行一帧 `RunFrame()` 后再调用
   `validateProject`，否则进入 Editor 主循环。
5. `ProjectModuleSession::Stop` 逆序处理每个已注册模块：先 `DSM::Runtime::RemoveComponentOwner(id)`，
   只有返回 `Ready` 才调用 `shutdown(state)`；全部成功后才 `FreeLibrary`。组件所有者或 `shutdown`
   未清理完成时保留 DLL 不卸载，并返回错误。
6. 失败回滚：组件所有者激活或 `registerModule` 失败时，对失败模块执行 `RemoveComponentOwner` 与
   `shutdown`（已赋值 state 时），并对之前已注册模块逆序执行 `RemoveComponentOwner` 与 `shutdown`；
   `startup` 失败时对全部已注册模块逆序回滚；回滚后释放全部 DLL。
7. `ActivateComponentOwner` 在 World 处于运行或清理阶段时返回 `WorldBusy`，安装失败返回
   `WorldInstallFailed` 并回滚已安装的 World；`RemoveComponentOwner` 在仍有运行中回调或 World 忙时返回
   `Pending`，因此异步引用未归还时不会卸载 DLL。

## 当前项目实现边界

仓库内唯一项目为 `Projects/RenderLab/`（`projectId=renderlab`，Runtime 模块 ID `renderlab.runtime`，
目标 `RenderLabModule`）。`Projects/RenderLab/Source/RenderLabModule.cpp` 的职责：

- `registerModule`：校验 `DSMHostServiceTableV2`，调用
  `DSM::RenderLabValidation::RegisterDlssValidationScripts()` 向活动 World 注册两个 Behaviour 类型
  `renderlab.dlss-validation.motion` 与 `renderlab.dlss-validation.transparent-motion`（owner 为
  `renderlab.runtime`）。
- `startup`：按 `argv` 是否包含 `--deferred` 选择 `DSM::Runtime::SelectBuiltInRenderPipeline`
  （Forward/Deferred），随后 `DSM::Runtime::LoadProject(services.projectFile)`；若传入 `--scene <path>`
  再调用 `LoadScene`。
- `validateProject`：调用 `DSM::Runtime::ValidateLoadedProject` 打印项目摘要，并调用
  `ValidateDlssValidationComponent()` 校验验证场景中的组件数据、Behaviour 驱动以及场景往返序列化
  （场景中没有 DLSS 验证对象时只做往返检查）。
- `shutdown`：调用 `DSM::Runtime::UnloadProjectModule("renderlab.runtime")` 清理该 owner 的 Behaviour
  实例与类型注册。

项目自定义组件 `DSM::RenderLabValidation::DlssValidationMotionData`（`RenderLabValidationComponent.h/.cpp`）
在项目模块内通过 `DSM_REGISTER_COMPONENT(..., "DlssValidation.Motion")` 登记，owner 为 `renderlab.runtime`。

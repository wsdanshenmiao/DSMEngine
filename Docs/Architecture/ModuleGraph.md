# DSMEngine 模块图

本文是模块化架构的模块边界、依赖方向和目标产物约定。CMake target 图与各模块目录的
`CMakeLists.txt` 是唯一事实来源；历史迁移过程保存在 `Docs/ExecPlans/`，只作为迭代记录。

## 目标产物

| 产物 | 类型 | 职责 |
| --- | --- | --- |
| `DSMEngineRuntime.dll` | SHARED | Runtime 唯一公共 Facade，内部私有吸收全部静态/OBJECT 模块 |
| `DSMEngine.exe`（target `DSMEngineHost`） | EXE | 唯一 Runtime 进程入口，通过参数选择项目 |
| `DSMImGui.dll` | SHARED | 共享 ImGui context/allocator、输入桥和 D3D12 overlay |
| `DSMEditor.dll` | SHARED | Editor 基础设施 |
| `DSMEditorHost.exe`（target `DSMEditorHost`） | EXE | 唯一 Editor 进程入口 |
| `<Project>Module.dll` | SHARED | 项目 Runtime 逻辑，由 `DSMEngine.exe` 和 EditorHost 复用 |
| `<Tool>.exe` | EXE | `.dsmproj` 的 `build.tools` 声明的可选项目工具，不进入 Runtime Host 闭包 |

## 内部静态模块

`dsm_add_engine_module` 为每个模块同时创建 `<ID>Objects` OBJECT 库与 `<ID>` STATIC 包装 target，
`DSMEngineRuntime.dll` 只吸收各模块的 OBJECT 目标。依赖一列来自各模块 `CMakeLists.txt`：

| 模块 | 目录（`Engine/Source/Runtime/`） | 职责 | 依赖（`PUBLIC_DEPS`；括号内为 `PRIVATE_DEPS`） |
| --- | --- | --- | --- |
| `DSMMath` | `Math/` | 数学、DirectXMath 适配和碰撞基础类型 | 无 |
| `DSMCore` | `Core/` | 日志、配置、VFS、路径、Timer、Event 和通用工具 | `DSMMath` |
| `DSMPlatform` | `Platform/` | Window、Input、平台工具和私有 GLFW 适配 | `DSMCore`（私有 `glfw`、`gdi32`、`shell32`） |
| `DSMGraphics` | `Graphics/` | RHI 抽象、D3D12 后端、公开设备/纹理加载入口（含 DDSTextureLoader12） | `DSMCore`、`DSMMath`（私有 `DSMPlatform`、D3D12/DXGI） |
| `DSMRenderCore` | `RenderCore/` | Shader、DXC、磁盘 Shader 缓存、RenderGraph、`FrameContext` | `DSMCore`、`DSMPlatform`、`DSMGraphics`（私有 `EngineDXC`） |
| `DSMFramework` | `Framework/` | World、GameObject、Behaviour、ECS、内建组件和组件注册/反射 | `DSMMath`、`DSMCore`（私有 `EngineBoostPfr`） |
| `DSMAssets` | `Assets/` | Mesh、Material、Model、Texture、AssetRegistry 和私有 Assimp/stb 适配 | `DSMCore`、`DSMGraphics`、`DSMRenderCore`、`DSMFramework`（私有 `EngineAssimp`） |
| `DSMProject` | `Project/` | `.dsmproj`、场景序列化、项目路径和加载 | `DSMCore`、`DSMAssets`、`DSMFramework` |
| `DSMRender` | `Render/` | Renderer、Forward/Deferred 管线、Pass 和 Upscaler | `DSMGraphics`、`DSMRenderCore`、`DSMAssets`、`DSMFramework`（私有 `DSMPlatform`、Streamline） |
| `DSMRuntime` | `EngineRuntime/` | Runtime 生命周期、`DSM::Runtime` 项目编排、组件所有者激活和 Facade 定义 | `DSMPlatform`、`DSMRender`、`DSMFramework`（私有 `DSMProject`） |

`Engine/Source/Runtime/Launch/` 不是模块，只提供 `DSMEngineHost` 的 `main.cpp` 与共享的模块加载实现。
`DSMFramework` 的编译定义 `DSM_MODULE_ID="DSMEngineRuntime"` 是其内建组件注册时使用的 owner 标识。

内部静态模块只进入 `DSMEngineRuntime.dll`。`dsm_finalize_engine_module_graph` 在最终校验中拒绝
任何非静态产品 target 直接依赖内部静态模块（`DSMEngineRuntime` Facade 自身除外）。

## 外部依赖方向

```text
DSMEngineRuntime.dll
  <- DSMImGui.dll
    <- DSMEditor.dll
      <- DSMEditorHost.exe

DSMEngineRuntime.dll
  <- DSMEngineHost / DSMEngine.exe
       -- runtime manifest --> <Project>Module.dll
```

`DSMEngineRuntime.dll` 不得依赖 `DSMImGui.dll`、`DSMEditor.dll` 或任何第三方 UI 类型。
ImGuizmo 与 ImGui core 一起编入 `DSMImGui.dll`，因为它们必须访问唯一的 `GImGui` context；
该 DLL 只由 EditorHost 加载，不进入 Runtime Host 闭包。`DSMImGui.dll` 关闭
`WINDOWS_EXPORT_ALL_SYMBOLS`：C 入口 `DSMImGui_Initialize`、`DSMImGui_Shutdown`、
`DSMImGui_GetOverlay`、`DSMImGui_GetCurrentWindow` 由 `DSM_IMGUI_API`（`DSM_IMGUI_BUILD` 下的
`dllexport`）导出；`Engine/Source/Editor/ImGui/DSMImGui.def` 只列出 Editor 当前实际导入的
ImGui/ImGuizmo 修饰符号。

## 目录与构建

- 目录名不使用 `DSM` 前缀，目标名继续使用 `DSM` 前缀。`Engine/Source/Runtime/` 下的模块目录为
  `Math`、`Core`、`Platform`、`Graphics`、`RenderCore`、`Assets`、`Framework`、`Render`、`Project`、
  `EngineRuntime`，各自持有源码和 `CMakeLists.txt`；`Launch/` 只承载 Host 入口。
  `DSMEngineRuntime.dll` Facade target 由 `EngineRuntime/CMakeLists.txt` 创建，没有单独的 `Facade/` 目录。
- CMake target 图是唯一事实来源。`Engine/BuildSystem/DSMEngineTargets.cmake` 提供
  `dsm_add_engine_module`、`dsm_add_runtime_facade`、`dsm_finalize_engine_module_graph` 等辅助函数；
  `Engine/BuildSystem/DSMProjects.cmake` 负责把 `.dsmproj` 转成项目和工具目标。
  注册函数在注册期拒绝重复 target/ID；`dsm_finalize_engine_module_graph` 解析依赖顺序、拒绝循环依赖
  和非 Facade 产品对静态模块的直连，并把模块图写入
  `build/cmake/<preset>/generated/dsm_modules.json`（含 `engineModules` 与 `externalDeployments`）。
- CMake 在配置期扫描 `Projects/*/*.dsmproj`；设置 `DSM_PROJECT_FILE` 时只加载该指定项目，不再扫描
  `Projects/`。生成物 `dsm_modules.json` 只供 staging 与校验使用，不是源码真源。
- CMake 自动把项目 Runtime 模块和 Tools 归入 `DSMProjectTargets`；构建预设不需要硬编码项目目标名。
- `DSMTool validate-module-graph`（由 `python Engine/Tools/dsm.py verify-module-graph` 调用）校验项目
  schema 和运行 manifest；传入生成的模块图时同时检查重复目标、非法静态依赖和循环依赖。
- `Engine/Binaries/<Config>[-Capture]/` 保存 Engine 最终产物；`build/` 保存构建中间物和验证记录。
- 项目根目录可以是仓库内 `Projects/<Project>/`，也可以是仓库外任意目录；其 `Binaries/<Config>[-Capture]/`
  保存项目模块和 runtime manifest。
- 项目只有一个 Runtime 模块时，源码根为 `<Project>/Source/`，只编译该目录顶层 `*.cpp`；多个 Runtime
  模块使用 `Source/<Target>/` 子目录递归收集 `*.cpp`。项目模块目标定义
  `DSM_MODULE_ID="<runtime.modules[].id>"` 并链接 `DSMEngineProjectSdk`。
- `build.tools` 条目按 `id`、`target`、`source` 生成可执行目标：`source` 是项目根内相对目录，递归收集
  `*.cpp`，输出到 `<Project>/Binaries/<Config>[-Capture]/Tools/<Target>/`，并在该目录 stage 一份 Runtime 闭包。
- Engine 的脚本归属 `Engine/Tools/`；仓库不维护顶层 `Tools/` 或 `Tests/`。

## 开发期运行闭包

- CMake 构建目标后调用 `DSMTool stage-runtime`，从生成的模块图和 `externalDeployments` 计算共享
  DLL/PDB、DXC 与 Streamline 运行文件。
- Host 输出目录为 `Engine/Binaries/<Config>[-Capture]/`，其中包含 `DSMEngine.exe`、`DSMEditorHost.exe`、
  Engine DLL/PDB、运行库和 `dsm.<Target>.closure.json`。
- 项目输出目录只包含项目模块 DLL/PDB 和 `*.runtime.json`，不复制 Host 或 Engine 运行库。
- SDK 输出由 `python Engine/Tools/dsm.py stage-sdk` 生成到 `Engine/Binaries/<Config>[-Capture]/Sdk/`
  （`Include`、`Schema`、`sdk.json` 哈希清单）和独立 `ImportLibs/`；导入库只包含 `DSMEngineRuntime.lib`。

## 公共头与 ABI

- `Engine/Source/Contracts/DSM/` 保存稳定契约，当前包含：
  `Engine/Source/Contracts/DSM/Engine/DSMEngineRuntimeApi.h`（`DSM_RUNTIME_API_MAJOR/MINOR`）、
  `Engine/Source/Contracts/DSM/Engine/ModuleExport.h`（`DSM_RUNTIME_API`、`DSM_CORE_API` 等导出宏）、
  `Engine/Source/Contracts/DSM/ProjectModuleApi/DSMProjectModuleApi.h`（`DSMProjectModuleApiV2`、
  `DSMHostServiceTableV2`）、`Engine/Source/Contracts/DSM/Schema/dsmproj.schema.json`、
  `Engine/Source/Contracts/DSM/Schema/runtime.schema.json`。
- 每个 Runtime/Editor 模块在自己的 `Public/` 中保存接口，`Private/` 保存实现和第三方适配；路径不重复
  模块名。头文件直接放在 `Public/` 根下或具有真实领域含义的子目录中，例如
  `Core/Public/VirtualFileSystem/`、`RenderCore/Public/RenderGraph/`、`RenderCore/Public/Shader/`、
  `Framework/Public/Common/Component/`、`Framework/Public/Ecs/`、`Framework/Public/Gameplay/`。
- `Private/` 同样只保留有实现意义的目录边界，例如 `Graphics/Private/D3D12/`、
  `RenderCore/Private/Shader/Detail/`、`Framework/Private/Ecs/`、`Framework/Private/World/`、
  `Framework/Private/Gameplay/`、`Project/Private/Serializer/`。
- `DSMEngineProjectSdk` 是 INTERFACE target：include 目录为 `Engine/Source/Contracts` 加上全部已注册
  Runtime 模块的 `Public/`（包括 `Framework/Public/Common`、`Ecs`、`Gameplay` 和 Boost.PFR 头），并链接
  `DSMEngineRuntime`、`EngineEnTT`、`EngineBoostPfr`。项目模块因此能看到所有 Runtime 模块的公共头，
  但看不到任何 `Private/` 或 Assimp、spdlog 等私有实现。
- 内部静态模块不生成独立 DLL。`DSMEngineRuntime.dll` 只导出显式标注 `DSM_RUNTIME_API` 的接口
  （`DSM_MODULE_API` 在 `DSM_RUNTIME_BUILD` 下展开为 `__declspec(dllexport)`）；`EcsState`、EnTT、
  RenderGraph 实现、ShaderCache、Assimp、spdlog 等实现细节不得进入导出表。
- `DSMImGui.dll` 的 C 入口由 `DSM_IMGUI_API` 导出，其余只按 `DSMImGui.def` 白名单导出 Editor 导入的
  ImGui/ImGuizmo 符号；`DSMEditor.dll` 只导出 `DSMEDITOR_API` 标注的 `DSMEditor` 接口，项目模块只导出
  `DSM_ProjectModule_GetApi`。

## 场景实体与组件

- 公共入口位于 `Framework/Public/Gameplay/`（`World.h`、`GameObject.h`、`Behaviour.h`、
  `BehaviourDiagnostics.h`、`Framework.h`）和 `Framework/Public/Ecs/`（`ComponentRegistration.h`、
  `ComponentReflection.h`、`ComponentSchemaAccess.h`、`ComponentSchemaTypes.h`、`Ecs.h`、`EcsView.h`、
  `Entity.h`、`System.h`、`WorldFactory.h`）。`WorldHandle`、`EntityId`、`AssetId`、`ComponentTypeId`
  和 `UpdatePhase` 定义在 `Framework/Public/Common/FrameworkTypes.h`。
- 内建组件是普通聚合结构体，位于 `Framework/Public/Common/Component/`：`LocalTransformData`、
  `WorldTransformData`、`MeshRendererData`、`LightData`、`CameraData`、`EntityInfo`、`Hierarchy`。
  `ComponentTraits<T>::gameObject`（`GameObjectComponentPolicy{readable, writable, allowAddRemove}`）
  决定 `GameObject` 模板是否可用，`ComponentAccess.h` 用 concept 约束调用。
- `GameObject` 模板提供 `Has<T>`、`TryGet<T>`、`Get<T>`、`AddComponent<T>`、`SetComponent<T>`、
  `RemoveComponent<T>`，另有 `Create`/`Find`、名称、标签、启停、父子层级和 `Destroy`。模板在调用方
  实例化，只把 `WorldHandle`、`EntityId` 和 `std::type_index` 传给 `DSMEngineRuntime.dll` 导出的非模板
  分派函数；`entt::registry`、`EcsState`、`GameplayState`、`WorldState` 都留在 `Private/`。
- `World` 提供实体/对象创建销毁、`GetRootGameObjects`、`RegisterBehaviour`/`UnregisterBehaviour`/
  `AddBehaviour`/`RemoveBehaviour`/`SetBehaviourEnabled`/`GetBehaviours`、`RunPhase(UpdatePhase, dt)`、
  `UnloadModule(ownerModuleId)` 和 `Shutdown`。`DSMEngine::Update` 经 `Runtime::Detail::TickRuntimeWorlds`
  以固定 60 Hz 步进（单帧最多补 8 步）执行 `FixedUpdate`，再执行 `Update` 与 `LateUpdate`。
- Behaviour 以 `Behaviour` 为基类，生命周期回调为 `OnAttach`、`OnEnable`、`OnStart`、`OnFixedUpdate`、
  `OnUpdate`、`OnLateUpdate`、`OnDisable`、`OnDetach`。项目通过 `World::RegisterBehaviour<T>` 注册稳定
  类型名和工厂，选项由 `BehaviourRegistrationOptions` 指定（`ownerModuleId`、`updateOrder`、
  `allowMultiplePerEntity`）；通过 `AddBehaviour(entity, stableTypeName)` 按名称挂接，不跨 DLL 依赖
  `typeid`。回调失败通过 `BehaviourFailureSink` 上报。
- 组件注册与反射：`DSM_REGISTER_COMPONENT(Type, LocalName)` 在所属模块的单个 `.cpp` 中展开一次，
  在匿名命名空间生成静态 `AutoComponentRegistrar<Type>`，构造时把 `ComponentSchemaDescriptor` 注册进
  `DSMEngineRuntime.dll` 内的 `ComponentSchemaCatalog`。owner 取编译定义 `DSM_MODULE_ID`：引擎内建
  组件由 `Framework/Private/Ecs/Builtin*Registration.cpp` 以 owner `DSMEngineRuntime` 登记，项目组件由
  项目模块自己的 `.cpp` 登记（owner 为 `.dsmproj` 中的模块 ID，例如 `renderlab.runtime`）。
  `ComponentTypeId` 是 `ownerModuleId` 与 `localName` 的 FNV-1a 哈希（`MakeComponentTypeId`）。宏只接受
  聚合、默认可构造、非多态且可被 Boost.PFR 遍历的类型，字段编解码走 `ValueCodec`/`SerializationValue`。
  `Hierarchy` 与 `WorldTransformData` 通过 `RegisterRuntimeOnlySchema` 登记为仅运行时组件，不持久化。
- 所有者生命周期：Host 在 `ProjectModuleSession::Start` 中先对每个模块调用
  `DSM::Runtime::ActivateComponentOwner(module.id)`，把该 owner 的 schema 安装进全部活动 World，再调用
  模块的 `registerModule`，全部成功后才依次调用 `startup`；`Stop` 时逆序先
  `RemoveComponentOwner(id)`，只有返回 `Ready` 才调用 `shutdown` 并卸载 DLL。`World::UnloadModule`
  清理该 owner 的 Behaviour 实例与组件存储，存在运行中回调时返回 `Pending`。项目模块在 `shutdown`
  中调用 `DSM::Runtime::UnloadProjectModule(ownerModuleId)` 完成自己的类型清理（RenderLab 即如此）。
- 场景序列化：`Project/Private/Serializer/SceneSerializer.cpp` 输出 `schemaVersion: 3`，对象字段为
  `name`、`tag`、`enabled`、`parent`、`components`、`behaviours`。组件条目是
  `{"type": {"ownerModuleId": ..., "localName": ...}, "fields": {...}}`，Behaviour 条目是
  `{"type": "<stableTypeName>", "enabled": bool}`。内建持久化组件为 `DSMEngineRuntime` 下的
  `EntityInfo`、`LocalTransform`、`Camera`、`Light`、`MeshRenderer`；项目组件示例为 `renderlab.runtime`
  下的 `DlssValidation.Motion`。场景文件不再使用 `dsm.scene.*` 字符串键或 `class DSM::...` 迁移路径。
- 渲染数据流：`DSMRender` 不直接遍历 ECS。`RenderResource::UpdateRenderResource(camera, world)` 每帧把
  `World` 提取为 `RenderWorldData`（`RenderMeshInstance`、`RenderLightInstance`、`RenderCameraInstance`，
  只含 `EntityId`/`AssetId` 和值数据）及 `RenderObject` 列表，供 RenderGraph Pass 使用；
  `InvalidateExtractionIdentity()` 在项目或场景切换时清除活动 World 身份，使下一次
  `UpdateRenderResource` 重新提取并递增提取代次，驱动时间历史重置。
- Editor：`ComponentDrawerManager` 从 `ComponentEditorRegistry` 取工厂创建 Drawer，
  `RegisterBuiltInComponentEditors` 显式登记 `LocalTransform`、`Camera`、`Light`、`MeshRenderer` 四个内建
  编辑器；对象面板同时按稳定类型名列出 Behaviour 并切换启用状态。`EngineRuntime/Public/EditorRuntimeApi.h`
  是供 Editor 使用的 Runtime 桥接接口（`EditorBeginPlay`、`EditorEndPlay`、`EditorDispatchGui`、
  `EditorImportModel`、`EditorGetMeshRendererFirstMaterial`）。

# DSMEngine 模块图

本文是插件化模块架构的模块边界、依赖方向和目标产物约定。具体执行状态以
`Docs/ExecPlans/Completed/2026-12-23-ModulePublicBoundaryAndExtensionApiRefactor.md` 为准。

## 目标产物

| 产物 | 类型 | 职责 |
| --- | --- | --- |
| `DSMEngineRuntime.dll` | SHARED | Runtime 唯一公共 Facade |
| `DSMEngine.exe` | EXE | 唯一 Runtime 进程入口，通过参数选择项目 |
| `DSMImGui.dll` | SHARED | 共享 ImGui context/allocator、输入桥和 D3D12 overlay |
| `DSMEditor.dll` | SHARED | Editor 基础设施和插件宿主服务 |
| `DSMEditorHost.exe` | EXE | 唯一 Editor 进程入口 |
| `<Project>Module.dll` | SHARED | 项目 Runtime 逻辑，由 `DSMEngine.exe` 和 EditorHost 复用 |
| `<Plugin>.dll` | SHARED | Engine 或项目的 Editor 工具插件，通过宿主服务表工作 |
| `<Tool>.exe` | EXE | 项目可选工具，不进入 Runtime 运行闭包 |

## 内部静态模块

| 模块 | 职责 | 允许依赖 | 建立里程碑 |
| --- | --- | --- | --- |
| `DSMMath` | 数学、DirectXMath 适配和碰撞基础类型 | 无 | M2 |
| `DSMCore` | 日志、配置、VFS、路径、Timer、Event 和通用工具 | `DSMMath` | M2 |
| `DSMPlatform` | Window、Input、平台工具和私有 GLFW 适配 | `DSMCore` | M2 |
| `DSMGraphics` | RHI、D3D12 后端、公开设备/纹理加载入口 | `DSMCore`、`DSMMath`，私有依赖 `DSMPlatform` | M2 |
| `DSMRenderCore` | Shader、DXC、HLSL 布局和 RenderGraph | `DSMCore`、`DSMPlatform`、`DSMGraphics` | M2 |
| `DSMAssets` | Mesh、Material、Model、Texture 和私有 Assimp/stb 适配 | `DSMCore`、`DSMGraphics`、`DSMRenderCore` | M2 |
| `DSMScene` | Scene、GameObject、Component 和渲染数据契约 | `DSMCore`、`DSMMath`、`DSMAssets` | M2 |
| `DSMRender` | Renderer、具体管线、Pass 和 Upscaler | `DSMGraphics`、`DSMRenderCore`、`DSMAssets`、`DSMScene` | M2 |
| `DSMRuntime` | 生命周期、服务集合、插件管理和模块编排 | `DSMPlatform`、`DSMRender`、`DSMProject` | M3 |
| `DSMProject` | `.dsmproj`、场景序列化、项目路径和加载 | `DSMCore`、`DSMAssets`、`DSMScene` | M5 |

内部静态模块只进入 `DSMEngineRuntime.dll`。任何非静态产品 target 不得直接链接内部静态库。

## 外部依赖方向

```text
DSMEngineRuntime.dll
  <- DSMImGui.dll
    <- DSMEditor.dll
      <- DSMEditorHost.exe

DSMEngineRuntime.dll
  <- DSMEngineHost / DSMEngine.exe
       -- runtime manifest --> <Project>Module.dll

DSMEditorHost.exe
  -- Plugin SDK service tables --> project plugins / third-party plugins
```

`DSMEngineRuntime.dll` 不得依赖 `DSMImGui.dll`、`DSMEditor.dll` 或任何第三方 UI 类型。
插件不直接链接 `DSMEditor.dll` 或 `DSMImGui.dll`。
ImGuizmo 与 ImGui core 一起编入 `DSMImGui.dll`，因为它们必须访问唯一的 `GImGui` context；
该 DLL 只由 EditorHost 加载，不进入 Runtime Host 闭包。`DSMImGui.dll` 关闭
`WINDOWS_EXPORT_ALL_SYMBOLS`，通过 `Engine/Source/Editor/ImGui/DSMImGui.def` 只导出 DSM C 入口和
Editor 当前实际导入的 ImGui/ImGuizmo 符号。

## 目录与构建

- 目录名不使用 `DSM` 前缀，目标名继续使用 `DSM` 前缀。`Engine/Source/Runtime/` 下各模块目录分别持有自己的源码和 `CMakeLists.txt`：`Math`、`Core`、`Platform`、`Graphics`、`RenderCore`、`Assets`、`Scene`、`Render`、`Project`、`EngineRuntime` 和 `Launch`。`DSMEngineRuntime.dll` Facade target 由 `EngineRuntime/CMakeLists.txt` 创建，不再保留单独的 `Facade/` 目录。
- CMake target 图是唯一事实来源。`Engine/BuildSystem/DSMEngineTargets.cmake` 提供公共辅助函数，各模块目录的 `CMakeLists.txt` 声明源码、依赖、include 和外部系统。
- CMake 在配置期扫描内部 `Projects/*/*.dsmproj`，或读取 `DSM_PROJECT_FILE` 指定的仓库外项目描述，并直接扫描对应插件 manifest；staging 所需的模块图写入 `build/cmake/<preset>/generated/dsm_modules.json`，该生成文件不是源码真源。
- `.dsmproj` 的 `runtime.plugins` 与 `editor.plugins` 分别匹配项目插件的 `hosts`；同一 manifest 可同时服务两个 Host，但只生成一个目标并部署到对应两个加载目录。
- CMake 自动把项目 Runtime 模块、插件和 Tools 归入 `DSMProjectTargets`；构建预设不需要硬编码项目目标名。
- `DSMTool validate-module-graph`（由 `python Engine/Tools/dsm.py verify-module-graph` 调用）校验项目/插件 schema、运行 manifest；传入生成的模块图时同时检查重复目标、非法静态依赖和循环依赖。
- `Engine/Binaries/<Config>/` 保存 Engine 最终产物；`build/` 保存构建中间物和验证记录。
- 项目根目录可以是仓库内 `Projects/<Project>/`，也可以是仓库外任意目录；其 `Binaries/<Config>/` 保存项目模块、runtime manifest 和项目插件输出。
- 项目只有一个 Runtime 模块时，源码根为 `Projects/<Project>/Source/`，只编译该目录顶层 `*.cpp`；多个 Runtime 模块使用 `Source/<Target>/` 子目录，避免多目标重复编译。
- 项目的 `build.tools` 由 `.dsmproj` 中的逻辑目标声明生成。
- Engine 的脚本和插件分别归属 `Engine/Tools/`、`Engine/Plugins/`；仓库不维护顶层 `Tools/` 或 `Tests/`。

## 开发期运行闭包

- CMake 构建目标后调用 `DSMTool stage-runtime`，从生成的模块图和 `externalDeployments` 计算共享 DLL/PDB、DXC 与 Streamline 运行文件。
- Host 输出目录为 `Engine/Binaries/<Config>[-Capture]/`，其中包含 `DSMEngine.exe`、`DSMEditorHost.exe`、Engine DLL/PDB、运行库和 `dsm.<Target>.closure.json`。
- 项目输出目录只包含项目模块 DLL/PDB、`*.runtime.json` 与可选插件加载目录，不复制 Host 或 Engine 运行库。
- SDK 输出为 `Engine/Binaries/<Config>/Sdk/`（Include、Schema、Samples）和独立 `ImportLibs/`；插件输入不包含 Editor/ImGui 导入库。
- 插件按 `hosts` 输出：Runtime 产物进入项目 `Plugins/<Name>/` 或 Engine `Plugins/<Name>/`，Editor 产物进入项目或 Engine `EditorPlugins/<Name>/`。

## 公共头与 ABI

- `Engine/Source/Contracts/DSM/` 保存项目模块、外部插件、Host 与 Schema 使用的稳定契约。
- 每个 Runtime/Editor 模块在自己的 `Public/` 中保存模块接口，`Private/` 保存实现和第三方适配；
  路径不重复模块名，项目 SDK 只暴露 `Math`、`Core`、`Scene`、`EngineRuntime` 的公开头。
- 头文件直接放在模块 `Public/` 根下或具有真实领域含义的子目录中，例如 `Core/Public/VirtualFileSystem/`、
  `RenderCore/Public/RenderGraph/`、`Scene/Public/Component/`；不再机械重复外层 `Runtime` 与模块名层级。
- `Private/` 同样只保留有实现意义的目录边界，例如 `Graphics/Private/D3D12/`、`Scene/Private/Component/`
  与 `Scene/Private/Object/`，这些目录不应为了“统一”而展平。
- 内部静态模块不生成独立 DLL。`DSMEngineRuntime.dll` 只导出显式标注的项目 SDK、Host 和必要
  Editor 接口；`SceneImpl`、EnTT、RenderGraph、ShaderCache、Assimp、spdlog 等实现细节不得进入导出表。
- `DSMImGui.dll` 通过 `.def` 白名单导入，`DSMEditor.dll`、项目模块和插件使用各自固定导出入口。

## 场景实体与组件

- `GameObject` 公共接口只提供 `HasComponent<T>`、`GetComponent<T>`、`AddComponent<T>` 和
  `RemoveComponent<T>` 四个模板；新增内建组件不修改 `GameObject`。`Scene::ForEachObjectWithComponent<T>`
  提供引擎系统所需的批量遍历，不在 `Scene` 上增加逐组件专用接口。
- 模板在调用方头文件实例化，只向 `DSMEngineRuntime.dll` 导出的分派函数传递场景句柄、对象句柄和
  显式 `ComponentTypeId`。EnTT、`SceneImpl`、`GameObjectImpl` 和内部 `*Impl` 组件类型保持在 Private 层。
- 内建组件类型 ID 集中在 `Scene/Public/Component/ComponentTypeIds.h` 中固定声明并做编译期唯一性检查；
  组件类只引用具名常量，运行时不使用 RTTI 哈希、静态变量地址或编译顺序生成身份。
  公共组件的访问方法、显式 `ComponentOperations`、依赖规则和场景复制规则都放在
  `Private/Component/<Component>.cpp`，新增内建组件不需要修改 `GameObjectImpl`、`SceneFacade.cpp` 或
  `Scene.cpp`。通用组件注册表只保存各组件提供的操作指针；项目自定义跨 DLL 组件系统仍是延期项。
- `Component`、`MeshRenderer` 和 `Light` 等公共组件对象是轻量值句柄，不拥有内部组件。场景句柄、
  对象句柄和组件实例身份共同决定有效性；对象销毁或组件删除后旧句柄永久失效，重新添加或 EnTT
  复用实体槽位不会让旧句柄复活。场景注册和对象创建各自使用独立的函数内原子计数器；组件实例 ID
  由所属对象内单调计数并直接保存在 `IComponent`，
  EnTT 移动组件时身份随组件数据一起转移。
- Render 等高频系统每帧通过 `SceneRenderSnapshot` 批量取得 Mesh/Light 数据，不在渲染子网格循环中
  反复调用组件句柄 getter；快照只包含公开句柄、数学数据和资源指针，不暴露 `SceneImpl` 或 EnTT。
- NativeScript 也通过公共 `NativeScriptComponent` 句柄接入同一组件系统；Editor 使用通用组件模板
  查询、增删和切换启用状态，不再依赖按组件导出的 EditorRuntime 专用函数。内部
  `NativeScriptComponentImpl` 只负责脚本对象所有权和 EnTT 更新。项目模块通过
  `RegisterNativeScript` 注册稳定的脚本类型名和工厂，场景文件保存 `scriptType`；加载与场景复制时
  由 `NativeScriptComponent::Bind` 创建脚本实例，脚本生命周期钩子仍由 Scene 的 EnTT 更新驱动。
  项目模块卸载前必须解绑并反注册自己注册的脚本类型，避免留下指向已卸载 DLL 的虚表。
- 运行时组件分派使用数值 `ComponentTypeId`；场景文件使用
  `dsm.scene.transform`、`dsm.scene.camera` 等稳定字符串键。Project 模块维护独立的
  `ComponentSerializationRegistry`，每个组件提供保存、读取和旧 `class DSM::...` 键迁移入口；
  Scene 序列化器不再枚举 `AllComponents` 或使用 `typeid(T).name()`。
- Editor 使用独立的 Drawer 注册表。内建 Editor 注册函数显式登记各面板工厂，
  `ComponentDrawerManager` 不再直接包含或创建具体组件 Drawer。


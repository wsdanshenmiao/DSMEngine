# DSMEngine 模块图

本文是插件化模块架构的模块边界、依赖方向和目标产物约定。具体执行状态以
`Docs/ExecPlans/Completed/2026-12-20-PluginReadyEngineArchitecture.md` 为准。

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
| `DSMGraphics` | RHI 与 D3D12 后端 | `DSMCore`、`DSMMath` | M2 |
| `DSMRenderCore` | Shader、DXC、HLSL 布局和 RenderGraph | `DSMCore`、`DSMGraphics` | M2 |
| `DSMAssets` | Mesh、Material、Model、Texture 和私有 Assimp/DDS/stb 适配 | `DSMCore`、`DSMGraphics`、`DSMRenderCore` | M2 |
| `DSMScene` | Scene、GameObject、Component 和渲染数据契约 | `DSMCore`、`DSMMath`、`DSMAssets` | M2 |
| `DSMRender` | Renderer、具体管线、Pass 和 Upscaler | `DSMGraphics`、`DSMRenderCore`、`DSMAssets`、`DSMScene` | M2 |
| `DSMRuntime` | 生命周期、服务集合、插件管理和模块编排 | `DSMPlatform`、`DSMRender`、`DSMProject` | M3 |
| `DSMProject` | `.dsmproj`、场景序列化、项目路径和加载 | `DSMCore`、`DSMAssets`、`DSMScene` | M5 |

内部静态模块只进入 `DSMEngineRuntime.dll`。产品 target 不得直接链接内部静态库。
唯一例外是 `role=test` 且声明 `testedModules` 的不部署测试 EXE。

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
该 DLL 只由 EditorHost 加载，不进入 Runtime Host 闭包。

## 目录与构建

- 目录名不使用 `DSM` 前缀，目标名继续使用 `DSM` 前缀。`Engine/Source/Runtime/` 下各模块目录分别持有自己的源码和 `CMakeLists.txt`：`Math`、`Core`、`Platform`、`Graphics`、`RenderCore`、`Assets`、`Scene`、`Render`、`Project`、`EngineRuntime`、`Facade` 和 `Launch`。
- CMake target 图是唯一事实来源。`Engine/BuildSystem/DSMEngineTargets.cmake` 提供公共辅助函数，各模块目录的 `CMakeLists.txt` 声明源码、依赖、include 和外部系统。
- CMake 在配置期直接扫描 `.dsmproj` 与插件 manifest，并把 staging 所需的模块图写入 `build/cmake/<preset>/generated/dsm_modules.json`；该生成文件不是源码真源。
- `VerifyModuleGraph.ps1` 校验项目/插件 schema、运行 manifest；传入生成的模块图时同时检查重复目标、非法静态依赖和循环依赖。
- `Engine/Binaries/<Config>/` 保存 Engine 最终产物；`build/` 保存构建中间物和验证记录。
- `Projects/<Project>/Binaries/<Config>/` 保存项目模块、runtime manifest 和项目插件输出。
- 项目只有一个 Runtime 模块时，源码根为 `Projects/<Project>/Source/`，只编译该目录顶层 `*.cpp`；多个 Runtime 模块使用 `Source/<Target>/` 子目录，避免多目标重复编译。
- 项目的 `build.tools`、`build.tests` 由 `.dsmproj` 中的逻辑目标声明生成；测试目标输出到 `build/verification/projects/`，不部署。
- Engine 的脚本、测试和插件分别归属 `Engine/Tools/`、`Engine/Tests/`、`Engine/Plugins/`；仓库不再维护顶层 `Tools/` 或 `Tests/`。

## 开发期运行闭包

- CMake 构建目标后调用 `Engine/Tools/StageRuntimeClosure.ps1`，从生成的模块图和 `externalDeployments` 计算共享 DLL/PDB、DXC 与 Streamline 运行文件。
- Host 输出目录为 `Engine/Binaries/<Config>[-Capture]/`，其中包含 `DSMEngine.exe`、`DSMEditorHost.exe`、Engine DLL/PDB、运行库和 `dsm.<Target>.closure.json`。
- 项目输出目录只包含项目模块 DLL/PDB、`*.runtime.json` 与可选插件加载目录，不复制 Host 或 Engine 运行库。
- SDK 输出为 `Engine/Binaries/<Config>/Sdk/`（Include、Schema、Samples）和独立 `ImportLibs/`；插件输入不包含 Editor/ImGui 导入库。
- 项目插件只输出到项目的 `EditorPlugins/<Name>/`；Engine 插件按 `hosts` 输出到 Engine `Plugins/` 与/或 `EditorPlugins/`。

## 公共头与 ABI

- `Engine/Source/Public/DSM/` 是唯一外部稳定契约根。
- 内部模块的 `Public/` 只表示在 Engine 模块图内可见，不自动成为 SDK。
- `Private/` 只对当前模块可见；`Internal/` 只对当前模块和声明的测试 target 可见。


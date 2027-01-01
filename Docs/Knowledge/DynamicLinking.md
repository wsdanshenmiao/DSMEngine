# Windows 动态链接与运行库部署

本文记录 DSMEngine 当前的物理模块边界、导出规则、运行库闭包和排查入口。模块和依赖由
各模块目录的 `CMakeLists.txt` 声明，CMake target 图是唯一事实来源；历史迁移过程见
`Docs/ExecPlans/Completed/` 中的相关计划，那些计划描述的是当时的拓扑，不代表当前实现。

## 物理边界

| 产物 | 形态 | 职责与依赖方向 |
| --- | --- | --- |
| `DSMEngineRuntime.dll` | SHARED | Runtime 唯一公共 Facade，内部私有吸收十个静态/OBJECT 模块，显式导出 `DSM_RUNTIME_API` |
| `DSMEngine.exe`（target `DSMEngineHost`） | EXE | 唯一 Runtime 进程入口；只依赖 `DSMEngineRuntime.dll`，不依赖 Editor/ImGui |
| `DSMImGui.dll` | SHARED | 共享 ImGui context、allocator、输入桥、D3D12 overlay 与 ImGuizmo 实现 |
| `DSMEditor.dll` | SHARED | Editor 基础设施与宿主服务，显式导出 `DSMEDITOR_API`，依赖 Runtime 和 ImGui |
| `DSMEditorHost.exe`（target `DSMEditorHost`） | EXE | 唯一 Editor 进程入口，依赖 `DSMEditor.dll`、`DSMImGui.dll` 与 `DSMEngineRuntime.dll` |
| `RenderLabModule.dll` 等 | SHARED | 项目 Runtime 模块，只导出 `DSM_ProjectModule_GetApi`，由两个 Host 运行时加载 |

Runtime 内部静态/对象模块为：

`DSMMath`、`DSMCore`、`DSMPlatform`、`DSMGraphics`、`DSMRenderCore`、`DSMFramework`、`DSMAssets`、
`DSMRender`、`DSMProject`、`DSMRuntime`（目录为 `Engine/Source/Runtime/` 下的 `Math`、`Core`、`Platform`、
`Graphics`、`RenderCore`、`Framework`、`Assets`、`Render`、`Project`、`EngineRuntime`）。

它们只由 `DSMEngineRuntime.dll` 私有链接。项目模块、Editor 和其他产品目标不得直接链接
这些静态模块，否则单例、分配器和 GPU 缓存会在多个 PE 中出现副本。

```text
DSMMath <- DSMCore <- DSMPlatform
DSMCore + DSMMath <- DSMGraphics（私有 DSMPlatform）
DSMCore + DSMPlatform + DSMGraphics <- DSMRenderCore
DSMMath + DSMCore <- DSMFramework
DSMCore + DSMGraphics + DSMRenderCore + DSMFramework <- DSMAssets
DSMCore + DSMAssets + DSMFramework <- DSMProject
DSMGraphics + DSMRenderCore + DSMAssets + DSMFramework（私有 DSMPlatform）<- DSMRender
DSMPlatform + DSMRender + DSMFramework（私有 DSMProject）<- DSMRuntime
DSMRuntime 等十个模块 -> DSMEngineRuntime.dll

DSMEngineRuntime.dll <- DSMEngine.exe
DSMEngineRuntime.dll <- DSMImGui.dll <- DSMEditor.dll <- DSMEditorHost.exe

DSMEngine.exe / DSMEditorHost.exe --runtime-manifest--> <Project>Module.dll
```

## 第三方依赖归属

| 依赖 | 归属 |
| --- | --- |
| GLFW | 以 OBJECT library 私有合入 `DSMPlatform`，公共头不暴露 GLFW |
| DDSTextureLoader | `DDSTextureLoader12.cpp` 编入 `DSMGraphics`，通过公开的 `TextureLoader.h` 加载入口供上层调用 |
| Assimp、stb_image | 私有进入 `DSMAssets`（`Model.cpp`、`TextureManager.cpp`），最终只存在于 `DSMEngineRuntime.dll` 内部 |
| pugixml | 随 Assimp 私有编译；CMake 注入 `Engine/Source/ThirdParty/Overrides/PugixmlConfigOverride.h`，禁止其 `dllexport` 泄漏 |
| entt、nlohmann/json、spdlog、Boost.PFR | header-only/interface，不生成独立 DLL；Boost.PFR 由 `EngineBoostPfr` 提供，供 `DSMFramework` 组件反射和 `DSMEngineProjectSdk` 使用 |
| DXC | 固定版本 `directxshadercompiler 1.8.2405`，由 `python Engine/Tools/dsm.py install-dxc` 安装，部署 `dxcompiler.dll`/`dxil.dll` |
| Streamline | 默认配置链接 `sl.interposer.lib` 并部署最小 6 个 DLL（`NvLowLatencyVk.dll`、`nvngx_dlss.dll`、`sl.common.dll`、`sl.dlss.dll`、`sl.interposer.dll`、`sl.pcl.dll`）；Capture 配置不链接、不部署 |
| ImGui | 只进入 `DSMImGui.dll`，由 EditorHost 加载 |
| ImGuizmo | 编入 `DSMImGui.dll`。它的模板/全局访问直接依赖 ImGui 的 `GImGui`，与 ImGui core 放在同一 DLL 才能保证跨 Editor 调用时访问同一个 context；Runtime Host 不加载该 DLL |

`EngineThirdParty.dll` 已从构建目标和部署闭包中退役。

## 导出规则

- `DSMEngineRuntime.dll` 关闭自动导出全部符号，只导出各 Runtime 模块显式标注 `DSM_RUNTIME_API` 的 Public API、Host 接口和必要 Editor 桥接函数；不使用 `/WHOLEARCHIVE`、不扫描静态库生成 `.def`。内部模块 `Private/`、RenderGraph 实现、ShaderCache、`EcsState`、EnTT、Assimp、spdlog 均不导出。`Engine/Source/Contracts/DSM/Engine/ModuleExport.h` 中的 `DSM_CORE_API` 等宏在 `DSM_RUNTIME_BUILD` 下都展开为 `DSM_RUNTIME_API`。
- `DSMEditor.dll` 关闭自动导出全部符号，只导出 `DSMEditor` 的显式 `DSMEDITOR_API` 接口（定义在 `Engine/Source/Editor/Public/DSMEditorAPI.h`）。
- 项目模块只导出 `DSM_ProjectModule_GetApi`，使用 `DSMProjectModuleApiV2`。
- `DSMImGui.dll` 关闭自动导出和 `WINDOWS_EXPORT_ALL_SYMBOLS`。C 入口 `DSMImGui_Initialize`、`DSMImGui_Shutdown`、`DSMImGui_GetOverlay`、`DSMImGui_GetCurrentWindow` 由 `DSM_IMGUI_API`（`DSM_IMGUI_BUILD` 下的 `dllexport`）导出；`Engine/Source/Editor/ImGui/DSMImGui.def` 只列出 Editor 当前实际导入的 ImGui/ImGuizmo 修饰符号。它不属于 Runtime 公共 SDK。
- 任何 Runtime 导出或依赖中都不应出现 Assimp、pugixml、stb 等私有第三方符号。

跨 DLL 接口不得拥有或传递跨分配器的 STL 容器、异常、第三方类型或匿名布局。仓库内同构建的
C++ 接口要求同工具链、同标准库和同构建配置，不承诺跨编译器 C++ ABI 稳定。

## 构建与部署闭包

各 Engine 模块目录的 `CMakeLists.txt` 声明目标、依赖、外部系统和 include 边界；CMake 在配置期
生成 `build/cmake/<preset>/generated/dsm_modules.json` 供 staging 与校验使用。CMake 目标图
是唯一事实来源，原生 `DSMTool stage-runtime` 不再手写 DLL 列表。

`DSMTool stage-runtime` 按目标依赖图计算：

1. 所有传递依赖中的共享模块 DLL/PDB；
2. 依赖图中声明的外部系统运行文件；
3. 当前配置启用时的 Streamline DLL；
4. 固定版本 DXC 的 `dxcompiler.dll` 与 `dxil.dll`；
5. `dsm.<Target>.closure.json` 机器可读清单。

产物位置：

- Engine 最终产物：`Engine/Binaries/<Config>[-Capture]/`
- 项目模块与 manifest：`Projects/<Project>/Binaries/<Config>[-Capture]/`
- 项目 Tools（`build.tools` 非空时）：`<Project>/Binaries/<Config>[-Capture]/Tools/<Target>/`
- SDK 输入（由 `python Engine/Tools/dsm.py stage-sdk` 生成）：`Engine/Binaries/<Config>[-Capture]/Sdk/`（`Include`、`Schema`、`sdk.json`）
- 项目模块导入库：`Engine/Binaries/<Config>[-Capture]/ImportLibs/`（仅 `DSMEngineRuntime.lib`）

项目运行目录不复制 `DSMEngine.exe`、Runtime/Editor DLL、DXC/Streamline 运行库或项目数据；它只保存项目
模块和 runtime manifest。

## 运行库与配置

- Debug 使用 `/MDd`，Release 使用 `/MD`；仓库内 DLL 和最终 EXE 使用一致运行库。
- CMake 默认配置目录为 `Debug`/`Release`；`DSM_ENABLE_STREAMLINE=OFF` 使用 `Debug-Capture`/`Release-Capture`。
- DXC 两个运行文件在默认与 Capture 构建中都会部署，并固定为 1.8.2405。
- Streamline 六文件只在默认配置链接和部署，Capture 配置不出现 `sl.interposer.dll` 依赖。

## 验证入口

默认 Debug：

```powershell
cmake --preset renderlab
cmake --build --preset renderlab-debug
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --validate-runtime
.\Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json
```

Capture：

```powershell
cmake --preset renderlab-capture
cmake --build --preset renderlab-capture-debug
.\Engine\Binaries\Debug-Capture\DSMEngine.exe --no-streamline --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug-Capture\RenderLab.runtime.json --validate-runtime
```

依赖与导出核对（`dumpbin` 可从 VS Developer PowerShell 获取）：

```powershell
dumpbin /dependents Engine\Binaries\Debug\DSMEngine.exe
dumpbin /dependents Engine\Binaries\Debug\DSMEngineRuntime.dll
dumpbin /dependents Engine\Binaries\Debug-Capture\DSMEngineRuntime.dll
dumpbin /exports Engine\Binaries\Debug\DSMEngineRuntime.dll
dumpbin /exports Engine\Binaries\Debug\DSMImGui.dll
dumpbin /exports Engine\Binaries\Debug\DSMEditor.dll
dumpbin /exports Projects\RenderLab\Binaries\Debug\RenderLabModule.dll
```

预期：

- `DSMEngine.exe` 只依赖 Runtime DLL 与系统/CRT；不依赖 `DSMEditor.dll`、`DSMImGui.dll` 或旧 `EngineThirdParty.dll`。
- 默认 `DSMEngineRuntime.dll` 依赖 `sl.interposer.dll` 和 `dxcompiler.dll`；Capture 不依赖 Streamline。
- `DSMEngineRuntime.dll` 依赖中没有 Editor/ImGui；导出中没有 Assimp/pugixml/stb 符号。
- `DSMEditorHost.exe` 直接依赖 `DSMEditor.dll`/`DSMEngineRuntime.dll`，`DSMEditor.dll` 依赖 `DSMImGui.dll`。
- 项目模块只导出 `DSM_ProjectModule_GetApi`。

## 剩余限制

- 同构建 C++ ABI 仍要求相同 MSVC、标准库与运行时配置；项目模块边界是稳定 C ABI 2。
- `DSMEngine` 目前只支持 Windows/MSVC，其他平台尚不属于验证范围。

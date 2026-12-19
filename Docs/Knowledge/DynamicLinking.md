# Windows 动态链接与运行库部署

本文记录 DSMEngine 当前 Windows/MSVC 构建中的静态/动态链接边界、部署约定和排查入口。具体实施过程见：

- `Docs/ExecPlans/Completed/2026-12-11-EnableDynamicLinkage.md`
- `Docs/ExecPlans/Completed/2026-12-13-HybridStaticRuntime.md`

## 目标边界

| 组件 | 形态 | 原因 |
| --- | --- | --- |
| `EngineThirdParty` | DLL | GLFW、ImGui、ImGuizmo 和 DDSTextureLoader 需要由所有引擎/编辑器模块共享同一实现。ImGui 的 context、allocator 和全局状态不能在每个 DLL 中各有一份。 |
| `DSMEngineCore` | static | Runtime 的 Core、Framework、Graphics、Render、RenderGraph 和 Pass 实现作为内部热路径静态库，只允许由 `DSMEngine.dll` 整库链接。 |
| `DSMEngine` | DLL facade | 提供跨项目稳定运行库入口，整库链接 `DSMEngineCore` 并导出 Runtime C++ 符号。PBR、Editor 和测试只链接该 DLL。 |
| `DSMEditor` | DLL | 编辑器逻辑独立于项目入口，并与 `DSMEngine` 共享 ImGui 和 `Project` 单例。 |
| Assimp | static | 只由 `DSMEngine.dll` 内部使用，公共模型接口不暴露 Assimp 所有权；静态链接可少部署一个 ABI 不稳定的第三方 DLL。 |
| entt、nlohmann/json、spdlog、stb_image | header-only/interface | 没有独立 ABI 和运行状态，动态化只会增加目标数量。 |
| `DDSTextureLoader` | 并入 `EngineThirdParty.dll` | 小型工具库，无需独立 DLL；作为兼容层的一部分自动导出函数。 |
| DXC | 外部 DLL | `dxcompiler.dll` 与 `dxil.dll` 是编译器运行库，不在仓库内重编译。 |
| Streamline | 外部 DLL | 最小 SR/DLAA 运行子集随普通 Git 版本化，默认构建部署；Capture 配置不链接也不部署。 |

## 导出规则

- `DSMEditor` 和 `EngineThirdParty` 继续使用各自构建系统的自动导出。
- `DSMEngineCore` 使用 `/WHOLEARCHIVE` 链接进 `DSMEngine.dll`，避免链接器按引用裁剪 Pass、RTTI 或工厂对象。
- Xmake 与 CMake 均调用 `Tools/GenerateStaticLibraryExportDef.ps1`，从 `DSMEngineCore.lib` 生成 `DSMEngine.dll` 的完整 `.def`。
- `DSMEngineCore` 不是 PBR、Editor 或测试的链接输入，只作为 `DSMEngine.dll` 的内部构建依赖。
- 进程级静态数据必须显式使用 `DSMENGINE_API`，当前包括：
  - `DSMEngine::sm_GlobalContext`
  - `PostEffectManager::sm_Enable`
  - `Shadows::sm_Setting`、`Shadows::sm_Active`
  - `TaaPass::sm_Settings`
- `Project::GetInstance()` 是 `DSMEditor.dll` 内的显式唯一入口，避免 header-only `Singleton<T>` 在 EXE 与 Editor DLL 中各自创建实例。
- `EngineThirdParty.dll` 通过 `DsmImguiConfig.h` 统一定义 ImGui 的导入/导出宏；所有 C++ 使用方强制包含该文件。

不得把 `DSMEngine` 与 `DSMEditor` 分别 DLL 化后继续各自静态链接 ImGui。这样会产生多个 `GImGui`，表现为 UI context、allocator 或布局状态在 DLL 两侧不一致。

同样不得让 PBR、Editor 或测试直接链接 `DSMEngineCore`。否则同一套 Runtime 静态状态会进入多个 PE，重新产生单例分裂和资源生命周期问题。

## 混合静态运行时

当前链接拓扑：

```text
PBR.exe / DSMEditor.dll / tests
                |
                v
          DSMEngine.dll
                |
        whole-archive link
                |
                v
        DSMEngineCore.lib
```

静态核心的输出位于 `build/engine/<Config>[-Capture]/DSMEngineCore.lib`。它属于构建期内部产物，不随项目可执行文件部署。

## 运行库与产物

Debug 使用 `/MDd`，Release 使用 `/MD`。所有仓库内 DLL 和最终 EXE 必须使用一致运行库。

相对产物布局：

- 默认：`build/engine/<Config>/`、`build/thirdparty/<Config>/`
- Capture：`build/engine/<Config>-Capture/`、`build/thirdparty/<Config>-Capture/`
- PBR：`Projects/PBR/Binaries/<Config>[-Capture]/`

每个可执行目标目录必须与以下运行库同目录：

- `EngineThirdParty.dll`
- `DSMEngine.dll`
- `DSMEditor.dll`（依赖编辑器的目标）
- `dxcompiler.dll`
- `dxil.dll`
- 对应版本的 `*.pdb`
- 默认 PBR/RT 配置下的 Streamline DLL 组

Capture 配置不链接 `sl.interposer.lib`，也不部署 Streamline DLL。Windows 默认不搜索 EXE 的父目录，因此不能依赖从仓库根或构建目录偶然启动。

`Engine/ThirdParty/Streamline` 直接跟踪 6 个运行 DLL 和
`lib/x64/sl.interposer.lib`，不依赖 Git LFS。完整 SDK、PDB 和未启用插件不入库；
Xmake 与 CMake 均从已跟踪的最小运行子集向最终目标目录部署。

## 验证入口

```powershell
xmake f -m debug --dsm_streamline=y
xmake
xmake run PBR --validate-runtime --project Projects\PBR\PBR.dsmproj

xmake f -m debug --dsm_streamline=n
xmake build PBR
xmake run PBR --validate-runtime --project Projects\PBR\PBR.dsmproj
```

VS 18 对应的 CMake 可能比系统 PATH 中的版本新。本机应使用 Visual Studio 内置 CMake：

```powershell
& 'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --preset pbr
& 'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build --preset pbr-debug

& 'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --preset pbr-capture
& 'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build --preset pbr-capture-debug
```

依赖检查：

```powershell
dumpbin /dependents Projects\PBR\Binaries\Debug\PBR.exe
dumpbin /dependents Projects\PBR\Binaries\Debug\DSMEngine.dll
dumpbin /dependents Projects\PBR\Binaries\Debug-Capture\DSMEngine.dll
```

预期差异：

- 默认 `DSMEngine.dll` 依赖 `sl.interposer.dll`。
- Capture `DSMEngine.dll` 不依赖 `sl.interposer.dll`。
- PBR 默认与 Capture 均依赖 `DSMEngine.dll`、`DSMEditor.dll`、`EngineThirdParty.dll`。

## 剩余限制

- 当前导出策略偏向“整体 C++ ABI 兼容层”，不是稳定的公开 SDK ABI。所有 DLL 与使用方仍必须在相同 MSVC、标准库和编译选项下构建。
- 当前仍自动导出大量 Runtime C++ 符号；后续若需要第三方插件或跨版本 Editor Host，应逐步收敛为显式 facade。
- 静态核心已经建立，但尚未启用 LTO。`/GL`、`/LTCG` 与完整 `.def` 生成需要在后续单独验证后再开启。
- PBR 仍在可执行文件内实例化 Forward/Deferred Pipeline 和部分 header-only Pass 代码；后续应把 Pipeline 创建和帧驱动收回到 Engine/Editor Facade。
- Xmake 默认使用 `directxshadercompiler 1.8.2405` 包中的 DXC，CMake 默认使用 Windows SDK DXC；文件名和 staging 契约一致，但具体二进制版本可能不同。需要完全一致时通过 `DSM_DXC_RUNTIME_DIR` 指定同一目录。
- Engine 尚未提供独立 Editor Host；`DSMEditor.dll` 当前仍由项目可执行程序驱动。
- Release PDB 是否生成取决于后续 MSVC 调试信息策略；当前保证 Debug DLL/PDB 同目录部署。

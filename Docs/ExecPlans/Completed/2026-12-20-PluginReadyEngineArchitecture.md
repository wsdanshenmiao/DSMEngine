# DSMEngine 插件化模块架构重构

## 恢复摘要 (Resume)

状态：completed | 最后更新：2026-12-21
当前里程碑：M0–M7 全部完成（M8 不在本次交付）
下一步：无；后续专项见 `Docs/ExecPlans/TechDebtTracker.md`
阻塞与待确认：无
最近一次有效验证：Xmake/CMake 默认与 Capture 构建通过；Runtime/Editor Host、项目模块、项目插件、SDK 独立样例、全部单元与契约测试、导出/依赖边界检查通过（2026-12-21）
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、`Docs/Verification.md`、`Engine/BuildSystem/Modules.json`、`Docs/Knowledge/DynamicLinking.md`

## 摘要 (Summary)

本计划把 DSMEngine 从“当前可工作的混合静态 Runtime + Facade DLL”重构为可长期维护 Editor、项目模块和插件的模块化架构。目标不是尽可能增加 DLL，而是先建立清晰的源码模块、单向依赖和公共接口，只在生命周期、共享进程状态、独立交付或未来模块级热重载确有需要的位置保留物理 DLL 边界。

最终交付形态：

- `DSMEngineRuntime.dll` 是唯一 Runtime 公共边界，内部由多个静态逻辑模块组成。
- `DSMImGui.dll` 只承载 ImGui core、allocator/context 和渲染/输入适配，Engine 核心不依赖 Editor UI。
- `DSMEditor.dll` 提供编辑器基础设施，由独立 `DSMEditorHost.exe` 驱动。
- 程序入口统一由引擎侧 `DSMEngine.exe` 和 `DSMEditorHost.exe` 提供；项目不编写 `main/WinMain`，只交付项目 Runtime 模块、按需启用的自有 Editor 工具插件和项目描述。
- 启动项目时由引擎 Host 解析项目描述、加载项目模块、完成 ABI 校验和注册，再进入运行时或编辑器循环。
- 插件使用带版本校验的 manifest、纯 C 加载入口、服务表和显式注册令牌，支持受控加载、安全卸载与能力查询。
- Xmake 与 CMake 从同一份模块清单读取模块边界、依赖、导出、输出和部署规则。
- 本阶段不实现 Live Coding；只冻结项目模块和插件所需的模块边界、可撤销注册和释放顺序，使后续能够增加模块级热重载。Engine 内部静态模块变更始终完整构建并重启 Editor。

范围内：

- Runtime 内部模块拆分与源码目录重构。
- `DSMEngineRuntime`、`DSMImGui`、`DSMEditor` 的明确 DLL/ABI 边界。
- `DSMEngine.exe`、`DSMEditorHost.exe`、项目 Runtime 模块、项目自有 Editor 工具插件和 SamplePlugin。
- 插件 manifest、版本协商、加载顺序、服务注册和卸载生命周期。
- Xmake/CMake 模块清单、开发期运行目录、运行闭包元数据、SDK 输出和验证 gate。
- 项目自有 Editor 工具插件和通用插件的加载、注册、注销与安全卸载契约，以及未来模块级热重载所需的架构预留。

明确不做：

- 不照搬 UE 的模块数量、C# 运行时或 UBT 结构。
- 不把 `Core`、`Math`、`Graphics`、`RenderGraph` 等内部模块全部拆成独立 DLL。
- 不修改 `Engine/ThirdParty/` 中的 vendor 源码或依赖版本。
- 不在本计划中实现 Live Coding，包括 UE 式函数级二进制补丁，以及编辑器内项目模块或插件的重编译、DLL 替换和重新加载工作流；本阶段只建立后续能够实现这些能力的模块边界。
- 不实现跨进程插件隔离；插件运行在 Editor 进程内，共享地址空间和崩溃域。
- 不以跨编译器稳定 C++ ABI 为目标；外部插件稳定契约是 C ABI，同仓库模块可使用版本化 C++ 接口。
- 不重写 Graphics、RenderGraph、Scene 或 Shader 算法，只调整所有权、接口和依赖方向。
- 不在初始交付中启用 Shipping Monolithic 模式；模块模型必须不妨碍以后增加，但本次不实现和验证该变体。
- 本阶段不实现正式发布打包，包括内容 Cooking/Pak、压缩安装包、安装器、签名和更新系统；只保留无 Editor 依赖的运行闭包、相对路径和模块元数据，使后续打包器可以直接消费。

## 背景 (Context)

### 当前结构

当前主要构建拓扑：

```text
EngineThirdParty.dll
        ^
        |
DSMEngine.dll
   whole-archive
        |
DSMEngineCore.lib
        ^
        |
DSMEditor.dll / RenderLab.exe / RayTracing.exe / GaussianSplatting.exe / tests
```

当前已经解决的问题：

- Runtime 非 inline 实现只进入 `DSMEngine.dll`，不会再静态复制到 RenderLab 和 Editor。
- RenderLab、Editor 和测试只链接 `DSMEngine.dll`，不直接链接 `DSMEngineCore.lib`。
- 默认构建保留 Streamline/DLSS，Capture 构建不链接也不部署 Streamline。
- `DSMEngine.dll`、`DSMEditor.dll`、DXC、Streamline 和 PDB 已按目标目录部署。

当前结构仍存在以下长期维护问题：

- `DSMEngineCore` 仍是覆盖全部 Runtime 的单一静态库，目录分层没有形成可强制的编译期依赖边界。
- `DSMEngine.dll` 通过 `/WHOLEARCHIVE` 和扫描静态库符号生成 `.def` 自动导出约三万个符号，公共 API 没有真正收敛。
- RenderLab 与 Editor 继续直接包含 Runtime 内部 Renderer、Pass、RenderGraph 和资产类型，项目入口承担 Editor Host 职责。
- Renderer 直接依赖 ImGui/ImGuizmo；Engine UI、Editor 和 Runtime 生命周期仍混在同一模块中。
- `Project` 和 Serializer 位于 Editor，但 RenderLab 运行时也必须加载项目并支持无 Editor 的验证入口。
- `EngineThirdParty.dll` 把 GLFW、ImGui、ImGuizmo、DDSTextureLoader 等不同领域和 ABI 聚在一个部署单元中。
- Xmake 与 CMake 重复编码导出文件生成、静态库 whole-archive、依赖和 staging 规则，新增模块和插件会继续放大漂移风险。
- 没有稳定的模块清单、插件入口、版本协商或卸载契约，无法安全支持长期 Editor/项目模块/插件生态。

### 目标架构

采用“分层模块化内核 + 引擎侧 Runtime/Editor Host + 版本化项目/插件模块”。

内部静态模块：

| 模块 | 主要职责 | 允许的直接依赖 |
| --- | --- | --- |
| `DSMMath` | 数学、DirectXMath 适配、碰撞基础类型 | 无 |
| `DSMCore` | 日志、配置、VFS、ContentPaths、Timer、事件、通用工具 | `DSMMath` |
| `DSMPlatform` | Window、Input、平台工具、私有 GLFW 适配 | `DSMCore` |
| `DSMGraphics` | 独立 RHI 层：图形设备、资源、描述符、命令提交抽象和 D3D12 后端 | `DSMCore`、`DSMMath` |
| `DSMRenderCore` | 基于 RHI 的基础渲染框架：Shader 类型/编译/缓存、HLSL 布局、DXC 和 RenderGraph | `DSMCore`、`DSMGraphics` |
| `DSMAssets` | Mesh、Material、Model、TextureManager、私有 Assimp/DDS/stb 适配 | `DSMCore`、`DSMGraphics`、`DSMRenderCore` |
| `DSMScene` | Scene、GameObject、Component 和渲染数据契约 | `DSMCore`、`DSMMath`、`DSMAssets` |
| `DSMRender` | 基于 RHI 与 RenderCore 的实际渲染：Renderer、具体管线、Pass、Upscaler 和可选 Streamline 适配 | `DSMGraphics`、`DSMRenderCore`、`DSMAssets`、`DSMScene` |
| `DSMProject` | `.dsmproj`、场景序列化、项目路径和项目加载 | `DSMCore`、`DSMAssets`、`DSMScene` |
| `DSMRuntime` | Engine Runtime 生命周期、服务集合、窗口/输入/渲染/项目编排 | `DSMPlatform`、`DSMProject`、`DSMRender` |

渲染内部按三层组织：`DSMGraphics` 只处理 RHI 与 GPU 提交；`DSMRenderCore` 在其上提供 Shader、编译缓存、布局和 RenderGraph 等基础框架；`DSMRender` 再基于前两者实现具体 Renderer、管线和算法。这样 RHI 可以独立替换和测试，Shader/RenderGraph 可供多个渲染器复用，具体算法不会反向污染底层。

内部静态模块只允许作为 `DSMEngineRuntime.dll` 的私有构建输入。RenderLab、Editor、项目模块和插件等产品 target 不得直接链接这些静态库，否则会重新引入重复静态状态和生命周期分裂。唯一例外是不会部署的测试 EXE：它可以通过 `testedModules` 明确链接被测内部静态模块并访问该模块的 `Internal/`，但不得把这种依赖传递给其他产品 target。

物理动态模块和可执行目标：

| Target | 类型 | 职责 |
| --- | --- | --- |
| `DSMEngineRuntime` | SHARED，输出 `DSMEngineRuntime.dll` | Runtime 唯一公共 Facade，导出显式 `DSM_RUNTIME_API` |
| `DSMImGui` | SHARED | 共享 ImGui core、context、allocator、输入桥和 D3D12 overlay 适配 |
| `DSMEditor` | SHARED | Editor 基础设施、命令、面板、检查器和项目编辑服务，显式导出 `DSM_EDITOR_API` 与插件宿主 C API |
| `DSMEditorHost` | EXE | 唯一编辑器入口，加载 Engine/Editor、项目 Runtime 模块、项目声明的 Editor 工具插件和通用插件 |
| `DSMEngineHost` | EXE，输出名 `DSMEngine.exe` | 唯一 Runtime 入口，按参数选择项目、加载 Runtime/项目模块并运行主循环 |
| `RenderLabModule` | SHARED | RenderLab Runtime 注册、渲染管线工厂和项目运行逻辑 |
| `RenderLabTools` | SHARED，Editor 插件，可选 | RenderLab 专用 Editor 面板、检查器和编辑命令 |
| `RayTracingModule` / `RayTracingTools` | 同上 | RayTracing 项目及其可选 Editor 工具插件 |
| `GaussianSplattingModule` / `GaussianSplattingTools` | 同上 | GaussianSplatting 项目及其可选 Editor 工具插件 |
| `DSMSamplePlugin` | SHARED | 验证插件 SDK、加载、服务注册、注销和卸载 |

`DSMEditorHost.exe` 是唯一链接 `DSMEditor.dll` 的产品入口。唯一的 Runtime EXE 是 `Engine/Binaries/<Config>/DSMEngine.exe`，它不得依赖 `DSMEditor.dll` 或 `DSMImGui.dll`。RenderLab、RayTracing、GaussianSplatting 不再拥有 `main.cpp`，也不再生成 `RenderLab.exe` 等项目名可执行文件；项目选择完全由 `--project` 和 runtime manifest 参数决定。Runtime Facade 使用 `DSMEngineRuntime.dll`，与 `DSMEngine.exe` 名称明确区分。

目标依赖方向：

```text
DSMMath <- DSMCore
DSMCore + DSMMath <- DSMPlatform
DSMCore + DSMMath <- DSMGraphics
DSMCore + DSMGraphics <- DSMRenderCore
DSMCore + DSMGraphics + DSMRenderCore <- DSMAssets
DSMCore + DSMMath + DSMAssets <- DSMScene
DSMGraphics + DSMRenderCore + DSMAssets + DSMScene <- DSMRender
DSMCore + DSMAssets + DSMScene <- DSMProject
DSMPlatform + DSMProject + DSMRender <- DSMRuntime
DSMRuntime <- DSMEngineRuntime.dll

DSMEngineRuntime.dll
  <- DSMImGui.dll
    <- DSMEditor.dll
      <- DSMEditorHost.exe

DSMEngineRuntime.dll
  <- DSMEngineHost / DSMEngine.exe
       <- 运行时加载 RenderLabModule.dll / RayTracingModule.dll / GaussianSplattingModule.dll

DSMEditorHost.exe
  links DSMEngineRuntime.dll + DSMImGui.dll + DSMEditor.dll
  loads via Plugin SDK:
    RenderLabTools
    第三方插件

Plugin SDK (C ABI + header-only wrapper)
  used by RenderLabTools / third-party plugins
  Editor services are implemented by DSMEditor.dll and passed in at Register
```

任何模块不得通过“同时包含两个头目录”绕过上述方向；依赖由 target 的 public/private 属性强制。

### 引擎侧入口与项目加载

Engine 侧提供两个 Engine-owned 可执行入口：

- `DSMEngine.exe`（构建目标 `DSMEngineHost`）：用于按命令行参数独立运行不同项目。
- `DSMEditorHost.exe`：用于打开项目、运行 PIE，并加载项目声明的 Editor 工具插件和通用插件。

项目侧不再提供进程入口。`Projects/RenderLab/` 最终只包含：

- `RenderLab.dsmproj`：项目数据和 Editor/Runtime 共享描述。
- `RenderLabModule.dll`：项目 Runtime 注册、渲染管线工厂、场景/游戏回调。
- `RenderLabTools`：可选的 RenderLab 自有 Editor 插件包，包含 manifest 与 DLL，提供面板、检查器和命令。
- 项目资源与配置。

独立运行命令：

```powershell
DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json
DSMEditorHost.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json
```

Runtime Host 启动顺序：

1. `DSMEngine.exe` 的 `wmain/WinMain` 解析必需的 `--project` 和 `--runtime-manifest`；无参数时输出用法并退出，不根据 EXE 名称或 sidecar 猜测项目。
2. 读取 `.dsmproj` 的公共身份与 `runtime` 分段，校验 schema、`projectId`、内容根目录和 `runtime.modules` 逻辑模块 ID；Runtime Host 忽略 `editor` 与 `build` 分段。
3. 读取 runtime manifest，核对 `projectId`、schema、平台、架构、Engine API、构建 ID、模块相对路径和 `.dsmproj` 的 `runtime.modules` ID。
4. 初始化 `DSMEngineRuntime.dll` 的基础服务、日志、平台和运行配置。
5. 先加载并验证 manifest 中的全部项目 Runtime 模块，再按依赖顺序执行 `Register` 和 `Startup`。
6. 项目模块通过公开服务注册项目类型、渲染管线工厂、游戏循环回调或验证命令；引擎进入帧循环。失败或退出时按后述契约逆序回滚、撤销令牌并释放模块。

Editor Host 在步骤 4 之后加载 `DSMEditor.dll` 和 `DSMImGui.dll`，再加载项目 Runtime 模块、项目声明的 Editor 工具插件和通用插件。`RenderLabTools` 不进入 Runtime 模块输出，`RenderLabModule.dll` 则同时被 `DSMEngine.exe` 和 `DSMEditorHost.exe` 使用，避免项目运行逻辑维护两份。项目专用编辑器功能继续以插件 manifest、ABI 校验和注册令牌接入，不再定义独立的“项目 Editor 模块”类型。

不再把一个 Runtime Host 复制成多个项目名 EXE，也不生成依赖 EXE 名称的 `*.runtime.json` sidecar。Runtime manifest 是构建生成的模块映射文件；`.dsmproj` 与 `Content/` 始终留在 `Projects/<Project>/`，`DSMEngine.exe` 通过显式路径读取它们。

### 项目描述、Runtime manifest 与项目模块契约

三个文件职责固定，避免互相重复：

| 文件 | 所有者与生成方式 | 只负责 | 不负责 |
| --- | --- | --- | --- |
| `RenderLab.dsmproj` | 项目作者维护 | 公共身份与 `runtime`（内容根、逻辑 Runtime 模块）、`editor`（插件 ID）和 `build`（可选 Tools/Tests）三个命名空间分段 | DLL 路径、具体 CMake/Xmake 规则、ABI 版本、构建 ID |
| `RenderLab.runtime.json` | Xmake/CMake staging 或未来打包器生成 | `projectId`、目标平台/架构、Engine 兼容信息、按 ID 解析的模块相对路径、模块 API 版本和构建 ID | 项目内容设置、`projectFile`、绝对路径、当前工作目录推断 |
| `RenderLabTools.dsmplugin.json` | 源码声明由插件作者维护；部署副本由 BuildSystem 生成 | 源码 ID、版本、Host/ABI、能力、依赖、加载阶段和入口；生成副本额外包含目标平台/架构、构建 ID、相对模块路径和产物校验信息 | 项目业务数据、Runtime 模块映射、运行时启停设置 |

`*.runtime.json` 只是构建生成的模块与兼容清单，不承担 EXE 自发现职责。Host 把 manifest 所在目录作为模块路径基准，规范化后确认模块路径没有通过绝对路径或 `..` 逃出清单声明的模块根；项目路径来自显式 `--project` 参数，不在清单内重复保存。

`.dsmproj` 保留单文件，但按读取者划分命名空间；Runtime Host、EditorHost 和 BuildSystem 只解析各自需要的分段。例如：

```json
{
  "schemaVersion": 1,
  "projectId": "renderlab",
  "displayName": "RenderLab",
  "runtime": {
    "contentRoot": "Content",
    "modules": [
      { "id": "renderlab.runtime", "target": "RenderLabModule" }
    ]
  },
  "editor": {
    "plugins": [
      { "id": "renderlab.editor-tools" }
    ]
  },
  "build": {
    "tools": [
      {
        "id": "renderlab.asset-audit",
        "target": "RenderLabAssetAudit",
        "source": "Tools/AssetAudit"
      }
    ],
    "tests": [
      {
        "id": "renderlab.runtime",
        "target": "RenderLabRuntimeTests",
        "source": "Tests/Runtime",
        "testedModules": ["DSMRuntime"]
      }
    ]
  }
}
```

Runtime Host 只读取公共身份与 `runtime`；EditorHost 额外读取 `editor.plugins`；Engine BuildSystem 读取 `runtime`、`editor` 和 `build` 来生成项目 target。`build.tools[].source` 与 `build.tests[].source` 只能是项目根内的相对目录；`tools` 生成普通工具 EXE，`tests` 生成不部署的测试 EXE。测试的 `testedModules` 只在推导出的 target 为 `role=test` 时生效，产品 target 不得使用该字段。需要拆分时，整个 `build` 对象可原样移动到未来独立的 `RenderLab.build.json`。

项目 Runtime 模块使用独立于 Editor 插件的 `Engine/Source/Public/DSM/ProjectModuleApi/` 契约：

- 每个 DLL 只固定导出 `DSM_ProjectModule_GetApi`，参数使用宿主 ABI 版本，返回 `const DSMProjectModuleApiV1*`；该查询函数必须无副作用，不注册能力、不创建线程或对象。表内至少包含 `structSize`、`abiMajor`/`abiMinor`、`engineBuildId`、`id` 以及 `Register`、`Startup`、`Shutdown` 回调。
- 模块内部可以使用 C++ 和同构建版本化的 C++ 服务接口；跨 DLL 的导出入口、描述结构、错误码和回调参数保持 C ABI、固定宽度整数、不透明句柄和调用方拥有的内存，不传拥有所有权的 STL、异常或第三方对象。
- manifest 与二进制描述必须同时匹配模块 ID、Engine API、平台、架构和构建 ID；当前项目模块允许使用 same-build C++ 服务，因此 `engineBuildId` 必须完全一致，不兼容时在调用 `Register` 前拒绝。
- `Register` 只登记类型、管线工厂和回调并返回可撤销令牌，不启动线程或帧工作；`Startup` 在所有模块注册成功后按依赖顺序调用。`Shutdown` 必须容忍“Register 成功但 Startup 未调用”的回滚场景，并保持可重复调用的安全语义。
- 任一步失败都按逆序回滚：对已成功 `Register` 的模块调用 `Shutdown`（即使 `Startup` 尚未调用），撤销所有令牌，确认宿主不再持有模块地址后再按逆序 `FreeLibrary`。若令牌或异步引用未归还，宿主不得卸载该 DLL，应保留模块并返回可诊断错误。
- 正常退出执行同样的逆序关闭；模块回调不得把异常抛过 DLL 边界，统一返回错误码，由 Host 输出模块 ID、阶段和失败原因。

### 源码与目录契约

目标目录：

```text
Engine/
  Binaries/          # 生成目录：Engine Host、DLL、PDB 和对应配置运行库
  BuildSystem/
    Modules.json
    cmake/
    xmake/
  Content/
  Plugins/
    SamplePlugin/
  Shader/
  Source/
    Public/
      DSM/
        ProjectModuleApi/
        PluginApi/
    Runtime/
      Launch/
      DSMMath/
      DSMCore/
      DSMPlatform/
      DSMGraphics/
      DSMRenderCore/
      DSMAssets/
      DSMScene/
      DSMRender/
      DSMProject/
      DSMRuntime/
    Editor/
      Launch/
      DSMEditor/
      DSMImGui/
  ThirdParty/
  Tools/
  Tests/
    Unit/
    Contract/
    Integration/
Projects/
  RenderLab/
    RenderLab.dsmproj
    Content/
    Plugins/
      RenderLabTools/
    Source/
    Tools/
    Tests/
  RayTracing/
    RayTracing.dsmproj
    Content/
    Plugins/
      RayTracingTools/
    Source/
    Tools/
    Tests/
  GaussianSplatting/
    GaussianSplatting.dsmproj
    Content/
    Plugins/
      GaussianSplattingTools/
    Source/
    Tools/
    Tests/
```

规则：

- `Engine/Source/Public/DSM/` 是 Engine 向 Editor、项目和插件发布的唯一稳定契约根，只放公开 ABI、schema 和 header-only 包装；模块自己的 `Public/` 仅表示可在 Engine 模块图内使用，不自动成为外部 SDK。
- 内部模块位于 `Engine/Source/Runtime/<Module>/` 或 `Engine/Source/Editor/<Module>/`，模块目录内部继续区分 `Public/`、`Private/` 和 `Internal/`。
- `Launch/` 只包含对应 EXE 的入口和启动编排，业务实现放在其调用的模块中；不再增加通用 `Host/` 或 `Modules/` 包装层。
- `Private/` 只对当前模块编译可见。
- `Internal/` 只对当前模块和声明了 `role=test`、`testedModules` 指向该模块的测试 target 可见；普通产品 target 始终不可见。
- 第三方头文件只能出现在模块 `Private/` 实现或专用适配器中，不出现在 Runtime/Editor 公共头中。
- 公共头使用 `DSM/<Module>/...` include 前缀，不再使用宽泛的 `Engine/Source` 根路径互相穿透。
- 项目默认只有一个 Runtime 模块时，`Projects/<Project>/Source/` 直接作为该模块的源码根；Engine BuildSystem 从 `.dsmproj` 的 `runtime.modules`、`editor.plugins` 和 `build.tools`/`build.tests` 生成对应 target，不再维护每项目构建 JSON，也不多套一层 `Source/RenderLabModule/`。
- 项目专属 Editor 工具插件放在 `Projects/<Project>/Plugins/<Tool>/`，Engine 通用插件放在 `Engine/Plugins/`；仓库不再维护顶层 `Plugins/`、`Sdk/`、`Tools/` 或 `Tests/` 目录。
- 源码插件目录不直接加载。编译后的 Engine Runtime 插件进入 `Engine/Binaries/<Config>/Plugins/<Name>/`，Engine Editor 插件进入 `Engine/Binaries/<Config>/EditorPlugins/<Name>/`，项目 Editor 插件进入 `Projects/<Project>/Binaries/<Config>/EditorPlugins/<Name>/`；每个加载目录同时包含 DLL、复制/生成的 manifest 和所需运行文件。
- 源码移动前先建立目标边界和验证 gate；单次提交不同时进行大规模目录移动和行为重写。

### 公共 ABI 与运行状态

使用两层 ABI：

1. **Same-build C++ ABI**
   - 适用于仓库内项目 Runtime 模块和使用同版本 C++ 包装的项目 Editor 工具插件。
   - 使用版本化纯虚接口、值类型、句柄和调用方拥有的内存。
   - 不跨动态模块传递拥有所有权的 STL 容器、第三方类型、异常对象或匿名结构体。
   - 只保证同一工具链、同一标准库和兼容构建配置，不宣称跨编译器稳定。
2. **Stable Plugin C ABI**
   - 插件加载入口、manifest 校验、服务表、能力和注册令牌使用纯 C ABI。
   - 跨 DLL 分配由 Engine/Editor 提供的分配函数、回调或调用方缓冲区管理。
   - C++ 头文件只作为对 C ABI 的 header-only 包装。

这里的“纯 C 加载入口”指 DLL 只导出固定的 `extern "C"` 符号，参数和返回值只使用 C 兼容类型、尺寸明确的 POD 结构、不透明句柄和宿主提供的函数指针表。它不要求插件内部也用 C 编写；插件仍可使用 C++，只在跨 DLL 的稳定边界使用 C ABI。C++ 名字修饰、STL 与 CRT 对象布局、异常和 RTTI 都依赖编译器及运行库，直接导出 C++ 入口会让宿主的 `LoadLibrary`/`GetProcAddress` 与第三方插件构建环境强耦合。固定 C 符号则可以先解析入口并校验 ABI 大小和版本，再由插件在自己的 C++ 实现中承接后续逻辑。

版本字段至少包含：

- `engineApiMajor` / `engineApiMinor`
- `editorApiMajor` / `editorApiMinor`
- `pluginAbiVersion`
- 平台、架构和兼容构建模式
- 开发版额外校验 Engine 构建版本 ID；不匹配时给出明确诊断并拒绝加载

兼容策略：

- 同 Major 的新 Minor 可以加载旧插件。
- Major 不同直接拒绝，不尝试猜测布局。
- 插件声明所需最低 Engine/Editor API；宿主不满足时不进入插件入口函数。

状态规则：

- 新公共接口不再依赖 `DSMEngine::sm_GlobalContext`、inline static 或跨 DLL 全局对象。
- Engine 进程级服务由 `DSMEngine` 实例唯一持有，通过显式上下文或服务表提供。
- 内部模块可有缓存和线程本地状态，但不能把其地址暴露为长期跨模块契约。
- 注册、回调和资源均返回令牌；卸载时反向注销并验证不再有宿主引用。

### 插件与项目模块生命周期

manifest 是部署在二进制旁边的纯数据声明文件，不参与编译，也不包含可执行逻辑。宿主先读取它，就能在执行任何插件代码前知道模块 ID、版本、入口、目标平台、依赖和能力要求，并据此执行发现与兼容性筛选。manifest 只负责描述和预检，不能代替二进制内的 ABI 尺寸与版本握手，因为文件可能过期或被错误编辑；两侧校验都通过后才调用模块入口。

插件 manifest 使用两层形式，文件名仍为 `<Name>.dsmplugin.json`，但源码声明与输出产物职责不同：

- 源码侧声明由插件作者维护，包含 `schemaVersion`、`id`、`displayName`、`version`、`hosts`、`entry`、目标模块名、`engineApi`、`editorApi`、`pluginAbi`、`requires`、`provides`、`capabilities` 和 `loadPhase`；不写死具体操作系统、架构、构建 ID 或部署绝对路径。
- 构建输出侧由 Engine BuildSystem 读取源码声明后生成到插件加载目录，保留全部身份与能力字段，并补充实际 `target.os`、`target.architecture`、`engineBuildId`/模块构建 ID、相对 `module` 路径以及可选的产物摘要；Host 只读取这个生成的部署 manifest。
- 运行时面板只保存插件启用状态和插件自己的业务设置，显示状态与诊断；它不得改写插件 ID、ABI、入口、依赖或产物信息。

`hosts` 与 `loadPhase` 使用固定枚举，不再由各 Host 自行解释：

- `hosts` 必须是非空数组，元素只能取 `runtime` 或 `editor`；重复元素和未知值直接拒绝。数组包含两个值时，同一插件必须同时满足两个 Host 的服务与能力约束。
- `loadPhase` 按顺序取 `engine`、`project`、`editor`：`engine` 在 `DSMEngineRuntime` 初始化后、项目模块加载前；`project` 在项目 Runtime 模块 `Startup` 后；`editor` 在 Editor/ImGui 服务和项目 Runtime 模块就绪后。
- 仅 Runtime 插件允许 `engine`/`project`，仅 Editor 插件允许 `project`/`editor`，同时支持两者的插件允许 `engine`/`project`。不合法组合在 `LoadLibrary` 前拒绝。
- 同一阶段先按 `requires` 拓扑排序，再按插件 `id` 排序以保证结果确定；跨阶段依赖不得要求尚未启动的后阶段插件。
- `DSMEngine.exe` 只扫描 `Engine/Binaries/<Config>/Plugins/` 中声明 `hosts` 含 `runtime` 的插件；`DSMEditorHost.exe` 只扫描 Engine `EditorPlugins/` 和 `.dsmproj` 声明的项目 `EditorPlugins/` 中声明含 `editor` 的插件，不扫描源码目录或当前工作目录。

插件加载作为一个完整事务处理失败：

1. manifest、Host、阶段、ABI、依赖或能力校验失败时，不加载任何二进制。
2. `LoadLibrary` 或 `GetApi` 失败时，只按已加载顺序逆序释放本次事务中尚未注册的 DLL；`GetApi` 必须无副作用。
3. 任一 `Register` 失败时，先撤销该插件已经返回的局部令牌（插件不得留下未登记状态），再对更早注册插件逆序调用容忍未启动状态的 `Shutdown`，撤销全部令牌后逆序卸载。
4. 任一 `Startup` 失败时，对已启动及仅注册插件按逆序调用 `Shutdown`，撤销全部令牌并逆序卸载；存在未归还令牌或异步引用时不得卸载对应 DLL，返回包含插件 ID 与阶段的诊断。

加载流程：

1. 发现并解析生成的部署 manifest，不加载二进制。
2. 校验源码共同字段与生成字段：ABI、Host、目标平台/架构、构建 ID、产物摘要、依赖和重复 ID。
3. 按依赖拓扑和 `loadPhase` 加载 DLL。
4. 调用纯 C 查询入口，检查返回描述和 ABI 大小。
5. 调用 `Register`，插件通过宿主服务表注册能力并取得卸载令牌。
6. 所有依赖完成后调用 `Startup`。
7. 卸载时先执行 `Shutdown`，注销全部令牌，释放宿主持有的对象，再从反向依赖顺序释放 DLL。

EditorHost 只扫描配置的插件根目录和项目声明的 Editor 工具插件目录，不扫描任意当前工作目录。

Editor 工具插件的 UI 采用“纯 C 入口 + 宿主服务表”，插件不直接包含 ImGui 头或链接 `DSMImGui.dll`：

- `Register` 收到只读、带版本和 `structSize` 的 `DSMEditorHostServicesV1`，其中提供命令、菜单、面板、检查器和 UI 绘制函数表。宿主负责面板创建、停靠、输入、焦点、ImGui context/allocator 和实际 D3D12 提交。
- 插件只提交面板描述和回调，并通过 `DSMUiContext*` 加 C 函数绘制文本、按钮、输入框、树、属性和布局；`DSMUiContext` 及所有 UI 句柄均为不透明 C 类型，不暴露 `ImGuiContext`、`ImDrawList` 或 `ImGuiIO`。
- 面板回调只在 Editor UI 线程、模块处于已启动且令牌有效时调用。插件创建的长期状态必须带销毁回调或由宿主句柄拥有；令牌撤销后宿主不得继续调用旧 DLL 地址。
- 简单插件可以直接使用 C API；同仓库的 `RenderLabTools` 在内部使用 C++，通过 SDK 的 header-only 包装调用同一服务表。需要新的复杂控件或自定义 surface 时，通过版本化服务扩展提供，不把第三方 UI 类型加入稳定 ABI。

## 实施计划 (Implementation Plan)

所有里程碑都必须在默认构建保持可用的前提下独立落地。每个里程碑完成后，把真实结果写回本计划顶部恢复摘要和 `进展`，不得把未执行的验证写成已通过。

### M0：架构契约与基线冻结

目标：把边界、目标类型、允许依赖和迁移顺序写成稳定文档，在代码迁移前冻结基线。

文件：

- 新增 `Docs/Architecture/ModuleGraph.md`
- 新增 `Docs/Architecture/PluginAbi.md`
- 新增 `Docs/Architecture/ProjectModuleContract.md`
- 新增 `Docs/Architecture/StaticRegistrationInventory.md`
- 确认 `.gitignore` 已忽略生成的 `Engine/Binaries/`
- 更新本 ExecPlan 的决策记录和基线命令

行为：

- 记录所有当前 Xmake/CMake target、kind、输出、依赖和 staging 行为。
- 盘点每个依靠 `/WHOLEARCHIVE` 保留下来的工厂、Pass、RTTI 和静态自注册项，记录当前来源、目标模块以及 M3 后由哪个显式初始化/注册函数负责。
- 固化模块表、物理 DLL 表、允许依赖矩阵和禁止依赖。
- 固化三层契约：内部静态模块、same-build C++ 模块、Stable Plugin C ABI。
- 固化 `.dsmproj`、`*.runtime.json`、项目模块 `DSM_ProjectModule_GetApi`、失败回滚和路径解析规则。
- 固化源码插件 manifest 与生成部署 manifest 的字段边界，确保平台、架构、构建 ID 和相对产物路径只在构建输出层确定。
- 固化 Editor 插件宿主服务表、宿主绘制 UI 的 C ABI 所有权和线程规则。
- 固化插件 `hosts`/`loadPhase` 允许值与阶段顺序，以及 `LoadLibrary`/`GetApi`/`Register`/`Startup` 各阶段失败的事务回滚步骤。
- 明确哪些现有文件属于过渡结构，禁止在新代码中继续扩大这些依赖。
- 明确 `build/` 保存 CMake 中间产物与验证日志，`Engine/Binaries/` 保存 Engine 最终 Host、DLL、PDB 和运行库，二者都是生成目录。

完成标准：

- 文档能独立指导一个无状态开发者执行后续里程碑。
- 每个当前 target 都能映射到“迁移前临时角色”或“目标角色”。
- 静态注册清单中的每一项都有明确接管模块和初始化函数，不允许以“链接器可能保留”作为依据。
- Xmake 与 CMake 基线构建结果记录到本计划。

### M1：统一模块清单与依赖检查

目标：让 Xmake 与 CMake 不再各自手工维护模块关系。

文件：

- 新增 `Engine/BuildSystem/Modules.json`
- 新增 `Engine/BuildSystem/cmake/DSMModules.cmake`
- 新增 `Engine/BuildSystem/xmake/modules.lua`
- 新增 `Engine/Tools/VerifyModuleGraph.ps1`
- 更新根 `CMakeLists.txt`、`xmake.lua` 和现有子目录构建文件

`Engine/BuildSystem/Modules.json` 只描述 Engine 自有模块、可复用的目标模板和构建适配规则，不保存具体项目副本。至少描述：

- `id`、`type`（`static`/`shared`/`executable`/`interface`/`package`）
- `role`（`foundation`/`runtime`/`editor`/`project-runtime`/`editor-plugin`/`plugin`/`host`/`test`）
- `root`、`publicIncludes`、`privateIncludes`
- `publicDeps`、`privateDeps`
- `apiMacro`、`abi`（如有）
- `testedModules`（仅 `role=test` 可用，列出被测内部静态模块）
- `features`、`defines`、`outputGroup`
- `deploy` 规则或所属 deployment bundle

行为：

- Xmake/CMake 适配器读取同一清单，生成各自 target、include/link 传递和编译定义。
- 适配器扫描 `Projects/*/*.dsmproj`：读取 `runtime.modules` 并结合 `Projects/<Project>/Source/` 约定生成 `<Project>Module` target，按 `build.tools`/`build.tests` 生成工具和测试 target，再根据 `editor.plugins` 引用的 `.dsmplugin.json` 生成 Editor 工具插件 target；`Engine/BuildSystem/` 下不建立 `Projects/*.json`。
- `VerifyModuleGraph.ps1` 检查重复模块、未知依赖、循环、非法分层依赖、共享模块缺少 API 元数据和 deployment 漏项；只有 `role=test` 的 target 可以依赖 `testedModules` 中的内部静态模块，其他 target 直接链接时判定失败。
- `VerifyModuleGraph.ps1` 同时校验 `.dsmproj` 的公共 `projectId`、`runtime`/`editor`/`build` 分段 schema、分段内逻辑 ID、相对源码目录与推导出的 target、runtime manifest 和插件 manifest，发现重复、目录越界、分段错放或无法解析的 ID 时失败。
- 模块可以声明 `externalSystems`，例如 DXC、Streamline、ImGui，但这些不能伪装成普通内部依赖；DXC 等需要部署运行库的外部系统还要记录固定版本、头文件/导入库定位和运行文件清单，供 Xmake/CMake 共用。
- 先让现有目标进入清单并保持产物不变，再在后续里程碑替换链接形态。
- 根 `CMakeLists.txt` 与 `xmake.lua` 只保留薄转发入口；项目目录不再维护自己的 CMake/Xmake 文件。

完成标准：

- Xmake 与 CMake 得到相同 target 名称、kind、public/private 依赖和输出组。
- Xmake 与 CMake 都能仅从 `Engine/BuildSystem/Modules.json`、`Projects/*/*.dsmproj` 和插件 manifest 得到相同的项目 target 集合，不依赖每项目构建文件。
- `VerifyModuleGraph.ps1` 在正常和故意注入的循环依赖样例上给出预期结果。
- 默认与 Capture 构建保持通过，产物路径在这一阶段不发生行为回归。

### M2：拆分 Runtime 基础内部静态模块

目标：拆掉单一大 `DSMEngineCore`，先建立数学、核心、平台、RHI、基础渲染、资产、场景和具体渲染八类可并行静态模块。`DSMRuntime` 在 M3 随公共生命周期契约建立，`DSMProject` 在 M5 随 Project/Serializer 迁出 Editor 建立；M2 不创建空壳模块，完整十模块图在 M5 闭合。

模块文件迁移：

- `DSMMath`：`Runtime/Math` 中数学和 DirectXMath 内容。
- `DSMCore`：LogSystem、Config、ContentPaths、VirtualFileSystem、CpuTimer、Instrumentor、Event、Utils 和不依赖窗口类型的核心类型。
- `DSMPlatform`：Window、Input、PlatformUtils 和私有 GLFW 编译。
- `DSMGraphics`：`Runtime/Graphics` 中的 RHI 抽象接口、资源/描述符/命令合同和 `Graphics/D3D12` 实现。
- `DSMRenderCore`：`Render/Shader`、DXC、Shader cache、HLSL 布局、RenderGraph 等基于 RHI 的基础渲染框架。
- `DSMAssets`：Mesh、Material、Model、TextureManager、Geometry、Assimp、DDSTextureLoader 和 stb_image。
- `DSMScene`：Framework 的 Scene、GameObject 和 Component。
- `DSMRender`：基于 `DSMGraphics` 与 `DSMRenderCore` 的 Renderer、Forward/Deferred、CommonPass、PostEffect、Upscaler 和可选 Streamline 适配。

M2 不包含 `DSMProject` 与 `DSMRuntime` 的实现迁移；这两项分别按 M5 和 M3 的交付边界创建。

迁移约束：

- 先以现有源文件创建目标边界，确认无环，再分批移动目录，避免“一边移动文件一边改行为”。
- `MeshRenderer` 只持有 Assets 定义的资源句柄，不依赖 Renderer 实现。
- `DSMRender` 可以依赖 `DSMScene`，`DSMScene` 不能反向包含 Renderer、RenderGraph 或 Pass。
- `DSMRenderCore` 拥有 Shader、HLSL 数据布局和 RenderGraph 合同，并建立在 `DSMGraphics` 的 RHI 之上；Assets/Render 只依赖这些底层公共合同。具体 Renderer、管线和算法保留在 `DSMRender`，不得下沉到 RHI、Shader 或 RenderGraph。
- 所有 Runtime 静态模块只作为 `DSMEngine.dll` 私有依赖。RenderLab、Editor、项目和插件等产品 target 仍只链接 `DSMEngine.dll`；仅隔离的单元测试 EXE 可按 `testedModules` 链接被测模块。

过渡兼容：

- M2 可以暂时继续由 `DSMEngine.dll` 生成兼容导出表，但导出脚本必须接受多个内部静态库输入，不能为了兼容重新合并回一个来源库。
- 兼容导出只作为 M2 的临时状态，必须在 M3 删除。

完成标准：

- `DSMEngineCore` 不再承载全部 Runtime 源文件。
- Xmake/CMake 都构建出相同静态模块集合，模块之间无环。
- M2 产物包含上述八个基础模块；`DSMProject`、`DSMRuntime` 未被空壳化，其建立与验收分别在 M5、M3 完成。
- RenderLab、Editor、项目和插件等产品产物的二进制依赖没有出现内部静态库；测试 EXE 只允许出现其 `testedModules` 声明的测试依赖。
- 现有 RenderLab/Editor/RenderGraph/TemporalAA 运行验证通过。

### M3：收敛 `DSMEngineRuntime.dll` 公共 Facade

目标：把“导出所有 Runtime C++ 符号”的技术兼容层替换为可维护的显式公共 API，并把 Runtime target/输出从 `DSMEngine` 更名为 `DSMEngineRuntime`。

文件：

- 新增或整理 `Engine/Source/Public/DSM/Engine/...`
- 新增 `Engine/Source/Runtime/DSMRuntime/`，承载 `EngineHost`/`EngineServices` 实现和显式模块初始化入口
- 新增 `DSMEngineAPI.h` 的版本常量和 `DSM_RUNTIME_API`
- 新增 `EngineHost`、`EngineServices`、`FrameContext`、`RenderPipeline` 等公共契约；`Project` 公共契约延后到 M5，与 `DSMProject` 实现同时交付
- 修改 Engine 构建适配，将共享库 target/输出由 `DSMEngine` 改为 `DSMEngineRuntime`，并更新所有产品调用方的导入目标
- 删除或停止依赖 `Engine/Tools/GenerateStaticLibraryExportDef.ps1`

行为：

- `DSMEngineRuntime.dll` 只导出 `Public/` 中标记 `DSM_RUNTIME_API` 的函数、类型和版本入口。
- 内部静态模块不再 `/WHOLEARCHIVE`；逐一按 `StaticRegistrationInventory.md` 转为 `DSMRuntime`/`DSMRenderCore`/`DSMRender` 等归属模块的显式初始化函数，只有确需保留全部对象的局部目标才使用 object library。
- RenderLab 不再在 `main.cpp` 中直接实例化 Forward/Deferred Pipeline 和 header-only Pass。
- 项目模块通过公共 `IRenderPipelineFactory` 或等价扩展点注册自己的管线。
- 运行服务通过显式上下文或只读服务表提供，逐步移除对 `sm_GlobalContext` 的新增使用。
- 保留必要的同版本 C++ 接口，但不在公共 API 中暴露拥有所有权的 STL 容器和第三方类型。

完成标准：

- `DSMEngineRuntime.dll` 导出表由显式 API 构成，不再出现整库符号扫描产物。
- `DSMRuntime` 正式成为 Runtime 生命周期和服务编排模块，并接管 `DSMEngineRuntime.dll` 的显式初始化入口。
- 迁移前的现有 RenderLab 入口和 `DSMEditor.dll` 等产品只从 `DSMEngineRuntime.dll` 导入；内部单元测试可按例外链接 `testedModules`。RenderLab 的进程入口在 M5 迁入引擎 Host。
- 现有场景、TAA、DLSS、RenderGraph 行为不回退。
- 无 `/WHOLEARCHIVE:DSMEngineCore.lib` 和统一 `.def` 自动导出依赖。

### M4：隔离 UI 与第三方依赖

目标：Engine 核心不依赖 Editor UI，第三方库由对应模块私有适配。

文件：

- 新增 `Engine/Source/Editor/DSMImGui/` 和 `DSMImGui` SHARED target
- 修改 `RendererDX12`、`WindowUI`、`EditorUI`、`Project` 和所有第三方 include
- 更新 `Engine/ThirdParty/CMakeLists.txt`、`Engine/ThirdParty/xmake.lua`
- 删除或退役 `EngineThirdParty` target

行为：

- 在 `DSMEngineRuntime` 公共层增加通用 overlay 注册接口，不出现 ImGui 类型。
- 将 ImGui D3D12 渲染、输入桥、context/allocator 和 setup/teardown 移入 `DSMImGui.dll`。
- `RendererDX12` 只调用 overlay 接口；不再包含 `imgui.h`、ImGuizmo 或 Editor 头文件。
- ImGuizmo 与 ImGui core 一起编译进 `DSMImGui.dll`，确保它们访问唯一的 `GImGui` context；该 DLL 只属于 EditorHost 运行闭包，Runtime Host 不加载。
- GLFW 私有进入 `DSMPlatform`，项目、Editor 和公共头不得直接调用 GLFW。
- Assimp、DDSTextureLoader、stb_image 私有进入 `DSMAssets`。
- DXC 私有进入 `DSMRenderCore`；Xmake 与 CMake 统一使用引擎固定版本的同一套 DXC 头文件、导入库和运行库，初始版本沿用 Xmake 当前的 `directxshadercompiler 1.8.2405`，不再让 CMake 隐式回退到 Windows SDK DXC。
- Streamline 只在可选 Upscaler 适配模块内出现；`DSM_ENABLE_STREAMLINE` 不再作为全体模块的全局定义。
- entt、json、spdlog 按私有需求传递，不产生单独 DLL。
- 不修改 vendor 源码；宏和编译选项放在仓库自有适配层。

完成标准：

- `DSMEngineRuntime.dll` 不依赖 `DSMImGui.dll`、`DSMEditor.dll` 或 ImGui/ImGuizmo 头。
- 不启动 Editor 的 `DSMEngine.exe` 及其项目运行包不加载 `DSMImGui.dll`。
- `EngineThirdParty.dll` 不再被任何目标链接或部署。
- ImGui context、allocator 在 Editor 和 overlay 之间唯一，默认/Capture 构建均通过。
- Xmake 与 CMake 解析到同一 DXC 版本和文件集合，`dxcompiler.dll`/`dxil.dll` 来源一致。

### M5：引擎侧 Host 与项目模块加载

目标：把进程入口迁入引擎，让项目只交付可加载模块；解耦 Editor、运行时 Host 和项目可执行文件。

文件：

- 新增 `Engine/Source/Runtime/Launch/main.cpp`（`DSMEngineHost`，输出 `DSMEngine.exe`）、启动参数和项目加载流程
- 新增 `Engine/Source/Editor/Launch/main.cpp` 和 `Engine/Source/Editor/DSMEditor/` 公共内容
- 新增 `Engine/Source/Public/DSM/ProjectModuleApi/` 项目模块 C ABI、版本定义和 schema
- 新增 `Engine/Source/Runtime/DSMProject/` 并迁移 `Project`、Serializer、项目路径和项目加载实现
- 新增由 `DSMProject` 实现的 `Project` 公共契约，与 M3 的 Engine 生命周期契约衔接
- 项目运行源码收敛为 `RenderLabModule` 等项目 Runtime 模块，移除项目侧 `main.cpp/WinMain`
- 取消 `RenderLab`、`RayTracing`、`GaussianSplatting` 等项目名 EXE 包装目标；项目构建只产出 Runtime 模块、Editor 工具插件和生成 manifest
- 更新 Engine 构建适配、根 `xmake.lua`/CMake 薄转发入口和 presets；项目目录不新增 CMake/Xmake 文件

行为：

- `DSMEngine.exe` 与 `DSMEditorHost.exe` 的入口函数、参数解析、模块加载和主循环全部由 Engine 维护。
- `DSMEngine.exe` 同时接收 `--project` 和 `--runtime-manifest`：前者指定项目数据目录，后者按逻辑 ID 查找项目 Runtime 模块；无参数时报告用法错误。
- 项目不提供 `main/WinMain`；`RenderLabModule.dll` 只实现模块查询、`Register`、`Startup` 和 `Shutdown`。
- `RenderLabModule.dll` 只导出无副作用的 `DSM_ProjectModule_GetApi`；Host 读取描述后、调用 `Register`/`Startup` 前完成 manifest/二进制双端版本与构建 ID 校验，并实现部分初始化失败时的逆序回滚。
- `RenderLabModule.dll` 通过公开服务注册项目类型、管线工厂、场景/游戏回调和验证命令，不直接调用项目入口。
- 项目不再定义 `RenderLabEditor` 一类模块。项目专用 Editor 功能在 M6 通过 `RenderLabTools` 项目自有 Editor 工具插件接入，由 EditorHost 按 `.dsmproj` 声明加载。
- `DSMEngine.exe` 只加载项目 Runtime 模块，不链接或加载 `DSMEditor.dll`、`DSMImGui.dll` 或 `RenderLabTools`。
- M5 的 EditorHost 只加载自身基础设施和同一项目 Runtime 模块，不提前实现项目 Editor 工具插件加载；项目插件管理器、`RenderLabTools` 接入和对应验证统一放在 M6，避免在插件 SDK 存在前引入第二套加载逻辑。
- `.dsmproj` 继续只保存项目数据；DLL 解析来自生成的 `RenderLab.runtime.json` 和逻辑模块 ID，不写死绝对路径或依赖当前工作目录。
- 项目 `Binaries` 的 Runtime 输出只保存 `RenderLabModule.dll` 和 `RenderLab.runtime.json`，不复制 Engine EXE，也不混入 `RenderLabTools`；Editor 工具插件进入独立插件输出目录。唯一 Runtime 可执行文件始终是 `Engine/Binaries/<Config>/DSMEngine.exe`。
- `DSMEngine.exe` 和 `DSMEditorHost.exe` 都支持 headless/验证模式，用于自动化。

完成标准：

- `Projects/RenderLab`、`Projects/RayTracing`、`Projects/GaussianSplatting` 中不存在 `main()`、`wmain()` 或 `wWinMain()` 实现。
- `Engine/Binaries/Debug/DSMEngine.exe --project Projects/RenderLab/RenderLab.dsmproj --runtime-manifest Projects/RenderLab/Binaries/Debug/RenderLab.runtime.json --validate-runtime` 可启动并退出 0。
- 不兼容模块、缺失导出、版本不符、`Register`/`Startup` 中途失败均由契约测试验证，失败后不进入帧循环且已加载模块按逆序释放。
- `Projects/RenderLab/Binaries/Debug/` 不存在 `RenderLab.exe`；同一个 `DSMEngine.exe` 可通过切换 `--project`/`--runtime-manifest` 启动 RenderLab、RayTracing 和 GaussianSplatting。
- `DSMEditorHost.exe --headless --validate-project Projects/RenderLab/RenderLab.dsmproj --runtime-manifest Projects/RenderLab/Binaries/Debug/RenderLab.runtime.json` 可启动并退出 0。
- `dumpbin /dependents Engine/Binaries/Debug/DSMEngine.exe` 不包含 `DSMEditor.dll`、`DSMImGui.dll` 或内部静态模块。
- RenderLab、RayTracing、GaussianSplatting 在 `DSMEngine.exe` 与 EditorHost 中加载同一项目 `Module.dll`。
- 项目运行目录不存在 `RenderLabTools`、`RayTracingTools`、`GaussianSplattingTools` 或其他 Editor 插件。
- Editor 核心不包含 RenderLab/RayTracing 专用类型。
- `DSMProject` 正式建立后，目标内部模块集合完整闭合；`Projects/*/Source`、Editor 和项目插件不直接依赖任何内部静态模块。

### M6：插件 SDK、版本协商与生命周期

目标：建立可供长期维护和第三方接入的插件契约。

文件：

- 新增 `Engine/Source/Public/DSM/PluginApi/` 纯 C API、版本定义、manifest schema 和 header-only C++ 包装
- 新增 Engine/Editor 插件加载器、服务表、能力注册和卸载令牌
- 新增 `Engine/Plugins/SamplePlugin/`
- 新增 `Projects/RenderLab/Plugins/RenderLabTools/` 作为首个项目自有 Editor 工具插件
- 新增 `Engine/Tests/Contract/PluginContractTests.cpp`

行为：

- 插件入口为 `DSM_PLUGIN_EXPORT` 纯 C 函数，返回 ABI 大小、插件描述和函数表。
- `DSMEditor.dll` 是插件宿主 C API 的唯一导出模块，新增显式 `DSM_EDITOR_API` 与插件宿主 API 宏；移除 `DSMEditor` 的自动导出全部符号规则。SDK 向插件分发 C ABI 头、schema 和 header-only 包装，EditorHost 自己使用对应导入库调用宿主实现。
- BuildSystem 把源码 `.dsmplugin.json` 展开生成到对应加载目录，补齐 `target`、构建 ID、相对模块路径和产物摘要；源码 manifest 不包含具体输出平台或绝对路径。
- 加载器只读取生成的部署 manifest，校验 ID、版本、Host、平台、架构、构建 ID、产物摘要、依赖、能力冲突和加载阶段。
- 加载器按 `hosts`/`loadPhase` 矩阵筛选插件，并按阶段、依赖拓扑和稳定 ID 排序；任何阶段失败都执行前述事务回滚，不进入半加载状态。
- Engine 向插件提供服务：日志、配置、线程/任务、资产、渲染设备、场景和项目读取接口。
- Editor 向插件提供宿主服务表：命令、宿主绘制的面板/菜单/检查器 UI、资产导入器和事件订阅；插件不接收也不传递 ImGui、ImDrawList 或 STL 对象。
- 插件注册任何能力都必须返回卸载令牌；重复 ID、缺失依赖和 ABI 不匹配必须给出可诊断错误。
- `Shutdown` 期间禁止创建新任务或向宿主提交回调；卸载前验证令牌已全部归还。
- SamplePlugin 演示菜单项、Editor 面板、Engine 服务和可撤销注册。
- `RenderLabTools` 通过同一插件 SDK 的宿主服务表注册并绘制 RenderLab 专用面板、检查器和命令，只在 EditorHost 中加载；DLL 不直接链接 `DSMEditor.dll` 或 `DSMImGui.dll`，实际代码由 EditorHost 代为实现。
- 不兼容 Major、错误 Host、错误目标平台/架构、构建 ID 或产物摘要不匹配的测试插件必须被拒绝，且在调用插件代码前失败。

完成标准：

- SamplePlugin 可以从命令行加载、执行最小测试，并在注销全部注册后安全卸载。
- `RenderLabTools` 只依赖 `Sdk/` 中的公开 C ABI、schema 与包装头构建，不直接链接 `DSMEditor.dll`/`DSMImGui.dll`，通过 EditorHost 传入的服务表工作；Runtime 运行目录不包含它。
- 不兼容插件、重复 ID、循环依赖和缺失依赖均有确定性错误码/诊断。
- 非法 `hosts`/`loadPhase`、`LoadLibrary`/`GetApi` 失败以及 `Register`/`Startup` 中途失败均有契约测试，验证已加载模块按逆序清理且不留下宿主回调。
- 插件卸载后，Editor 关闭前不再触发插件地址中的回调。
- 插件 SDK 只包含公开 C ABI、schema 和 header-only 包装，不包含 Engine private 路径或 Editor/ImGui 导入库。
- `dumpbin /exports DSMEditor.dll` 只包含显式 `DSM_EDITOR_API` 和插件宿主 C API，不包含自动导出的内部 C++ 类型与实现符号。

### M7：统一产物、开发期运行目录、SDK 与验证入口

目标：让开发期运行目录、插件输出和后续打包输入的闭包由清单驱动，不再靠每个目标手工维护复制列表。本阶段不实现正式发布打包。

文件：

- 扩展 `Engine/BuildSystem/Modules.json` 的 deployment/SDK 元数据
- 更新 Xmake/CMake staging helper
- 更新 `Engine/Tools/dsm.ps1`
- 更新 `CMakePresets.json`
- 确认 `.gitignore` 将 `Engine/Binaries/` 作为生成的 Engine 运行产物目录
- 更新 `AGENTS.md`、`Docs/Verification.md`、`Docs/Knowledge/DynamicLinking.md`
- 新增 `Docs/Architecture/ModuleGraph.md`、`Docs/Architecture/PluginAbi.md`、`Docs/Architecture/ProjectModuleContract.md` 的最终内容

行为：

- deployment 解析器根据 target 依赖和插件依赖生成开发期闭包，复制 DLL、PDB、manifest 和外部运行库。
- `DSMEngine.exe`、`DSMEditorHost.exe` 和插件输出目录不再手写每个 DLL 的复制列表。
- Engine 输出目录生成唯一的 `DSMEngine.exe`、Host DLL 和运行库闭包；项目输出目录只生成 `RenderLabModule`、`RenderLab.runtime.json` 及按需生成的 Editor 工具插件，不复制 Runtime EXE，也不复制 `.dsmproj`/`Content`。
- Engine 插件按加载角色进入 `Engine/Binaries/<Config>/Plugins/` 或 `EditorPlugins/`；项目插件只进入项目输出的 `EditorPlugins/`，Host 只扫描与自身角色对应的生成目录。
- 模块与插件清单保留角色、Host、加载阶段、依赖、ABI、实际目标平台/架构、构建 ID 和相对路径，保证未来打包器可以复用闭包结果，而不需要改造运行时模块模型。
- SDK 输出拆为 `Engine/Binaries/<Config>/Sdk/`（Include、Schema、Samples）和 `ImportLibs/`（仅宿主及同构建组件使用的 `DSMEngineRuntime.lib`、`DSMEditor.lib`、`DSMImGui.lib`）；插件 SDK 不包含 Editor/ImGui 导入库。
- `Engine/Tools/dsm.ps1` 增加模块图检查、EditorHost 启动、项目验证和插件验证入口。
- Xmake/CMake preset 生成相同命名和输出组。
- 更新项目 `AGENTS.md`，使“当前架构事实”在迁移完成后与新结构一致。

完成标准：

- 从空构建目录可分别用 Xmake 和 CMake 生成相同模块边界与等价开发期运行清单。
- 每个 Engine EXE/插件目录的依赖闭包完整，不依赖 PATH 或父目录。
- `Engine/Binaries/<Config>/` 只有一个 Runtime EXE：`DSMEngine.exe`；任何 `Projects/*/Binaries/` 内都不存在项目名 EXE。
- Runtime 运行目录自动排除 Editor 工具插件，Editor 工具插件目录不会反向进入 Runtime 闭包。
- SDK 样例插件只使用 SDK 输出即可编译和加载。
- SDK 样例的构建配置显式不链接 `DSMEditor.lib` 或 `DSMImGui.lib`，EditorHost 以服务表加载后完成验证。
- `VerifyModuleGraph.ps1` 作为构建前 gate 通过。
- Xmake 与 CMake 的开发期运行目录包含相同版本和哈希的 DXC 运行文件。

### M8：后续阶段——模块级热重载（不纳入本次交付）

目标：为以后在 EditorHost 中实现项目 Runtime 模块、项目自有 Editor 工具插件和通用插件的重编译、DLL 替换及重新加载保留清晰边界。本阶段不新增 `Reload` 命令，不实现替换文件或自动触发构建的工作流，也不把这些能力作为 M0-M7 的验收门槛。

本次架构必须保留的预留约束：

- 模块注册的命令、面板、回调、服务和对象都记录所属模块与可撤销令牌，不把裸函数地址作为永久宿主状态。
- 模块管理器记录依赖顺序，统一释放路径能够按反向依赖注销模块并闭合异步任务边界。
- 模块创建且交给宿主长期持有的对象有明确的销毁回调或所有者，不依赖 DLL 卸载时由全局析构器兜底。
- manifest 每次加载都重新读取并校验，模块入口契约不假设同一 ID 在进程生命周期内只能加载一次。
- 加载器把“发现、兼容性校验、加载、注册、启动、关闭、注销、释放”分开，后续热重载复用这些阶段，不复制退出路径。
- Engine 内部静态模块以及 `DSMEngineRuntime.dll` 更新始终走完整构建和重启，不属于未来可热卸载对象。

后续真正实现热重载时再增加 EditorHost 模块管理器、显式 `Reload` 命令和对应集成测试；届时至少满足：

- 重载前暂停使用目标模块的命令、面板和回调，显式销毁其创建的对象。
- 先卸载 DLL，再允许外部构建步骤重编译，随后重新校验 manifest 并加载。
- 依赖该模块的插件按反向顺序一并卸载，完成后再按拓扑顺序重新加载。
- 宿主仍持有未释放令牌、未完成异步任务或注册对象时拒绝卸载并报告调用方。
- 重复 10 次加载/卸载不出现崩溃、宿主残留回调或模块句柄泄漏。

## 验证 (Validation)

默认工作目录：仓库根目录 `E:\Code\DSMEngine`。若环境变化，以 `git rev-parse --show-toplevel` 返回目录为准。

每个里程碑的验证产物放在：

```text
build/verification/plugin-architecture/<milestone>-<timestamp>/
```

至少记录 `status.raw.json`、失败/成功日志和必要的依赖/导出摘要，不把大型日志放入 `Docs/`。

基础构建矩阵：

```powershell
xmake f -m debug --dsm_streamline=y
xmake
xmake f -m debug --dsm_streamline=n
xmake build RenderLabModule
xmake f -m debug --dsm_streamline=y
```

VS 18 使用其内置 CMake；PATH 中的旧版 CMake 不作为 VS 18 preset 的有效验证工具：

```powershell
$cmake = 'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
& $cmake --preset renderlab
& $cmake --build --preset renderlab-debug
& $cmake --preset renderlab-capture
& $cmake --build --preset renderlab-capture-debug
```

计划完成后的稳定入口应至少包括：

```powershell
xmake build DSMEngineRuntime
xmake build DSMEditor
xmake build DSMEngineHost
xmake build DSMEditorHost
xmake build RenderLabModule
xmake build RenderLabTools
xmake build RayTracingModule
xmake build GaussianSplattingModule
xmake build DSMSamplePlugin

.\Engine\Tools\dsm.ps1 check Projects\RenderLab\RenderLab.dsmproj
Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --validate-runtime
Engine\Binaries\Debug\DSMEditorHost.exe --headless --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --validate-project
Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-plugin DSMSamplePlugin
```

命令最终名称可以在 M1/M5 固化，但必须同时写入 Xmake、CMake preset、`Engine/Tools/dsm.ps1` 和本计划；未最终固化的入口要在对应里程碑记录实际命令。

依赖与边界检查：

- `dumpbin /dependents Engine/Binaries/Debug/DSMEngine.exe` 不包含 `DSMEditor.dll`、`DSMImGui.dll` 或内部静态模块。
- `dumpbin /dependents DSMEngineRuntime.dll` 不包含 `DSMImGui.dll`、`DSMEditor.dll`。
- `dumpbin /dependents DSMEditorHost.exe` 包含 `DSMEditor.dll`，并按其依赖加载 `DSMImGui.dll`/`DSMEngineRuntime.dll`。
- `dumpbin /exports DSMEngineRuntime.dll` 只包含显式 `DSM_RUNTIME_API` 与必要数据符号，不包含整库扫描的 Pass/STL/内部工具符号。
- `dumpbin /exports DSMEditor.dll` 只包含显式 `DSM_EDITOR_API` 与插件宿主 C API，不包含自动导出的内部 C++ 符号。
- Capture 配置的 `DSMEngineRuntime.dll` 不导入 `sl.interposer.dll`，默认配置仍可初始化 Streamline/DLSS。
- 项目 Editor 工具插件和通用插件只从 `Engine/Source/Public/DSM/` 的公开契约根编译。
- `Projects/*/Source` 中不存在进程入口函数，`Projects/*/Binaries` 中不存在项目名 EXE；所有项目共享同一个 `DSMEngine.exe` 入口代码。
- 项目 Runtime 模块不依赖 `DSMEditor.dll` 或 `DSMImGui.dll`。
- 只有 `role=test` 且声明 `testedModules` 的不部署测试 EXE 可以链接内部静态模块；对任何产品 target 的同类链接均由模块图检查拒绝。

行为检查：

- 默认 RenderLab：启动日志确认 Streamline/DLSS 初始化，项目、标题、ImGui 布局和日志路径验证通过。
- Capture RenderLab：不加载 Streamline，项目与单帧渲染验证通过。
- `DSMEngine.exe`：不带 Editor 启动项目，日志确认已加载对应项目 `Module.dll` 并执行项目注册。
- EditorHost/PIE：加载同一项目 Runtime 模块，并按项目声明加载 `RenderLabTools` 等 Editor 工具插件。
- EditorHost：打开 RenderLab 场景，`RenderLabTools` 提供的项目专用面板/命令可见；SamplePlugin 面板和菜单可操作。
- 插件错误路径：错误 ABI、重复 ID、循环依赖、缺失依赖和卸载时未归还令牌均有测试。
- 模块生命周期预留：项目模块和插件的全部注册都能按所属模块与令牌反向撤回，进程关闭后不再调用已卸载模块地址；编辑器内替换 DLL 与重复重载属于后续 M8，不纳入本次验收。

文档与差异检查：

```powershell
git diff --check
```

还需人工核对：

- `AGENTS.md` 中的当前架构描述与完成后的产物一致。
- `Docs/Architecture/ModuleGraph.md` 的依赖图与 `Engine/BuildSystem/Modules.json` 一致。
- `Docs/Architecture/PluginAbi.md` 的版本和生命周期规则与插件头一致。
- `Docs/Architecture/ProjectModuleContract.md` 的 schema、ABI、回滚步骤与项目模块头一致。
- `Docs/Knowledge/DynamicLinking.md` 不再描述已退役的 `DSMEngineCore` 整库导出或 `EngineThirdParty`。

### 2026-12-21 实际验证证据

默认工作目录为 `E:\Code\DSMEngine`。下列命令均已实际执行并以退出码 0 结束：

1. 模块图与生成同步：
   - `pwsh -File Engine\Tools\VerifyModuleGraph.ps1 -ProjectFile Projects\RenderLab\RenderLab.dsmproj`
   - 结果：`24` 个 Engine 模块、`3` 个项目、`2` 个插件；生成文件与源声明一致。
2. Xmake Debug 默认全量：
   - `xmake f -m debug --dsm_streamline=y -y`
   - `xmake -y`
   - 结果：全量构建通过；清理旧生成目录后从空 `Engine/Binaries` 与 `Projects/*/Binaries` 重新生成。
3. Xmake Debug Capture 全量：
   - `xmake f -m debug --dsm_streamline=n -y`
   - `xmake -y`
   - 结果：全量构建通过；Capture Runtime 不依赖 `sl.interposer.dll`。
4. Host 与项目：
   - `Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --validate-runtime`
   - `Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json`
   - `Engine\Binaries\Debug-Capture\DSMEngine.exe --no-streamline --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug-Capture\RenderLab.runtime.json --validate-runtime`
   - `Engine\Binaries\Debug-Capture\DSMEditorHost.exe --headless --validate-project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug-Capture\RenderLab.runtime.json`
   - `pwsh -File Engine\Tools\dsm.ps1 validate Projects\RenderLab\RenderLab.dsmproj -Configuration Debug`
   - 结果：RenderLab 模块加载、484 个对象、Sponza100Lights 场景与 RenderLabTools 插件验证通过。
5. 单元与契约：
   - `VirtualFileSystemTests.exe`、`SceneBoundsTests.exe`、`RenderGraphCompilerTests.exe`、`PluginContractTests.exe` 直接运行通过。
   - `ShaderCacheTests.exe`、`RenderGraphTests.exe`、`TemporalAATests.exe` 真实 GPU 直接运行通过；测试产生的 Streamline 标准输出较长，ExecPlan 仅记录退出码为 0 与通过结论。
   - `.github` 对应 PowerShell 测试：`Engine\Tests\Tools\TestVerify.ps1`、`Engine\Tests\Tools\TestRepositoryHygiene.ps1` 通过。
6. CMake（VS 18 自带 CMake）：
   - `cmake --preset renderlab`、`cmake --build --preset renderlab-debug` 通过。
   - `cmake --preset renderlab-capture`、`cmake --build --preset renderlab-capture-debug` 通过。
   - `cmake --build build\cmake\renderlab --config Debug --target PluginContractTests --parallel` 构建并运行通过；`DSMSamplePlugin` CMake 目标构建并由 EditorHost 验证通过。
   - `Engine\Tools\dsm.ps1 build Projects\RenderLab\RenderLab.dsmproj -BuildSystem xmake` 与 `-BuildSystem cmake` 均完成配置和多目标构建并通过。
7. SDK：
   - `Engine\Tools\StageSdk.ps1 -Configuration Debug` 与 `-Capture` 通过。
   - `Engine\Tools\VerifySdkSample.ps1 -Configuration Debug` 与 `-Capture` 通过；独立 `cl.exe` 只引用 `Sdk/Include`，`dumpbin` 确认无 `DSMEditor.dll`/`DSMImGui.dll`/`DSMEngineRuntime.dll` 依赖，并由 EditorHost 加载。
8. 导出与依赖审计（`dumpbin`）：
   - `DSMEngineRuntime.dll`：641 个显式导出，Assimp/pugixml/stb 导出为 0；默认依赖 `sl.interposer.dll`，Capture 不依赖；两者均不依赖 `DSMEditor.dll`/`DSMImGui.dll`。
   - `DSMEngine.exe`：不依赖 `DSMEditor.dll`/`DSMImGui.dll`；`DSMEditor.dll` 显式导出 11 个符号且依赖 `DSMImGui.dll`。
   - `RenderLabModule.dll` 唯一导出 `DSM_ProjectModule_GetApi`；`DSMSamplePlugin.dll` 唯一导出 `DSM_GetPluginApi`。
   - `Projects/*/Binaries/` 中项目 EXE 数量为 0；旧 `EngineThirdParty.dll`、`DSMEngine.dll` 残留数量为 0；RenderLab 项目 Debug 目录只包含 `RenderLabModule.dll/.pdb`、`RenderLab.runtime.json`、`RenderLabTools.dll/.pdb/.dsmplugin.json`。
9. 文档与差异：
   - `Engine\Tools\Verify.ps1 -Gate docs -Task final-docs` 通过（等价 `git diff --check`）。
   - 最终文档扫描确认当前有效的 `AGENTS.md`、`README.md`、`Docs/Verification.md`、`Docs/Knowledge/DynamicLinking.md` 与三份架构契约不再把旧 `DSMEngineCore`/`EngineThirdParty`/项目 EXE 描述为当前实现。
10. 无 `pwsh` 回退回归：
   - 将子进程 PATH 限制为 `System32`/`Windows`，强制重编 `DSMContractLeakToken`、`RenderLabTools`、`RenderLabModule`、`DSMEngineHost` 全部通过；证明 Windows PowerShell 5.1 回退可完成插件 manifest、项目 runtime manifest 与运行闭包 staging。

说明：上面“旧生成目录清理后全量构建”覆盖默认与 Capture；之后修改的插件 `buildTarget` 字段和双 Host 阶段校验已重新执行默认/Capture Xmake 构建、两套 CMake preset、插件 staging、契约测试、SDK 样例与最终 `dumpbin` 审计。

## 进展 (Progress)

- [x] 已读取 `AGENTS.md` 和 `PLANS.md`。
- [x] 已盘点当前 `DSMEngineCore`、`DSMEngine`、`DSMEditor`、`EngineThirdParty`、项目与测试目标。
- [x] 已确定目标为“内部静态模块 + 少量物理 DLL + Stable Plugin C ABI”。
- [x] 已确定进程入口迁入 Engine 侧 Host，项目只提供可加载模块和项目描述。
- [x] 已创建本 ExecPlan。
- [x] M0：架构契约、注册清单、Xmake/CMake 基线记录已建立。
- [x] M1：`Engine/BuildSystem/Modules.json`、Xmake/CMake 适配器、项目/插件生成规则与 `VerifyModuleGraph.ps1` 已建立并通过检查；生成文件同步校验通过。
- [x] M2：十个 Runtime 内部静态模块已闭合，对象闭包只进入 `DSMEngineRuntime.dll`。
- [x] M3：`DSMEngineRuntime.dll` 关闭自动导出与 `/WHOLEARCHIVE`，显式导出 641 个 Public API 符号，无 Assimp/pugixml/stb 泄漏。
- [x] M4：`DSMEngineRuntime` 不依赖 Editor/ImGui；`DSMImGui.dll` 共享唯一 ImGui context/allocator，`DSMEditor.dll` 显式导出 11 个符号，`EngineThirdParty.dll` 已退役。
- [x] M5：`DSMEngine.exe` 与 `DSMEditorHost.exe` 已接管入口；项目 `main` 和项目构建文件已删除；RenderLab/RayTracing/GaussianSplatting 模块由同一 Host 加载，RenderLab 场景验证 484 个对象。
- [x] M6：插件 manifest/ABI/版本/哈希/依赖/阶段校验、服务表、注册令牌、事务回滚和卸载保护已实现；SamplePlugin、RenderLabTools 与契约测试通过。
- [x] M7：统一 staging、SDK 分离、Xmake/CMake 目标生成、`Engine/Tools/dsm.ps1`、验证入口与文档已收口；默认/Capture 与 SDK 独立样例通过。

后续扩展，不纳入当前交付：M8 项目 Runtime 模块、项目自有 Editor 工具插件和通用插件热重载。

最终状态：`Engine/BuildSystem/Modules.json` 与 `.dsmproj`/插件 manifest 成为目标图真源；Engine 与项目分别拥有自己的 Content、Plugins、Source、Tools、Tests；项目输出目录仅保留模块/插件产物与 manifest，Engine 输出目录承载唯一 Host、Engine DLL、运行库闭包、闭包清单和 SDK。`Engine/ThirdParty/imgui` 既有 dirty 状态保持未动，未修改任何 vendor 源码。

## 意外与发现 (Surprises & Discoveries)

- 当前 `DSMEngineCore` 静态库 + `DSMEngine.dll` whole-archive 方案已经消除了 Runtime 非 inline 代码的多 PE 复制，适合作为迁移基线，但 `/WHOLEARCHIVE` 与静态库 `.def` 扫描仍是过渡实现。
- `DSMEngine.dll` 当前导出约三万个符号；在 M3 显式 API 完成前，不能把该导出表当作稳定 SDK。
- Renderer 直接使用 ImGui/ImGuizmo，Project/Serializer 位于 Editor，导致 Runtime/Editor 物理分离后仍保留源码级耦合。
- ImGui context、allocator 和全局状态要求 Engine overlay 与 Editor 共享同一个实现 DLL；不能分别静态吸收。
- Streamline、DXC 等第三方运行库需要和可执行文件同目录部署；模块化后部署闭包必须由清单统一生成，不能由每个新插件自行处理。
- VS 18 需要其内置 CMake；旧 PATH 版本会拒绝 `Visual Studio 18 2026` 生成器。
- 当前 RenderLab、RayTracing、GaussianSplatting 各自拥有 `main.cpp` 并直接驱动 Editor，与目标“引擎提供进程入口、启动后加载项目代码”不符；该职责必须在 M5 迁移到 Engine Host。
- Xmake 描述阶段沙箱不提供 `os.execv`，因此 Xmake 不把源声明扫描伪装成配置期魔法；`GenerateXmakeProjectData.ps1` 生成 `generated_projects.lua`，`VerifyModuleGraph.ps1` 以临时重生成对比强制防止漂移，CI 与 `dsm.ps1` 在构建前执行该 gate。
- CMake Capture 首次链接时暴露出 `DSMEngineRuntime` 缺少对 `d3d12/dxgi` 的直接链接；默认配置只是被 `sl.interposer.lib` 间接补齐，已在 `Engine/CMakeLists.txt` 显式声明。
- Capture Xmake 首次构建时 `Modules.json` 里的裸 `DSM_ENABLE_STREAMLINE` define 覆盖了配置值 `0`，已把 feature 与 compile define 分离；Capture 重新全量构建通过且 `sl.interposer.dll` 依赖消失。
- ImGuizmo 的模板实现直接访问 ImGui `GImGui`；若单独放入 `DSMEditor.dll`，跨 DLL 会出现不同 context/global 地址风险。最终与 ImGui core 同置 `DSMImGui.dll`，该 DLL 只在 EditorHost 闭包中。
- 插件源码 manifest 与部署 manifest 最初复用 `target` 键但类型不同（字符串 vs 对象），容易让生成器误覆盖；最终源码统一使用 `buildTarget`，部署使用 `target.os/architecture`。
- 并行全量构建时多个目标会同时向同一输出目录 staging 运行库；`StageRuntimeClosure.ps1` 增加同文件快速跳过与重试，解决共享 DLL 被同时写入的锁冲突。
- 项目 Runtime 模块导入库/exp/ilk/compile PDB 属于链接中间物；manifest staging 后只保留 DLL、PDB、部署 manifest，项目 `Binaries` 目录不混入 Host/Engine 产物。
- RayTracing 与 GaussianSplatting 的旧专用算法实现尚未迁移到公开项目管线扩展点，当前最小模块使用内置 Forward 管线完成 Host 边界与生命周期验证；已登记到 `Docs/ExecPlans/TechDebtTracker.md`，不在本计划“不重写渲染算法”范围内强行移植。
- 部分终端没有把 PowerShell 7 的 `pwsh.exe` 放入 Xmake 子进程 PATH；现在 Xmake 在 PATH 和标准安装目录中查找 `pwsh.exe`，找不到时回退到系统自带 Windows PowerShell 5.1。四个 Xmake 构建钩子脚本使用 UTF-8 BOM，并去除 `Path.GetRelativePath` 等仅 .NET Core 可用的调用。

## 决策记录 (Decision Log)

- 决策：采用“逻辑多模块、少量物理 DLL”。
  - 原因：保留源码级清晰边界和并行构建，同时避免当前大量 C++ 类、STL 和 inline 状态造成不可控的 DLL ABI 成本。
- 决策：保留 `DSMEngineRuntime.dll` 作为唯一 Runtime Facade，Runtime 进程入口固定为 `DSMEngine.exe`。
  - 原因：RenderLab、独立项目、Editor 和插件需要共享唯一 Runtime 状态；多个内部 Runtime DLL 不提供当前规模所需的部署或隔离收益。
- 决策：内部模块为 static，只由 `DSMEngineRuntime.dll` 私有链接。
  - 原因：防止项目或 Editor 重复静态链接模块导致单例、分配器和注册表出现多个实例，同时让 Runtime Facade 名称与 `DSMEngine.exe` 明确区分。
- 决策：仅 `role=test` 且声明 `testedModules` 的不部署测试目标可以链接内部静态模块并访问其 `Internal/`。
  - 原因：内部单元测试需要覆盖实现细节，但产品 DLL、项目模块和插件不能重复吸收静态状态；把例外约束在测试 target 可在测试能力与产品边界之间保持清晰。
- 决策：渲染内部拆分为 `DSMGraphics`、`DSMRenderCore`、`DSMRender` 三层。
  - 原因：RHI 只负责 GPU 设备、资源和提交；Shader、RenderGraph 等基础框架建立在 RHI 上并可服务多个渲染器；具体 Renderer、管线和算法再依赖前两层，避免算法反向污染基础设施。
- 决策：M2 只拆八个基础静态模块；`DSMRuntime` 在 M3 建立并接管公共生命周期/初始化，`DSMProject` 在 M5 随 Project/Serializer 迁移建立。
  - 原因：M3 要移除 WholeArchive 并收敛公共上下文，需要真实的 Runtime 编排归属；Project 与 Serializer 仍依赖 Editor 迁移路径，提前在 M2 建空壳只会制造临时依赖和重复搬迁。
- 决策：M2 暂留自动导出兼容层，M3 再删除 whole-archive 和符号扫描。
  - 原因：把目标拆分与公共 API 收敛分开，避免一次变更同时重构目录、链接和所有调用方。
- 决策：源码模块清单放在 `Engine/BuildSystem/`，不使用与 Windows 生成目录冲突的 `Build/`。
  - 原因：仓库生成目录为 `build/`，Windows 大小写不敏感且该路径已被忽略；独立命名可直接版本控制并避免清理构建时被删除。
- 决策：`Engine/BuildSystem/` 只保留 `Modules.json` 与 CMake/Xmake 适配器；项目 target 由 `.dsmproj`、插件 manifest 和统一目录约定生成，不建立每项目构建 JSON。
  - 原因：项目 ID、逻辑模块和插件声明已经存在于项目自身描述中；再复制成 Engine 侧项目文件会引入第二份事实来源，只会增加漂移校验和迁移成本。
- 决策：`.dsmproj` 保留单文件但按公共身份、`runtime`、`editor`、`build` 分段；项目工具和测试在 `build` 命名空间声明逻辑 `id`、`target`、`source`，由 Engine BuildSystem 生成，不单独维护 `*.dsmtest.json`。
  - 原因：工具、测试与项目模块同属项目逻辑目标，放在同一描述中可以统一校验 ID、目录和 `testedModules`，同时仍由 Engine 决定具体 CMake/Xmake 实现。
- 决策：Engine 与项目各自拥有 `Content/`、`Plugins/`、`Source/`、`Tools/` 和 `Tests/`；Engine 侧统一维护 `Engine/BuildSystem/`。
  - 原因：Engine 和具体项目是独立归属与交付单元，项目和项目插件不应依赖仓库顶层共享目录，构建规则由 Engine 单点维护。
- 决策：外部稳定契约放在 `Engine/Source/Public/DSM/`；模块目录内的 `Public/` 只服务 Engine 模块图内部。
  - 原因：同一套公开头同时承担内部模块协作和外部 ABI/SDK 会让私有重构泄漏到项目和插件；分离两个可见性层级后，发布契约边界明确。
- 决策：两个 EXE 的入口源码分别位于 `Engine/Source/Runtime/Launch/` 和 `Engine/Source/Editor/Launch/`，模块直接位于 `Runtime/`、`Editor/` 下，不再增加 `Host/`、`Modules/` 通用层级。
  - 原因：`Launch` 表达可执行入口职责，模块目录本身已表达功能归属；减少无语义的目录包装更接近 Engine/Editor 的实际结构。
- 决策：Engine 自己构建的 Host、DLL、PDB 和对应运行库进入生成的 `Engine/Binaries/<Config>/`；项目运行目录继续使用 `Projects/<Project>/Binaries/<Config>/`。
  - 原因：源码与生成产物分离，Engine 产物归属 Engine；项目输出目录只保存项目模块、插件和 runtime manifest，不再保存复制的 Host、项目名 EXE 或项目数据副本。
- 决策：项目默认只有一个 Runtime 模块时，`Projects/<Project>/Source/` 直接作为源码根，目标名仍由 Engine BuildSystem 指定。
  - 原因：当前每个项目不需要多个独立 Runtime DLL，目录再套一层模块名只会重复表达 target 身份；独立 Editor 工具插件仍留在项目 `Plugins/`。
- 决策：拆解 `EngineThirdParty.dll`，按领域放入模块适配层。
  - 原因：当前聚合 DLL 混合窗口、UI、资源和 C++ ABI；按模块归属后才能隔离 Engine 与 Editor，并独立控制 Streamline/Capture。
- 决策：UI 使用独立 `DSMImGui.dll`，Engine 通过 overlay 契约接入。
  - 原因：ImGui 的 context/allocator 必须共享，但 Runtime 核心不应反向依赖 Editor UI。
- 决策：`DSMEditor.dll` 使用显式 `DSM_EDITOR_API` 与插件宿主 C API，不再自动导出内部 C++ 符号。
  - 原因：项目 Editor 工具插件和第三方插件需要稳定、可核对的宿主边界，继续 export-all 会把内部实现变成事实上的 ABI。
- 决策：Editor 工具插件通过宿主服务表和 C UI 上下文绘制，不直接链接 `DSMEditor.dll`/`DSMImGui.dll` 或暴露 ImGui 类型。
  - 原因：项目自有工具和第三方插件共用稳定的纯 C 边界，同时由 `DSMImGui.dll` 继续持有唯一 context/allocator；插件内部仍可使用 C++ 和 header-only 包装保持可读性。
- 决策：源码插件目录与生成加载目录分离，并将 SDK 拆为插件输入 `Sdk/` 与宿主链接输入 `ImportLibs/`。
  - 原因：源码树不携带编译产物，Host 只扫描明确的加载根；插件作者只看 C ABI、schema 和示例，不会因导入库与头文件混放而误链 Editor/ImGui，宿主工具仍可从独立目录获得同构建导入库。
- 决策：插件身份、能力与依赖写在源码 manifest，具体平台、架构、构建 ID、相对产物路径和摘要由 BuildSystem 生成部署 manifest 时补齐；运行时面板只管理启停和业务设置。
  - 原因：插件在加载前就需要可信的身份和兼容信息，同时同一源码要被不同平台与配置构建；分离声明与产物字段既避免源码写死平台，也防止面板配置篡改 ABI 和入口。
- 决策：插件使用固定 `hosts`/`loadPhase` 枚举，并把一次图加载视为事务；`LoadLibrary`、`GetApi`、`Register`、`Startup` 任一失败都按逆序清理本次已加载插件。
  - 原因：Host 扫描范围、阶段顺序和失败行为必须跨 Xmake/CMake 与两个 Host 保持一致；事务回滚避免半注册插件、悬挂回调和模块句柄泄漏。
- 决策：Xmake 与 CMake 共用同一套引擎固定的 DXC 版本和运行文件，不复用 Windows SDK 中的隐式 DXC。
  - 原因：DXC 的头文件、编译器和 `dxil.dll` 必须配套；构建系统使用不同版本会让相同模块清单产生不可复现的运行库闭包。
- 决策：由引擎提供唯一的 Runtime EXE `DSMEngine.exe`（目标 `DSMEngineHost`）和编辑器入口 `DSMEditorHost.exe`。
  - 原因：进程启动、参数解析、模块加载、主循环和退出顺序属于引擎基础设施；项目只由命令行参数选择，项目目录不再复制或生成自己的 EXE。
- 决策：项目源码拆为 Runtime 模块、按需启用的项目自有 Editor 工具插件和项目描述，不再含 `main/WinMain` 或独立“项目 Editor 模块”类型。
  - 原因：同一个项目 Runtime 模块可被 Runtime Host 和 EditorHost/PIE 复用；项目专属编辑功能通过统一插件 SDK 和 manifest 接入，打包时按产物角色自然排除，并复用通用插件的版本、依赖、生命周期和未来重载机制。
- 决策：`.dsmproj` 只保存项目数据，生成的 `*.runtime.json` 负责模块相对路径与兼容信息，项目模块只导出 `DSM_ProjectModule_GetApi` 并通过版本化 C 表回调 Host。
  - 原因：作者数据、构建产物和可执行 ABI 的变更周期不同；拆分职责并定义失败回滚后，Host 与项目 DLL 可以独立构建和验证，未来打包器也能直接复用 runtime manifest。
- 决策：M5 只交付 Engine Host 和项目 Runtime 模块加载，M6 再交付插件加载器与 `RenderLabTools`。
  - 原因：插件加载、版本协商、服务表和卸载令牌应由同一套 SDK 一次性引入，避免 M5 为项目 Editor 工具临时实现随后又替换的加载路径。
- 决策：本阶段不实现正式发布打包，只让运行目录与清单元数据可被未来打包器直接消费。
  - 原因：当前重点是稳定 Host、模块边界、产物角色和依赖闭包；Cooking、压缩、安装器、签名和更新系统应在模块模型稳定后独立设计。
- 决策：不生成 `RenderLab.exe` 等项目名可执行文件；统一使用 `Engine/Binaries/<Config>/DSMEngine.exe --project <dsmproj> --runtime-manifest <json>`。
  - 原因：Engine 和 Project 是独立归属单元，项目只提供数据、模块和插件；单一 Runtime EXE 已能按参数加载不同项目，继续复制 EXE 会增加无意义的产物和启动约定。
- 决策：`/WHOLEARCHIVE` 移除前先完成静态注册盘点，并把每项迁移到明确模块的显式初始化函数。
  - 原因：当前整库链接承担了隐式注册作用；没有清单就直接移除会让工厂、Pass 或 RTTI 被链接器裁剪，形成编译成功但运行时功能缺失的问题。
- 决策：外部插件稳定入口采用纯 C ABI；同仓库模块可使用版本化 C++ 接口。
  - 原因：C ABI 能跨编译器版本和设备渠道更稳定；固定同一工具链的仓库内模块无需承担所有纯 C 样板。
- 决策：跨动态边界不传递拥有所有权的 STL 容器、第三方对象和匿名布局。
  - 原因：避免 CRT、标准库版本、分配器、RTTI 和析构跨 DLL 不一致。
- 决策：插件和项目模块注册必须返还可撤销令牌，卸载顺序显式管理。
  - 原因：Windows 只有在 DLL 内代码已不再被宿主引用时才能安全释放模块。
- 决策：本阶段不实现 Live Coding 或编辑器内模块重编译/重新加载，只完成未来热重载所需的架构预留。
  - 原因：当前优先级是先把模块、ABI、Host 和生命周期边界稳定下来；具体 `Reload` 工作流应在这些契约稳定后单独实现，避免把临时编辑器操作固化为公共架构。
- 决策：本计划不提供插件进程隔离。
  - 原因：进程内插件能直接共享 GPU 对象和 Editor 状态，成本最低；安全隔离应作为独立产品需求另行设计。
- 决策：Xmake/CMake 由同一份模块清单驱动，而不是二选一或长期双份维护。
  - 原因：当前仓库同时提供两套入口，插件和 SDK 出现后目标图会继续增长，独立维护会产生边界漂移。
- 决策：插件源码 manifest 使用 `buildTarget`；部署 manifest 使用 `target` 对象记录平台/架构。
  - 原因：避免同一字段在源声明与生成产物间改变类型，防止生成器覆盖构建目标名并让 schema 可校验。
- 决策：Xmake 的项目数据文件由 `GenerateXmakeProjectData.ps1` 生成并纳入版本控制，`VerifyModuleGraph.ps1` 静态对比重生成结果，CI 与 `dsm.ps1` 在配置/构建前执行。
  - 原因：Xmake 描述阶段不能调用外部进程；以确定性生成文件 + 过期检查既保持单一真源，也不牺牲配置解析可预测性。
- 决策：ImGuizmo 编入 `DSMImGui.dll` 而非单独 `DSMEditor.dll`。
  - 原因：ImGuizmo 模板与全局操作直接读取 ImGui 的 `GImGui`，与 core 同 DLL 才能确保 Editor 和 overlay 共用同一 context/allocator。
- 决策：项目产物目录只保留项目 DLL、PDB、生成的 runtime/plugin manifest 与插件运行文件；`lib/exp/ilk/compile.pdb` 在 staging 后清理由构建系统移除。
  - 原因：项目输出是部署/运行输入而非中间目录，保持闭包可被未来打包器直接消费。
- 决策：SDK 样例验证不链接任何 Engine/Editor/ImGui 导入库，只以 `Sdk/Include`、`/DDSM_PLUGIN_BUILD` 和系统 CRT 编译，再由 EditorHost 服务表加载。
  - 原因：这是验证插件 ABI 隔离是否回退的最直接可执行 gate。

## 结果与复盘 (Outcomes & Retrospective)

本计划 M0–M7 已落地并完成自动验证：

- Runtime 已拆为十个无环内部模块，`DSMEngineRuntime.dll` 只通过显式 API 导出；导出表为 641 个符号，无 Assimp/pugixml/stb；默认依赖 Streamline，Capture 不依赖 Streamline，均不依赖 Editor/ImGui。
- `DSMEngine.exe` 与 `DSMEditorHost.exe` 接管全部进程入口；项目 `main`、项目 Xmake/CMake 文件与项目名 EXE 全部删除。RenderLab/RayTracing/GaussianSplatting 只输出项目模块、runtime manifest 和可选 Editor 插件。
- Runtime Host 与 EditorHost 已加载真实 RenderLab 模块并通过验证（484 个对象、Sponza100Lights 场景）；RenderLabTools 与 SamplePlugin 通过服务表绘制面板/命令并安全卸载。
- Xmake 与 CMake 默认/Capture 构建均通过；同一模块清单、`.dsmproj` 与插件 manifest 驱动两套系统；`StageRuntimeClosure.ps1` 统一生成闭包和 `dsm.<Target>.closure.json`。
- 插件 SDK 与 `ImportLibs/` 分离；SDK SamplePlugin 在默认和 Capture 下均只使用 `Sdk/Include` 独立编译、无 Editor/ImGui/Runtime 导入，并由 EditorHost 成功加载。
- 契约测试覆盖 Register/Startup 失败回滚、未归还令牌、坏摘要、缺失依赖、循环、重复 ID、错误 Host/phase；全部既有 CPU/GPU 单元测试继续通过。
- 仓库规则、验证入口、动态链接知识、模块图、插件 ABI、项目模块契约、CI 路径和当前架构说明已同步更新。

需要持续监控的残余风险：

- 内部 same-build C++ ABI 仍要求工具链和标准库一致，不得对第三方承诺跨编译器兼容。
- 进程内插件错误可直接使 Editor 崩溃；需要故障隔离时应引入独立进程插件宿主。
- 模块卸载依赖插件归还全部令牌；宿主能拒绝卸载并诊断，但不能强制回收错误插件留下的外部资源。
- RayTracing/GaussianSplatting 旧专用算法文件仍作为参考保留，尚未迁移到公共项目管线扩展接口；当前最小模块与 Host 生命周期已可用，专项记录在 `TechDebtTracker.md`。
- 本机 DXC 包仓库元数据刷新且网络证书校验失败时，Xmake 需要已有固定版本缓存；干净网络环境由包管理器下载，离线环境应预热 `directxshadercompiler 1.8.2405` 缓存。
- SDK 和模块清单需要持续维护；生成文件过期会使 `VerifyModuleGraph.ps1` 与 CI 失败，必须运行对应 `GenerateXmake*` 脚本后再提交。

后续构建系统决策（2026-12-21）：本计划记录的双构建拓扑、`Modules.json`、Xmake 适配器和
生成 Lua 文件已由 `Docs/ExecPlans/Completed/2026-12-21-UnifyCMakeBuild.md` 取代。当前仓库只使用
CMake，各模块在自己的源码目录声明构建目标，CMake target 图是唯一事实来源。

# DSMEngine

DSMEngine 是一个基于 C++23 和 Direct3D 12 的实时渲染引擎实验项目。仓库统一使用 CMake 构建。

仓库包含 Runtime、Editor 和 RenderLab 示例项目；项目也可以位于仓库外并通过 `.dsmproj` 显式接入。

## 项目特点

- **Runtime / Editor 分离**：Runtime 位于 `Engine/Source/Runtime/`，Editor 位于 `Engine/Source/Editor/`。
- **Direct3D 12 渲染**：包含 D3D12 RHI（含 RayTracing 抽象）、RenderGraph、Forward Renderer、Deferred Renderer、阴影和后处理。
- **时间超分**：Forward 和 Deferred 支持 TAA、Streamline DLSS SR 和 DLAA；DLSS 不可用时回退 TAA。
- **Engine / Project 分离**：Engine 资源位于 `Engine/Content/`，项目资源和场景由 `Projects/<Name>/` 管理。
- **虚拟资源路径**：项目使用 `/Game/`、`/Engine/`、`/GameShaders/` 和 `/EngineShaders/`，避免在资源文件中保存本机绝对路径。
- **本地第三方依赖**：Assimp、GLFW、DXC、ImGui、ImGuizmo、EnTT、Boost.PFR、JSON、spdlog、stb_image、DDSTextureLoader 和 Streamline 等位于 `Engine/Source/ThirdParty/`。

## 当前状态

Runtime 由十个内部静态逻辑模块组成（`DSMMath`、`DSMCore`、`DSMPlatform`、`DSMGraphics`、`DSMRenderCore`、`DSMFramework`、`DSMAssets`、`DSMRender`、`DSMProject`、`DSMRuntime`），只由 `DSMEngineRuntime.dll` 私有吸收。各模块通过自己的 `Public/` 暴露接口、通过 `Private/` 保存实现和第三方细节；`DSMEngineProjectSdk` 是供项目模块使用的聚合 target，汇总 Contracts 与全部 Runtime 模块的公共头目录并链接 `DSMEngineRuntime.dll`。`DSMImGui.dll` 单独承载共享 ImGui context/allocator，并使用显式导出清单；`DSMEditor.dll` 只暴露显式 Editor API。引擎提供唯一的 `DSMEngine.exe`（目标 `DSMEngineHost`）和 `DSMEditorHost.exe`；项目不提供 `main()`，只交付 `*Module.dll` 和 `.dsmproj`。

模块目录不机械重复模块名：公共头放在 `Public/` 根或真实领域子目录中，私有实现保留有语义的边界，例如 `Graphics/Private/D3D12/`、`Framework/Private/Ecs/` 和 `Framework/Private/World/`。`DSMFramework` 提供 World/GameObject/Behaviour、ECS 与内建组件；组件是普通聚合结构体，由所属模块的 `.cpp` 通过 `DSM_REGISTER_COMPONENT` 登记，字段反射使用 Boost.PFR。

每个 Engine 模块在自己的源码目录提供 `CMakeLists.txt`；CMake 直接读取这些文件和 `.dsmproj` 生成目标，并在构建目录生成供 staging 使用的模块图。

RenderLab 以及仓库外项目都以项目模块形式由同一个 `DSMEngine.exe` 按 `--project` 与 `--runtime-manifest` 启动；EditorHost 复用同一个项目 Runtime 模块。项目模块 ABI 为 `DSMProjectModuleApiV2`。

## 目录结构

```text
DSMEngine/
├─ Engine/
│  ├─ Binaries/              # 生成的 Host、DLL、PDB、SDK 与运行库闭包
│  ├─ BuildSystem/           # CMake 公共构建规则与目标辅助函数
│  ├─ Config/                # BaseEngine.json：窗口、Streamline 与 Shader 缓存默认配置
│  ├─ Source/
│  │  ├─ Contracts/DSM/      # 项目模块契约、C ABI、schema
│  │  ├─ Runtime/
│  │  │  └─ <Module>/Public|Private/
│  │  ├─ Editor/
│  │  └─ ThirdParty/
│  ├─ Engine.dsmengine.json  # 引擎资源根描述（Content/Shaders）
│  ├─ Shaders/
│  ├─ Content/
│  └─ Tools/
├─ Projects/
│  ├─ RenderLab/
│  │  ├─ Source/             # RenderLabModule.dll 源码根
│  │  └─ RenderLab.dsmproj
├─ Docs/
├─ CMakeLists.txt
└─ CMakePresets.json
```

## 资源组织

场景和资源文件使用虚拟路径。引擎资源根由 `Engine/Engine.dsmengine.json` 声明（默认 `contentRoot=Content`、`shaderRoot=Shaders`），默认挂载关系如下：

| 虚拟根 | 物理目录 | 权限 |
| --- | --- | --- |
| `/Game/` | `Projects/<Name>/Content/` | 可写 |
| `/Engine/` | `Engine/Content/` | 只读 |
| `/GameShaders/` | `Projects/<Name>/Shaders/` | 可写 |
| `/EngineShaders/` | `Engine/Shaders/` | 只读 |

项目使用 `<Project>/<Project>.dsmproj` 描述公共身份、Runtime 模块和可选项目 Tools，`runtime.startupScene` 可指定 `/Game/` 下的启动场景；二进制目标和 DLL 路径由构建系统生成到项目自己的 `Binaries/<Config>/`。仓库内默认项目为 `Projects/RenderLab/`，仓库外项目不需要复制或注册到 `Projects/`。

## 大型外部资产

主仓库只包含 Sponza、Kenney City 基线和小型夹具。Bistro、Emerald Square、
OSM2World、Project PLATEAU 及对应的大型 `Stress_*.dsmscene` 只保存在本地工作树，
不会进入 Git。仓库不提供这些资产的下载或安装工具；本地直接保留对应目录即可，
`.gitignore` 会屏蔽它们。

仓库大文件门禁与 GitHub 阈值一致：超过 50 MiB 提醒，超过 100 MiB 阻断。

```powershell
python Engine\Tools\dsm.py check-repository --range origin/main..HEAD
```

## 环境要求

- Windows 10/11
- Visual Studio 2026，安装 MSVC v145（14.52）或更新工具集
- Windows SDK，包含 D3D12 和 DXGI
- Git，并初始化仓库子模块
- CMake 4.2 或更新版本；可以直接使用 Visual Studio 2026 内置 CMake
- 默认 preset 使用 `Visual Studio 18 2026` generator 与 MSVC v145 工具集
- Python 3（仅使用标准库）运行开发者 CLI
- 固定版本 DXC 1.8.2405，首次配置时自动下载并校验到 `build/dependencies/`
- 支持 DirectX 12 的 GPU
- 使用 DXR 的项目需要支持 DXR 的 GPU
- DLSS 需要兼容的 NVIDIA GPU 和驱动

仓库默认 preset 使用 `Visual Studio 18 2026` generator。直接运行 PATH 中的 `cmake` 时，需要 CMake 4.2 或更新版本；如果 `cmake --version` 低于 4.2，应先升级或移除 PATH 中优先命中的旧版本。也可以使用 Visual Studio 2026 内置 CMake，或通过 `python Engine\Tools\dsm.py configure` 自动选择。需要使用其他 Visual Studio 版本或 Ninja 时，请显式指定对应 generator，并在切换 generator 前清理对应的 `build/cmake/<preset>` 目录。

初始化子模块：

```powershell
git submodule update --init --recursive
```

## 使用 CMake 构建

首次配置时如果未找到固定版本 DXC，CMake 会自动下载并校验到 `build/dependencies/`。离线环境可以提前运行 `python Engine\Tools\dsm.py install-dxc`，或通过 `-DDSM_DXC_KIT_DIR=<目录>` 指定本地 DXC 工具包。

构建 Engine 与 Host：

```powershell
cmake --preset engine
cmake --build --preset engine-debug
```

构建 RenderLab 的 Host 和项目模块：

```powershell
cmake --preset renderlab
cmake --build --preset renderlab-debug
```

Capture 配置：

```powershell
cmake --preset renderlab-capture
cmake --build --preset renderlab-capture-debug
```

构建单个目标：

```powershell
cmake --build build/cmake/renderlab --config Debug --target RenderLabModule
cmake --build build/cmake/renderlab --config Release --target DSMEngineHost
```

Release 构建：

```powershell
cmake --preset engine
cmake --build --preset engine-release
cmake --preset renderlab
cmake --build --preset renderlab-release
```

仓库已包含 Streamline `2.14.16` 的最小 DLSS SR/DLAA 运行子集。默认配置启用
Streamline；无 NVIDIA 环境可使用 TAA 或 `--no-streamline`。`renderlab-capture` preset
关闭 Streamline 并输出到 `Debug-Capture`/`Release-Capture`。

## 运行示例

运行 RenderLab：

```powershell
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json
```

使用 Deferred Renderer：

```powershell
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --deferred
```

使用 DLSS Quality：

```powershell
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --upscaler=dlss-quality
```

打开 Editor：

```powershell
.\Engine\Binaries\Debug\DSMEditorHost.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json
```

统一项目入口：

```powershell
python Engine\Tools\dsm.py check Projects\RenderLab\RenderLab.dsmproj
python Engine\Tools\dsm.py build Projects\RenderLab\RenderLab.dsmproj
python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj
```

`Engine/Tools/dsm.py` 提供 `configure`、`check`、`build`、`run`、`editor`、`validate`、`stage-sdk`、`verify-module-graph`、`install-dxc`、`verify`、`check-shader-includes`、`check-repository`、`install-git-hooks` 等命令；从 `Engine/Tools/` 也可运行 `python -m dsm`。CMake 构建后置动作调用原生 C++ `DSMTool`，不依赖 PowerShell。

## 更多文档

- 文档目录：`Docs/README.md`
- 协作与编码规范：`AGENTS.md`

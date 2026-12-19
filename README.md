# DSMEngine

DSMEngine 是一个基于 C++23 和 Direct3D 12 的实时渲染引擎实验项目。项目使用 Xmake 作为默认构建入口，同时提供 CMake 构建方式。

仓库包含 Runtime、Editor、PBR 示例、RayTracing/ReSTIR DI 示例和 GaussianSplatting 示例。

## 项目特点

- **Runtime / Editor 分离**：Runtime 位于 `Engine/Source/Runtime/`，Editor 位于 `Engine/Source/Editor/`。
- **Direct3D 12 渲染**：包含 D3D12 RHI、RenderGraph、Forward Renderer、Deferred Renderer、阴影、后处理和 RayTracing 支持。
- **时间超分**：Forward 和 Deferred 支持 TAA、Streamline DLSS SR 和 DLAA；DLSS 不可用时回退 TAA。
- **Engine / Project 分离**：Engine 资源位于 `Engine/Content/`，项目资源和场景由 `Projects/<Name>/` 管理。
- **虚拟资源路径**：项目使用 `/Game/`、`/Engine/`、`/GameShaders/` 和 `/EngineShaders/`，避免在资源文件中保存本机绝对路径。
- **本地第三方依赖**：Assimp、GLFW、DXC、ImGui、ImGuizmo、EnTT、JSON、spdlog 和 Streamline 等位于 `Engine/ThirdParty/`。

## 当前状态

Runtime 热路径实现构建为静态库 `DSMEngineCore`，再整库链接进 `DSMEngine.dll` Facade。PBR、RayTracing、GaussianSplatting、测试和 `DSMEditor.dll` 只链接 `DSMEngine.dll`，不会把 Runtime 实现再次链接进各自的 PE。Editor 当前构建为 DLL；仓库没有独立的 `EditorHost.exe`，编辑器通过项目示例进程启动。

可直接运行的目标：

- `PBR`：PBR、阴影、后处理和 DLSS 示例。
- `RayTracing`：DXR 与 ReSTIR DI 示例。
- `GaussianSplatting`：标准 3DGS PLY 的 D3D12 实时前向查看器。

## 目录结构

```text
DSMEngine/
├─ Engine/
│  ├─ Source/
│  │  ├─ Runtime/
│  │  └─ Editor/
│  ├─ Shaders/
│  ├─ Content/
│  └─ ThirdParty/
├─ Projects/
│  ├─ PBR/
│  ├─ RayTracing/
│  └─ GaussianSplatting/
├─ Tests/
├─ Tools/
├─ Docs/
├─ xmake.lua
├─ CMakeLists.txt
└─ CMakePresets.json
```

## 资源组织

场景和资源文件使用虚拟路径。默认挂载关系如下：

| 虚拟根 | 物理目录 | 权限 |
| --- | --- | --- |
| `/Game/` | `Projects/<Name>/Content/` | 可写 |
| `/Engine/` | `Engine/Content/` | 只读 |
| `/GameShaders/` | `Projects/<Name>/Shaders/` | 可写 |
| `/EngineShaders/` | `Engine/Shaders/` | 只读 |

项目入口使用 `Projects/<Name>/<Name>.dsmproj` 描述，字段包括启动目标、启动场景和模块信息。

## 大型外部资产

主仓库只包含 Sponza、Kenney City 基线和小型夹具。Bistro、Emerald Square、
OSM2World、Project PLATEAU 及对应的大型 `Stress_*.dsmscene` 只保存在本地工作树，
不会进入 Git。仓库不提供这些资产的下载或安装工具；本地直接保留对应目录即可，
`.gitignore` 会屏蔽它们。

仓库大文件门禁与 GitHub 阈值一致：超过 50 MiB 提醒，超过 100 MiB 阻断。

```powershell
.\Tools\CheckRepositoryHygiene.ps1 -Range origin/main..HEAD
```

## 环境要求

- Windows 10/11
- Visual Studio/MSVC，支持 C++23
- Windows SDK，包含 D3D12、DXGI 和 DXC
- Git，并初始化仓库子模块
- Xmake 3.x
- 支持 `Visual Studio 18 2026` generator 的 CMake，使用仓库提供的 CMake preset
- 支持 DirectX 12 的 GPU
- RayTracing 示例需要支持 DXR 的 GPU
- DLSS 需要兼容的 NVIDIA GPU 和驱动

当前 CMake preset 固定使用 `Visual Studio 18 2026` generator。如果 PATH 中的 CMake 不识别该 generator，请使用 Visual Studio 2026 自带的 CMake 或升级 CMake。

初始化子模块：

```powershell
git submodule update --init --recursive
```

## 使用 Xmake 构建

以下命令均在仓库根目录执行。

构建全部 Debug 目标：

```powershell
xmake f -m debug
xmake
```

单独构建常用目标：

```powershell
xmake build DSMEngine
xmake build PBR
xmake build RayTracing
xmake build GaussianSplatting
```

Release 构建：

```powershell
xmake f -m release
xmake
```

切回 Debug：

```powershell
xmake f -m debug
```

仓库已包含 Streamline `2.14.16` 的最小 DLSS SR/DLAA 运行子集，干净克隆后可直接
按默认 Release 配置构建：

```powershell
xmake f -m release -y
xmake build PBR
```

该配置输出到 `Projects/PBR/Binaries/Release/`，并自动复制所需 Streamline DLL。
有兼容 NVIDIA GPU 和驱动时可启用 DLSS；无 NVIDIA 环境仍可使用 TAA 或
`--no-streamline`。仍需要不包含 Streamline 的产物时，可显式使用
`--dsm_streamline=n` 的 Capture 配置。

生成 Visual Studio 工程：

```powershell
xmake project -k vsxmake2026
```

## 使用 CMake 构建

只构建 Engine Runtime：

```powershell
cmake --preset engine
cmake --build build\cmake\engine --config Debug --target DSMEngine --parallel
```

构建 PBR：

```powershell
cmake --preset pbr
cmake --build build\cmake\pbr --config Debug --target PBR --parallel
```

构建 RayTracing：

```powershell
cmake --preset raytracing
cmake --build build\cmake\raytracing --config Debug --target RayTracing --parallel
```

构建 GaussianSplatting：

```powershell
cmake --preset gaussiansplatting
cmake --build build\cmake\gaussiansplatting --config Debug --target GaussianSplatting --parallel
```

## 运行示例

运行 PBR：

```powershell
xmake run PBR --project Projects\PBR\PBR.dsmproj
```

使用 Deferred Renderer：

```powershell
xmake run PBR --project Projects\PBR\PBR.dsmproj --deferred
```

使用 DLSS Quality：

```powershell
xmake run PBR --project Projects\PBR\PBR.dsmproj --upscaler=dlss-quality
```

运行 RayTracing：

```powershell
xmake run RayTracing --project Projects\RayTracing\RayTracing.dsmproj
```

运行 GaussianSplatting：

```powershell
xmake run GaussianSplatting --project Projects\GaussianSplatting\GaussianSplatting.dsmproj
```

`Tools/dsm.ps1` 提供 `check`、`build` 和 `run` 三个统一项目入口，也可以直接使用上面的 Xmake 或 CMake 命令。

## 更多文档

- 文档目录：`Docs/README.md`
- 协作与编码规范：`AGENTS.md`

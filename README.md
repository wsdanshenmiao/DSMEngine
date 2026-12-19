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

## 外部资产包

默认工作树只包含 Sponza、Kenney City 基线和小型夹具，不包含 Bistro、Emerald
Square、OSM2World 与 Project PLATEAU 的四套大型压力资产。这些资产通过版本化
Asset Pack 按需安装，清单位于 `Projects/PBR/Config/AssetPacks.json`。

查看安装状态：

```powershell
.\Tools\dsm.ps1 assets status
```

从本地归档离线安装（归档位于被忽略的 `artifacts/asset-packs/`）：

```powershell
.\Tools\FetchAssets.ps1 -Project Projects\PBR\PBR.dsmproj `
  -Pack bistro -Archive artifacts\asset-packs\dsm-pbr-bistro-v5.2.0.zip
```

`dsm.ps1 assets fetch -Pack <name>` 或 `assets fetch -All` 会使用清单 URL 下载；
当前清单中的下载地址是占位 URL。安装器会校验大小、SHA-256、zip 路径边界与安装
记录。完整格式、许可、重新打包和排查说明见
[`Docs/Knowledge/AssetPacks.md`](Docs/Knowledge/AssetPacks.md)。

仓库大文件门禁：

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
- DLSS 需要兼容的 NVIDIA GPU、驱动和插件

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

干净克隆不包含被 `.gitignore` 排除的 NVIDIA Streamline 导入库与运行库。无需 DLSS
二进制即可构建和运行 Capture 版本：

```powershell
xmake f -m release --dsm_streamline=n -y
xmake build PBR
```

该配置输出到 `Projects/PBR/Binaries/Release-Capture/`。需要 DLSS 时，按
`Engine/ThirdParty/Streamline/README.md` 准备对应 SDK 文件并保持 `dsm_streamline`
启用。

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

`Tools/dsm.ps1` 提供 `check`、`build`、`run` 和 `assets` 统一入口，也可以直接使用上面的 Xmake、CMake 或 Asset Pack 脚本。

## 更多文档

- 文档目录：`Docs/README.md`
- 协作与编码规范：`AGENTS.md`

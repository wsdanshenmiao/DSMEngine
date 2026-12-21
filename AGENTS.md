# DSMEngine 项目规则入口

本文件是 DSMEngine 的**基础项目规则入口**。开始任何任务前先读取本文档，再按文档地图加载所需流程和验证文档；目标位于子目录时，更接近目标目录的 `AGENTS.md` 可补充或收紧局部约束。

## 工程概况

DSMEngine 是基于 CMake、MSVC、C++23 和 Direct3D 12 的 Windows 引擎。

- Engine 代码：`Engine/Source/`
- Engine 外部契约：`Engine/Source/Public/DSM/`
- Runtime：`Engine/Source/Runtime/`
- Editor：`Engine/Source/Editor/`
- Engine Shader：`Engine/Shaders/`
- Engine Content：`Engine/Content/`
- Engine CMake 公共构建规则：`Engine/BuildSystem/`
- Engine 构建与验证工具：`Engine/Tools/`
- Engine 自动化测试：`Engine/Tests/`
- Engine 插件：`Engine/Plugins/`
- Engine 第三方依赖：`Engine/Source/ThirdParty/`
- 项目：`Projects/PBR/`、`Projects/RayTracing/`、`Projects/GaussianSplatting/`
- 项目描述：`Projects/*/*.dsmproj`
- 生成产物：`build/`、`Engine/Binaries/`、`Projects/*/Binaries/`、`Projects/*/Intermediate/`

Runtime 内部逻辑模块为 `DSMMath`、`DSMCore`、`DSMPlatform`、`DSMGraphics`、`DSMRenderCore`、`DSMAssets`、`DSMScene`、`DSMRender`、`DSMProject` 和 `DSMRuntime`，源码分别位于 `Engine/Source/Runtime/` 下不带 `DSM` 前缀的本地模块目录，并在各自目录的 `CMakeLists.txt` 中声明。它们以静态/对象闭包只由 `DSMEngineRuntime.dll` 私有吸收，产品和测试规则不得绕过该边界；只有声明 `testedModules` 的不部署测试可链接被测内部静态模块。

当前物理动态边界为 `DSMEngineRuntime.dll`、`DSMImGui.dll`、`DSMEditor.dll`、项目 `*Module.dll` 和插件 DLL。`DSMEngineHost` 输出唯一 Runtime 入口 `DSMEngine.exe`，`DSMEditorHost` 输出唯一 Editor 入口；项目不提供 `main/WinMain`。CMake 直接消费 `Projects/*/*.dsmproj`、源码插件 manifest 和各模块本地 `CMakeLists.txt`，并在 `build/cmake/<preset>/generated/dsm_modules.json` 生成供 staging 使用的模块图；该文件不是源码清单。`Engine/Tools/StageRuntimeClosure.ps1` 按生成的模块图部署开发期运行闭包。

## 文档地图

- `PLANS.md`：ExecPlan 协议、状态和归档规则。
- `Docs/README.md`：Harness 文档目录和维护规则。
- `Docs/Verification.md`：仓库级验证入口、产物协议和失败排查。
- `Docs/ExecPlans/Active/`：进行中的复杂任务计划。
- `Docs/ExecPlans/Completed/`：已完成计划归档。
- `Docs/ExecPlans/TechDebtTracker.md`：延期技术债和后续事项。
- `Docs/Knowledge/`：稳定工程知识和可复用排查经验。
- `Docs/Reviews/`：Review 记录和验证证据。
- `.agents/skills/`：项目本地 Skill 说明。
- `Engine/Tools/`：Engine 构建、部署、SDK 和项目 CLI 包装。
- `Engine/Tests/`：Engine 单元、契约和集成测试；项目测试放在各自 `Projects/<Name>/Tests/`。
- `.tmp/`：临时日志、清单和验证输出。

`Docs/` 下的分类目录和说明性文档使用 PascalCase；`README.md`、`.gitkeep` 和日期前缀中的连字符保留约定格式。

## 工程边界

- `TARGET_ROOT`：当前仓库工作树根目录，由执行环境决定；不要假设固定盘符。
- `TARGET_ENGINE`：本机 Unreal Engine 源码路径由具体任务或环境配置提供，不在本文件硬编码为 DSMEngine 路径。

## 工程约束

- 保留用户已有改动；编辑已修改文件前先阅读并保持范围聚焦。
- 除非任务明确要求，不修改 `Engine/Source/ThirdParty/` 中的 vendor 源码或依赖版本。
- 代码、脚本和文档保持 UTF-8；项目注释使用中文；使用 `DSM` 命名空间。
- 改动完成后运行可用的最小验证，并记录无法验证的原因。
- 不为 C++ 类型系统已经保证的行为额外编写测试。
- 只有新增文件不在现有 glob 覆盖范围内，或确实改变目标/构建规则时，才更新对应目录的 `CMakeLists.txt`。

## 上下文纪律

- 先使用定向检索定位相关文件，只加载直接受影响代码和必要背景。
- 未涉及本任务时，不展开历史计划、Review、Knowledge、vendor 源码或生成目录；恢复 ExecPlan 时遵守 `PLANS.md` 的恢复读取协议。
- 本地 Agent 记忆不是项目权威来源，不作为默认上下文。

## 计划和重构

复杂功能、跨模块修改和显著重构必须先阅读 `PLANS.md`，在 `Docs/ExecPlans/Active/` 创建并持续维护 ExecPlan，完成后移入 `Docs/ExecPlans/Completed/`。

重构时先对齐外部契约：边界、接口、行为和交付形态；再替换内部实现。不为兼容旧实现保留无价值的旧路径、fallback 或冗余中间层。

## 常用构建与验证

默认工作目录：当前仓库根目录（可通过 `git rev-parse --show-toplevel` 获取）。

```powershell
.\Engine\Tools\InstallDxc.ps1
cmake --preset engine
cmake --build --preset engine-debug
cmake --preset pbr
cmake --build --preset pbr-debug
cmake --preset pbr-capture
cmake --build --preset pbr-capture-debug
cmake --build build/cmake/pbr --config Debug --target PBRModule
cmake --build build/cmake/pbr --config Debug --target PBRTools
cmake --build build/cmake/pbr --config Debug --target DSMSamplePlugin
cmake --build build/cmake/pbr --config Debug --target VirtualFileSystemTests

.\Engine\Tools\dsm.ps1 check Projects\PBR\PBR.dsmproj
.\Engine\Tools\dsm.ps1 build Projects\PBR\PBR.dsmproj
.\Engine\Tools\dsm.ps1 validate Projects\PBR\PBR.dsmproj

.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json --validate-runtime
.\Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json
```

渲染、资源、场景或编辑器改动还应根据 `Docs/Verification.md` 和对应 workflow 执行运行验证。涉及 Release 或性能时，使用：

```powershell
cmake --preset pbr
cmake --build --preset pbr-release
```

## 任务流

- 小范围局部修改可以直接处理，但仍需先识别影响模块并运行最小验证。
- 不熟悉的领域先探索入口、调用链和约束，再决定实施方案。
- 开启计划模式后不能直接修改文件；必须先按 `PLANS.md` 创建计划并等待批准。
- 对话和中间临时输出使用中文。

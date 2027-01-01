# 架构说明

源码是最终权威。本目录用于帮助 Agent 快速定位子系统和入口，避免重复加载大量上下文。

## 系统地图

- [RenderGraph](RenderGraph.md)：当前 DSMEngine RenderGraph 的组成、编译执行流程、
  资源生命周期、Pass 编写方式和 Forward/Deferred 接入方式。
- [模块图](ModuleGraph.md)：目标产物、内部模块职责与依赖、公共头边界、组件与行为系统。
- [项目模块契约](ProjectModuleContract.md)：`.dsmproj`、runtime manifest、`DSMProjectModuleApiV2` 和加载回滚。
- [静态注册与所有权清单](StaticRegistrationInventory.md)：全局状态、构造期注册对象的归属和保持规则。
- `Engine/Source/Contracts/DSM/`：项目模块 C ABI、导出宏和 `.dsmproj`/runtime manifest schema。
- `Engine/BuildSystem/`：CMake 模块图、目标注册和项目目标生成规则。
- `Engine/Source/Runtime/Core/`：日志、配置、VFS、计时、事件和通用工具。
- `Engine/Source/Runtime/Platform/`：窗口、输入和 GLFW 适配。
- `Engine/Source/Runtime/Graphics/`：图形 API 抽象和 D3D12 后端。
- `Engine/Source/Runtime/RenderCore/`：Shader、DXC、RenderGraph 等渲染基础框架。
- `Engine/Source/Runtime/Framework/`：World、GameObject、Behaviour、ECS、内建组件以及组件注册与反射。
- `Engine/Source/Runtime/Assets/`：Mesh、Material、Model、Texture 和资源导入适配。
- `Engine/Source/Runtime/Render/`：Renderer、具体管线、Pass 和 Upscaler。
- `Engine/Source/Runtime/Project/`：项目描述、场景序列化和项目加载。
- `Engine/Source/Runtime/EngineRuntime/`：Runtime 生命周期、项目编排，以及 `DSMEngineRuntime.dll` 公共 Facade target 的 CMake 定义。
- `Engine/Source/Runtime/Launch/`：`DSMEngineHost` 入口（输出 `DSMEngine.exe`）和 Host 共享的模块加载实现。
- `Engine/Source/Runtime/Math/`：数学基础类型和空间查询。
- `Engine/Source/Editor/`：编辑器基础设施、面板和工具服务。
- `Engine/Source/Editor/ImGui/`：共享 ImGui/ImGuizmo 与 D3D12 overlay。
- `Engine/Source/Editor/Launch/`：`DSMEditorHost` 入口。
- `Engine/Source/ThirdParty/`：第三方源码、submodule 和依赖适配规则。
- `Engine/Tools/`：原生 C++ `DSMTool` 与 Python `dsm` CLI。
- `Engine/Shaders/`：HLSL 着色器代码。
- `Engine/Content/`：引擎级默认内容（字体、默认天空盒、图标）。

## 记录原则

- 只有当架构说明能帮助后续 Agent 找入口或避坑时才新增。
- 临时调查过程放入 Exec-Plan。
- 如果文档过期，应明确标记或删除，避免误导。

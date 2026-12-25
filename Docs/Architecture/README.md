# 架构说明

源码是最终权威。本目录用于帮助 Agent 快速定位子系统和入口，避免重复加载大量上下文。

## 系统地图

- [RenderGraph](RenderGraph.md)：当前 DSMEngine RenderGraph 的组成、编译执行流程、
  资源生命周期、Pass 编写方式和 Forward/Deferred 接入方式。
- `Engine/Source/Runtime/Core/`：日志、配置、VFS、计时、事件和通用工具。
- `Engine/Source/Runtime/Platform/`：窗口、输入和 GLFW 适配。
- `Engine/Source/Runtime/Graphics/`：图形 API 抽象和 D3D12 后端。
- `Engine/Source/Runtime/RenderCore/`：Shader、DXC、RenderGraph 等渲染基础框架。
- `Engine/Source/Runtime/Assets/`：Mesh、Material、Model、Texture 和资源导入适配。
- `Engine/Source/Runtime/Scene/`：Scene、GameObject、Component 和 ECS 集成。
- `Engine/Source/Runtime/Render/`：Renderer、具体管线、Pass 和 Upscaler。
- `Engine/Source/Runtime/Project/`：项目描述、场景序列化和项目加载。
- `Engine/Source/Runtime/EngineRuntime/`：引擎生命周期、插件管理和运行时编排。
- `Engine/Source/Runtime/EngineRuntime/`：Runtime 生命周期、项目/插件编排，以及 `DSMEngineRuntime.dll` 公共 Facade target 的 CMake 定义。
- `Engine/Source/Runtime/Math/`：数学基础类型和空间查询。
- `Engine/Source/Editor/`：编辑器基础设施、面板和工具服务。
- `Engine/Source/Editor/ImGui/`：共享 ImGui/ImGuizmo 与 D3D12 overlay。
- `Engine/Source/ThirdParty/`：第三方源码、submodule 和依赖适配规则。
- `Engine/Shaders/`：HLSL 着色器代码。

## 记录原则

- 只有当架构说明能帮助后续 Agent 找入口或避坑时才新增。
- 临时调查过程放入 Exec-Plan。
- 如果文档过期，应明确标记或删除，避免误导。

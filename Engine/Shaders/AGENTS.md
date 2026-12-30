# Engine Shaders 规则

- 引擎 shader include 只能使用 `/EngineShaders/...` 虚拟根，不使用裸相对路径或物理路径。
- 修改 include、挂载或路径规则后运行 `python Engine\Tools\dsm.py verify --gate shader-includes`。
- 修改编译、缓存或 DXC 接入后执行对应项目构建与运行验证；涉及画面行为时再执行 `python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj` 和人工观察。
- 约束背景见 `Docs/Knowledge/ShaderIncludeConvention.md`，只在需要时加载。
- 除非任务明确要求，不修改 `Engine/Source/ThirdParty/dxc/`，也不绕过项目 include handler。

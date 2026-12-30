状态：completed | 最后更新：2026-12-24
当前里程碑：M3 完成
下一步：无
阻塞与待确认：无
最近一次有效验证：2026-12-24 Debug/Release 构建、SceneBoundsTests、RenderLab 验证与外部项目 SDK 验证通过
本轮需要先读的文件：Engine/Source/Runtime/Scene/Private/SceneFacade.cpp、Engine/Source/Runtime/Scene/Private/SceneHandleAllocator.h、Engine/Source/Runtime/Scene/Private/Component/ComponentFacade.h

# 本地化场景组件门面实现

## 摘要 (Summary)

删除未使用的 `ObjectIDAllocator`，用一个私有 Scene 句柄分配器统一分配场景、对象和组件实例身份。将 Transform、Camera、MeshRenderer、Light 的公共方法实现从 `SceneFacade.cpp` 移到各自私有组件实现文件，使新增组件时在组件自己的实现处完成公共方法转发。

同时移除 `GameObjectImpl.h` 中集中维护的内部类型到公共类型 ID 映射，把类型 ID 声明在各内部组件类上。完成后新增内建组件不需要修改 `SceneFacade.cpp` 或 `GameObjectImpl.h`。

## 背景 (Context)

- `ObjectIDAllocator.h` 没有任何引用，且分配值从 0 开始，不符合当前 `SceneHandle`、`ObjectHandle` 和组件实例身份以 0 表示无效的约定。
- 当前场景、对象和组件实例分别使用多份原子或成员计数器，职责重复。
- `SceneFacade.cpp` 除 Scene/GameObject 门面与类型分派入口外，还承载四个公共组件类的全部方法转发，新增组件会被迫扩大该文件。
- `GameObjectImpl.h` 的 `ComponentInstanceTraits` 额外为每个组件的内部实现声明公共类型 ID，组件新增逻辑分散在总门面文件中。

## 实施计划 (Implementation Plan)

### M1 统一句柄分配

- 删除 `Engine/Source/Runtime/Scene/Private/Object/ObjectIDAllocator.h`。
- 增加私有 `SceneHandleAllocator.h`，使用原子 `fetch_add` 分配从 1 开始的进程内唯一 64 位值。
- SceneHandle、ObjectHandle 和组件实例身份统一调用该分配器；删除 `Scene.cpp` 的独立对象计数器及 `SceneImpl::AllocateComponentHandle`。

### M2 组件门面实现本地化

- 在 `Engine/Source/Runtime/Scene/Private/Component/` 增加公共组件解析辅助头，统一验证场景、对象、组件类型、实例身份与内部实现存在性。
- 将四个组件公共类的方法实现分别迁入 `TransformComponent.cpp`、`CameraComponent.cpp`、`MeshRenderer.cpp` 和 `Light.cpp`。
- 每个内部组件类声明自己的公共 `ComponentTypeId`；`GameObjectImpl` 通过概念检测使用该 ID，不再维护组件类型特化表。
- `SceneFacade.cpp` 只保留 Scene、GameObject、句柄注册和类型分派入口。

### M3 文档与验证

- 更新 `Docs/Architecture/ModuleGraph.md` 中新增组件涉及的落点说明。
- 搜索确认 `ObjectIDAllocator`、旧组件门面实现符号和集中式 `ComponentInstanceTraits` 不再存在。
- 构建受影响目标并运行 Scene 测试；重新执行外部项目 SDK 与 RenderLab 项目验证。

## 验证 (Validation)

1. 搜索旧结构残留：

```powershell
rg -n "ObjectIDAllocator|ComponentInstanceTraits|AllocateComponentHandle" Engine Projects Docs/Architecture
rg -n "TransformComponent::|CameraComponent::|MeshRenderer::|Light::" Engine/Source/Runtime/Scene/Private/SceneFacade.cpp
```

2. Debug/Release 构建 `DSMEngineRuntime`、Host、Editor 和 `SceneBoundsTests`。
3. 运行 Debug/Release `SceneBoundsTests`。
4. 构建 Debug RenderLabModule/RenderLabTools/DSMEditor，并执行 RenderLab `validate`。
5. 执行 `VerifyExternalProject.ps1 -Configuration Debug`。

实际结果：旧分配器和集中式类型特化无命中，`SceneFacade.cpp` 无具体组件方法；Debug/Release Engine 目标、Debug RenderLab 目标和外部项目 SDK 验证通过，Debug/Release `SceneBoundsTests` 通过。

## 进展 (Progress)

- 2026-12-24：完成 M1，删除 `ObjectIDAllocator.h`，新增共享 `SceneHandleAllocator`，场景、对象和组件实例身份统一从 1 单调分配。
- 2026-12-24：完成 M2，新增 `ComponentFacade.h` 与四个独立组件门面实现文件；各内部组件类自行声明 `PublicTypeId`，删除 `ComponentInstanceTraits`。
- 2026-12-24：完成 M3，更新架构文档并完成 Debug/Release、RenderLab 与外部项目验证。

## 意外与发现 (Surprises & Discoveries)

- 重复运行外部项目脚本时发现 Streamline 启动的 NVIDIA 更新辅助进程会继承日志句柄，短暂阻止脚本清理旧 fixture；结束这些本次验证产生的辅助进程后脚本正常完成，与 Scene 源码无关。

## 决策记录 (Decision Log)

- 不保留一个命名误导且从 0 分配的旧分配器；统一为语义明确的 Scene 句柄分配器。
- 组件公共方法实现与内部组件实现放在同一私有组件目录；总 Scene 门面不再承担具体组件转发。
- 组件操作表仍保持显式声明，不引入静态自注册；新增组件只修改自身公共头、内部实现、同名门面 `.cpp` 和显式操作表，不修改 `SceneFacade.cpp` 或 `GameObjectImpl.h`。

## 结果与复盘 (Outcomes & Retrospective)

`SceneFacade.cpp` 已缩减为 Scene、GameObject 和句柄注册入口。组件公共方法转发与内部实现按组件聚合，内部类型 ID 映射归于内部组件类，句柄身份由一个私有分配器统一提供。没有已知功能风险或后续阻塞。

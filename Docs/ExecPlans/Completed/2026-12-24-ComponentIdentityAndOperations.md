状态：completed | 最后更新：2026-12-24
当前里程碑：M3 完成
下一步：无
阻塞与待确认：无
最近一次有效验证：2026-12-24 Debug/Release 构建、SceneBoundsTests、RenderLab Debug/Release 和外部项目 SDK 验证通过
本轮需要先读的文件：Engine/Source/Runtime/Scene/Private/Component/Component.h、Engine/Source/Runtime/Scene/Private/Object/GameObjectImpl.h、Engine/Source/Runtime/Scene/Private/Component/ComponentRegistry.cpp

# 组件实例身份与操作本地化

## 摘要 (Summary)

删除 `GameObjectImpl` 中的组件实例影子表和类型 ID 探测逻辑，让每个 `IComponent` 自己持有实例 ID。实例 ID 由所属对象内单调递增，不再为组件分配消耗全局原子。

组件操作表改为 `get/add/remove/copy`。查询组件即取得身份；复制规则和依赖规则移动到各组件自己的 `.cpp`，`Scene.cpp` 不再逐项枚举公共组件执行复制。

## 背景 (Context)

- `GameObjectImpl::m_ComponentInstances` 以公共类型 ID 保存组件实例身份，与 EnTT 中真实组件分离。
- 删除组件后旧句柄依赖删除映射才能失效，新增组件还需要维护 `PublicTypeId` 和身份同步模板。
- `ComponentOperations` 只有 `has/add/remove`，Camera 的 Transform 依赖写在公共注册文件，四种组件的场景复制仍散落在 `Scene.cpp`。
- 添加组件和复制 MeshRenderer 材质数组可能分配内存，不应以 `noexcept` 包装。

## 实施计划 (Implementation Plan)

### M1 组件实例身份

- `IComponent` 增加 `m_InstanceId`、`GetInstanceId()`、自定义移动构造与移动赋值；禁止复制。
- 新增私有 `Component.cpp` 实现 `IComponent` 构造和移动，调用所属 `GameObjectImpl::AllocateComponentInstanceId()`。
- `GameObjectImpl` 增加对象内单调计数器，删除 `m_ComponentInstances` 及全部身份维护函数。

### M2 组件操作与复制规则

- 将 `ComponentOperations` 改为 `typeId/get/add/remove/copy`，`get` 返回 `const IComponent*`。
- 每个组件 `.cpp` 提供自己的操作访问函数，复制回调只复制值，不负责判断源组件是否存在。
- `ComponentRegistry.cpp` 只保存显式操作指针，并提供 `CopyRegisteredComponents`，统一处理缺失、添加和值复制。
- Transform 删除操作拒绝在 Camera 仍存在时执行，保持“Camera 依赖 Transform”；Camera 添加继续自动补齐 Transform。
- `Scene.cpp` 删除四个公共组件的复制代码，改为调用 `CopyRegisteredComponents`；NativeScript 暂保持内部显式复制。
- 去除可能分配内存的组件操作方法上的 `noexcept`，包括组件添加、复制和 Renderer 材质赋值。

### M3 验证

- 更新 `SceneBoundsTests` 以覆盖依赖约束、组件删除重加、复制后组件身份独立和源组件缺失保留。
- 构建 Debug/Release Runtime、Host、Editor、RenderLab 目标和 Scene 测试。
- 运行 Debug/Release `SceneBoundsTests`、RenderLab 验证和外部项目 SDK 验证。

## 验证 (Validation)

在仓库根目录执行 Debug/Release 定向构建和 `SceneBoundsTests`；构建 Debug RenderLabModule/RenderLabTools/DSMEditor 并运行 `dsm.ps1 validate`；执行 `VerifyExternalProject.ps1 -Configuration Debug`。搜索确认 `GameObjectImpl` 不含 `m_ComponentInstances` 和 `GetComponentInstance`。

## 进展 (Progress)

- 2026-12-24：完成审查并确定对象内组件编号、组件自持身份和本地复制规则方案。
- 2026-12-24：完成 M1，`IComponent` 持有实例 ID，禁止复制并实现转移所有权的移动；删除 `GameObjectImpl` 的身份映射和维护函数。
- 2026-12-24：完成 M2，操作表改为 `get/add/remove/copy`，四个组件各自拥有依赖和复制规则，Scene 复制改为通用遍历。
- 2026-12-24：完成 M3，增强 Scene 测试并完成 Debug/Release、RenderLab 和外部项目验证。

## 意外与发现 (Surprises & Discoveries)

- Camera 当前可以在 Transform 被公共接口删除后继续存在；组件复制集中化需要明确维持“Camera 添加时补齐 Transform”，并阻止删除仍被 Camera 依赖的 Transform。
- EnTT 存储扩容会移动组件数据；测试新增 128 个 Camera 触发扩容，验证实例 ID 随移动转移且旧公共句柄继续有效。

## 决策记录 (Decision Log)

- 组件实例 ID 只需在所属对象内唯一，使用 `GameObjectImpl` 成员计数器，不调用全局句柄分配器。
- `IComponent` 禁止复制；移动操作转移实例 ID 并把源 ID 清零，避免 EnTT 连续存储重排时出现重复身份。
- 组件操作使用静态函数指针表，不用 `std::function`。
- 复制规则属于 Scene 运行时，不把序列化和 Editor 元数据加入组件操作表。
- `ComponentRegistry` 保留显式组件清单，不引入静态自注册。

## 结果与复盘 (Outcomes & Retrospective)

组件实例身份已直接归属内部组件，`GameObjectImpl` 不再维护公共类型到实例身份的影子映射。组件操作、依赖和复制规则已经按组件聚合，`Scene.cpp` 只保留通用复制入口和 NativeScript 特例。

运行证据位于 `.tmp/verification/scene-components/`。Debug/Release Engine 目标、Debug/Release `SceneBoundsTests`、Debug/Release RenderLab 验证和外部项目 SDK 验证全部通过。没有已知功能阻塞；项目自定义组件登记、通用反射以及 NativeScript 的统一操作描述仍为后续事项。

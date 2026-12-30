状态：completed | 最后更新：2026-12-24
当前里程碑：M3 完成
下一步：无
阻塞与待确认：无
最近一次有效验证：2026-12-24 Debug/Release 构建、SceneBoundsTests、RenderLab Debug/Release 和外部项目 SDK 验证通过
本轮需要先读的文件：Engine/Source/Runtime/Math/Public/Transform.h、Engine/Source/Runtime/Scene/Private/Component/TransformComponentImpl.h、Engine/Source/Runtime/Scene/Private/SceneHandleAllocator.h

# Transform 状态去重与句柄域拆分

## 摘要 (Summary)

删除 `TransformComponentImpl` 隐藏 `Math::Transform` 成员后重新定义的位置、缩放和旋转字段，让其构造函数、读取函数和数学计算直接复用父类。派生类只保留场景对象相关的世界矩阵计算和修改后的脏标记。

公共 `SceneHandle` 与 `ObjectHandle` 不再共用一个数值分配器，分别由独立内部函数生成。对象句柄继续保持不透明，不直接暴露 EnTT 实体值。

## 背景 (Context)

- `TransformComponentImpl : public Math::Transform` 再次声明 `m_Position`、`m_Scale` 和 `m_Rotation`，导致一个组件中存在两套状态。
- 父类方法不是虚函数，派生类方法只是隐藏父类实现；通过父类指针修改会与派生类读取结果不一致。
- 当前场景和对象都调用 `AllocateSceneHandle()`，但二者是不同类型与生命周期域，共享数值序列没有架构收益。

## 实施计划 (Implementation Plan)

### M1 Transform 状态去重

- `TransformComponentImpl` 删除自有的三个变换字段和重复读取函数。
- 带初始值的构造函数调用 `Math::Transform` 对应构造。
- `GetWorldMatrix`、`GetWorldToLocal` 保留在派生类，世界矩阵依赖 GameObject 父链。
- Set、Translate、Rotate、LookAt、LookTo 转发给 `Math::Transform` 后设置 `m_IsDirty`。
- 增加验证：通过 `Math::Transform` 基类引用修改位置后，派生组件读取到同一状态。

### M2 句柄域拆分

- `SceneHandleAllocator.h` 只提供 `AllocateSceneHandle()`，供 Scene 注册表使用。
- 新增 `ObjectHandleAllocator.h`，只提供 `AllocateObjectHandle()`，供 `SceneImpl::CreateObject` 使用。
- 组件实例 ID 继续由所属 `GameObjectImpl` 分配，不参与公共句柄分配。
- 保留 `ObjectHandle -> ObjectID` 映射和跨场景隔离测试。

### M3 验证

- Debug/Release 构建 Runtime、Host、Editor 和 `SceneBoundsTests`。
- 运行 Debug/Release `SceneBoundsTests`。
- 构建 Debug RenderLabModule/RenderLabTools/DSMEditor，运行 Debug RenderLab 验证。
- 执行外部项目 SDK 验证。

## 验证 (Validation)

在仓库根目录执行 Engine 与 RenderLab 的 Debug/Release 定向构建，运行 Scene 测试、RenderLab `validate` 和 `VerifyExternalProject.ps1 -Configuration Debug`。搜索确认 `TransformComponentImpl` 不再声明变换数据字段，且 Object 分配不调用 `AllocateSceneHandle()`。

## 进展 (Progress)

- 2026-12-24：确认 Transform 存在两套状态，确定拆分 Scene 与 Object 分配器。
- 2026-12-24：完成 M1，删除 TransformComponentImpl 的重复字段和读取实现，改为直接复用 Math::Transform。
- 2026-12-24：完成 M2，新增独立 ObjectHandleAllocator，Scene 与对象不再共享分配序列。
- 2026-12-24：完成 M3，新增基类状态一致性测试并完成 Debug/Release、RenderLab、外部项目验证。

## 意外与发现 (Surprises & Discoveries)

- EnTT 默认完整实体值包含版本位，但直接暴露仍会让不同 Scene 的实体数值重叠，并使公共 ABI 依赖 EnTT；本轮继续使用不透明对象句柄。
- Debug 项目验证进程最初缺少 Visual Studio Debug CRT 搜索路径并返回 `0xC0000135`；将对应 `debug_nonredist` 目录加入当前验证进程后 RuntimeHost、EditorHost 和插件验证全部通过，不涉及仓库产物缺失。

## 决策记录 (Decision Log)

- `Math::Transform` 是唯一变换状态所有者；`TransformComponentImpl` 只增加 GameObject 关系、世界矩阵与脏状态。
- SceneHandle 和 ObjectHandle 使用独立分配序列，不为了少写一个计数器共享身份域。
- 不直接暴露 EnTT 实体 ID，保留跨场景隔离和内部存储替换能力。

## 结果与复盘 (Outcomes & Retrospective)

`TransformComponentImpl` 现只保存 IComponent 身份与脏状态，所有变换数据直接归属 `Math::Transform`；通过父类或派生类接口访问都操作同一份状态。公共 Scene 与 Object 句柄使用独立分配序列，组件 ID 继续由对象局部计数器维护。

运行证据位于 `.tmp/verification/scene-components/`。Debug/Release Engine 目标与 Scene 测试、Debug/Release RenderLab 验证、外部项目 SDK 验证均通过。没有剩余功能阻塞。

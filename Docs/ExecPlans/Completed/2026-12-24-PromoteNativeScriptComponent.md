状态：completed | 最后更新：2026-12-24
当前里程碑：M3 完成
下一步：无
阻塞与待确认：无
最近一次有效验证：2026-12-24 Debug/Release 构建、SceneBoundsTests、RenderLab Debug/Release 和外部项目 SDK 验证通过
本轮需要先读的文件：Engine/Source/Runtime/EngineRuntime/Private/EditorRuntimeApi.cpp、Engine/Source/Editor/Private/EditorUI/ComponentDrawer/NativeScriptDrawer.h、Engine/Source/Runtime/Scene/Private/Component/NativeScript.h

# NativeScript 组件接口正规化

## 摘要 (Summary)

把只能由 EditorRuntime 专用函数访问的 NativeScript 改为正式公共组件 `NativeScriptComponent`。Editor Drawer 使用通用 Scene 组件模板完成查询、增删和启用切换，删除六个以 `Editor*NativeScript*` 命名的 Runtime 导出函数。

## 背景 (Context)

- NativeScript 当前是 Scene Private 类型，Editor 无法包含其头，于是 EngineRuntime 添加了 Has、Enabled、SetEnabled、Add、Remove、IsBound 六个专用桥接函数。
- Scene 复制和 Project 序列化已经按组件操作/编解码注册处理 NativeScript，但 EditorRuntime 仍存在按组件编写的硬编码接口。
- NativeScript 的脚本绑定对象 `ScriptableObject` 不需要暴露到公共头，公共句柄只需要稳定身份、启用状态和是否绑定。

## 实施计划 (Implementation Plan)

### M1 公共门面与内部重命名

- `ComponentTypeIds.h` 增加 NativeScript 数值 ID 和已有稳定字符串键 `dsm.scene.native-script`。
- 新增 `Public/Component/NativeScriptComponent.h`，提供 `TypeId`、`IsValid`、启用状态读写和 `IsBound`。
- 将 `NativeScript` 重命名为 `NativeScriptComponentImpl`，移动到同名 Impl 头；原 NativeScript.cpp 改为 NativeScriptComponent.cpp，同时实现公共转发和 ComponentOperations。
- ComponentRegistry 使用正式 TypeId 注册 NativeScriptComponentImpl，并让 Scene 更新、复制和 GameObject 聚合头使用新内部类型。

### M2 Editor 与序列化清理

- NativeScriptDrawer 改为直接使用 `HasComponent/GetComponent/AddComponent/RemoveComponent<NativeScriptComponent>()`。
- 删除 EditorRuntimeApi.h/.cpp 中六个 NativeScript 专用导出函数及内部类型访问。
- Project 序列化文件改用 NativeScriptComponentImpl 和公共稳定字符串键。
- 保留 Scene.cpp 使用 EnTT view 驱动 NativeScriptComponentImpl 更新，这是脚本系统自身职责。

### M3 验证

- 搜索确认 Engine/Editor 不再存在 `Editor*NativeScript*` 桥接函数。
- Debug/Release 构建 Runtime、Host、Editor、SceneBoundsTests 和 RenderLab 目标。
- 运行 SceneBoundsTests、RenderLab Debug/Release 验证与外部项目 SDK 验证。

## 验证 (Validation)

构建 `DSMEngineRuntime`、`DSMEngineHost`、`DSMEditorHost`、`SceneBoundsTests`、RenderLabModule、RenderLabTools 和 DSMEditor；运行 Debug/Release SceneBoundsTests 和 RenderLab `validate`，以及外部项目 SDK 验证。

## 进展 (Progress)

- 2026-12-24：确认 NativeScript 的额外硬编码集中在 EditorRuntime 六个专用导出接口，开始 M1。
- 2026-12-24：完成 M1，新增公共 NativeScriptComponent，内部实现重命名为 NativeScriptComponentImpl，并纳入统一组件操作表。
- 2026-12-24：完成 M2，NativeScriptDrawer 改用通用组件模板，六个 EditorRuntime 专用 NativeScript 导出全部删除。
- 2026-12-24：完成 M3，NativeScript 复制状态测试和 Debug/Release、RenderLab、外部项目验证通过。

## 意外与发现 (Surprises & Discoveries)

- 当前没有额外发现。

## 决策记录 (Decision Log)

- NativeScript 作为正式 Scene 组件公开轻量句柄，不公开内部 ScriptableObject 所有权和更新实现。
- Editor 只能通过通用公共组件模板操作 NativeScript，不再获得 Runtime 私有组件专用接口。

## 结果与复盘 (Outcomes & Retrospective)

NativeScript 现在与其他内建组件使用相同的公共类型 ID、模板操作、复制、序列化和 Editor 注册路径。EditorRuntime 不再导出任何 NativeScript 专用接口，内部 `ScriptableObject` 仍完全位于 Private 层。

运行证据位于 `.tmp/verification/scene-components/`。Debug/Release Runtime、Host、Editor、SceneBoundsTests 和 RenderLab 目标构建通过；Debug/Release RenderLab 验证与外部项目 SDK 验证通过。

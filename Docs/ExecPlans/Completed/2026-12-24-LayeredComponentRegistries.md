状态：completed | 最后更新：2026-12-24
当前里程碑：M3 完成
下一步：无
阻塞与待确认：无
最近一次有效验证：2026-12-24 Debug/Release 构建、SceneBoundsTests、RenderLab Debug/Release 与外部项目 SDK 验证通过
本轮需要先读的文件：Engine/Source/Runtime/Project/Private/Serializer/Serializer.h、Engine/Source/Editor/Private/EditorUI/ComponentDrawer/ComponentDrawer.cpp

# 组件序列化与 Editor 注册解耦

## 摘要 (Summary)

保持 Scene Runtime 的组件身份和存储不变，把 Project 序列化与 Editor 组件面板从显式类型列表、`typeid` 名称和硬编码 Drawer 列表中拆出。

Project 建立独立的组件序列化注册表，按稳定字符串键保存组件数据，并兼容当前场景文件中的 `class DSM::...` 旧字段。Editor 建立 Drawer 注册表，由内建 Editor 注册函数提供列表，ComponentDrawerManager 不再认识具体组件。

本次不实现项目自定义动态组件存储、第三方反射库和插件卸载协议。

## 背景 (Context)

- 当前 SceneImpl 的 JSON 序列化依靠 `AllComponents` 类型列表和 `typeid(T).name()` 字段名。
- 当前场景文件使用 `class DSM::TransformComponent`、`class DSM::MeshRenderer` 等旧名称保存组件。
- Editor 的 ComponentDrawerManager 构造函数直接创建五个 Drawer，新增组件必须修改该管理器。
- 现有 Renderer、Camera 等 JSON 字段结构必须保持兼容。

## 实施计划 (Implementation Plan)

### M1 稳定字符串键与序列化注册

- 在 `ComponentTypeIds.h` 增加 Transform、Camera、MeshRenderer、Light 和 NativeScript 的稳定字符串键。
- 在 `Runtime/Project/Private/Serializer/Component/` 新增 `ComponentSerializationRegistry.h/.cpp` 和五类组件的独立编解码文件。
- `ComponentSerializationOperations` 提供稳定键、旧键列表、save 回调和 load 回调；Registry 负责保存与识别新旧 JSON。
- Scene 的新格式将组件放入每个对象的 `components` 对象；读取时兼容对象顶层的旧 `class DSM::...` 字段。
- `Serializer.h` 的 SceneImpl serializer 改为调用 Registry，不再遍历 `AllComponents`。
- 删除 `Component.h` 中的 `AllComponents` 和不再需要的 `type_list`。

### M2 Editor Drawer 注册

- 新增 `ComponentEditorRegistry.h/.cpp`，保存组件稳定键和 Drawer 工厂。
- 新增 `BuiltInComponentEditors.cpp`，显式注册五个现有 Drawer。
- ComponentDrawerManager 只从 Registry 创建 Drawer，不再包含具体 Drawer 头和类型。
- 保持现有 Drawer 的 UI、显示名、添加和删除行为不变。

### M3 测试与验证

- 在 SceneBoundsTests 中增加场景保存/读取验证：新格式使用稳定键、旧顶层键可读取、组件值保持一致。
- 搜索确认 SceneImpl serializer 不再使用 `AllComponents` 或组件 `typeid(T).name()`。
- 构建 Debug/Release Runtime、Host、Editor、SceneBoundsTests。
- 运行 SceneBoundsTests、RenderLab Debug/Release 验证和外部项目 SDK 验证。

## 验证 (Validation)

从仓库根目录执行 `cmake --preset engine`、目标 `DSMEngineRuntime`、`DSMEngineHost`、`DSMEditorHost`、`SceneBoundsTests`；执行 RenderLab Debug/Release 构建与 `dsm.ps1 validate`；执行 `VerifyExternalProject.ps1 -Configuration Debug`。Debug 运行进程需将 MSVC 14.44 `debug_nonredist/x64/Microsoft.VC143.DebugCRT` 加入当前进程 PATH。

## 进展 (Progress)

- 2026-12-24：确认旧场景组件键和 Editor Drawer 硬编码位置，开始 M1。
- 2026-12-24：完成 M1，新增 Project 组件序列化注册表与五类编解码文件，Scene 新格式使用 `components` 稳定键并兼容旧顶层 `class DSM::...` 字段，删除 `AllComponents`。
- 2026-12-24：完成 M2，新增 Editor Drawer 注册表和显式内建 Editor 注册函数，ComponentDrawerManager 不再包含具体组件 Drawer。
- 2026-12-24：完成 M3，新增新旧场景格式测试并完成 Debug/Release、RenderLab 与外部项目验证。

## 意外与发现 (Surprises & Discoveries)

- 现有场景文件仅使用 `class DSM::TransformComponent`、`class DSM::Light` 和 `class DSM::MeshRenderer` 旧键；Camera 尚需为新格式和旧键兼容同时提供注册。
- 序列化字段级 `adl_serializer` 暂保留在现有 Serializer.h，类型分派、存在性检查和旧格式迁移已经由独立 Registry 管理；后续使用反射或代码生成时再替换字段编解码实现。

## 决策记录 (Decision Log)

- 新场景格式使用可读的稳定命名空间字符串键，不保存数值 TypeId，也不使用 RTTI 名称。
- 每个组件的序列化回调放在 Project 模块自己的文件中，Scene 不依赖 JSON。
- Editor 面板注册独立于 Runtime 和 Project，不把 UI 回调加入组件操作表。
- 不引入第三方反射库。

## 结果与复盘 (Outcomes & Retrospective)

Scene 不再枚举组件类型保存 JSON，运行时不依赖 `typeid(T).name()`。Project Registry 用稳定字符串键保存并兼容读取旧场景；Editor 由独立 Drawer Registry 创建面板，管理器不再认识具体组件。

运行证据位于 `.tmp/verification/scene-components/`。Debug/Release Engine 与 RenderLab 目标构建、Debug/Release SceneBoundsTests、Debug/Release RenderLab 验证以及外部项目 SDK 验证全部通过。未引入第三方反射库，也没有新增动态项目组件或插件卸载规则。

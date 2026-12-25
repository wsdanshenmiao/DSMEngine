# 修复场景公开句柄导致的帧率下降

状态：completed | 最后更新：2026-12-25
当前里程碑：完成
下一步：无
阻塞与待确认：无
最近一次有效验证：Release 500/2500 帧差值 7.36 ms/帧（约 136 FPS），CPU 6.08 ms/帧；Debug/Release Runtime 与 Editor 项目验证退出 0
本轮需要先读的文件：Engine/Source/Runtime/Scene/Public/SceneRenderData.h、Engine/Source/Runtime/Render/Private/Renderer/CommonPass/RenderResource.cpp、Engine/Source/Runtime/Render/Private/Renderer/CommonPass/Shadows.cpp

## 摘要 (Summary)

消除 Render 热路径对 Scene/组件公开句柄的重复解析，同时保持 Scene `Private/` 封装。

## 背景 (Context)

将 Render 改为使用公开 `GameObject`/组件句柄后，每帧各 Pass、阴影和 BVH 会反复通过全局场景注册表解析组件。性能基线为 16.9 ms/帧（约 64 FPS），CPU 12.3 ms/帧。临时计数显示每帧发生 32,905 次 `ResolveScene` 和 32,898 次 `ResolveObject`。

## 实施计划 (Implementation Plan)

1. Scene Public 提供 `SceneRenderSnapshot`，每帧一次性抽取 Mesh 实例和 Light 实例数据。
2. RenderResource 将快照转换为 GPU 资源数据和 `RenderObject` 缓存，Pass/阴影只读取缓存。
3. BVH 增加带世界包围盒的更新接口，避免重复解析 Transform/MeshRenderer。
4. 删除临时 `[DEBUG-a4f2]` 计数并复测帧时间。

## 验证 (Validation)

- Release 500/2500 帧差值：16.9 ms/帧降至 7.36 ms/帧，CPU 12.3 ms/帧降至 6.08 ms/帧。
- Debug/Release `DSMEngineRuntime` 目标构建退出 0。
- Debug/Release Runtime `--validate-runtime` 与 EditorHost `--headless --validate-project` 退出 0。
- `git diff --check` 退出 0。

## 进展 (Progress)

- 已确认根因是热路径中每帧约 3.3 万次句柄解析。
- 已实现统一帧快照与 RenderObject 缓存。
- 已删除全部临时计数代码。

## 意外与发现 (Surprises & Discoveries)

- 组件公开句柄适合低频工具/项目代码，不适合在每个渲染子网格上重复调用 getter。
- 单个 Scene 快照既保留模块边界，也能把场景解析降到每帧一次。

## 决策记录 (Decision Log)

- 不暴露 `*Impl` 或 EnTT，不在组件句柄中缓存易失效裸指针。
- 采用 Scene -> Render 的帧快照数据契约，Render 在快照之上维护 GPU 资源缓存。

## 结果与复盘 (Outcomes & Retrospective)

帧时间降低约 56%，等效帧率从约 64 FPS 提升到约 136 FPS，Debug/Release 场景加载验证通过。

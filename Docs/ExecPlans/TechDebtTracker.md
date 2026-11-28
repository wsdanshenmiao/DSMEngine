# 技术债跟踪

本文件记录 Exec-Plan 执行过程中发现、但不属于当前任务范围的后续事项。

| 日期 | 领域 | 事项 | 来源计划 | 状态 |
| --- | --- | --- | --- | --- |
| 2026-11-15 | Shader 缓存 | 引擎/项目 DXIL 尚无 generation/容量淘汰策略；新格式上线后历史无 magic 文件和孤儿 key 会继续保留 | `2026-11-15-ShaderCompilationCacheRefactor.md` | open |
| 2026-11-19 | Shader 编译 | 正式引入多线程批量编译前，需要验证共享 `IDxcCompiler3` 的并发契约，再决定保持共享或改为每线程实例 | `2026-11-19-ShaderCacheHardening.md` | open |
| 2026-11-19 | Shader 缓存 | 当前依赖 hash 覆盖整个来源树，正确但粒度过粗；热重载或 ShaderCompileWorker 落地时应实现 include closure | `2026-11-19-ShaderCacheHardening.md` | open |

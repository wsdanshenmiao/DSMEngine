# 技术债跟踪

本文件记录 Exec-Plan 执行过程中发现、但不属于当前任务范围的后续事项。

| 日期 | 领域 | 事项 | 来源计划 | 状态 |
| --- | --- | --- | --- | --- |
| 2026-11-15 | Shader 缓存 | 引擎/项目 DXIL 尚无 generation/容量淘汰策略；新格式上线后历史无 magic 文件和孤儿 key 会继续保留 | `2026-11-15-ShaderCompilationCacheRefactor.md` | open |
| 2026-11-19 | Shader 编译 | 正式引入多线程批量编译前，需要验证共享 `IDxcCompiler3` 的并发契约，再决定保持共享或改为每线程实例 | `2026-11-19-ShaderCacheHardening.md` | open |
| 2026-11-19 | Shader 缓存 | 当前依赖 hash 覆盖整个来源树，正确但粒度过粗；热重载或 ShaderCompileWorker 落地时应实现 include closure | `2026-11-19-ShaderCacheHardening.md` | open |
| 2026-12-10 | 构建 | PATH 中的 CMake 4.1.2 不识别 `Visual Studio 18 2026`；已验证 VS2026 自带 CMake 4.3.1 可生成 Engine、PBR 和 RayTracing 的 VS2026 工程 | `2026-12-09-RasterStreamlineDlssSrDlaa.md` | open |
| 2026-12-09 | DLSS 验证 | 本机未安装 RenderDoc；DLSS 相机运动、物体运动、透明材质和长期历史稳定性仍缺少 GPU capture 与人工画质证据 | `2026-12-09-RasterStreamlineDlssSrDlaa.md` | open |
| 2026-12-09 | DLSS 显存 | RTX 4060 Laptop 8 GB 在 300 帧 smoke 后可能触发 Streamline VRAM budget warning；当前保持 DLSS 并限频告警，仍需评估项目级显存峰值和卡顿 | `2026-12-09-RasterStreamlineDlssSrDlaa.md` | open |

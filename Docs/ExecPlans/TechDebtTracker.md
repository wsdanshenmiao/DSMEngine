# 技术债跟踪

本文件记录 Exec-Plan 执行过程中发现、但不属于当前任务范围的后续事项。

| 日期 | 领域 | 事项 | 来源计划 | 状态 |
| --- | --- | --- | --- | --- |
| 2026-11-15 | Shader 缓存 | 引擎/项目 DXIL 尚无 generation/容量淘汰策略；新格式上线后历史无 magic 文件和孤儿 key 会继续保留 | `2026-11-15-ShaderCompilationCacheRefactor.md` | open |
| 2026-11-19 | Shader 编译 | 正式引入多线程批量编译前，需要验证共享 `IDxcCompiler3` 的并发契约，再决定保持共享或改为每线程实例 | `2026-11-19-ShaderCacheHardening.md` | open |
| 2026-11-19 | Shader 缓存 | 当前依赖 hash 覆盖整个来源树，正确但粒度过粗；热重载或 ShaderCompileWorker 落地时应实现 include closure | `2026-11-19-ShaderCacheHardening.md` | open |
| 2026-12-11 | DLSS 验证 | RenderDoc 1.44 已安装；DLSS 相机运动、物体运动、透明材质和长期历史稳定性仍缺少 GPU capture 与人工画质证据 | `2026-12-09-RasterStreamlineDlssSrDlaa.md` | open |
| 2026-12-09 | DLSS 显存 | RTX 4060 Laptop 8 GB 在 300 帧 smoke 后可能触发 Streamline VRAM budget warning；当前保持 DLSS 并限频告警，仍需评估项目级显存峰值和卡顿 | `2026-12-09-RasterStreamlineDlssSrDlaa.md` | open |
| 2026-12-23 | 项目组件 | 尚未提供项目自定义跨 DLL ECS 组件类型系统；Engine 内建组件已具备模板化 `GameObject` 公共 API、稳定类型 ID 和失效安全句柄，自定义组件登记与通用反射仍延期 | `2026-12-24-TemplateSceneComponentArchitecture.md` | deferred |
| 2026-12-23 | Editor 项目切换 | 同一 Editor 进程内切换项目尚未实现；当前一个 `DSMEditorHost.exe` 进程对应一个 `.dsmproj`，切换需退出并重启 | `2026-12-23-ModulePublicBoundaryAndExtensionApiRefactor.md` | deferred |
| 2026-12-23 | 插件隔离 | 插件仍在 Host 进程内共享地址空间，错误插件可直接导致 Editor 崩溃；跨进程插件隔离未实现 | `2026-12-23-ModulePublicBoundaryAndExtensionApiRefactor.md` | deferred |
| 2026-12-23 | 模块热重载 | 尚未实现 Live Coding 或编辑器内项目模块/插件重编译重载；当前仅保留显式卸载、令牌和生命周期边界 | `2026-12-23-ModulePublicBoundaryAndExtensionApiRefactor.md` | deferred |
| 2026-12-23 | 发布打包 | 尚未实现正式内容 Cooking/Pak、压缩安装包、签名更新和 Shipping Monolithic；当前运行闭包和 manifest 仅保证可由未来打包器消费 | `2026-12-23-ModulePublicBoundaryAndExtensionApiRefactor.md` | deferred |
| 2026-12-23 | 外部项目构建 | 仓库外项目当前通过 `DSM_PROJECT_FILE`、`project` preset 或 `dsm.ps1` 复用 Engine CMake 图构建，尚未提供脱离 Engine 源码配置的独立 `find_package(DSMEngine)` SDK 构建入口 | `2026-12-23-ModulePublicBoundaryAndExtensionApiRefactor.md` | deferred |

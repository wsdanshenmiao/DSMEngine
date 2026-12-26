# 技术债跟踪

本文件记录 Exec-Plan 执行过程中发现、但不属于当前任务范围的后续事项。

| 日期 | 领域 | 事项 | 来源计划 | 状态 |
| --- | --- | --- | --- | --- |
| 2026-12-23 | 项目组件 | 尚未提供项目自定义跨 DLL ECS 组件类型系统；Engine 内建组件已具备模板化 `GameObject` 公共 API、稳定类型 ID 和失效安全句柄，自定义组件登记与通用反射仍延期 | `2026-12-24-TemplateSceneComponentArchitecture.md` | deferred |
| 2026-12-23 | Editor 项目切换 | 同一 Editor 进程内切换项目尚未实现；当前一个 `DSMEditorHost.exe` 进程对应一个 `.dsmproj`，切换需退出并重启 | `2026-12-23-ModulePublicBoundaryAndExtensionApiRefactor.md` | deferred |

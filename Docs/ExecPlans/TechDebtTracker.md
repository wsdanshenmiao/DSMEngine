# 技术债跟踪

本文件记录 Exec-Plan 执行过程中发现、但不属于当前任务范围的后续事项。

| 日期 | 领域 | 事项 | 来源计划 | 状态 |
| --- | --- | --- | --- | --- |
| 2026-11-15 | Shader 缓存 | 引擎/项目 DXIL 尚无 generation/容量淘汰策略；新格式上线后历史无 magic 文件和孤儿 key 会继续保留 | `2026-11-15-ShaderCompilationCacheRefactor.md` | open |
| 2026-11-19 | Shader 编译 | 正式引入多线程批量编译前，需要验证共享 `IDxcCompiler3` 的并发契约，再决定保持共享或改为每线程实例 | `2026-11-19-ShaderCacheHardening.md` | open |
| 2026-11-19 | Shader 缓存 | 当前依赖 hash 覆盖整个来源树，正确但粒度过粗；热重载或 ShaderCompileWorker 落地时应实现 include closure | `2026-11-19-ShaderCacheHardening.md` | open |
| 2026-12-10 | 构建 | PATH 中的 CMake 4.1.2 不识别 `Visual Studio 18 2026`；已验证 VS2026 自带 CMake 4.3.1 可生成 Engine、PBR 和 RayTracing 的 VS2026 工程 | `2026-12-09-RasterStreamlineDlssSrDlaa.md` | open |
| 2026-12-11 | DLSS 验证 | RenderDoc 1.44 已安装；DLSS 相机运动、物体运动、透明材质和长期历史稳定性仍缺少 GPU capture 与人工画质证据 | `2026-12-09-RasterStreamlineDlssSrDlaa.md` | open |
| 2026-12-09 | DLSS 显存 | RTX 4060 Laptop 8 GB 在 300 帧 smoke 后可能触发 Streamline VRAM budget warning；当前保持 DLSS 并限频告警，仍需评估项目级显存峰值和卡顿 | `2026-12-09-RasterStreamlineDlssSrDlaa.md` | open |
| 2026-12-11 | Gaussian Splatting | 当前稳定基数排序的组内名次由单线程顺序分配；需要以 25 万、50 万、100 万高斯验证吞吐，并决定是否恢复 WaveMatch 或引入多波前稳定排名 | `2026-12-11-GaussianSplattingProject.md` | open |
| 2026-12-11 | Gaussian Splatting | 尚未与普通不透明网格、深度缓冲、阴影和 TAA 做完整混合；混合路径需要单独定义深度分层、透明排序和运动向量契约 | `2026-12-11-GaussianSplattingProject.md` | open |
| 2026-12-11 | Gaussian Splatting | 当前未导入 `cameras.json`，自动取景不能复现训练相机；需要增加相机元数据导入和固定参考视角 | `2026-12-11-GaussianSplattingProject.md` | open |
| 2026-12-11 | Gaussian Splatting | 本机未安装官方 3DGS Viewer；现有 CPU 参考可验证数学，但仍缺少与官方 CUDA/SIBR Viewer 的跨实现图像对照 | `2026-12-11-GaussianSplattingProject.md` | open |
| 2026-12-11 | Gaussian Splatting | 本地真实测试 PLY 的来源页没有明确许可证，未纳入仓库；需要补充一套许可清晰、可再分发的 smoke fixture | `2026-12-11-GaussianSplattingProject.md` | open |
| 2026-12-11 | Gaussian Splatting | 记录容量按 16 倍高斯数估算，达到 16M 上限时只报告 overflow，尚未实现自动扩容、压缩或分块 LOD | `2026-12-11-GaussianSplattingProject.md` | open |
| 2026-12-11 | Gaussian Splatting | 当前通过启动参数选择 PLY，尚未实现编辑器内运行时切换/重载资产，也未把 GPU 统计回读后显示在 UI | `2026-12-11-GaussianSplattingProject.md` | open |
| 2026-12-11 | SSAO | 已替换为 4×4 确定性旋转噪声、16 样本半球核和深度/法线感知双边滤波；后续只需实机调参与画质验证 | SSAO 质量修复 | completed |
| 2026-12-11 | 动态链接 | 当前 DLL 使用自动导出并暴露大量内部 C++ 符号，不具备跨编译器/跨标准库 ABI 稳定性；插件或公开 SDK 落地前应收敛为显式 facade | `2026-12-11-EnableDynamicLinkage.md` | completed（2026-12-21 插件化模块架构） |
| 2026-12-11 | DXC 部署 | Xmake 默认部署 `directxshadercompiler 1.8.2405`，CMake 默认部署 Windows SDK DXC；需要时通过 `DSM_DXC_RUNTIME_DIR` 手工统一，尚未提供自动共享解析 | `2026-12-11-EnableDynamicLinkage.md` | completed（固定版本统一） |
| 2026-12-11 | Editor Host | `DSMEditor.dll` 已独立，但 Engine 仍无独立 Editor Host 可执行程序；当前由 PBR/RayTracing 等项目入口驱动 | `2026-12-11-EnableDynamicLinkage.md` | completed（`DSMEditorHost.exe`） |
| 2026-12-13 | 构建性能 | `DSMEngineCore` 已静态化，但尚未验证 `/GL`、`/LTCG` 与完整 `.def` 自动导出的兼容性；LTO 落地前需要单独检查符号提取、链接时间和 Debug 可调试性 | `2026-12-13-HybridStaticRuntime.md` | open |
| 2026-12-13 | Render 架构 | PBR 仍在可执行文件内创建 Forward/Deferred Pipeline 和部分 header-only Pass；后续应把 Pipeline、帧驱动和项目加载收回 Engine/Editor Facade | `2026-12-13-HybridStaticRuntime.md` | completed（项目 `main` 已移除） |
| 2026-12-19 | 第三方依赖 | Streamline 最小运行子集已直接纳入普通 Git；默认配置无需 Capture 即可链接和部署 DLSS 库，完整 SDK 仍未入库 | `2026-12-19-BundleStreamlineRuntime.md` | completed |
| 2026-12-19 | 构建 | Xmake 的 Assimp 包由 Visual Studio 生成器产出 Release CRT，Debug 目标链接会出现 `LNK2038/LNK1319`；需要修正包安装配置使 Debug/Release 库与引擎运行库一致 | `2026-12-16-AssetPackRepositoryHygiene.md` | completed（Debug 包按 MDd 安装） |
| 2026-12-21 | 项目渲染 | RayTracing 与 GaussianSplatting 的旧专用算法实现仍保留在 `Projects/*/Source/*` 子目录作为参考，尚未迁移到项目模块可用的公共管线扩展接口；当前模块选择内置 Forward 管线并通过 Host 验证 | `2026-12-20-PluginReadyEngineArchitecture.md` | open |

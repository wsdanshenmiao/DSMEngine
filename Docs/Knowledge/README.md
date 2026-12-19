# 知识库

本目录应轻量使用。目标是沉淀高频复用的活知识，而不是保存所有调查过程。

## 适合保留

- 高频复用的领域事实。
- 从源码中不容易直接看出的稳定约定。
- 已被多次验证的排查路径。
- 权威外部或内部资料链接。

## 避免放入

- 一次性调查流水账。
- 大段复制源码解释，容易随实现变化而过期。
- 大型原始日志。
- 应归入 `Docs/ExecPlans/` 的计划和过程记录。

## 维护规则

如果一篇知识记录变得过期或低价值，应删除，或改为引用对应的归档 Exec-Plan。

## ReSTIR DI 资料

- [RestirDI 实现地图（Markdown）](ReSTIRDISampleImplementation.md)：当前 `Projects/RayTracing/Source/RayTracing/RestirDI` 的数据流、数学合同、论文映射、参数和验证证据。
- [RestirDI 实现地图（HTML）](ReSTIRDISampleImplementation.html)：可搜索、可打印的同内容版本。
- [ReSTIR 原始论文中文精读与公式讲解](Bitterli2020ReSTIRChineseGuide.md)：面向个人学习的中文解读，不替代原论文。
- [SIGGRAPH 2023 ReSTIR 课程中文学习指南（PDF）](AGentleIntroductionToReSTIRSIGGRAPH2023CourseNotesZH精翻版.pdf)：课程笔记的原创学习提纲与实现提示。

原始论文请从 [NVIDIA Research 官方页面](https://research.nvidia.com/publication/2020-07_spatiotemporal-reservoir-resampling-real-time-ray-tracing-dynamic-direct) 获取。中间翻译 PDF、页面图片、缓存和生成脚本不纳入仓库知识库；本地整理副本位于 `D:\Notes\ReSTIR\archive`。

## Gaussian Splatting

- [高斯溅射资料与学习入口](GaussianSplatting/README.md)：原始论文、官方实现文档、版本信息、许可证边界、阅读顺序和文件哈希。
- [高斯溅射原理初步学习资料](GaussianSplatting/GaussianSplattingPrinciples.md)：从三维高斯表示、EWA 投影、瓦片排序、alpha 合成到 D3D12 实现边界的中文导读。

## Shader

- [Shader Include 约定](ShaderIncludeConvention.md)：虚拟挂载路径、DXC include handler 行为和静态检查入口。
- [UE 5.7.4 Shader 系统源码分析](UE57ShaderSystemAnalysis.md)：从 ShaderType、permutation、ShaderMap、DDC、Worker、参数绑定到 ShaderCodeLibrary 与 PSO cache 的源码级分析。

## 构建与部署

- [Windows 动态链接与运行库部署](DynamicLinking.md)：DLL 边界、MSVC 导入/导出、运行库与 PDB staging、默认/Capture 依赖差异。
- [外部 Asset Pack 与仓库卫生](AssetPacks.md)：大型压力资产的清单、可复现归档、离线安装、校验边界、许可和 Git 大文件门禁。

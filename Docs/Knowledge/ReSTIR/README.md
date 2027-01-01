# ReSTIR 资料与实现分析

本目录集中保存 ReSTIR 学习资料、论文翻译、UE 对比和 DSMEngine 的历史实现分析，
避免研究资料与高频工程文档混杂在知识库根目录。

## 从这里开始

1. 先读 [ReSTIR 原始论文中文精读与公式讲解](Bitterli2020ReSTIRChineseGuide.md)，建立
   RIS、reservoir、temporal/spatial reuse 和权重归一化的整体概念。
2. 对照 [ReSTIR 原始论文](ReSTIRPaper.pdf) 和
   [SIGGRAPH 2023 ReSTIR 课程英文原文](AGentleIntroductionToReSTIRSIGGRAPH2023CourseNotesEN.pdf)。
3. 需要中文课程提纲时阅读
   [SIGGRAPH 2023 ReSTIR 课程中文学习指南](AGentleIntroductionToReSTIRSIGGRAPH2023CourseNotesZH精翻版.pdf)。
4. 研究 ReSTIR PT 时阅读 [Lin 2026 原始论文](Lin2026ReSTIRPTEnhanced.pdf)，再按需查看
   [中文精翻](Lin2026ReSTIRPTEnhanced中文精翻.md) 和
   [深度技术分析](Lin2026ReSTIRPTEnhanced深度技术分析.md)。

原始 ReSTIR DI 论文可从
[NVIDIA Research 官方页面](https://research.nvidia.com/publication/2020-07_spatiotemporal-reservoir-resampling-real-time-ray-tracing-dynamic-direct)
获取。

## DSMEngine 实现与 UE 对比

- [DSMEngine ReSTIR DI 实现地图（Markdown）](ReSTIRDISampleImplementation.md)
- [DSMEngine ReSTIR DI 实现地图（HTML）](ReSTIRDISampleImplementation.html)
- [ReSTIR、UE 5.8 与 DSMEngine 源码级分析（Markdown）](ReSTIRUE5.8DSMEngineAnalysis.md)
- [ReSTIR、UE 5.8 与 DSMEngine 源码级分析（PDF）](ReSTIRUE5.8DSMEngineAnalysis.pdf)

`Projects/RayTracing` 是已从当前主线移除的实验项目，需要时可从 Git 历史恢复。
实现地图保留该实验项目的源码路径和验证记录，属于历史实现参考，不代表当前默认项目。

## ReSTIR PT Enhanced 资料

- [原始论文](Lin2026ReSTIRPTEnhanced.pdf)
- [中文精翻（Markdown）](Lin2026ReSTIRPTEnhanced中文精翻.md)
- [中文精翻（PDF）](Lin2026ReSTIRPTEnhanced中文精翻.pdf)
- [深度技术分析（Markdown）](Lin2026ReSTIRPTEnhanced深度技术分析.md)
- [深度技术分析（PDF）](Lin2026ReSTIRPTEnhanced深度技术分析.pdf)

## 论文与课程

- [ReSTIR 原始论文](ReSTIRPaper.pdf)
- [ReSTIR 原始论文中文精读](Bitterli2020ReSTIRChineseGuide.md)
- [ReSTIR 原始论文中文精读（PDF）](Bitterli2020ReSTIRChineseGuide.pdf)
- [ReSTIR GI：路径重采样原始论文（2021）](Ouyang2021ReSTIRGI.pdf)
- [Generalized Resampled Importance Sampling（2022）](Lin2022GeneralizedResamplingImportanceSampling.pdf)
- [面向生产环境重构时空重采样（2021）](WymanPanteleev2021RearchitectingSpatiotemporalResampling.pdf)
- [SIGGRAPH 2023 课程英文原文](AGentleIntroductionToReSTIRSIGGRAPH2023CourseNotesEN.pdf)
- [SIGGRAPH 2023 课程中文学习指南](AGentleIntroductionToReSTIRSIGGRAPH2023CourseNotesZH精翻版.pdf)

新增 3 份原始论文的出处、本地优化方式和许可边界见
[实时渲染技术资料集来源清单](../RenderingTechniques/Sources.md)。

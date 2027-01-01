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

## 工程活文档

- [Windows 动态链接与运行库部署](DynamicLinking.md)：DLL 边界、MSVC 导入/导出、运行库与 PDB staging、默认/Capture 依赖差异。
- [Shader Include 与缓存约定](ShaderIncludeConvention.md)：虚拟挂载路径、DXC include handler、实际依赖清单、磁盘缓存和静态检查入口。
- [RenderDoc 与 Streamline 截帧冲突](RenderDocCapture.md)：D3D12 帧捕获、GLFW 上下文和 Capture 构建排查。
- [DLSS 接入、调优与验证分析](DlssIntegrationAndValidation.md)：Streamline/NGX 数据契约、模式与参数取舍、低分辨率边界、RTX 4060 性能显存基线及自动/人工证据边界。
- [大型外部资产与仓库大文件](RepositoryHygiene.md)：本地大型资产忽略范围、GitHub 大文件阈值和检查入口。

## 图形与渲染研究

- [实时渲染技术资料集](RenderingTechniques/README.md)：DDGI、OIT、RayTracing、ReflectionProbes、SSAO、SSR 的论文原文、阅读路线、[DXR Functional Spec](RenderingTechniques/RayTracing/Microsoft_DirectXRaytracingFunctionalSpec.md)（v1.52）、来源清单与校验值。
- [ReSTIR 资料与实现分析](ReSTIR/README.md)：ReSTIR DI/PT 论文、中文解读、课程资料、UE 对比和 DSMEngine 历史实现分析。

## Unreal Engine 源码分析

- [UE 5.7.4 Shader 系统源码分析](UE/UE57ShaderSystemAnalysis.md)：ShaderType、permutation、ShaderMap、DDC、Worker、参数绑定和 PSO cache。

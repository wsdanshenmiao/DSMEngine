# 实时渲染技术资料集

本目录集中保存全局光照、光线追踪、屏幕空间反射、环境光照/反射探针、
屏幕空间环境遮蔽和顺序无关透明相关的一手资料。选择原则是优先保留原始论文、
作者或厂商公开技术资料、官方规范，以及能够直接指导工程落地的少量参考实现。

本目录只保存外部资料和阅读索引。DSMEngine 的实现分析、验证结果和任务计划
仍应写入 `Docs/Knowledge/` 中对应的活文档、`Docs/Reviews/` 或
`Docs/ExecPlans/`。

## 完整性与出处

- [Sources.md](Sources.md)：逐文件记录作者、年份、出处、下载 URL、本地优化方式和
  使用边界。
- [References.bib](References.bib)：可直接导入 Zotero、JabRef、BibLaTeX 等工具的
  BibTeX 条目。
- [SHA256SUMS.txt](SHA256SUMS.txt)：本目录全部外部文档及本轮新增 3 份 ReSTIR
  论文的 SHA-256。清单路径相对于 `Docs/Knowledge/`，采用标准
  `<sha256>  <path>` 格式。

## 推荐阅读顺序

### 混合全局光照与光追管线

1. [Dynamic Diffuse Global Illumination with Ray-Traced Irradiance Fields](DDGI/Majercik2019_DynamicDiffuseGlobalIllumination.pdf)：
   先理解 DDGI 的探针网格、八面体辐照度/可见性存储和查询方式。
2. [Scaling Probe-Based Real-Time Dynamic Global Illumination for Production](DDGI/Majercik2021_ScalingProbeBasedDDGIForProduction.pdf)：
   了解 RTXGI、Unity 和 UE4 落地时需要的自阴影偏置、探针状态机、级联体积及
   性能优化。
3. [Dynamic Diffuse Global Illumination Resampling](DDGI/Majercik2021_DynamicDiffuseGlobalIlluminationResampling.pdf)：
   研究 DDGI 与 ReSTIR 式重采样的组合，以及它和完整路径追踪的关系。
4. [ReSTIR GI](../ReSTIR/Ouyang2021ReSTIRGI.pdf)、
   [Generalized Resampled Importance Sampling](../ReSTIR/Lin2022GeneralizedResamplingImportanceSampling.pdf)、
   [Rearchitecting Spatiotemporal Resampling for Production](../ReSTIR/WymanPanteleev2021RearchitectingSpatiotemporalResampling.pdf)：
   分别覆盖间接路径复用、ReSTIR 理论基础和生产化实现。
5. [DirectX Raytracing Functional Specification](RayTracing/Microsoft_DirectXRaytracingFunctionalSpec.md)
   和 [Ray Tracing Gems](RayTracing/HainesAkenineMoller2019_RayTracingGems.pdf)：
   前者用于核对 DXR、Shader Table 与 Inline Raytracing 契约，后者用于查阅
   混合渲染、阴影、反射和降噪的工程章节。

完整 ReSTIR 阅读路线、中文材料和历史实现分析见
[ReSTIR 资料与实现分析](../ReSTIR/README.md)。

### 屏幕空间反射

1. [Efficient GPU Screen-Space Ray Tracing](SSR/McGuireMara2014_EfficientGPUScreenSpaceRayTracing.pdf)：
   透视正确 DDA、深度缓冲求交、多层深度和实现细节。
2. [An Adaptive Acceleration Structure for Screen-space Ray Tracing](SSR/Widmer2015_AdaptiveAccelerationStructureForScreenSpaceRayTracing.pdf)：
   面向复杂屏幕空间射线遍历的自适应加速结构。

### 环境光照与反射探针

1. [Rendering Synthetic Objects into Real Scenes](ReflectionProbes/Debevec1998_RenderingSyntheticObjectsIntoRealScenes.pdf)：
   理解 HDR 环境采集和基于图像光照的源头。
2. [An Efficient Representation for Irradiance Environment Maps](ReflectionProbes/RamamoorthiHanrahan2001_IrradianceEnvironmentMaps.pdf)：
   球形谐波漫反射环境光照和高阶近似边界。
3. [Real Shading in Unreal Engine 4](ReflectionProbes/Karis2013_RealShadingInUnrealEngine4.pdf)：
   GGX、split-sum、预滤波环境图和 BRDF LUT 的工程基线。
4. [Moving Frostbite to Physically Based Rendering 3.0](ReflectionProbes/Lagarde2014_MovingFrostbiteToPBR.pdf)：
   反射探针、IBL、能量一致性和大量生产环境细节。

### SSAO、GTAO 与间接遮蔽

1. [The Alchemy Screen-Space Ambient Obscurance Algorithm](SSAO/McGuire2011_AlchemyScreenSpaceAmbientObscurance.pdf)：
   屏幕空间遮蔽的采样和可视化模型。
2. [Scalable Ambient Obscurance](SSAO/McGuire2012_ScalableAmbientObscurance.pdf)：
   面向前向/延迟管线的深度预过滤、带宽和并行度优化。
3. [Practical Realtime Strategies for Accurate Indirect Occlusion](SSAO/Jimenez2016_PracticalRealtimeStrategiesForAccurateIndirectOcclusion.pdf)
   及 [2019 更新技术备忘](SSAO/Jimenez2019_PracticalRealtimeStrategies_UpdatedTechnicalMemo.pdf)：
   GTAO、多次反弹 AO、方向遮蔽和 GTSO。
4. [Intel XeGTAO README](SSAO/IntelXeGTAO_README.md)：
   可作为 GTAO 工程实现和参数组织的参考；项目已停止维护，但历史实现和说明仍完整。

### 顺序无关透明

1. [Weighted Blended Order-Independent Transparency](OIT/McGuireBavoil2013_WeightedBlendedOIT.pdf)
   和 [Layered Weighted Blended Order-Independent Transparency](OIT/Friederichs2021_LayeredWeightedBlendedOIT.pdf)：
   固定带宽、按层改进的加权混合路线。
2. [Dual Depth Peeling](OIT/BavoilMyers2008_DualDepthPeeling.pdf)：
   多层精确排序路线及其固定层数限制。
3. [Stochastic Transparency](OIT/Enderton2011_StochasticTransparency.pdf)
   和 [Stratified Sampling for Stochastic Transparency](OIT/Laine2011_StratifiedSamplingForStochasticTransparency.pdf)：
   用随机采样统一处理透明、抗锯齿和深阴影。
4. [Moment-Based Order-Independent Transparency](OIT/Muenstermann2018_MomentBasedOIT.pdf)
   和 [Phenomenological Transparency](OIT/McGuire2017_PhenomenologicalTransparency.pdf)：
   代表性高阶路线，分别覆盖矩重建和现象学透明模型。

## 选型提醒

- ReSTIR DI、ReSTIR GI 和 ReSTIR PT 解决的是不同采样域，不能把 ReSTIR DI
  直接视为全局光照方案。
- DDGI 主要解决动态漫反射间接光，不能替代清晰镜面反射；镜面部分仍需 SSR、
  反射探针或光追反射。
- SSAO/GTAO 是遮蔽近似，不是完整 GI；接入 GI 后应区分直接光和间接光的遮蔽。
- OIT 没有单一通用最优解。加权混合偏性能与稳定性，多层方法保留更多顺序信息，
  随机方法适合能与时间采样统一的渲染流程，矩方法则要单独评估重建稳定性。

## 使用边界

- 链接公开可访问不等于允许任意再分发。各文件的版权和许可仍归原作者、出版方或
  发布机构所有；未明确标注开放许可的论文按“本地学习与研究参考”处理。
- Ray Tracing Gems 为 CC BY-NC-ND 4.0；DXR 规范为 CC BY 4.0；
  Intel XeGTAO README 为 MIT。具体出处和处理方式见 [Sources.md](Sources.md)。
- 部分大型 PDF 是为了避免触发仓库大文件门禁而生成的本地优化副本，只重压缩图像
  或优化对象流，不改变论文标题、作者、页数和正文内容。对外发布仓库前应逐项复核
  再分发条件。

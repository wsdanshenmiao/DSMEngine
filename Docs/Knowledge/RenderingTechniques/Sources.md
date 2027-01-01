# 来源、处理方式与使用边界

本清单记录 [README.md](README.md) 中全部外部文档的来源。除特别说明外，
本地文件均来自原作者、会议、JCGT、NVIDIA Research、Microsoft 或出版机构提供的
公开页面。

## 本地优化说明

以下 7 份原始 PDF 体积较大或超过仓库 100 MiB 门禁，因此使用 PyMuPDF 做本地
图像重压缩，保留 PDF 文本、矢量、页面尺寸、页数和文档内容。处理参数均为
`dpi_threshold=201`、`dpi_target=200`；标为“有损”的条目使用
`quality=82`，其余使用无损图像编码。

| 本地文件 | 原始字节 | 本地字节 | 页数 | 处理 |
|---|---:|---:|---:|---|
| `ReSTIR/Ouyang2021ReSTIRGI.pdf` | 165,410,530 | 25,196,550 | 13 | 有损图像重压缩 |
| `ReSTIR/WymanPanteleev2021RearchitectingSpatiotemporalResampling.pdf` | 92,156,535 | 6,127,113 | 19 | 有损图像重压缩 |
| `ReSTIR/Lin2022GeneralizedResamplingImportanceSampling.pdf` | 53,532,327 | 8,907,958 | 23 | 无损图像重压缩 |
| `ReflectionProbes/Lagarde2014_MovingFrostbiteToPBR.pdf` | 54,643,517 | 7,348,384 | 122 | 有损图像重压缩 |
| `SSAO/Jimenez2019_PracticalRealtimeStrategies_UpdatedTechnicalMemo.pdf` | 33,214,096 | 2,155,925 | 15 | 无损图像重压缩 |
| `OIT/Muenstermann2018_MomentBasedOIT.pdf` | 37,494,620 | 1,630,175 | 20 | 有损图像重压缩 |
| `OIT/McGuire2017_PhenomenologicalTransparency.pdf` | 41,381,041 | 3,907,149 | 14 | 有损图像重压缩 |

优化后均重新打开核对页数。除 GRIS 第 2 页有两个图内数字在文本提取顺序上出现
差异外，其余优化的 PDF 逐页提取文本与原文件一致；GRIS 第 2 页同时做了原文件与
本地文件的并排视觉检查。

## ReSTIR 新增论文

| 本地文件 | 文献 | 来源与本地处理 |
|---|---|---|
| [Ouyang2021ReSTIRGI.pdf](../ReSTIR/Ouyang2021ReSTIRGI.pdf) | Y. Ouyang, S. Liu, M. Kettunen, M. Pharr, J. Pantaleoni. *ReSTIR GI: Path Resampling for Real-Time Path Tracing*. Computer Graphics Forum 40(8), 2021. DOI: `10.1111/cgf.14378`。 | [NVIDIA 原始 PDF](https://d1qx31qr3h6wln.cloudfront.net/publications/ReSTIR%20GI.pdf)；本地为优化副本。 |
| [WymanPanteleev2021RearchitectingSpatiotemporalResampling.pdf](../ReSTIR/WymanPanteleev2021RearchitectingSpatiotemporalResampling.pdf) | Chris Wyman, Alexey Panteleev. *Rearchitecting Spatiotemporal Resampling for Production*. High-Performance Graphics 2021. DOI: `10.2312/hpg.20211281`。 | [NVIDIA 原始 PDF](https://d1qx31qr3h6wln.cloudfront.net/publications/hpg21_rearchitectingReSTIR.pdf)；本地为优化副本。 |
| [Lin2022GeneralizedResamplingImportanceSampling.pdf](../ReSTIR/Lin2022GeneralizedResamplingImportanceSampling.pdf) | Daqi Lin, Markus Kettunen, Benedikt Bitterli, Jacopo Pantaleoni, Cem Yuksel, Chris Wyman. *Generalized Resampled Importance Sampling: Foundations of ReSTIR*. ACM Transactions on Graphics 41(4), 2022. DOI: `10.1145/3528223.3530158`。 | [NVIDIA 原始 PDF](https://d1qx31qr3h6wln.cloudfront.net/publications/sig22_GRIS.pdf)；本地为优化副本。 |

ReSTIR 原始论文、课程笔记、中文材料和 ReSTIR PT Enhanced 由
[ReSTIR/README.md](../ReSTIR/README.md) 维护。

## DDGI

| 本地文件 | 文献 | 来源与本地处理 |
|---|---|---|
| [Majercik2019_DynamicDiffuseGlobalIllumination.pdf](DDGI/Majercik2019_DynamicDiffuseGlobalIllumination.pdf) | Zander Majercik, Jean-Philippe Guertin, Derek Nowrouzezahrai, Morgan McGuire. *Dynamic Diffuse Global Illumination with Ray-Traced Irradiance Fields*. Journal of Computer Graphics Techniques 8(2), 2019，30 页。 | [JCGT 官方 low-resolution PDF](https://jcgt.org/published/0008/02/01/paper-lowres.pdf)；原始高分辨率 PDF 为 137.8 MB，未纳入仓库。 |
| [Majercik2021_ScalingProbeBasedDDGIForProduction.pdf](DDGI/Majercik2021_ScalingProbeBasedDDGIForProduction.pdf) | Zander Majercik, Adam Marrs, Josef Spjut, Morgan McGuire. *Scaling Probe-Based Real-Time Dynamic Global Illumination for Production*. Journal of Computer Graphics Techniques 10(2), 2021，29 页。 | [JCGT 官方 low-resolution PDF](https://jcgt.org/published/0010/02/01/paper-lowres.pdf)。 |
| [Majercik2021_DynamicDiffuseGlobalIlluminationResampling.pdf](DDGI/Majercik2021_DynamicDiffuseGlobalIlluminationResampling.pdf) | Zander Majercik, Thomas Müller, Alexander Keller, Derek Nowrouzezahrai, Morgan McGuire. *Dynamic Diffuse Global Illumination Resampling*. arXiv:2108.05263，2021；期刊版本见 Computer Graphics Forum 41(1):158-171, 2022，DOI: `10.1111/cgf.14427`。 | [arXiv 官方 PDF](https://arxiv.org/pdf/2108.05263)。 |

## SSR

| 本地文件 | 文献 | 来源与本地处理 |
|---|---|---|
| [McGuireMara2014_EfficientGPUScreenSpaceRayTracing.pdf](SSR/McGuireMara2014_EfficientGPUScreenSpaceRayTracing.pdf) | Morgan McGuire, Michael Mara. *Efficient GPU Screen-Space Ray Tracing*. Journal of Computer Graphics Techniques 3(4), 2014，73-85。 | [JCGT 官方 low-resolution PDF](https://jcgt.org/published/0003/04/04/paper-lowres.pdf)。 |
| [Widmer2015_AdaptiveAccelerationStructureForScreenSpaceRayTracing.pdf](SSR/Widmer2015_AdaptiveAccelerationStructureForScreenSpaceRayTracing.pdf) | S. Widmer, D. Pająk, A. Schulz, K. Pulli, J. Kautz, M. Goesele, D. Luebke. *An Adaptive Acceleration Structure for Screen-space Ray Tracing*. High-Performance Graphics 2015. DOI: `10.1145/2790060.2790069`。 | [NVIDIA Research 官方 PDF](https://research.nvidia.com/sites/default/files/pubs/2015-08_An-Adaptive-Acceleration/AcceleratedSSRT_HPG15.pdf)。 |

## 环境光照与反射探针

| 本地文件 | 文献 | 来源与本地处理 |
|---|---|---|
| [Debevec1998_RenderingSyntheticObjectsIntoRealScenes.pdf](ReflectionProbes/Debevec1998_RenderingSyntheticObjectsIntoRealScenes.pdf) | Paul Debevec. *Rendering Synthetic Objects into Real Scenes: Bridging Traditional and Image-based Graphics with Global Illumination and High Dynamic Range Photography*. SIGGRAPH 1998. DOI: `10.1145/280814.280864`。 | [作者官方 PDF](https://www.pauldebevec.com/Research/IBL/debevec-siggraph98.pdf)。 |
| [RamamoorthiHanrahan2001_IrradianceEnvironmentMaps.pdf](ReflectionProbes/RamamoorthiHanrahan2001_IrradianceEnvironmentMaps.pdf) | Ravi Ramamoorthi, Pat Hanrahan. *An Efficient Representation for Irradiance Environment Maps*. SIGGRAPH 2001. DOI: `10.1145/383259.383317`。 | [作者官方 PDF](https://cseweb.ucsd.edu/~ravir/papers/envmap/envmap.pdf)。 |
| [Karis2013_RealShadingInUnrealEngine4.pdf](ReflectionProbes/Karis2013_RealShadingInUnrealEngine4.pdf) | Brian Karis. *Real Shading in Unreal Engine 4*. SIGGRAPH 2013 Physically Based Shading course notes，59 页。 | [Epic 官方 PDF](https://cdn2.unrealengine.com/Resources/files/2013SiggraphPresentationsNotes-26915738.pdf)。 |
| [Lagarde2014_MovingFrostbiteToPBR.pdf](ReflectionProbes/Lagarde2014_MovingFrostbiteToPBR.pdf) | Sébastien Lagarde, Charles de Rousiers. *Moving Frostbite to Physically Based Rendering 3.0*. SIGGRAPH 2014 course notes，122 页。 | [作者公开 PDF](https://seblagarde.files.wordpress.com/2015/07/course_notes_moving_frostbite_to_pbr_v32.pdf)；本地为优化副本。 |

## SSAO、GTAO 与间接遮蔽

| 本地文件 | 文献 | 来源与本地处理 |
|---|---|---|
| [McGuire2011_AlchemyScreenSpaceAmbientObscurance.pdf](SSAO/McGuire2011_AlchemyScreenSpaceAmbientObscurance.pdf) | Morgan McGuire, Brian Osman, Michael Bukowski, Padraic Hennessy. *The Alchemy Screen-Space Ambient Obscurance Algorithm*. High-Performance Graphics 2011. DOI: `10.1145/2018323.2018327`。 | [NVIDIA Research 官方 PDF](https://research.nvidia.com/sites/default/files/pubs/2011-08_The-Alchemy-Screen-space/paper.pdf)。 |
| [McGuire2012_ScalableAmbientObscurance.pdf](SSAO/McGuire2012_ScalableAmbientObscurance.pdf) | Morgan McGuire, Michael Mara, David Luebke. *Scalable Ambient Obscurance*. High-Performance Graphics 2012。 | [NVIDIA Research 官方 PDF](https://research.nvidia.com/sites/default/files/pubs/2012-06_Scalable-Ambient-Obscurance/McGuire12SAO.pdf)。 |
| [Jimenez2016_PracticalRealtimeStrategiesForAccurateIndirectOcclusion.pdf](SSAO/Jimenez2016_PracticalRealtimeStrategiesForAccurateIndirectOcclusion.pdf) | Jorge Jimenez, Xian-Chun Wu, Angelo Pesce, Adrian Jarabo. *Practical Realtime Strategies for Accurate Indirect Occlusion*. Technical Memo ATVI-TR-16-01，2016，9 页。 | [Activision 官方 PDF](https://www.activision.com/cdn/research/PracticalRealtimeStrategiesTRfinal.pdf)。 |
| [Jimenez2019_PracticalRealtimeStrategies_UpdatedTechnicalMemo.pdf](SSAO/Jimenez2019_PracticalRealtimeStrategies_UpdatedTechnicalMemo.pdf) | 同上作者。*Practical Real-Time Strategies for Accurate Indirect Occlusion*. Technical Memo ATVI-TR-19-01，2019，15 页。 | [Activision 官方 PDF](https://www.activision.com/cdn/research/Practical_Real_Time_Strategies_for_Accurate_Indirect_Occlusion_NEW%20VERSION_COLOR.pdf)；本地为优化副本。 |
| [IntelXeGTAO_README.md](SSAO/IntelXeGTAO_README.md) | Intel GameTechDev. *XeGTAO: An implementation of Jimenez et al., 2016 Ground Truth Ambient Occlusion*. 仓库已停止维护，仅作为历史实现参考。 | [GitHub 原始 README](https://raw.githubusercontent.com/GameTechDev/XeGTAO/master/README.md)，提交 `a5b1686c7ea37788eeb3576b5be47f7c03db532c`，MIT。 |

## 顺序无关透明

| 本地文件 | 文献 | 来源与本地处理 |
|---|---|---|
| [BavoilMyers2008_DualDepthPeeling.pdf](OIT/BavoilMyers2008_DualDepthPeeling.pdf) | Louis Bavoil, Kevin Myers. *Order Independent Transparency with Dual Depth Peeling*. NVIDIA，2008。 | [University of Utah 课程存档 PDF](http://www.eng.utah.edu/~cs5610/handouts/DualDepthPeeling.pdf)，当前重定向到 `my.eng.utah.edu`。 |
| [Enderton2011_StochasticTransparency.pdf](OIT/Enderton2011_StochasticTransparency.pdf) | Eric Enderton, Erik Sintorn, Peter Shirley, David Luebke. *Stochastic Transparency*. IEEE TVCG 17(8), 2011. DOI: `10.1109/TVCG.2010.123`。 | [NVIDIA Research 官方 PDF](https://research.nvidia.com/sites/default/files/pubs/2011-08_Stochastic-Transparency/stochtransp-tvcg.pdf)。 |
| [Laine2011_StratifiedSamplingForStochasticTransparency.pdf](OIT/Laine2011_StratifiedSamplingForStochasticTransparency.pdf) | Samuli Laine, Tero Karras. *Stratified Sampling for Stochastic Transparency*. Computer Graphics Forum 30(4), EGSR 2011. DOI: `10.1111/j.1467-8659.2011.01978.x`。 | [NVIDIA Research 官方 PDF](https://research.nvidia.com/sites/default/files/pubs/2011-06_Stratified-Sampling-for/laine2011egsr_paper.pdf)。 |
| [McGuireBavoil2013_WeightedBlendedOIT.pdf](OIT/McGuireBavoil2013_WeightedBlendedOIT.pdf) | Morgan McGuire, Louis Bavoil. *Weighted Blended Order-Independent Transparency*. Journal of Computer Graphics Techniques 2(2), 2013，20 页。 | [JCGT 官方 low-resolution PDF](https://jcgt.org/published/0002/02/09/paper-lowres.pdf)。 |
| [McGuire2017_PhenomenologicalTransparency.pdf](OIT/McGuire2017_PhenomenologicalTransparency.pdf) | Morgan McGuire, Michael Mara. *Phenomenological Transparency*. IEEE TVCG 23(9), 2017. DOI: `10.1109/TVCG.2017.2656082`。 | [NVIDIA Research 官方 PDF](https://research.nvidia.com/sites/default/files/pubs/2017-03_Phenomenological-Transparency/McGuire2017Transparency.pdf)；本地为优化副本。 |
| [Muenstermann2018_MomentBasedOIT.pdf](OIT/Muenstermann2018_MomentBasedOIT.pdf) | Cedrick Münstermann, Stefan Krumpen, Reinhard Klein, Christoph Peters. *Moment-Based Order-Independent Transparency*. PACMCGIT, 2018. DOI: `10.1145/3203206`。 | [KIT 公开机构库 PDF](https://publikationen.bibliothek.kit.edu/1000119988/79792119)；本地为优化副本。 |
| [Friederichs2021_LayeredWeightedBlendedOIT.pdf](OIT/Friederichs2021_LayeredWeightedBlendedOIT.pdf) | Fabian Friederichs, Martin Eisemann, Elmar Eisemann. *Layered Weighted Blended Order-Independent Transparency*. Graphics Interface 2021. DOI: `10.20380/GI2021.22`。 | [Graphics Interface 官方 PDF](https://graphicsinterface.org/wp-content/uploads/gi2021-22.pdf)。 |

## 光线追踪规范与综合资料

| 本地文件 | 文献 | 来源与本地处理 |
|---|---|---|
| [Microsoft_DirectXRaytracingFunctionalSpec.md](RayTracing/Microsoft_DirectXRaytracingFunctionalSpec.md) | Microsoft. *DirectX Raytracing (DXR) Functional Specification*, v1.52，2026-12-08。 | [Microsoft DirectX-Specs](https://raw.githubusercontent.com/microsoft/DirectX-Specs/543cd41ff7da48db74c22e711fd391af0c589957/d3d/Raytracing.md)，提交 `543cd41ff7da48db74c22e711fd391af0c589957`，CC BY 4.0。 |
| [HainesAkenineMoller2019_RayTracingGems.pdf](RayTracing/HainesAkenineMoller2019_RayTracingGems.pdf) | Eric Haines, Tomas Akenine-Möller (eds.). *Ray Tracing Gems: High-Quality and Real-Time Rendering with DXR and Other APIs*. Apress, 2019. DOI: `10.1007/978-1-4842-4427-2`。 | [Springer 官方开放获取 PDF](https://link.springer.com/content/pdf/10.1007/978-1-4842-4427-2.pdf)，CC BY-NC-ND 4.0，未修改。 |

## 版权与许可

- 明确开放许可：DXR 规范为 CC BY 4.0；Ray Tracing Gems 为
  CC BY-NC-ND 4.0；XeGTAO README 为 MIT。
- 其余论文来自公开下载页面，但公开可访问不代表允许在公开仓库中再分发。
  本目录将其作为本地学习与研究资料保存；如需将仓库公开发布，应逐项核对作者、
  会议或出版方的再分发条款，再决定保留链接还是文件。
- 本地优化副本不改变署名和文献出处，但不能替代原始版本作为归档引用。

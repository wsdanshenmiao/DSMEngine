# 高斯溅射资料与学习入口

本目录保存 DSMEngine 实现静态 3D Gaussian Splatting 所需的原始论文、官方文档快照、
来源信息和学习笔记。

整理日期：2026-12-11

## 从这里开始

1. 先读 [高斯溅射原理初步学习资料](GaussianSplattingPrinciples.md)，重点掌握三维高斯
   表示、二维协方差投影、瓦片排序和 alpha 合成。
2. 再读 [3D Gaussian Splatting 原始论文](Papers/2023-3D-Gaussian-Splatting.pdf)，
   对应第 4、6、7 节和补充材料。
3. 阅读 [EWA Splatting](Papers/2002-EWA-Splatting-TR.pdf)，理解屏幕空间椭圆足迹和
   低通滤波的来源。
4. 阅读 [gsplat 论文](Papers/2024-gsplat.pdf) 的 forward pass、栅格化和 dense
   rasterization 说明，把数学公式映射到 GPU 实现。
5. 根据后续路线选择 Mip-Splatting、2DGS、Scaffold-GS、4DGS 或压缩综述。

项目实现计划见：

- `Docs/ExecPlans/Completed/2026-12-11-GaussianSplattingProject.md`

当前 DSMEngine 实现入口：

- `Projects/GaussianSplatting/README.md`
- `Projects/GaussianSplatting/Source/GaussianSplatting/`
- `Projects/GaussianSplatting/Shaders/GaussianSplatting/`

## 推荐阅读顺序

| 顺序 | 资料 | 目的 |
| ---: | --- | --- |
| 1 | 本目录原理文档 | 建立完整概念和数据流 |
| 2 | 3DGS 原始论文 | 掌握原始表示、优化和实时渲染方法 |
| 3 | gsplat 论文 | 对照现代开源实现和 forward pass 公式 |
| 4 | EWA Splatting | 理解二维协方差投影与滤波 |
| 5 | A Survey on 3D Gaussian Splatting | 建立方法分支和应用版图 |
| 6 | Mip-Splatting | 解决多尺度抗锯齿 |
| 7 | 2D Gaussian Splatting | 理解几何一致性和表面重建 |
| 8 | Scaffold-GS | 理解结构化、LOD 和冗余控制 |
| 9 | 4D Gaussian Splatting | 理解动态场景路线 |
| 10 | 压缩综述 | 评估显存、带宽和部署方案 |
| 11 | InstantSplat | 理解稀疏视角和快速重建上游流程 |

## 论文

| 文件 | 标题 | 来源 | 版本/发表信息 | 阅读重点 |
| --- | --- | --- | --- | --- |
| [2002-EWA-Splatting-TR.pdf](Papers/2002-EWA-Splatting-TR.pdf) | EWA Splatting | MERL TR2002-49；[DOI](https://doi.org/10.1109/TVCG.2002.1021576) | IEEE TVCG 8(3)，2002 | 椭圆高斯、屏幕投影、滤波和表面/体 splatting 基础 |
| [2023-3D-Gaussian-Splatting.pdf](Papers/2023-3D-Gaussian-Splatting.pdf) | 3D Gaussian Splatting for Real-Time Radiance Field Rendering | [arXiv:2308.04079](https://arxiv.org/abs/2308.04079)；[项目页](https://repo-sam.inria.fr/fungraph/3d-gaussian-splatting/) | ACM TOG 42(4)，2023 | 原始表示、协方差投影、瓦片排序、alpha 合成和训练 |
| [2023-Mip-Splatting.pdf](Papers/2023-Mip-Splatting.pdf) | Mip-Splatting: Alias-free 3D Gaussian Splatting | [arXiv:2311.16493](https://arxiv.org/abs/2311.16493)；[项目页](https://niujinshuchong.github.io/mip-splatting/) | CVPR 2024 | 多尺度抗锯齿、3D 平滑滤波和 2D Mip filter |
| [2023-Scaffold-GS.pdf](Papers/2023-Scaffold-GS.pdf) | Scaffold-GS: Structured 3D Gaussians for View-Adaptive Rendering | [arXiv:2312.00109](https://arxiv.org/abs/2312.00109)；[项目页](https://city-super.github.io/scaffold-gs/) | CVPR 2024 | 锚点结构、神经高斯、冗余和视图自适应 |
| [2024-2D-Gaussian-Splatting.pdf](Papers/2024-2D-Gaussian-Splatting.pdf) | 2D Gaussian Splatting for Geometrically Accurate Radiance Fields | [arXiv:2403.17888](https://arxiv.org/abs/2403.17888)；[DOI](https://doi.org/10.1145/3641519.3657428) | SIGGRAPH 2024 | 二维定向高斯、ray-splat intersection、深度和几何一致性 |
| [2024-4D-Gaussian-Splatting.pdf](Papers/2024-4D-Gaussian-Splatting.pdf) | 4D Gaussian Splatting for Real-Time Dynamic Scene Rendering | [arXiv:2310.08528](https://arxiv.org/abs/2310.08528)；[项目页](https://guanjunwu.github.io/4dgs/) | CVPR 2024 | 时序变形、动态场景和 4D 表示 |
| [2024-InstantSplat.pdf](Papers/2024-InstantSplat.pdf) | InstantSplat: Sparse-view SfM-free Gaussian Splatting in Seconds | [arXiv:2403.20309](https://arxiv.org/abs/2403.20309)；[项目页](https://instantsplat.github.io/) | arXiv v6，2025 | 稀疏视角、无 SfM 初始化和快速重建 |
| [2024-gsplat.pdf](Papers/2024-gsplat.pdf) | gsplat: An Open-Source Library for Gaussian Splatting | [arXiv:2409.06765](https://arxiv.org/abs/2409.06765)；[代码](https://github.com/nerfstudio-project/gsplat) | JMLR MLOSS，2024 | 现代训练/渲染库、forward/backward、密度控制、抗锯齿 |
| [2024-3DGS-Compression-Survey.pdf](Papers/2024-3DGS-Compression-Survey.pdf) | 3DGS.zip: A Survey on 3D Gaussian Splatting Compression Methods | [arXiv:2407.09510](https://arxiv.org/abs/2407.09510)；[DOI](https://doi.org/10.1111/cgf.70078) | Computer Graphics Forum 44(2)，2025 | 量化、剪枝、结构共享、文件压缩和显存优化 |
| [2026-3DGS-Survey.pdf](Papers/2026-3DGS-Survey.pdf) | A Survey on 3D Gaussian Splatting | [arXiv:2401.03890](https://arxiv.org/abs/2401.03890) | ACM Computing Surveys；本地为 2026 v9 | 领域全景、方法分类、挑战和应用 |

## 官方文档快照

| 文件 | 内容 | 远端来源 | 快照信息 |
| --- | --- | --- | --- |
| [Official3DGS-README.md](Articles/Official3DGS-README.md) | 原始实现、训练、渲染、查看器和资产说明 | [graphdeco-inria/gaussian-splatting README](https://github.com/graphdeco-inria/gaussian-splatting/blob/main/README.md) | 2026-12-11 抓取；commit `54c035f7834b564019656c3e3fcc3646292f727d` |
| [Official3DGS-LICENSE.md](Articles/Official3DGS-LICENSE.md) | 原始实现许可证 | [gaussian-splatting LICENSE](https://github.com/graphdeco-inria/gaussian-splatting/blob/main/LICENSE.md) | 同一 commit |
| [gsplat-README.md](Articles/gsplat-README.md) | 开源 gsplat 功能、安装、推理和最新进展 | [nerfstudio-project/gsplat README](https://github.com/nerfstudio-project/gsplat/blob/main/README.md) | 2026-12-11 抓取；commit `512d366b67073d77ca099ede742683c165dfc23b` |
| [gsplat-LICENSE](Articles/gsplat-LICENSE) | Apache License 2.0 | [gsplat LICENSE](https://github.com/nerfstudio-project/gsplat/blob/main/LICENSE) | 同一 commit |

## 文件完整性

本地文件 SHA-256 清单位于 [SHA256SUMS.txt](SHA256SUMS.txt)。

可用 PowerShell 校验：

```powershell
Get-ChildItem -File -Recurse |
    Where-Object Name -NotIn @('README.md', 'GaussianSplattingPrinciples.md', 'SHA256SUMS.txt') |
    ForEach-Object {
        $relative = $_.FullName.Substring((Get-Location).Path.Length + 1).Replace('\', '/')
        "$((Get-FileHash -Algorithm SHA256 $_.FullName).Hash.ToLowerInvariant())  $relative"
    }
```

标准 PDF 文件头还应为 `%PDF-`；可通过 `pdfinfo <file>` 检查页数和页面尺寸。

## 许可证与使用边界

- 论文 PDF 的版权和再分发条件仍受原作者、期刊或 arXiv 许可约束。本目录中的副本用于
  本地学习和工程评估，不代表 DSMEngine 获得再次分发或商业使用授权。
- EWA 技术报告页面明确限制商业复制；需要对外分发时，应回到正式出版渠道确认许可。
- 原始 `gaussian-splatting` 代码是非商业研究许可证。不得把其 CUDA 光栅器直接复制到
  DSMEngine 的商业代码路径；许可证快照已保留在 `Articles/`。
- `gsplat` 使用 Apache 2.0，但其核心实现为 Python/CUDA。它可作为算法、数值和验证参考，
  不代表应直接把 CUDA 运行时引入 DSMEngine。
- 预训练 Gaussian PLY、训练图像和数据集有各自的许可证，不能因为渲染器开源就默认可
  再分发。

## 当前实现建议

对 DSMEngine 的首版建议：

- 目标为静态 3DGS 前向推理查看器，而不是训练器。
- 输入优先支持标准 3DGS PLY。
- 使用 D3D12 Compute 做投影、瓦片分桶、深度排序和逐像素合成。
- 首版保持 FP32，并优先保证坐标、投影、排序和颜色正确。
- 先独立显示高斯场景，不与 PBR 网格和阴影管线混合。
- 将 Mip-Splatting、2DGS、Scaffold-GS、4DGS 和压缩作为后续独立分支。

## 资料核对记录

- 2026-12-11：修正过一次 EWA 来源误命中。最初 MERL `TR-2002-12` 实际为另一篇论文，
  已替换为正确的 MERL `TR2002-49`《EWA Splatting》，并重新计算文件哈希。
- 2026-12-11：所有 PDF 均检查了 `%PDF-` 文件头和页数。

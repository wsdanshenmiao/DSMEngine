# GaussianSplatting

DSMEngine 的静态 3D Gaussian Splatting 前向推理项目。

当前实现：

- 读取 ASCII 或 binary little-endian 标准 3DGS PLY。
- 支持 SH 0 到 3 阶视点相关颜色。
- D3D12 Compute 高斯投影、椭圆裁剪和 `16 x 16` 瓦片分块。
- 64 位逻辑键稳定基数排序。
- 逐瓦片前后向 alpha 合成。
- Editor 相机交互、最终颜色/Alpha/深度调试视图。
- CPU/GPU 投影、瓦片、排序和参考图像自动对照。

首版只负责查看训练好的模型，不包含训练、COLMAP、动态 4DGS 或 PBR 光照。

## 构建

```powershell
cmake --preset gaussiansplatting
cmake --build --preset gaussiansplatting-debug
.\Engine\Tools\dsm.ps1 build Projects\GaussianSplatting\GaussianSplatting.dsmproj
```

## 运行

默认加载 `Content/Fixtures/SyntheticSplats.ply`：

```powershell
.\Engine\Tools\dsm.ps1 run Projects\GaussianSplatting\GaussianSplatting.dsmproj
```

加载标准 3DGS 模型目录中的 `point_cloud.ply`：

```powershell
.\Engine\Tools\dsm.ps1 run Projects\GaussianSplatting\GaussianSplatting.dsmproj --load-ply <path\to\point_cloud.ply>
```

若资产世界坐标需要 Y 轴镜像，可追加 `--flip-y`。该转换会同时作用于中心、
四元数旋转轴和后续由旋转/尺度生成的协方差。

## 验证

资产解析：

```powershell
.\Engine\Tools\dsm.ps1 run Projects\GaussianSplatting\GaussianSplatting.dsmproj --validate-asset Projects\GaussianSplatting\Content\Fixtures\SyntheticSplats.ply
.\Engine\Tools\dsm.ps1 run Projects\GaussianSplatting\GaussianSplatting.dsmproj --validate-asset Projects\GaussianSplatting\Content\Fixtures\SyntheticSh3.ply
```

GPU 数学、排序、Debug Layer 和图像：

```powershell
.\Engine\Tools\dsm.ps1 run Projects\GaussianSplatting\GaussianSplatting.dsmproj --validate-gpu --validate-render --smoke-frames 3 --debug-layer --output build\verification\gaussian-splatting\synthetic
```

Editor 初始化：

```powershell
.\Engine\Tools\dsm.ps1 editor Projects\GaussianSplatting\GaussianSplatting.dsmproj --validate-editor --smoke-frames 5
```

输出包括：

- `final.bmp`
- `reference.bmp`，仅小规模 fixture 生成
- `gpu-validation.json`
- `image-validation.json`
- `image-comparison.json`

## 主要实现

- `Source/GaussianSplatting/Asset/`：PLY schema、激活规则、SH 和资产边界。
- `Source/GaussianSplatting/Math/`：CPU 投影与 SH 参考实现。
- `Source/GaussianSplatting/Render/GaussianSplattingPass.cpp`：GPU Pass 编排。
- `Shaders/GaussianSplatting/`：投影、瓦片、排序和光栅化。
- `Source/GaussianSplatting/Validation/`：资产、GPU、图像和 CPU 对照验证。

## 已知限制

- 尚未与普通不透明网格、深度、阴影和 TAA 做完整混合。
- 尚未支持动态高斯、LOD、训练反向传播或压缩格式。
- 排序先保证稳定正确，组内名次分配仍是单线程顺序前缀，后续可根据真实大场景数据优化。
- 当前测试资产许可证未知时只保存在 `.tmp/` 或 `build/verification/`，不提交到仓库。

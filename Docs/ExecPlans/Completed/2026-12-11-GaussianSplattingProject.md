# 在 DSMEngine 中新增独立高斯溅射项目（已完成）

状态：completed

## 摘要 (Summary)

在 `Projects/GaussianSplatting` 新增一个独立项目单元，使用 DSMEngine 现有的
D3D12 RHI 和 RenderGraph 实现静态 3D Gaussian Splatting 的实时前向查看器。

首版输入为标准 3DGS 训练产物 `point_cloud.ply`，输出为可交互的 RGBA 场景画面，
支持：

- 标准 3DGS PLY 载入。
- 0 到 3 阶 SH 视点相关颜色。
- 三维高斯到二维椭圆的 EWA 近似投影。
- 视锥、近平面、屏幕和异常尺度裁剪。
- 瓦片分桶、深度排序和前后向 alpha 合成。
- 相机交互、调试视图、资产与渲染自动验证。

首版不实现训练、反向传播、COLMAP 重建、动态 4DGS、高斯与不透明网格的完整混合、
CUDA 互操作或商业授权代码的直接复用。

## 背景 (Context)

### 现有工程边界

- 引擎为 Windows、MSVC、C++23、D3D12，Runtime 包含 `Graphics` 和 `Render` 模块。
- `Engine/Source/Runtime/Graphics` 已提供 Compute Shader、StructuredBuffer、
  SRV/UAV、`Dispatch`、`DispatchIndirect`、Buffer 清除、复制和自动资源状态转换。
- `Engine/Source/Runtime/Render/RenderGraph` 已支持 Pass 声明、资源分类、culling
  和跨队列执行。
- `RenderPipelineBase` 已统一相机、视口、输出资源和 RenderGraph 生命周期。
- 现有项目入口为 `Projects/RenderLab` 和 `Projects/RayTracing`，均使用独立可执行目标，
  通过 `.dsmproj` 指定启动目标和启动场景。
- 当前机器 GPU 为 RTX 4060 Laptop 8 GB，驱动 581.29；适合 1080p 基础验证，
  不适合以数百万高斯、8 GB 以上显存占用作为首轮验收目标。

### 学习和调研资料

高斯溅射的原理学习文档与原始资料位于：

- `Docs/Knowledge/GaussianSplatting/GaussianSplattingPrinciples.md`
- `Docs/Knowledge/GaussianSplatting/README.md`
- `Docs/Knowledge/GaussianSplatting/Papers/`
- `Docs/Knowledge/GaussianSplatting/Articles/`

### 关键约束

- 原始 `graphdeco-inria/gaussian-splatting` CUDA 实现使用非商业研究许可证，
  不能直接复制其 CUDA 光栅器到 DSMEngine 商业路径。
- `nerfstudio-project/gsplat` 使用 Apache 2.0，但其核心为 Python/CUDA，不作为
  D3D12 Runtime 依赖。
- 首版只做前向推理。HLSL 前向渲染器不自动具备训练所需反向传播能力。
- 3DGS 是外观表示，不是完整 PBR 材质系统。首版不与现有 PBR 光照、阴影和材质
  管线混合。
- 3DGS 画面依赖瓦片内深度排序，不能以未排序普通 alpha blend 代替。
- DSMEngine 相机为左手、局部 `+Z` 前向；3DGS 常见训练数据和相机元数据可能使用
  不一致的坐标约定。资产导入必须建立单一、可验证的坐标转换边界。

## 范围与交付边界

### 范围内

1. 新增 `Projects/GaussianSplatting` 独立项目、项目描述、场景、shader 和构建入口。
2. 载入 ASCII 或 binary little-endian 的标准 3DGS PLY。
3. 支持 `f_dc + f_rest` 形式的 SH 0 到 3 阶颜色。
4. 在 GPU 上完成中心变换、协方差投影、椭圆包围盒、裁剪和瓦片分块。
5. 实现确定性的瓦片-高斯记录生成、深度排序和 alpha 合成。
6. 使用 Editor 相机和项目 UI 交互查看结果。
7. 提供资产、投影、排序、渲染和 Debug Layer 验证入口。
8. 记录参考画质、性能数据、资源上限和失败诊断。

### 范围外

1. 不从照片训练新高斯，不实现可微光栅化。
2. 不嵌入 Python、PyTorch、CUDA 或官方 SIBR Viewer。
3. 不实现 COLMAP/SfM 前端，只读取已有训练产物。
4. 不实现动态场景、蒙皮、刚体动画和 4DGS。
5. 不在首版实现高斯与普通网格的完全正确透明排序。
6. 不为高斯生成传统阴影、GI、PBR BRDF 或精确法线。
7. 不引入新的第三方二进制依赖，除非后续计划明确记录许可证、体积和平台边界。

## 目标项目结构

计划最终形成以下结构：

```text
Projects/GaussianSplatting/
  GaussianSplatting.dsmproj
  CMakeLists.txt
  xmake.lua
  Config/
    DefaultEngine.json
  Content/
    Scenes/
      GaussianSplatting.dsmscene
    Fixtures/
      SyntheticSplats.ply
  Shaders/
    GaussianSplatting/
      GaussianCommon.hlsli
      GaussianProjectionPass.hlsl
      GaussianTileCountPass.hlsl
      GaussianTileScatterPass.hlsl
      GaussianSortPass.hlsl
      GaussianRasterPass.hlsl
      GaussianCompositePass.hlsl
  Source/
    GaussianSplatting/
      main.cpp
      App/
        GaussianSplattingApp.h
        GaussianSplattingApp.cpp
      Asset/
        GaussianPlyLoader.h
        GaussianPlyLoader.cpp
        GaussianScene.h
        GaussianScene.cpp
      Math/
        GaussianProjection.h
        GaussianProjection.cpp
      Render/
        GaussianSplattingRenderPipeline.h
        GaussianSplattingRenderPipeline.cpp
        GaussianRenderResources.h
        GaussianRenderResources.cpp
        GaussianRenderSettings.h
      Validation/
        GaussianSplattingValidation.h
        GaussianSplattingValidation.cpp
```

首版不预创建该目录。实施开始后先建立最小可构建骨架，再逐里程碑填充。

## 技术设计

### 数据 ABI

GPU 数据按“固定基础属性 + 独立 SH 系数”拆分，避免不同 SH 阶数破坏基础结构步长：

- `GaussianBaseGpu`
  - 世界中心 `float4`
  - 世界旋转四元数 `float4`
  - 三维尺度 `float4`
  - 不透明度和其他控制量 `float4`
- `GaussianShGpu`
  - 固定容量的 SH 系数块，首版最多 16 个 RGB 系数。
  - 若采用 `float4` 打包，必须提供 CPU/HLSL 共用的布局验证。
- `GaussianProjectedGpu`
  - 屏幕中心、深度、逆协方差 conic、椭圆包围盒、可见标记等。
- `GaussianTileRecord`
  - 瓦片 ID、深度键、高斯 ID。

所有跨 CPU/HLSL 的结构在 C++ 中使用 `static_assert` 检查大小和对齐。首版使用
FP32；FP16/BF16 量化属于后续性能里程碑，不能提前混合进正确性基线。

### 每帧 Pass 图

计划顺序如下：

1. `GaussianUploadPass`
   - 在资产切换或首帧上传不可变高斯数据。
   - 每帧只更新相机常量和动态设置。
2. `GaussianProjectionPass`
   - 计算相机空间中心和深度。
   - 投影二维协方差。
   - 做近平面、视锥、屏幕和半径裁剪。
   - 计算 SH 颜色或写入后续所需方向数据。
3. `GaussianTileCountPass`
   - 计算椭圆轴对齐包围盒。
   - 对相交瓦片执行原子计数。
   - 统计有效高斯数和记录总数。
4. `GaussianTilePrefixPass`
   - 对瓦片计数量做前缀和。
   - 生成每瓦片起始偏移和全局记录容量。
5. `GaussianTileScatterPass`
   - 再次处理瓦片相交。
   - 用每瓦片原子游标写入排序前记录。
6. `GaussianSortPass`
   - 按 `(tileID, depthKey, gaussianID)` 的确定性逻辑键排序。
   - 首版可采用 64 位逻辑键的稳定基数排序。
   - 若首轮选择更简单的原型排序，只能用于单高斯和小 fixture；正式渲染必须通过
     大规模排序验证。
7. `GaussianRasterPass`
   - 每个 $16 \times 16$ 瓦片读取自己的连续记录区间。
   - 每个像素从前往后累积颜色、alpha、透射率和可选深度。
8. `GaussianCompositePass`
   - 合成项目背景。
   - 执行最终颜色空间转换。
   - 输出 RenderGraph 最终颜色和调试视图。

资源池要跨帧复用。瓦片记录容量变化时采用扩容而不是每帧销毁重建；上传后必须等待
GPU 完成再替换旧资源。所有 UAV 读写顺序由显式或已验证的自动 barrier 保证。

### 投影约定

首版使用以下单一约定：

1. 资产导入阶段把 PLY 世界坐标转换到 DSMEngine 世界坐标。
2. 每帧只使用一张相机世界到相机矩阵和一张投影矩阵。
3. 高斯中心、旋转和协方差经过同一个坐标转换。
4. 相机空间 $+Z$ 为前向，近平面裁剪为 $z > \epsilon$。
5. 屏幕坐标约定在 shader 注释和验证 fixture 中固定，不能在多个 Pass 中各自翻转 Y。
6. SH 方向统一为“相机位置到高斯中心”的单位向量。

必须建立以下最小测试：

- 相机正前方偏右上的高斯应投影到屏幕右上。
- 相机向前移动时同一高斯屏幕尺寸应增大。
- 旋转相机时同一高斯的椭圆长轴应随之变化。
- X/Y 镜像、协方差转置或四元数逆序必须被 fixture 检出。

### 排序策略

正式路径使用瓦片-高斯记录排序，而不是整个场景只按中心深度排序。验收要求：

- 排序键包含瓦片 ID，保证同瓦片记录连续。
- 同瓦片深度键单调不减。
- 深度相同时用高斯 ID 或稳定序号作为确定性 tie-break。
- 排序前后记录总数、瓦片计数和每个高斯覆盖瓦片数一致。
- 不允许依赖某个 GPU 的原子执行顺序来形成稳定结果。

### 颜色与输出

首版先复现参考查看器的数值约定，再接入 DSMEngine 输出：

- 中间颜色使用 `RGBA16_FLOAT`。
- alpha 写入单独通道或调试资源。
- 默认背景色可配置，默认黑色。
- sRGB 编码、tone mapping 和高斯 SH 颜色空间作为显式设置记录。
- 在参考图通过前，不把高斯颜色送入 PBR 光照计算。

### 首版失败保护

必须处理并记录：

- 非有限中心、尺度、四元数和 SH。
- 零长度四元数。
- 非正定或近奇异二维协方差。
- 零或负深度。
- 超大屏幕半径。
- 瓦片记录总数超过显存预算。
- 原子计数溢出。
- 排序键非法或深度键乱序。
- 资产 SH 系数数量不完整。
- D3D12 资源状态或描述符越界。

## 实施计划 (Implementation Plan)

### 里程碑 0：参考基线、资产和许可证确认（已完成，采用替代参考）

工作：

- 固定一份允许用于开发验证的小型 3DGS PLY。
- 记录资产来源、许可证、高斯数量和文件哈希。
- 用 CPU 参考光栅器和确定性 fixture 建立 RGB/alpha 基线；本机未安装官方查看器，
  官方查看器对照转为后续技术债。
- 记录参考分辨率、相机矩阵、SH 阶数、背景色和颜色空间。
- 建立最多 $2^20$、$5 \times 10^5$、$10^6$ 三档压力样本的预算。
- 再次确认原始 3DGS CUDA 代码不能直接复制到商业路径。

文件：

- `Docs/ExecPlans/Completed/2026-12-11-GaussianSplattingProject.md`
- 验证摘要写入本计划。
- 大型参考图和测试资产不长期放入 `Docs/`；测试资产进入项目 `Content/Fixtures`
  或生成目录，并在文档中记录来源与哈希。

成功标准：

- 每个测试资产都有来源、许可证、数量和哈希。
- 至少一张固定相机的参考图可用于自动比较。
- 如果无法生成官方参考图，明确记录阻塞原因和后续替代方案。

### 里程碑 1：独立项目骨架与构建入口（已完成）

工作：

- 创建 `Projects/GaussianSplatting`。
- 新增 `.dsmproj`、`Config/DefaultEngine.json`、最小启动场景。
- 新增 `CMakeLists.txt`、`xmake.lua` 和 `main.cpp`。
- 项目启动时先初始化 `ContentPaths`，再启动 Engine，避免项目 shader 根未就绪。
- 修改根 `xmake.lua` includes。
- 修改根 `CMakeLists.txt` 增加项目选项和 `DSM_PROJECT_FILE` 分支。
- 修改 `CMakePresets.json` 增加 `gaussiansplatting` preset 和 Debug/Release build preset。
- 修改 `Tools/dsm.ps1` 的 CMake preset 映射。

文件：

- `Projects/GaussianSplatting/**`
- `xmake.lua`
- `CMakeLists.txt`
- `CMakePresets.json`
- `Tools/dsm.ps1`

成功标准：

- `Tools/dsm.ps1 check Projects\GaussianSplatting\GaussianSplatting.dsmproj` 通过。
- `xmake build GaussianSplatting` 通过。
- `cmake --preset gaussiansplatting` 与对应 Debug 构建通过。
- 可执行文件从项目目录启动 Editor，窗口标题和项目日志路径正确。
- 首版不修改 Engine Runtime 源码。

### 里程碑 2：PLY 解析、资产模型和坐标转换（已完成）

工作：

- 实现 ASCII、`binary_little_endian` PLY header 和 property 解析。
- 不依赖属性顺序；按名称查找标准 3DGS 属性。
- 支持 SH 0、1、2、3 阶，拒绝不完整或非标准系数数量。
- 实现 scale、opacity 和 quaternion 激活/校验。
- 实现资产坐标到 DSMEngine 坐标的统一转换矩阵。
- 实现 `--validate-asset <path.ply>`，输出 JSON 状态。
- 创建小型合成 PLY fixture，覆盖平移、旋转、各向异性、SH 和透明 alpha。

文件：

- `Source/GaussianSplatting/Asset/GaussianPlyLoader.*`
- `Source/GaussianSplatting/Asset/GaussianScene.*`
- `Content/Fixtures/SyntheticSplats.ply`
- `Source/GaussianSplatting/Validation/GaussianSplattingValidation.*`

成功标准：

- 正确读取标准 3DGS PLY。
- 属性重排后的同一 PLY 得到完全相同的 CPU 数据。
- 非有限值、零四元数和残缺 SH 返回明确错误，不崩溃。
- 合成 fixture 的高斯数量、属性范围和文件哈希固定。

### 里程碑 3：CPU 数学参考（已完成）

工作：

- 实现 CPU 端中心变换、协方差投影、conic、椭圆半径和瓦片包围盒。
- 实现小规模 CPU 前后向 alpha 合成。
- 实现瓦片排序键和记录计数参考。
- 对 $1$、$8$、$64$、$1024$ 高斯 fixture 生成可复现的期望数据。
- 明确矩阵行/列、Y 方向、深度键和 SH 方向约定。

文件：

- `Source/GaussianSplatting/Math/GaussianProjection.*`
- `Source/GaussianSplatting/Validation/GaussianSplattingValidation.*`

成功标准：

- 屏幕位置、二维协方差、半径、瓦片数量和像素 alpha 有确定性结果。
- 相机旋转、平移和分辨率变化的参考由测试覆盖。
- 参考结果不依赖 GPU 原子顺序。

### 里程碑 4：GPU 投影、裁剪和瓦片记录（已完成）

工作：

- 定义 CPU/HLSL 共用数据布局。
- 创建 Gaussian 基础属性、SH、投影结果、瓦片计数、偏移和记录 Buffer。
- 实现投影 Pass，并与 CPU 参考逐字段比较。
- 实现瓦片计数、前缀和和散射 Pass。
- 实现记录总数、最大瓦片记录数和溢出诊断。
- 提供 `--validate-tiles` 模式，把关键计数与 CPU 参考比较。

文件：

- `Shaders/GaussianSplatting/GaussianCommon.hlsli`
- `Shaders/GaussianSplatting/GaussianProjectionPass.hlsl`
- `Shaders/GaussianSplatting/GaussianTileCountPass.hlsl`
- `Shaders/GaussianSplatting/GaussianTileScatterPass.hlsl`
- `Source/GaussianSplatting/Render/GaussianRenderResources.*`

成功标准：

- 投影后的中心、深度、conic 和包围盒在容差内匹配 CPU。
- 每个瓦片记录数和全局记录总数匹配 CPU。
- 所有记录落入目标瓦片区间，无越界写入。
- 近平面、屏幕外大椭圆和异常尺度被正确裁剪或拒绝。

### 里程碑 5：GPU 排序、光栅化和交互查看（已完成）

工作：

- 实现稳定 64 位逻辑键排序或经过验证的等价多阶段排序。
- 实现每瓦片排序范围生成和排序调试诊断。
- 实现 $16 \times 16$ 瓦片 Raster Pass。
- 实现 RGBA16F 输出、背景合成和调试视图。
- 接入相机控制、项目 UI、PLY 切换和统计面板。
- 支持 `--validate-render <fixture.ply> --output <dir>` 与固定帧截图。

文件：

- `Shaders/GaussianSplatting/GaussianSortPass.hlsl`
- `Shaders/GaussianSplatting/GaussianRasterPass.hlsl`
- `Shaders/GaussianSplatting/GaussianCompositePass.hlsl`
- `Source/GaussianSplatting/Render/GaussianSplattingRenderPipeline.*`
- `Source/GaussianSplatting/App/GaussianSplattingApp.*`

成功标准：

- 每个瓦片深度键单调不减。
- 排序前后瓦片计数和记录 ID 集合一致。
- 合成图像与 CPU 小 fixture 参考的 RGB MAE 不超过 `2/255`，
  最大通道误差不超过 `8/255`，alpha 绝对误差不超过 `0.01`。
- 256x256 与 1280x720 输出非空，相机运动后画面发生预期变化。
- D3D12 Debug Layer 无错误。

### 里程碑 6：真实资产、鲁棒性和性能（首轮已完成）

工作：

- 用至少一个公开许可的真实 3DGS 场景做 1280x720 人工检查。
- 加入可调的二维低通/抗锯齿项，并对照不同视距和分辨率。
- 处理窗口缩放、资产重载、显存不足和恢复路径。
- 增加 GPU 计时：投影、计数、散射、排序、光栅化、合成。
- 统计高斯数、有效高斯数、记录数、最大/平均瓦片负载、峰值显存。
- 仅在正确性通过后评估 FP16/BF16、SH 截断和记录压缩。
- 如果真实资产暴露坐标或颜色空间差异，用固定参考相机校准。

实施记录：

- 使用 14,526 个高斯、SH 0、binary little-endian 的真实 PLY 完成本机 smoke。
- 该资产来源页未给出明确数据集许可证，因此只保存在 `.tmp/gaussian-assets/luigi.ply`，
  未提交到项目 `Content`。
- 1600x1024、RTX 4060 Laptop、Release 实测平均约 15.67 ms/帧，
  P50 约 15.40 ms，P90 约 15.93 ms。

成功标准：

- 在 RTX 4060 Laptop 8 GB 上加载不超过约 100 万高斯的目标场景不发生显存溢出。
- 1280x720、目标 25 万到 100 万高斯场景可交互；若未达到，记录瓶颈和下一步优化，
  不得用降低排序正确性换取表面帧率。
- 窗口连续缩放 20 次、资产连续重载 10 次后无资源泄漏、崩溃或 Debug Layer 错误。
- 抗锯齿开关和不同缩放下无明显 NaN、爆炸椭圆或持续闪烁。

### 里程碑 7：验证记录、文档和计划收口（已完成）

工作：

- 补齐本计划的验证证据、决策、风险和复盘。
- 在 `Docs/Knowledge/GaussianSplatting/README.md` 加入 DSMEngine 实现入口链接。
- 只在形成稳定、可复用知识时更新 `Docs/Knowledge/`；一次性调试细节留在本计划。
- 将计划状态改为 `completed`，并把未完成项转入 `Docs/ExecPlans/TechDebtTracker.md`。

成功标准：

- 自动验证和人工检查均有命令、输出目录、关键字段和结论。
- 文档中的文件路径、构建命令和 shader 根与实际项目一致。
- 没有未解释的阻塞项。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

### 调研资料

已执行：

```powershell
Get-ChildItem Docs\Knowledge\GaussianSplatting\Papers -Filter *.pdf |
    ForEach-Object { pdfinfo $_.FullName }
```

结果：

- 10 份 PDF 均具有 `%PDF-` 文件头。
- 页数范围为 13 到 41 页，详细清单写入资料 README 和
  `Docs/Knowledge/GaussianSplatting/SHA256SUMS.txt`。
- 14 个下载文件通过 SHA-256 校验。
- 原理文档、资料 README、知识库入口和本计划的本地 Markdown 链接通过存在性检查。
- `git diff --check` 通过。
- EWA 首次下载误命中其他 MERL 技术报告，已替换为正确的 `TR2002-49` 并重新计算哈希。

### 文档与项目描述

```powershell
.\Tools\dsm.ps1 check Projects\GaussianSplatting\GaussianSplatting.dsmproj
.\Tools\CheckShaderIncludes.ps1
git diff --check
```

检查：

- `.dsmproj` 的 `schemaVersion` 为 2。
- `startupTarget` 为 `GaussianSplatting`。
- `startupScene` 存在，并位于 `/Game/Scenes/`。
- 项目包含 `Content` 和 `Shaders`。
- shader include 使用 `/GameShaders/...` 或 `/EngineShaders/...`。

### Xmake

```powershell
xmake
xmake build GaussianSplatting
xmake run GaussianSplatting --project Projects\GaussianSplatting\GaussianSplatting.dsmproj --validate-asset Projects\GaussianSplatting\Content\Fixtures\SyntheticSplats.ply
xmake run GaussianSplatting --project Projects\GaussianSplatting\GaussianSplatting.dsmproj --validate-gpu --validate-render --smoke-frames 3 --output build\verification\gaussian-splatting\synthetic
```

真实资产 smoke：

```powershell
xmake run GaussianSplatting --project Projects\GaussianSplatting\GaussianSplatting.dsmproj --load-ply <path\to\point_cloud.ply> --smoke-frames 120 --debug-layer
```

实际执行摘要：

- `xmake build GaussianSplatting`：通过。
- `Tools/dsm.ps1 check` 和 `Tools/CheckShaderIncludes.ps1`：通过。
- Xmake Release GPU/CPU 对照：通过。
- D3D12 GPU-based validation：无资源越界、stride 或状态错误。
- synthetic fixture：8 个高斯、786 条瓦片记录、排序容量 4096。
- SH3 fixture：schema 与 SH 0 到 3 路径通过。
- CPU/GPU 图像对照：MAE 0.002/255，最大通道误差 1。
- 真实 binary PLY：14,526 个高斯、224,798 条记录、溢出 0、排序通过。

### CMake

```powershell
cmake --preset gaussiansplatting
cmake --build build\cmake\gaussiansplatting --config Debug --target GaussianSplatting
```

注意：PATH 中的 CMake 4.1.2 不支持 `Visual Studio 18 2026`。已验证
`Tools/dsm.ps1` 会优先选择 VS2026 自带 CMake，并成功完成 Debug 构建。

### 验证矩阵

| 验证项 | 输入 | 断言 | 产物 |
| --- | --- | --- | --- |
| PLY header | ASCII、binary LE、重排属性 | 解析结果一致 | `asset-status.json` |
| 坐标约定 | SH0/SH3 fixture | 屏幕位置、中心误差和 conic 匹配 CPU | `gpu-validation.json` |
| 瓦片记录 | 合成 fixture | 计数、游标、总数和最大瓦片匹配 CPU | `gpu-validation.json` |
| 排序 | 合成及真实资产 | 重复键 0、无效记录 0、每瓦片深度单调 | `gpu-validation.json` |
| 画面 | 合成 fixture | MAE、最大误差、alpha 误差达标 | `final.bmp`、`reference.bmp`、`image-comparison.json` |
| 运行 | 14,526 高斯 binary PLY | 非空、排序通过、无 Debug Layer 错误 | `final.bmp`、`image-validation.json` |
| 鲁棒性 | Editor 初始化与异常资产 | 帧循环推进、明确错误、不崩溃 | stdout、项目日志 |
| 性能 | 14,526 高斯首轮 | 记录平均/P50/P90；25 万以上转入技术债 | stdout timing |

验证产物默认写入 `build/verification/gaussian-splatting/<timestamp>/`。大型截图、日志和
PLY 不提交到 `Docs/`；持久结论只写入本计划和必要的知识文档。

### 人工检查

- 高斯密度和颜色是否与参考图一致。
- 相机绕场景旋转时是否出现明显前后层次错误。
- 近距离、远距离和窗口缩放时是否出现严重闪烁。
- 透明边缘、薄结构和反光区域是否异常。
- 调试视图能否定位投影、瓦片和排序问题。
- UI 是否显示资产数量、显存和关键 Pass 耗时。

## 进展 (Progress)

- [x] 读取项目规则、`PLANS.md`、验证协议和现有 Render/RHI 边界。
- [x] 收集并整理 3DGS 基础理论、原始方法、抗锯齿、几何、动态、压缩和开源实现资料。
- [x] 编写 `Docs/Knowledge/GaussianSplatting/GaussianSplattingPrinciples.md`。
- [x] 完成独立项目、数据流、Pass、验证和风险的首版 ExecPlan。
- [x] 完成 PDF 文件头、页数、SHA-256 和 Markdown 链接校验。
- [x] 计划已获准实施。
- [x] 完成 Xmake/CMake 独立项目骨架与构建入口。
- [x] 完成 ASCII/binary little-endian PLY、SH 0 到 3、激活和坐标转换。
- [x] 完成 CPU 投影、瓦片、排序和参考光栅器。
- [x] 完成 GPU 投影、瓦片计数、前缀和、稳定排序与光栅化。
- [x] 完成 Editor 初始化、Debug Layer、BMP 和 CPU/GPU 图像验证。
- [x] 完成真实 binary PLY 的首轮加载、排序和性能 smoke。
- [x] 创建 `Projects/GaussianSplatting`。
- [x] 完成资产解析与 CPU 参考。
- [x] 完成 GPU 投影、瓦片和排序。
- [x] 完成光栅化、交互查看和真实资产验证。

## 意外与发现 (Surprises & Discoveries)

- 现有 RHI 已具备实现瓦片式 3DGS 所需的 Compute、StructuredBuffer、UAV、
  `DispatchIndirect` 和资源状态能力，首版无需先扩展 Graphics 抽象。
- 原始 3DGS 官方代码为非商业研究许可证；直接复用其 CUDA 光栅器会形成明显的
  分发和商业使用风险。
- gsplat 的 2026 仓库已经包含稀疏瓦片、推理渲染和大规模场景优化，但其 Runtime
  仍以 Python/CUDA 为主，不能直接成为 DSMEngine D3D12 依赖。
- DSMEngine 使用左手相机，而 3DGS/COLMAP 资产需要显式坐标适配。只在中心上翻转
  符号而不同时处理协方差和相机，会产生看似可运行但方向错误的椭圆。
- 标准 3DGS PLY 的 `scale` 和 `opacity` 不是最终运行时值，必须在导入时应用指数和
  sigmoid。SH 颜色还必须遵守官方实现中的 `+0.5` 和负数裁剪约定。
- Compute 队列命令列表不会像 Graphics 队列一样在绑定集合时自动应用外部资源的完整
  状态转换。项目自有中间 Buffer 若走 Compute 队列，会缺少必要的 UAV 执行依赖。
- 第一个可工作的稳定基数排序版本采用“每组单线程顺序前缀 + 并行写出”。先保证稳定
  置换和确定性，再根据真实百万高斯性能决定是否恢复 WaveMatch 优化。
- SH Buffer 必须以“每个 SH 系数一个 float4”存储；按 12 个 float4 压缩会把
  `f_rest` 的 13 到 16 号系数读成越界未定义值。

## 决策记录 (Decision Log)

### 决策 1：首版只做前向推理

原因：可微训练器需要反向传播、梯度核、优化器和训练数据管理，规模远大于实时查看器。
先读取官方训练产物能最快验证 DSMEngine 的 D3D12 渲染能力。

### 决策 2：采用项目内自定义 Render Pass，不先改 Engine Runtime

原因：现有 RHI 和 RenderGraph 能力足够。把 3DGS 数据布局、排序和光栅化限制在独立项目
中，可以降低对现有 RenderLab/RayTracing 路径的回归风险。

### 决策 3：首版采用 Compute 瓦片光栅化

原因：它与论文算法一致，能显式控制瓦片记录、深度排序和 alpha 合成。每个高斯一个
屏幕四边形虽然更容易原型化，但难以形成正确、可扩展的核心实现。

### 决策 4：不使用 Assimp 解析 3DGS PLY

原因：3DGS PLY 依赖自定义属性语义和激活规则，Assimp 的通用网格/点云路径不能保证
保留完整自定义字段。项目内实现受限 PLY 解析器更容易验证和诊断。

### 决策 5：不直接集成原始 CUDA 实现

原因：许可证限制、CUDA/D3D12 互操作复杂度和部署成本均不适合首版。

### 决策 6：首版保持 FP32

原因：先建立可比较的数学正确性基线。量化和压缩需要单独的误差与性能证据。

### 决策 7：排序正确性优先于表面帧率

原因：省略或弱化排序会改变算法语义。性能优化必须在参考画质和排序验证通过后进行。

### 决策 8：首版 Gaussian Pass 使用 Graphics 队列

原因：项目自有中间资源未经过 RenderGraph 的跨队列状态推导。Graphics 队列绑定集合时会
自动插入 Buffer/Texture 状态和 UAV 依赖，优先保证正确性；后续可扩展项目内显式同步后
再迁回 Compute 队列。

### 决策 9：排序先采用稳定组内顺序前缀

原因：WaveMatch 版本在首个正式实现中暴露了组内稳定排名边界问题。当前方案仍为 GPU
基数排序，但每个 256 元素组由一个线程顺序分配稳定名次。正确性验证通过后再优化。

### 决策 10：记录容量按高斯数的 16 倍估算

原因：真实 14,526 高斯样本产生 224,798 条记录，约为高斯数的 15.5 倍。低于 16 倍会
截断密集中心区域。上限仍为 16M 记录。

### 决策 11：用 CPU 参考光栅器替代首轮官方 Viewer 对照

原因：本机未安装官方查看器。CPU 参考复用相同投影、排序键和 alpha 方程，可对 fixture
做逐通道比较；官方查看器的长期参考对照转入技术债。

## 风险与待确认项

1. 当前稳定排序的组内名次分配仍是单线程顺序前缀，百万高斯性能尚未验证。
2. 真实测试资产来源页没有明确许可证，只保存在 `.tmp/`，未进入项目正式 Content。
3. 尚未导入 `cameras.json`；当前使用场景包围盒自动取景。
4. 颜色空间、ToneMapping 和与现有 HDR 管线的融合尚未做最终校准。
5. 与普通不透明网格、深度、阴影、TAA 的混合不在首版范围。
6. 记录容量达到上限时目前通过统计计数报告溢出，尚未自动扩容。
7. 组内稳定排序仍可使用 WaveMatch 或 CUB 风格多波前方案进一步优化。

## 结果与复盘 (Outcomes & Retrospective)

计划已完成。实际结果：

- 独立项目位于 `Projects/GaussianSplatting`，可执行入口为
  `GaussianSplatting.exe`。
- 支持 ASCII、binary little-endian、SH 0 到 3 阶标准 3DGS PLY。
- 实现 EWA 近似投影、瓦片分块、64 位稳定基数排序、前后向 alpha 合成和三种调试视图。
- synthetic fixture 的 CPU/GPU 图像 MAE 为 `0.002/255`，最大通道误差 `1`。
- SH3 fixture 的 schema、投影、排序和图像路径通过。
- 真实 binary PLY 的 14,526 个高斯产生 224,798 条记录，GPU 对照和排序通过。
- RTX 4060 Laptop、1600x1024、Release 的首轮等待 GPU 完成帧时约为 15.67 ms。
- D3D12 Debug Layer / GPU-based validation 未发现资源越界、stride 或状态错误。

未纳入本计划的训练、动态高斯、百万高斯优化、混合渲染和官方 Viewer 对照已登记到
`Docs/ExecPlans/TechDebtTracker.md`。

运行时 PLY 切换、资产热重载和 UI GPU 统计回读也记录为后续技术债；当前资产通过
`--load-ply` 在启动时选择。

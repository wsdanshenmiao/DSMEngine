# 规范化压力场景的尺度、朝向与规模

状态：completed

## 摘要 (Summary)

修正五个压力场景的可见尺度和坐标轴朝向，并降低过重场景的对象数量与首次加载
时间。目标是让 Bistro、Emerald Square 和 PLATEAU 从源资产的 Z-up 坐标正确转换到
DSMEngine 的 Y-up 坐标，同时把场景包围盒控制在对编辑器导航和性能测试都合理的范围内。

## 背景 (Context)

- DSMEngine 使用 Y-up、左手坐标系；相机默认前向为 +Z。
- Bistro 和 Emerald Square 的 FBX 源数据基本使用厘米单位，且地面位于 XY 平面。
- PLATEAU LOD1 FBX 使用米制地理坐标，但同样以 XY 为地面、Z 为高度。
- OSM2World glTF 和 Kenney GLB 已经是 Y-up，不能套用 FBX 的轴转换。
- 当前 PLATEAU 场景包含 98,048 个对象，首次加载需要数分钟。
- 当前启动场景为 Bistro，冷启动 smoke 约 30 秒，不适合作为默认入口。

## 实施计划 (Implementation Plan)

### 里程碑 1：确定各资产坐标约定

- 通过场景 `localBounds` 判断哪些资产为 Z-up。
- Bistro、Emerald Square、PLATEAU 先使用绕 X 轴 `-90°` 转为 Y-up；各资产最终前向
  偏航由后续 `2026-12-11-PerAssetSceneOrientationAndTransformNaming.md` 单独校正。
- OSM2World、Kenney 保持原朝向。
- 成功标准：每个最终场景的地面高度接近 0，最大高度和水平尺寸合理。

### 里程碑 2：调整尺度与中心

- Bistro、Emerald Square 使用 `0.01` 缩放，将厘米转为米。
- PLATEAU 选择单个代表性 LOD1 瓦片，并使用 `0.25` 缩放控制编辑器内尺寸。
- 每个 Z-up 根节点补偿旋转后的平移，使场景中心位于原点、地面位于 `Y=0`。
- 成功标准：最终世界包围盒不包含十万级坐标或千米级偶然跨度。

### 里程碑 3：减少过重场景规模

- PLATEAU 从 30 个 FBX、98,017 个网格降为单个高密度 FBX。
- OSM2World 从 3x3 LOD3 瓦片降为居中 2x2 瓦片，并缩放至适合编辑器的尺寸。
- 使用较轻的 Kenney City 作为启动耗时对照；编辑器随后保存的用户场景选择不强行覆盖。
- 成功标准：PLATEAU 对象数显著下降，轻量场景可在数秒内启动，重型场景按需加载。

### 里程碑 4：重建与验证

- 使用 `RenderLab.exe --scene-spec` 重建调整后的场景。
- 对五个场景执行 `--validate-project`。
- 对五个场景执行至少一帧 smoke。
- 记录最终包围盒、对象数、有效网格数和冷启动耗时。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

```powershell
xmake build RenderLab
Projects\RenderLab\Binaries\Release\RenderLab.exe `
  --project Projects\RenderLab\RenderLab.dsmproj `
  --scene /Game/Scenes/Stress_Bistro.dsmscene `
  --validate-project --no-profiling
```

其余场景替换 `--scene` 路径。最终还需运行：

```powershell
Projects\RenderLab\Binaries\Release\RenderLab.exe `
  --project Projects\RenderLab\RenderLab.dsmproj `
  --smoke-frames 1 --no-profiling
```

自动检查：

- 五个场景均返回 0。
- 地面最低点与 `Y=0` 的误差不超过 1 个单位。
- 场景对象数符合预期，PLATEAU 不再包含约 9.8 万个对象。
- `Stress_KenneyCity.dsmscene` 作为轻量基线 smoke 可正常完成。

## 进展 (Progress)

- [x] 读取项目规则和现有场景。
- [x] 确认 Bistro、Emerald Square、PLATEAU 为 Z-up。
- [x] 确认 Bistro 冷启动约 30 秒，PLATEAU 当前规模过大。
- [x] 创建 `Projects/RenderLab/Config/StressSceneSpecs.json`。
- [x] 重建 Bistro、OSM2World、Emerald Square 和 PLATEAU。
- [x] 使用 `Stress_KenneyCity.dsmscene` 验证轻量启动基线。
- [x] 完成五场景加载、smoke 和包围盒验证。

## 意外与发现 (Surprises & Discoveries)

- 三个 FBX 来源场景的最大跨度达到数千米到一万多米，直接使用 `scale=1` 明显不合适。
- PLATEAU 单个 FBX 已包含约 5,500 个网格，单文件即可保留足够压力。
- Bistro 的 30 秒耗时主要是 FBX、纹理、大量网格上传和首帧管线准备，不是单一的 GPU
  计算瓶颈。
- 修正过程中 Kenney 基线 smoke 约 2.6 秒；Bistro 首次冷加载仍可能达到约 30 秒。
- 首次只修改场景根节点后，画面仍然没有变化。根因是 `TransformComponent` 以前只返回
  自身局部矩阵，`MeshRenderer` 和 GPU `MeshData.world` 都没有合成父节点变换。
- 修正层级矩阵后，Plateau 选中文件又暴露出部分网格缺少法线和 UV，导致 PSO 输入签名
  不匹配。导入器现已生成缺失法线，并为合并网格补齐默认 UV/切线属性。

## 决策记录 (Decision Log)

- FBX 和 glTF 分开处理，不在模型导入器中统一强制轴转换。
- 通过场景根节点变换修正单位和朝向，不修改正式模型数据。
- 降低重型场景的对象数量，同时保留多材质、多网格和透明材质压力。
- PLATEAU 选择单个最密集 LOD1 文件 `53392586_bldg_6677.fbx`，在 0.25 缩放下仍保留
  5,493 个网格。
- OSM2World 选择居中 2x2 瓦片并缩放为 0.5，避免 3x3 城市范围过大。
- 不强制覆盖编辑器保存的启动场景；项目当前可能继续记录用户最后选择的场景。
- 新增 `TransformComponent::GetWorldMatrix()`，渲染包围盒和 GPU 世界矩阵统一使用
  完整的父子变换链，而不是只看网格子节点自身变换。
- glTF/FBX 合并节点内允许不同子网格具有不同属性，但上传到单个 Mesh 时必须补齐数组，
  保证顶点属性数量严格一致。

## 结果与复盘 (Outcomes & Retrospective)

### 最终包围盒

| 场景 | 对象数 | 网格数 | X 尺寸 | Y 尺寸 | Z 尺寸 | 地面 Y |
|---|---:|---:|---:|---:|---:|---:|
| Bistro | 1,298 | 1,296 | 108.60 | 31.93 | 115.26 | 0.00 |
| OSM2World | 220 | 215 | 805.51 | 35.25 | 804.27 | 0.00 |
| Emerald Square | 1,032 | 1,030 | 133.19 | 110.74 | 143.84 | 0.00 |
| PLATEAU | 5,495 | 5,493 | 289.47 | 11.72 | 245.21 | 0.00 |
| Kenney City | 201 | 100 | 254.08 | 5.47 | 252.92 | 0.00 |

所有 Z-up FBX 场景先绕 X 轴旋转 `-90°` 到 Y-up，并平移到原点、地面落在 `Y=0`。
不同资产的前向轴随后在 `2026-12-11-PerAssetSceneOrientationAndTransformNaming.md`
中分别调整。
PLATEAU 场景从 98,048 个对象降到 5,495 个，场景 JSON 从约 127 MiB 降到约 7.1 MiB。

### 验证结果

- 五个场景 `--validate-project` 全部返回 0。
- 五个场景一帧 smoke 全部返回 0。
- OSM2World 和 PLATEAU 一帧 `--debug-layer` smoke 均返回 0。
- Release 五场景 smoke 实测：Bistro 12.18 秒、OSM2World 8.38 秒、
  Emerald Square 7.47 秒、PLATEAU 13.06 秒、Kenney City 7.52 秒。
- `--validate-project` 现在输出引擎实际计算的世界包围盒；Bistro 为
  `108.600 x 31.934 x 115.262`，MinY 为 0。
- `Tools\dsm.ps1 check Projects\RenderLab\RenderLab.dsmproj` 通过。

剩余风险：Bistro 和 Emerald Square 仍是百万三角形级资产，首次加载时间不会像 Kenney
场景一样低；如果需要秒级来回切换，应继续拆分这些重型场景或增加资源预热/后台加载机制。

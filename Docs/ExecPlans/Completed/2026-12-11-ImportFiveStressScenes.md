# 导入五套压力测试资产并生成 RenderLab 场景

状态：completed

## 摘要 (Summary)

已将五套外部渲染压力资产导入 RenderLab 项目，并在
`Projects/RenderLab/Content/Scenes` 生成五个可直接加载和运行的 `.dsmscene` 场景：

- `Stress_Bistro.dsmscene`
- `Stress_OSM2World.dsmscene`
- `Stress_EmeraldSquare.dsmscene`
- `Stress_Plateau.dsmscene`
- `Stress_KenneyCity.dsmscene`

五个场景均通过项目加载验证和至少一帧 smoke 渲染。OSM2World 额外通过 D3D12
Debug Layer 验证，渲染期间错误数为 0。

## 背景 (Context)

- DSMEngine 使用 Xmake/CMake、MSVC、C++23 和 D3D12。
- RenderLab 场景为 JSON 文本 `.dsmscene`，模型使用 `/Game/...` 虚拟路径。
- `.dsmproj` 是项目描述，不是场景文件；场景统一位于
  `Projects/RenderLab/Content/Scenes`。
- 外部资产位于 `Projects/RenderLab/Content/External`，来源和授权记录在
  `Projects/RenderLab/Content/External/SOURCES.md`。
- 当前 Lit shader 要求顶点输入包含 UV；glTF 内嵌图片可能是压缩 PNG/JPEG 字节流，
  不能按未压缩 RGBA texel 创建纹理。

## 实施计划 (Implementation Plan)

### 里程碑 1：资产入口与兼容性确认

- 确认 Bistro、OSM2World、Emerald Square、Project PLATEAU 和 Kenney City 的入口、
  格式和授权。
- 优先选择 Assimp 能读取的 FBX、GLB，以及 PNG/JPEG 纹理。
- 成功标准：每套资产有确定下载来源、目标目录和导入格式。

### 里程碑 2：下载与目录整理

- 资产放入 `Projects/RenderLab/Content/External` 下的五个独立目录。
- 保留原始 LICENSE、README 和下载包；资产边界不与现有内容混放。
- 成功标准：场景中的 `/Game/External/...` 路径可解析到实际文件。

### 里程碑 3：模型导入兼容性修复

- 为 RenderLab 增加批量场景生成和场景覆盖入口。
- 修复 glTF 压缩内嵌图片按原始 RGBA 创建纹理的问题。
- 为 OSM2World LOD3 中缺少 `TEXCOORD_0` 的道路标线补充零 UV。
- 成功标准：资产能加载网格、材质和纹理，至少一个代表瓦片可完成 smoke 渲染。

### 里程碑 4：生成五个场景

- 按五套资产分别生成场景，布置模型、方向光和必要变换。
- PLATEAU 保留大规模建筑实例，用对象数量和 draw 数据形成压力。
- OSM2World 使用 zoom 15 的 3x3 LOD3 瓦片。
- 成功标准：五个场景均可反序列化，对象和网格数量大于 0。

### 里程碑 5：验证与记录

- Release 构建 RenderLab。
- 对五个场景运行 `--validate-project`。
- 对五个场景运行至少一帧 smoke。
- 对 OSM2World 使用 `--debug-layer` 复核 D3D12 错误。
- 成功标准：构建和运行入口退出码为 0，验证结果写入本计划。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

构建：

```powershell
xmake build RenderLab
```

结果：通过，最终 Release 构建耗时约 68.3 秒。

项目加载验证：

```powershell
Projects\RenderLab\Binaries\Release\RenderLab.exe `
  --project Projects\RenderLab\RenderLab.dsmproj `
  --scene /Game/Scenes/Stress_Bistro.dsmscene `
  --validate-project --no-profiling
```

其余四个场景替换 `--scene` 参数执行同一入口。五个场景全部返回 0。

| 场景 | 对象数 | 有效网格数 | 加载后未标脏 |
|---|---:|---:|---|
| `Stress_Bistro.dsmscene` | 1,298 | 1,296 | 是 |
| `Stress_OSM2World.dsmscene` | 449 | 439 | 是 |
| `Stress_EmeraldSquare.dsmscene` | 1,032 | 1,030 | 是 |
| `Stress_Plateau.dsmscene` | 98,048 | 98,017 | 是 |
| `Stress_KenneyCity.dsmscene` | 201 | 100 | 是 |

smoke 渲染：

```powershell
Projects\RenderLab\Binaries\Release\RenderLab.exe `
  --project Projects\RenderLab\RenderLab.dsmproj `
  --scene /Game/Scenes/Stress_OSM2World.dsmscene `
  --smoke-frames 1 --debug-layer --no-profiling
```

结果：

- 五个场景均输出 `smoke 渲染完成：1 帧，GPU 已空闲`，退出码为 0。
- OSM2World 的 Debug Layer 结果为 `渲染期间 D3D12 验证错误：0 条`。
- PLATEAU 因场景规模较大，首次加载和首帧准备约需数分钟；smoke 本身通过。
- 不带 `--scene` 覆盖时，`RenderLab.dsmproj` 从 `Stress_Bistro.dsmscene` 启动的
  `--validate-project` 返回 0。

## 进展 (Progress)

- [x] 读取项目规则和 ExecPlan 协议。
- [x] 确认 RenderLab 场景 JSON 结构和项目/场景路径边界。
- [x] 下载并整理五套外部资产。
- [x] 添加可复现的场景规格和批量生成入口。
- [x] 生成五个 `.dsmscene`。
- [x] 修复 OSM2World 缺 UV 和 glTF 内嵌压缩纹理兼容问题。
- [x] 完成 Release 构建、五场景加载验证和五场景 smoke。
- [x] 记录资产来源、授权边界和兼容修改。

## 意外与发现 (Surprises & Discoveries)

- 用户明确纠正 `.dsmproj` 是项目文件，场景应位于
  `Projects/RenderLab/Content/Scenes`；最终产物已按该边界放置。
- OSM2World 每块 LOD3 瓦片都有一组 `ROAD_MARKING` 图元缺少 `TEXCOORD_0`。
  Lit shader 的输入签名要求 UV，因此 `CreateGraphicsPipelineState` 返回
  `E_INVALIDARG`。
- glTF 内嵌压缩图片由 Assimp 表示为 `mHeight == 0`、`mWidth == 压缩字节数`。
  原纹理加载路径误把字节数当宽度，创建出宽度为十万级、高度为 0 的纹理，随后
  描述符未初始化并在 draw 时崩溃。
- PLATEAU 场景的 98,048 个对象会显著拉长加载时间，不适合每次快速迭代都完整运行；
  适合作为长时间压力或稳定性测试场景。

## 决策记录 (Decision Log)

- 外部资产统一放在 `Content/External`，五个最终场景只写入 `Content/Scenes`。
- `RenderLab.dsmproj` 默认启动场景改为 `Stress_Bistro.dsmscene`，避免继续引用已删除的
  `Untitled.dsmscene`，同时保留用 `--scene` 切换其余压力场景的能力。
- OSM2World 保留 LOD3 3x3 瓦片，而不是缩小为单瓦片，以保留材质、透明遮罩和城市
  几何压力。
- 对无 UV 道路标线补零 UV，避免修改 Lit shader 的输入契约。
- 在 `TextureManager` 增加内存压缩图片解码入口，按 glTF/Assimp 的真实数据语义加载，
  不在资产侧拆包并改写所有纹理 URI。
- 保留 `--scene-spec` 和 `--scene` 作为批量生成与自动化验证入口，便于后续重建场景。
- 不把外部资产视为统一可再分发包；授权说明单独记录在 `SOURCES.md`。

## 结果与复盘 (Outcomes & Retrospective)

- 五套资产已下载并保存到 `Projects/RenderLab/Content/External`。
- 五个场景已生成到 `Projects/RenderLab/Content/Scenes`，均能加载和渲染。
- 正式 `RenderLab.dsmproj` 已改为从 `Stress_Bistro.dsmscene` 启动；使用正式项目描述和
  `--scene Stress_KenneyCity.dsmscene` 的加载验证返回 0。
- 资产规模和预期压力点不同：Bistro/Emerald 偏向网格与材质，OSM2World 偏向城市材质、
  道路标线和透明遮罩，PLATEAU 偏向海量对象/draw 数据，Kenney 提供较轻量的模块化基线。
- 修复了通用 glTF 内嵌压缩纹理加载缺陷，并对 OSM2World 缺 UV 网格做了资产兼容补丁。
- 后续若继续做性能基准，应优先使用 Release、固定分辨率、固定视角和固定 GPU 状态，
  并分别记录场景加载时间、CPU frame time、GPU trace 与显存占用。
- 剩余风险：视觉或商业发布前仍需逐项复核外部纹理和数据集授权；PLATEAU 全量场景的
  首次加载时间不适合快速冒烟循环。
- 后续已在 `2026-12-11-NormalizeStressSceneScaleAndOrientation.md` 中修正场景尺度、
  Y-up 朝向和默认启动负担，并缩减 OSM2World/PLATEAU 场景规模。

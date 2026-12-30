# 按资产修正场景朝向并清理变换 API 命名

状态：completed

## 摘要 (Summary)

将 `GetLocalToWorld()` 正式重命名为 `GetLocalMatrix()`，并保留
`GetWorldMatrix()` 负责父子层级合成。同时按 Bistro、Emerald Square、PLATEAU、
OSM2World 和 Kenney 各自来源坐标系设置独立旋转，不再给所有场景套同一个四元数。

## 背景 (Context)

- DSMEngine 使用 Y-up。
- Bistro 和 Emerald Square 经 Assimp 左手转换后，实际向上方向都是源 `-Z`；如果继续
  使用 `X=-90°` 会得到倒立结果。
- Bistro 和 Emerald Square 的前向轴也不一致，需要分别设置最终四元数。
- PLATEAU 是地理坐标 Z-up；OSM2World glTF 和 Kenney GLB 已经是 Y-up。
- 原先 `GetLocalToWorld()` 实际返回局部矩阵，名称容易被误解为已经包含父节点。
- 渲染与包围盒已经迁移到 `GetWorldMatrix()`，局部编辑仍需要独立局部矩阵。

## 实施计划 (Implementation Plan)

### 里程碑 1：变换 API 命名

- 将 `Math::GetLocalToWorld`、`Math::Transform::GetLocalToWorld` 和
  `TransformComponent::GetLocalToWorld` 统一重命名为 `GetLocalMatrix`。
- 更新 Frustum、BoundingBox、EditorViewport 等调用方。
- `TransformComponent::GetWorldMatrix` 继续负责子节点到全部祖先节点的矩阵合成。
- 成功标准：仓库中不再存在 `GetLocalToWorld` 调用。

### 里程碑 2：按资产设置旋转

- Bistro：按实际 `-Z` 上轴翻转 X 基准，并旋转 `180°` 对齐前向。
- Emerald Square：按实际 `-Z` 上轴翻转 X 基准，同时保持 UE 风格 `+X` 前向朝向默认视角。
- PLATEAU：只执行 Z-up 到 Y-up 的 `-90°` X 轴旋转。
- OSM2World、Kenney：保持原有 Y-up 朝向。
- 成功标准：每个模型在 `StressSceneSpecs.json` 中有明确且独立的最终四元数。

### 里程碑 3：重建与验证

- 重新生成受四元数影响的场景。
- 验证 Release 构建、世界包围盒、项目加载和一帧 smoke。
- 成功标准：五个场景全部返回 0，地面高度约为 0。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

```powershell
xmake build RenderLab
```

结果：Release 构建通过。

五个场景执行 `--validate-project` 和一帧 smoke，全部返回 0。最终世界包围盒：

```text
Bistro         Size=(108.600,  31.934, 115.262)  MinY=0.000
OSM2World      Size=(805.514,  35.250, 804.269)  MinY=0.000
EmeraldSquare  Size=(143.837, 110.739, 133.190)  MinY=0.000
Plateau        Size=(289.471,  11.724, 245.210)  MinY=-0.001
KenneyCity     Size=(254.084,   5.470, 252.920)  MinY=0.000
```

`Tools\dsm.ps1 check Projects\RenderLab\RenderLab.dsmproj` 通过。

发现 Bistro/Emerald 上下颠倒后，使用与引擎相同的 `DirectXMath` 矩阵实际验证了当前
四元数的源轴映射，并将二者上轴从源 `+Z` 改为源 `-Z`。重新生成后，两个场景的
`--validate-project` 和 `--debug-layer` 一帧 smoke 均返回 0。

## 进展 (Progress)

- [x] 完成局部矩阵 API 重命名。
- [x] 更新所有调用方。
- [x] 为每个来源资产设置独立最终旋转。
- [x] 重新生成场景。
- [x] 完成 Release 构建、加载验证和 smoke。

## 意外与发现 (Surprises & Discoveries)

- Bistro 和 Emerald Square 经 Assimp 导入后的实际上轴为 `-Z`，与前向轴一起导致二者
  需要不同的专用四元数。
- 不能只根据 FBX 文件声称的 Z-up 判断最终方向，必须检查 Assimp 左手转换后的实际轴映射。
- 增加世界 Y 轴偏航后，场景中心平移也需同步重算，否则模型会偏离原点。

## 决策记录 (Decision Log)

- `GetLocalMatrix()` 只表示对象相对父节点的局部矩阵。
- `GetWorldMatrix()` 才包含完整父节点链。
- 不把轴转换写死在模型导入器里，仍由具体场景规格决定最终朝向。
- 使用每模型 `rotation` 字段表达最终四元数，便于后续单独调整某个资产。
- 最终关键四元数：
  - Bistro：`(0, -0.70710678, 0.70710678, 0)`
  - Emerald Square：`(0.5, 0.5, -0.5, 0.5)`
  - PLATEAU：`(-0.70710678, 0, 0, 0.70710678)`

## 结果与复盘 (Outcomes & Retrospective)

- 变换 API 名称与实际语义已经一致。
- 五个场景使用不同旋转策略，避免把 OSM2World/Kenney 的 Y-up 数据重复转换。
- 如果后续发现某个资产仍需微调，只修改
  `Projects/RenderLab/Config/StressSceneSpecs.json` 中对应模型的 `rotation` 和补偿位置，
  然后重新执行 `--scene-spec` 即可。

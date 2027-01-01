# 外部压力测试资产来源

本目录只保存压力测试场景使用的外部资产。各资产的授权边界独立，不能把整个
`External` 目录视为同一许可证。

## Amazon Lumberyard Bistro v5.2

- 本地路径：`Bistro/Bistro_v5_2`
- 来源：NVIDIA ORCA 的 Amazon Lumberyard Bistro 示例资产
  <https://developer.nvidia.com/orca/amazon-lumberyard-bistro>
- 授权：以 `Bistro/Bistro_v5_2/LICENSE.txt` 和 `README.txt` 为准。
- 使用范围：`Stress_Bistro.dsmscene` 使用 `BistroExterior.fbx` 及其纹理；场景根节点
  将厘米转为米，并按 Assimp 导入后的 `-Z` 实际上轴和 Bistro 前向轴设置专用四元数。

## OSM2World 城市瓦片

- 本地路径：`OSM2World/Tiles`
- 生成器：`OSM2World 0.5.0-SNAPSHOT`
- 工具主页：<https://osm2world.org/>
- 原始数据：OpenStreetMap，版权与授权说明见
  <https://www.openstreetmap.org/copyright>。
- 授权边界：OSM 派生数据按 ODbL 使用和署名；瓦片内第三方纹理保留各自上游授权，
  发布或再分发前必须逐项复核。
- 使用范围：`Stress_OSM2World.dsmscene` 使用 zoom 15 的居中 2x2 LOD3 瓦片，
  并缩放为适合编辑器导航的城市街区尺寸。glTF 本身为 Y-up，因此不增加轴转换。
- 兼容处理：每块 LOD3 瓦片中的 `ROAD_MARKING` 图元缺少 `TEXCOORD_0`，已补充
  零 UV 以匹配 DSMEngine 当前 Lit shader；几何和材质数据未做其他修改。

## NVIDIA Emerald Square v4.1

- 本地路径：`EmeraldSquare/EmeraldSquare_v4_1`
- 来源：NVIDIA ORCA 的 Emerald Square 示例资产
  <https://developer.nvidia.com/emerald-square>
- 授权：以 `EmeraldSquare/EmeraldSquare_v4_1/LICENSE.txt` 和 `README.txt` 为准。
- 使用范围：`Stress_EmeraldSquare.dsmscene` 使用 `EmeraldSquare_Day.fbx` 及其纹理；
  场景根节点将厘米转为米，并按 Assimp 导入后的 `-Z` 实际上轴和 UE 风格前向轴设置
  专用四元数。

## Project PLATEAU 东京 533925

- 本地路径：`Plateau/Tokyo533925`
- 来源：Project PLATEAU 开放数据，数据集入口
  <https://www.geospatial.jp/ckan/dataset/plateau>
- 项目主页：<https://www.mlit.go.jp/plateau/>
- 使用范围：`Stress_Plateau.dsmscene` 使用网格 `533925` 中的代表性 LOD1 文件
  `53392586_bldg_6677.fbx`；场景根节点执行 Z-up 到 Y-up 转换并缩放为约
  `289 x 12 x 245` 米的街区，不增加额外偏航。
- 授权：原则上参考 Project PLATEAU 的开放数据条件（通常为 CC BY 4.0）；具体数据集
  可能包含例外，再分发前应核对下载页和元数据中的最终条款并保留署名。

## Kenney City Kit Commercial

- 本地路径：`KenneyCity`
- 来源：<https://kenney.nl/assets/city-kit-commercial>
- 授权：CC0 1.0，本地说明见 `KenneyCity/License.txt`。
- 使用范围：`Stress_KenneyCity.dsmscene` 使用 41 个 GLB 模型中的建筑模块生成
  100 个实例。GLB 本身为 Y-up，保持原朝向。

## 场景文件

五个场景位于 `Projects/RenderLab/Content/Scenes`：

- `Stress_Bistro.dsmscene`
- `Stress_OSM2World.dsmscene`
- `Stress_EmeraldSquare.dsmscene`
- `Stress_Plateau.dsmscene`
- `Stress_KenneyCity.dsmscene`

仓库只跟踪 `Stress_KenneyCity.dsmscene` 与 `External/KenneyCity/`；其余四个场景及对应外部资产
目录只存在于本地工作树，被 `.gitignore` 忽略（见 `Docs/Knowledge/RepositoryHygiene.md`）。

这些场景用于运行和 GPU 性能压力测试，不代表适合直接作为产品内容发布。

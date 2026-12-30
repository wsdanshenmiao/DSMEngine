# 修复树叶与草面片的黑色透明边缘

状态：completed

## 摘要 (Summary)

修复 FBX/glTF 植被材质没有进入 alpha mask/blend 路径的问题。Bistro、Emerald Square
和 OSM2World 中的树叶、草、双面贴片现在按纹理 alpha 进行裁切或透明混合，不再把
透明区域渲染成黑色矩形。

## 背景 (Context)

- Lit shader 一直会读取 BaseColor 的 alpha 并输出到最终颜色。
- 原材质导入只检查 `AI_MATKEY_OPACITY < 1`，没有处理 glTF `alphaMode=MASK`。
- Bistro 和 Emerald Square 的 FBX 材质把双面信息写在名称中，例如
  `Foliage_Leaves.DoubleSided`；Assimp 的 `AI_MATKEY_TWOSIDED` 仍返回 false。
- Bistro 的 `Pavement_*_BLENDSHADER` 使用 alpha 通道做地表层混合，不代表透明度；
  不能把所有 `BLENDSHADER` 材质都归类为 Alpha Mask。
- 原 PreZ GeometryPass 不支持 alpha test，会把整张 foliage 面片写成实心深度。
- 如果简单跳过 Mask，又会失去 alpha-test 深度预通道，导致叶片自身覆盖关系不稳定。

## 实施计划 (Implementation Plan)

### 里程碑 1：材质 alpha 三态

- `Material` 增加 `Opaque`、`Mask`、`Blend` 三种 alpha 模式。
- 增加 alpha cutoff。
- 序列化保留 `alphaMode` 和 `alphaCutoff`，旧场景的 `transparent` 字段继续兼容。
- 成功标准：材质能够区分不透明、Alpha Test 和 Alpha Blend。

### 里程碑 2：导入规则

- 读取 glTF `AI_MATKEY_GLTF_ALPHAMODE` 和 `AI_MATKEY_GLTF_ALPHACUTOFF`。
- 识别 opacity 纹理、opacity scalar 和 FBX 材质名中的植被/双面特征。
- `*.DoubleSided` 材质强制双面。
- `BLENDSHADER` 不参与透明分类，只处理植被、opacity 纹理和显式 `MASKED` 材质。
- 成功标准：Bistro 和 Emerald Square 不再全部识别为 Opaque。

### 里程碑 3：渲染路径

- LitPass 和 GBufferPass 在 `alpha < cutoff` 时执行 `discard`。
- PreZ GeometryPass 读取 UV、材质和 bindless 纹理，对 Mask 执行相同 alpha test 后写深度。
- LitPass 恢复只读深度；Mask 和不透明材质都依赖正确的 PreZ 深度。
- ShadowPass 使用材质 alpha cutoff。
- 修正 Shadow clip/non-clip 切换时残留 bindless binding 的问题。
- 成功标准：Forward 和 Deferred 路径都能正常 smoke，Debug Layer 为 0。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

```powershell
xmake build RenderLab
```

结果：Release 构建通过。

材质识别结果：

```text
Bistro         Opaque=124 Mask=8 Blend=0
EmeraldSquare  Opaque=191 Mask=29 Blend=0
OSM2World      Opaque=110 Mask=33 Blend=5
```

运行路径：

- Bistro Forward `--debug-layer` smoke：通过，D3D12 错误 0。
- Emerald Square Forward `--debug-layer` smoke：通过。
- OSM2World Forward `--debug-layer` smoke：通过。
- Bistro Deferred `--debug-layer` smoke：通过。

## 进展 (Progress)

- [x] 增加材质 alpha 三态和 cutoff。
- [x] 解析 glTF/FBX alpha 元数据与植被材质名。
- [x] 更新 MaterialData、Serializer 和 RenderResource。
- [x] 更新 Forward、Deferred、PreZ、Shadow 路径。
- [x] 修复深度资源状态和阴影根签名切换问题。
- [x] 完成 Release 构建与运行验证。

## 意外与发现 (Surprises & Discoveries)

- Assimp 对这批 FBX 的 `AI_MATKEY_TWOSIDED` 不可靠，但材质名稳定包含
  `.DoubleSided`。
- 第一版把 `BLENDSHADER` 也识别成 alpha 卡片，导致 Bistro 地板和部分墙面使用
  地表混合 alpha 执行裁切并出现半透明；已移除该规则。
- `Pavement_*_Leaves`、树干、树枝、花茎、`Grass_Patterned` 等虽然名称包含植被
  关键词，但并不是 alpha 卡片，现已通过语义排除。
- 单纯跳过 PreZ 会让 Mask 在颜色 pass 才写深度，叶片覆盖关系不稳定；最终改为
  PreZ 内执行 alpha test。
- Alpha mask 开启深度写入后，RenderGraph 的深度附件不能继续声明为 `DepthRead`。
- Shadow clip 和非 clip PSO 的根签名不同，GraphicsState 不能把上一个材质的
  bindless 表保留到下一个 shadow draw。

## 决策记录 (Decision Log)

- Alpha Mask 保持在 opaque pass，使用裁切而不是排序透明。
- Alpha Blend 继续使用透明 pass和 `SrcAlpha/InvSrcAlpha`。
- 双面植被依靠材质名和显式 alpha 信息共同识别，不修改 vendor Assimp。
- `BLENDSHADER` 默认保持不透明，避免把地表混合遮罩误当作透明度。
- 路面、树干、树枝、花茎和 patterned ground 不进入 alpha 卡片分类。
- 不把所有带纹理的材质都当作 Mask，避免失去 PreZ 优化。

## 结果与复盘 (Outcomes & Retrospective)

- 树叶、草和植被卡片已经能够使用纹理 alpha 裁切。
- Bistro 的 pavement/wall blend shader 已恢复不透明。
- PreZ alpha test 恢复了 Mask 材质正确的深度关系，同时避免颜色 pass 重复写深度。
- Forward、Deferred 和 Shadow 对 alpha 模式的处理保持一致。
- 后续若新增资产使用非标准植被命名，应优先提供 glTF `alphaMode`；FBX 可在材质导入
  规则中补充明确特征，避免依赖模糊猜测。

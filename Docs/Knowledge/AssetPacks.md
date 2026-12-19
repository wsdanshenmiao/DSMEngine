# 外部 Asset Pack 与仓库卫生

本文说明 PBR 外部压力资产包的布局、安装、重新打包、许可边界和仓库大文件门禁。
资产包清单的唯一权威来源是 `Projects/PBR/Config/AssetPacks.json`。

## 仓库边界

主仓库保留源码、配置、Sponza、Kenney City 基线和全部场景规格。以下四套大资产及
其大型生成场景不进入普通 Git，也不使用全量 Git LFS：

| Pack | 归档 | 安装后的主要内容 |
| --- | --- | --- |
| `bistro` | `dsm-pbr-bistro-v5.2.0.zip` | `External/Bistro/**`、`Scenes/Stress_Bistro.dsmscene` |
| `emerald` | `dsm-pbr-emerald-v4.1.0.zip` | `External/EmeraldSquare/**`、`Scenes/Stress_EmeraldSquare.dsmscene` |
| `osm2world` | `dsm-pbr-osm2world-v1.0.0.zip` | `External/OSM2World/**`、`Scenes/Stress_OSM2World.dsmscene` |
| `plateau` | `dsm-pbr-plateau-v1.0.0.zip` | `External/Plateau/**`、`Scenes/Stress_Plateau.dsmscene` |

`External/KenneyCity/**`、`Scenes/Stress_KenneyCity.dsmscene` 和默认 Sponza 场景继续
随仓库提供。四个按需包的目录、`External/ASSET-PACK-NOTICES/`、对应压力场景、
`.cache/assets/` 和 `artifacts/asset-packs/` 均由 `.gitignore` 忽略。

## 清单与归档格式

`AssetPacks.json` 记录每个包的版本、下载 URL、归档名、字节大小、SHA-256、安装根、
场景、payload、来源、许可和必须存在的说明文件。当前 URL 使用
`https://example.invalid/...` 占位，不代表已经发布下载地址。

zip 内路径相对于项目 `Content` 根，例如：

```text
External/Bistro/Bistro_v5_2/...
Scenes/Stress_Bistro.dsmscene
External/ASSET-PACK-NOTICES/bistro.txt
```

`PackAssets.ps1` 按路径固定排序，并把 entry 时间戳固定为 1980-01-01 UTC，因此相同
输入可生成字节一致的归档。打包完成后会回写清单中的真实大小和 SHA-256，并在输出
目录生成 `SHA256SUMS.txt`。

每个包都带有 `External/ASSET-PACK-NOTICES/<pack>.txt`。Bistro 与 Emerald Square
还会保留各自原始的 `LICENSE.txt`、`README.txt` 和 `CHANGELOG.txt`。

## 常用命令

以下命令默认在仓库根目录执行。

查看状态：

```powershell
.\Tools\dsm.ps1 assets status
```

使用本地归档离线安装：

```powershell
.\Tools\dsm.ps1 assets fetch -Pack bistro `
  -Archive .\artifacts\asset-packs\dsm-pbr-bistro-v5.2.0.zip
```

等价的直接入口：

```powershell
.\Tools\FetchAssets.ps1 -Project Projects\PBR\PBR.dsmproj `
  -Pack bistro -Archive .\artifacts\asset-packs\dsm-pbr-bistro-v5.2.0.zip
```

发布地址配置完成后，可省略 `-Archive` 从 `url` 下载。`-All` 处理全部包，
`-DryRun` 只报告状态或将要执行的动作，`-NoExtract` 只完成下载和校验，
`-Force` 允许覆盖安装或用正确内容重建损坏缓存。

从已经安装或存在原始素材的工作树重新生成全部归档：

```powershell
.\Tools\PackAssets.ps1 -All
```

## 安装行为与安全边界

`FetchAssets.ps1` 的流程固定为：

1. 根据项目描述定位 `Config/AssetPacks.json`，并要求 `installRoot` 等于该项目的
   `Content` 目录。
2. 若安装记录中的版本、大小、SHA-256、payload 和通知文件全部匹配且未指定
   `-Force`，直接跳过。
3. 从缓存或 `url` 获取归档。网络下载先写到临时文件，只有大小和 SHA-256 都通过后
   才移动到 `.cache/assets/`。
4. 解压前检查全部 zip entry，拒绝绝对路径、盘符、`..`、非法 Windows 文件名字符、
   大小写冲突和任何越出 `installRoot` 的路径。
5. 所有校验通过后才写入 `.cache/assets/.extract-*` 暂存目录，再移动到项目内容目录。
   没有匹配安装记录但目标文件已存在时，需要显式 `-Force`。
6. 将版本、归档大小、SHA-256、场景与 payload 写入
   `Projects/<Project>/Saved/AssetPacks/installed.json`。

下载失败、哈希或大小不匹配、路径越界、目标冲突都会返回非零退出码。缺少可用下载
地址时，错误信息会给出带本地 `-Archive` 的直接安装命令。

## 场景生成与重新打包

四个大型 `Stress_*.dsmscene` 随包恢复，人工源仍是
`Projects/PBR/Config/StressSceneSpecs.json`。修改规格并安装全部被引用的素材后，
可从仓库根目录重新生成：

```powershell
.\Projects\PBR\Binaries\Debug\PBR.exe `
  --project Projects\PBR\PBR.dsmproj `
  --scene-spec Projects\PBR\Config\StressSceneSpecs.json
```

`--scene-spec` 会按规格写入对应场景，因此在未安装外部包的工作树中只应处理所需
场景，不能直接运行包含缺失模型的规格。更新场景后重新执行 `PackAssets.ps1 -All`，
提交清单中新的归档大小与 SHA-256；zip 本身仍只保存在忽略目录或外部发布位置。

## 仓库卫生门禁

`Tools/CheckRepositoryHygiene.ps1` 支持两种入口：

```powershell
.\Tools\CheckRepositoryHygiene.ps1 -Staged
.\Tools\CheckRepositoryHygiene.ps1 -Range origin/main..HEAD
```

- 默认工作目录：仓库根目录。
- 普通 Git blob 达到 20 MiB：输出提醒，退出码仍为 0。
- 达到 50 MiB：阻断，退出码 1。
- 达到 100 MiB：触发绝对门禁，退出码 1，并提示改用 Asset Pack 或人工评估精确 LFS。
- Git LFS pointer、tree、commit 和 gitlink 不按普通大 blob 阻断。
- `-Range` 检查范围内提交历史中出现过的 blob，包括加入后又删除的文件。

本地可选安装 hook：

```powershell
.\Tools\InstallGitHooks.ps1
```

脚本会写入托管的 `pre-commit` 与 `pre-push`。若已有非托管 hook，默认拒绝覆盖；
确认后使用 `-Force`，旧 hook 会保留为 `.pre-dsm-hygiene.bak`。

`.github/workflows/repository-hygiene.yml` 在 PR 和 push 上运行 PowerShell 工具
测试与相同门禁；`.github/workflows/ci.yml` 不下载 Asset Pack，只使用仓库内基线，
以 `--dsm_streamline=n` 的 Release Capture 配置构建 PBR，并运行不依赖 D3D12
硬件的单元测试。干净克隆不携带被忽略的 NVIDIA Streamline SDK 二进制；需要真实
D3D12 GPU 的 smoke、DLSS 与 GPU 测试仍在具备显卡和完整运行库的环境执行。

## 许可与来源

许可边界按包独立处理，详细来源与限制写在清单和每包通知文件中：

- Bistro：CC BY 4.0，保留 `LICENSE.txt`、`README.txt` 和捆绑组件署名。
- Emerald Square：CC BY-NC-SA 3.0，保留原始许可与 README。
- OSM2World：OpenStreetMap 派生数据遵循 ODbL，瓦片内第三方纹理保留各自上游条款。
- Project PLATEAU：通常为 CC BY 4.0，再分发前仍需核对数据集元数据和例外。

本工具只生成本地归档和占位 URL，不会自动上传到 GitHub Release 或任何外部存储。
对外发布前必须逐项复核许可、确定真实 URL，并另行获得外发授权。

## 排查

- `归档 SHA-256 不匹配`：归档被改动或已过期；重新运行 `PackAssets.ps1`，或确认
  清单和归档属于同一版本。
- `目标文件已存在且没有匹配的安装记录`：使用 `-Force` 覆盖，或先核对本地修改。
- `缓存归档校验失败`：使用 `-Force` 重新下载；离线环境直接用 `-Archive`。
- `归档 entry ... 非法/越界`：归档被判定为不安全，不会留下目标文件。
- `Stress_*.dsmscene` 缺失：对应包尚未安装，先执行 `assets status` 和 `assets fetch`。
- 历史范围门禁提醒 PDF 为 20 到 50 MiB：这是警告，不阻断；50 MiB 及以上才会失败。

# 外部资产包与仓库卫生改造

- 状态：completed
- 创建日期：2026-12-16
- 目标仓库：`E:\Code\DSMEngine`

> 后续调整（2026-12-19）：用户决定不保留 Asset Pack 下载、打包和安装流程。
> `PackAssets.ps1`、`FetchAssets.ps1`、`AssetPacks.json`、相关测试及本地
> `artifacts/asset-packs/` 已移除；大型外部目录和场景继续仅在本机保留并由
> `.gitignore` 屏蔽。仓库卫生门禁同步调整为与 GitHub 一致：超过 50 MiB 提醒，
> 超过 100 MiB 阻断。本计划以下内容作为此前已执行过程的记录保留。

## 摘要 (Summary)

本计划将主 Git 仓库收敛为源码、配置、小型测试夹具和项目描述，把大型第三方示例场景迁出到版本化 Asset Pack。同时建立资产清单、下载校验、场景生成、仓库大小门禁和推送前检查。

用户可见结果：

- 全新克隆不需要下载 3 GB 以上的压力测试模型即可构建 RenderLab 和运行默认 Sponza smoke。
- 压力场景通过统一命令按需下载，使用 SHA-256 校验并可离线解压。
- 推送前即可发现超过阈值的普通 Git blob，避免再次在 GitHub pre-receive 阶段失败。
- Git LFS 只承担少量必须严格随提交版本化的小型二进制，不承担整套压力资产。

明确不在本次范围：

- 不自动上传 GitHub Release 或任何外部存储。
- 不修改已经推送到 `origin/main` 的历史。
- 不删除本地备份分支中的大文件历史；是否清理本地备份在最终验收后单独决定。
- 不重构 RenderLab 的资产导入格式，也不在首轮把 Emerald Square Day/Dusk 合并为单份几何。

## 背景 (Context)

当前仓库状态：

- `origin/main..main` 有 4 个未推送提交：`c377682`、`b4a36c6`、`f8476cc`、`904df70`。
- `origin/main` 中 `Projects/RenderLab/Content/External` 文件数为 0。
- 当前未推送树中该目录有 1328 个文件，约 3404.82 MB，全部可在首次成功推送前从本地历史移除。
- `b4a36c6` 中的 `BistroExterior.fbx`、`EmeraldSquare_Day.fbx`、`EmeraldSquare_Dusk.fbx` 超过 GitHub 100 MB 普通 blob 限制，导致 push 被 pre-receive 拒绝。
- 外部资产目录大小：
  - `Bistro`：642 个文件，约 1639.48 MB。
  - `EmeraldSquare`：360 个文件，约 1472.53 MB。
  - `Plateau`：32 个文件，约 209.00 MB。
  - `OSM2World`：115 个文件，约 76.78 MB。
  - `KenneyCity`：219 个文件，约 10.67 MB。
- `Projects/RenderLab/RenderLab.dsmproj` 当前默认启动场景是 `/Game/Scenes/Sponza100Lights.dsmscene`，不依赖大型外部资产。
- `Projects/RenderLab/Config/StressSceneSpecs.json` 保存压力场景的源描述。
- `.gitignore` 当前没有忽略 `Projects/*/Content/External/`。
- `.gitattributes` 当前只将 `Docs/Knowledge/*.pdf` 放入 Git LFS。
- `Engine/ThirdParty/imgui` 子模块存在未提交改动，任何历史重写都必须采用独立 worktree 或先备份该状态。

目标边界：

- 主仓库保留 Kenney City 这类小型基线夹具，以及 Sponza 等小型场景。
- Bistro、Emerald Square、OSM2World、Plateau 的原始资产和对应大型生成场景作为 Asset Pack 管理。
- Asset Pack 的许可证、来源、版本、归档大小和校验和必须可追溯。

## 实施计划 (Implementation Plan)

### 里程碑 0：冻结推送并建立安全基线

文件与操作：

- 暂停 `git push origin main`，保持 `origin/main` 不变。
- 创建只指向本地的大文件历史备份分支，例如 `backup/pre-hygiene-20261216`。
- 保存子模块状态：
  - 记录 `git -C Engine/ThirdParty/imgui status --short`。
  - 将子模块 diff 导出到 `.tmp/pre-hygiene/imgui.patch`。
- 确认 `git status --short --branch`，记录当前 4 个未推送提交。

完成标准：

- 原始 `main` 可由备份分支恢复。
- `Engine/ThirdParty/imgui` 的改动有独立补丁，不混入仓库卫生提交。
- `origin/main` 仍指向推送前提交。

### 里程碑 1：生成并保存外部资产归档

新增工具：

- `Tools/PackAssets.ps1`：从当前工作树读取明确的资产目录，生成可复现 zip 和 `sha256` 清单。
- 包输出目录：`artifacts/asset-packs/`，加入 `.gitignore`。

目标归档：

- `dsm-renderlab-bistro-v5.2.0.zip`：包含 Bistro 原始模型、纹理、HDR、场景文件和 LICENSE。
- `dsm-renderlab-emerald-v4.1.0.zip`：包含 Emerald Square Day/Dusk 和 LICENSE。
- `dsm-renderlab-osm2world-v1.0.0.zip`：包含 OSM2World 瓦片。
- `dsm-renderlab-plateau-v1.0.0.zip`：包含 Plateau 资源。

每个归档内部使用与项目内容根一致的相对路径，例如：

```text
External/Bistro/Bistro_v5_2/...
Scenes/Stress_Bistro.dsmscene
```

需要进入包内或作为独立文件的许可证：

- Bistro `LICENSE.txt`、`README.txt`、`CHANGELOG.txt`。
- Emerald Square `LICENSE.txt`、`README.txt`、`CHANGELOG.txt`。
- 其余资源各自的来源和许可说明。

完成标准：

- 四个归档可在不访问原始工作树的情况下解压并恢复完整压力场景。
- 每个归档有确定的字节大小和 SHA-256。
- 归档不进入 Git 工作区。

### 里程碑 2：清理未推送历史

实施方式：

- 从当前 `main` 创建候选重构分支或独立 worktree，不在含脏子模块的工作区直接 reset。
- 只重写 `origin/main..candidate`，保留 `origin/main` 为父提交。
- 从 4 个未推送提交中移除：
  - `Projects/RenderLab/Content/External/Bistro/**`
  - `Projects/RenderLab/Content/External/EmeraldSquare/**`
  - `Projects/RenderLab/Content/External/OSM2World/**`
  - `Projects/RenderLab/Content/External/Plateau/**`
  - `Projects/RenderLab/Content/Scenes/Stress_Bistro.dsmscene`
  - `Projects/RenderLab/Content/Scenes/Stress_EmeraldSquare.dsmscene`
  - `Projects/RenderLab/Content/Scenes/Stress_OSM2World.dsmscene`
  - `Projects/RenderLab/Content/Scenes/Stress_Plateau.dsmscene`
- 保留：
  - 全部引擎代码、Shader、测试和文档提交。
  - `Projects/RenderLab/Config/StressSceneSpecs.json`。
  - `Projects/RenderLab/Content/External/KenneyCity/**` 和 `Stress_KenneyCity.dsmscene`。
  - 默认 Sponza 场景。

完成标准：

- 候选分支仍以 `origin/main` 为祖先。
- `git rev-list origin/main..candidate` 中没有上述外部资产路径。
- `git rev-list --objects origin/main..candidate` 中不存在超过 50 MB 的普通 blob，更不存在超过 100 MB 的 blob。
- 原有 4 个代码提交的代码差异均得到保留。

### 里程碑 3：建立 Asset Pack 清单和下载工具

新增清单：

- `Projects/RenderLab/Config/AssetPacks.json`

建议结构：

```json
{
  "schemaVersion": 1,
  "project": "RenderLab",
  "packs": {
    "bistro": {
      "version": "5.2.0",
      "url": "https://example.invalid/releases/dsm-renderlab-bistro-v5.2.0.zip",
      "archive": "dsm-renderlab-bistro-v5.2.0.zip",
      "size": 0,
      "sha256": "REPLACE_WITH_REAL_HASH",
      "installRoot": "Projects/RenderLab/Content",
      "required": false,
      "scenes": [
        "/Game/Scenes/Stress_Bistro.dsmscene"
      ]
    }
  }
}
```

新增工具：

- `Tools/FetchAssets.ps1`
  - 参数：`-Project`、`-Pack`、`-All`、`-Archive`、`-Force`、`-DryRun`、`-NoExtract`。
  - 下载到 `.cache/assets/`。
  - 支持直接使用本地 `-Archive`，便于离线环境。
  - 下载到临时文件，SHA-256 和大小校验通过后再原子移动。
  - 解压前检查 zip entry，拒绝绝对路径、`..` 和越出 install root 的路径。
  - 记录安装结果到 `Projects/RenderLab/Saved/AssetPacks/installed.json`。
  - 已安装且哈希一致时跳过；`-Force` 时覆盖。
  - 缺少包时返回非零退出码并输出可直接执行的安装命令。
- `Tools/dsm.ps1` 增加资产子命令：
  - `assets status`
  - `assets fetch -Pack <name>`
  - `assets fetch -All`

文档：

- 新增 `Docs/Knowledge/AssetPacks.md`，记录包格式、目录映射、离线安装、许可与排查。
- README 增加 `FetchAssets.ps1` 使用说明。

完成标准：

- 正确归档可安装并写入安装记录。
- 篡改归档中的任意字节会因 SHA-256 不匹配而拒绝安装。
- 恶意相对路径归档被拒绝。
- 断网时使用本地归档仍可完成安装。

### 里程碑 4：忽略下载资源和生成场景

更新 `.gitignore`：

```gitignore
# Downloaded external assets
Projects/*/Content/External/Bistro/
Projects/*/Content/External/EmeraldSquare/
Projects/*/Content/External/OSM2World/
Projects/*/Content/External/Plateau/

# Generated stress scenes
Projects/RenderLab/Content/Scenes/Stress_Bistro.dsmscene
Projects/RenderLab/Content/Scenes/Stress_EmeraldSquare.dsmscene
Projects/RenderLab/Content/Scenes/Stress_OSM2World.dsmscene
Projects/RenderLab/Content/Scenes/Stress_Plateau.dsmscene

# Local asset cache and pack artifacts
artifacts/asset-packs/
.cache/assets/
```

保留 Kenney City 和 `Stress_KenneyCity.dsmscene`，不受上述规则影响。

场景工作流：

- 小型 Kenney 场景作为仓库内基线。
- 安装 Bistro/Emerald/OSM/Plateau 包后，对应 `Stress_*.dsmscene` 随包恢复。
- 修改 `StressSceneSpecs.json` 后，使用现有 `--scene-spec` 流程重新生成目标场景，并由 `PackAssets.ps1` 更新归档。

完成标准：

- 下载的四个大资产目录显示为 ignored，不会误提交。
- Kenney City 仍可正常提交和运行。
- 修改包内生成场景不会被误认为待提交源码改动。

### 里程碑 5：仓库大小门禁与提交流程

新增：

- `Tools/CheckRepositoryHygiene.ps1`
  - 检查暂存文件或 `origin/main..HEAD` 中所有新增/修改 blob。
  - 普通 blob 达到 20 MB 输出警告。
  - 普通 blob 达到 50 MB 返回失败。
  - 任何普通 blob 达到 100 MB 返回失败并提示 Asset Pack 或人工确认 LFS。
  - 忽略 Git LFS pointer。
- `Tools/InstallGitHooks.ps1`
  - 安装可选 `pre-commit` 和 `pre-push` hook，调用上述检查脚本。
- `.github/workflows/repository-hygiene.yml`
  - Pull Request 和 push 时执行大小门禁；无需下载大资产。
- `.github/workflows/ci.yml`
  - 执行无外部资产的默认构建与单元测试。

LFS 策略：

- `.gitattributes` 当前 `Docs/Knowledge/*.pdf` 规则保持不变。
- 不加入 `*.fbx`、`*.png`、`*.dds` 全量 LFS 规则。
- 如后续确需 LFS，按精确路径单独评审并记录配额影响。

完成标准：

- 本地预提交或 CI 能拒绝普通 Git 大 blob。
- 不依赖 GitHub 远端返回 `pre-receive hook declined` 才发现问题。

### 里程碑 6：第三方依赖治理

该里程碑不阻塞首次代码推送，单独在后续提交中完成：

- 统计 `Engine/ThirdParty` 中各目录体积和历史归属。
- 已进入远端历史的 vendor 树不盲目重写历史。
- DXC 优先统一为 Xmake/CMake 可复现的版本锁定包。
- Assimp、GLFW、spdlog、EnTT、JSON 使用固定版本子模块或包管理锁文件。
- 只提交必要的本地补丁和许可证。

完成标准：

- 新增第三方依赖不再通过复制完整发行包提交。
- Xmake 与 CMake 使用同一版本清单。

## 验证 (Validation)

默认工作目录均为 `E:\Code\DSMEngine`。

### 本地候选历史检查

```powershell
git merge-base origin/main candidate/main
git rev-list --count origin/main..candidate/main
git rev-list --objects origin/main..candidate/main |
    git cat-file --batch-check='%(objecttype) %(objectsize) %(rest)' |
    Sort-Object
```

通过标准：

- merge-base 等于 `origin/main`。
- 不存在超过 50 MB 的普通 blob。
- 目标外部资产路径不在候选历史中。
- 原 4 个提交的代码 diff 与备份分支一致，除被剥离的资产和生成场景外无意外变化。

### 归档与安装检查

```powershell
.\Tools\PackAssets.ps1 -All
.\Tools\FetchAssets.ps1 -Project Projects\RenderLab\RenderLab.dsmproj `
    -Pack bistro -Archive artifacts\asset-packs\dsm-renderlab-bistro-v5.2.0.zip
.\Tools\FetchAssets.ps1 -Project Projects\RenderLab\RenderLab.dsmproj -Pack bistro -DryRun
```

通过标准：

- 归档大小和哈希与清单一致。
- 篡改副本安装失败。
- 重复安装不会重复覆盖。
- 安装后可加载 `Stress_Bistro.dsmscene`。

### 构建与运行

无 Asset Pack 的全新工作树：

```powershell
xmake build RenderLab
.\Projects\RenderLab\Binaries\Debug\RenderLab.exe `
    --project Projects\RenderLab\RenderLab.dsmproj `
    --smoke-frames 1 `
    --upscaler=taa `
    --no-streamline
```

安装 Kenney 基线：

```powershell
.\Projects\RenderLab\Binaries\Debug\RenderLab.exe `
    --project Projects\RenderLab\RenderLab.dsmproj `
    --scene /Game/Scenes/Stress_KenneyCity.dsmscene `
    --smoke-frames 1 `
    --upscaler=taa `
    --no-streamline
```

安装 Bistro 包后：

```powershell
.\Projects\RenderLab\Binaries\Debug\RenderLab.exe `
    --project Projects\RenderLab\RenderLab.dsmproj `
    --scene /Game/Scenes/Stress_Bistro.dsmscene `
    --smoke-frames 1 `
    --upscaler=taa `
    --no-streamline
```

通过标准：

- 无大资产时构建和默认 Sponza smoke 通过。
- Kenney 基线 smoke 通过。
- Bistro 包安装后压力场景 smoke 通过。

### 推送检查

```powershell
.\Tools\CheckRepositoryHygiene.ps1 -Range origin/main..HEAD
git push --dry-run origin main
git push origin main
```

通过标准：

- 本地门禁返回 0。
- `--dry-run` 不再报告大文件。
- 最终 push 成功，远程 `main` 前进到验证过的候选提交。

### 执行记录（2026-12-19）

- 候选历史重写后保持 `origin/main` 为祖先；初始 4 个提交重放后候选范围不含四个大资产
  目录和四个大型场景，最大普通 blob 为 `35.94 MiB` 论文 PDF。后续实现提交加入后，
  门禁仍返回 0，仅对四篇原有 PDF 输出非阻断提醒。
- `TestRepositoryHygiene.ps1` 与 `TestAssetPackWorkflow.ps1` 均通过；覆盖 20/50/100 MiB
  阈值、历史范围、LFS pointer、hook 安装、可复现打包、哈希篡改、zip 越界、离线安装、
  `-Force`、`-DryRun` 和失败提示。
- 四个归档实际大小与 SHA-256 已写回清单：Bistro `918226069` 字节
  `2a46bc74...5468f6d`，Emerald Square `636990892` 字节 `7cbe1a8c...059659`，
  OSM2World `23873726` 字节 `6eb6f3cd...4dd084`，Plateau `60460827` 字节
  `2609ef75...5cc64`；完整值以 `AssetPacks.json` 为准。
- 干净候选 worktree 不含四个大型资产目录和对应场景，已独立初始化递归子模块。由于
  Streamline SDK 导入库/运行库被 `.gitignore` 排除且 Assimp 当前 Xmake 包为 Release
  CRT，使用 `xmake f -m release --dsm_streamline=n -y` 和 `xmake build RenderLab` 成功构建
  `Projects/RenderLab/Binaries/Release-Capture/RenderLab.exe`，耗时约 102 秒。
- 默认 Sponza、仓库内 Kenney City、离线安装 Bistro 后的 `Stress_Bistro` 均完成
  `--smoke-frames 1 --upscaler=taa --no-streamline`，退出码 0 并输出
  `smoke 渲染完成：1 帧，GPU 已空闲`。
- `VirtualFileSystemTests`、`SceneBoundsTests`、`RenderGraphCompilerTests` 均构建并
  运行通过。
- 本地门禁返回 0；`git push --dry-run origin main` 与正式
  `git push origin main` 均成功，远端 `main` 从 `560ce84` 前进到 `77008fa`。

## 进展 (Progress)

- [x] 已读取 `AGENTS.md`、`PLANS.md`、`Docs/Verification.md`。
- [x] 已确认远程已有历史不包含 `Projects/RenderLab/Content/External`。
- [x] 已统计外部资产大小和分布。
- [x] 已确认默认 RenderLab 启动场景不需要大资产。
- [x] 已创建本地备份分支并导出 `Engine/ThirdParty/imgui` 补丁。
- [x] 已生成四个 Asset Pack、`SHA256SUMS.txt` 和真实大小/哈希清单。
- [x] 已在 `candidate/main` 重写四个未推送提交并剔除 1153 个大型资产/场景路径。
- [x] 已实现 Asset Pack 清单、下载安装器、`dsm.ps1 assets`、大小门禁和 hook 安装器。
- [x] 已新增自动化测试、仓库卫生 CI 和无外部资产 CI。
- [x] 已通过脚本语法、工具测试和候选历史对象检查。
- [x] 已通过独立无资产工作树的构建、默认 Sponza smoke、Kenney smoke 和 Bistro smoke。
- [x] 已通过三项无 D3D12 硬件依赖的单元测试。
- [x] 已通过本地门禁、`git push --dry-run` 和正式 push；`origin/main` 已指向 `77008fa`。

## 意外与发现 (Surprises & Discoveries)

- 当前未推送提交实际为 4 个；除原 3 个外还包含 `904df70 添加rendergraph的资源检测`。
- `origin/main` 中 `Projects/RenderLab/Content/External` 文件数为 0，因此所有 1328 个大资产文件都只存在于本地未推送历史，适合在首次成功推送前清理。
- 外部资产目录累计约 3.40 GB，不只是三个超限 FBX；仅删除三个文件仍会把其余约 2.86 GB 资源送入主仓库。
- `Engine/ThirdParty/imgui` 子模块当前有未提交改动，不能直接在原工作区执行全仓库历史重写。
- `适配dlss` 提交跟踪了 Streamline 头文件和许可，但 `.gitignore` 排除了 `bin/` 与
  `*.lib`。原工作树存在本地 `Streamline/bin/x64` 和 `lib/x64/sl.interposer.lib`，
  干净克隆默认启用 DLSS 时会在链接阶段缺少 `sl.interposer.lib`；Capture 配置可构建，
  完整 NVIDIA 二进制供给仍需独立第三方治理。
- Xmake 为当前 Assimp 包生成的是 Release CRT 静态库，Debug 引擎对象与其链接会产生
  `LNK2038/LNK1319`。本次不扩大到第三方构建修复，无资产构建和 CI 使用 Release Capture。

## 决策记录 (Decision Log)

- 决策：Bistro、Emerald Square、OSM2World、Plateau 使用独立 Asset Pack，不提交到普通 Git 或 Git LFS。
  - 原因：四个包合计超过 3 GB，适合按场景按需下载；LFS 会增加配额和全量克隆负担。
- 决策：Kenney City 作为小型基线夹具保留在主仓库。
  - 原因：仅约 10.67 MB，可为不下载外部包的环境提供可运行压力夹具。
- 决策：保留 `StressSceneSpecs.json`，将大型生成场景放进对应 Asset Pack。
  - 原因：规格是人工源文件，大型 `.dsmscene` 可由规格和包内模型重建。
- 决策：先归档当前工作树，再在独立 worktree/分支重写未推送历史。
  - 原因：避免误删用户本地资产，也避免污染或覆盖脏子模块状态。
- 决策：不修改 `origin/main` 已有历史。
  - 原因：本次大资产全部只在未推送提交中，重写已发布历史没有必要且风险更高。
- 决策：不启用全量二进制 LFS 跟踪。
  - 原因：大规模外部资产应使用 Asset Pack；LFS 只保留 PDF 等已有精确规则。
- 决策：干净克隆 CI 使用 `xmake f -m release --dsm_streamline=n -y` 的 Release Capture。
  - 原因：不把被忽略的约 60 MB NVIDIA 运行库强行塞入普通 Git/全量 LFS，同时绕开当前
    Assimp 包只有 Release CRT 的既有构建缺陷；DLSS 二进制治理留待独立第三方任务。

## 结果与复盘 (Outcomes & Retrospective)

- 已完成外部资产包迁移、未推送历史清理、校验安装器、仓库大文件门禁、CI 和验证。
- 主历史不再包含四个大资产目录或四个大型生成场景，最大普通 blob 为 `35.94 MiB`；
  `origin/main` 已在保持既有已发布历史不变的前提下成功前进。
- 四个归档保存在本地 ignored 的 `artifacts/asset-packs/`，真实大小与 SHA-256 写入
  Asset Pack 清单；原工作区的四套本地资产由归档恢复，安装记录保存在
  `Projects/RenderLab/Saved/AssetPacks/installed.json`。
- 干净候选树完成 Release Capture 构建、默认 Sponza smoke、Kenney smoke、离线安装
  Bistro 后 pressure smoke 和三个 CPU 单元测试。`imgui` 原始改动由补丁导出并验证
  在切换工作树后保持不变，原备份分支 `backup/pre-hygiene-20261216` 保留。
- 剩余事项：下载 URL 仍是占位地址，GitHub Release/外部存储上传与真实 URL 需单独
  授权；干净克隆不包含本地 ignored 的 Streamline 运行库，完整 DLSS 需按第三方任务
  补齐；Assimp 的 Xmake Debug CRT 链接问题另记技术债；原工作区未提交的用户文档改动
  未被混入本次任何提交。

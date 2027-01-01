# 大型外部资产与仓库大文件

DSMEngine 主仓库只跟踪源码、配置、Sponza 和 Kenney City 等小型内容。
Bistro、Emerald Square、OSM2World、Plateau 以及它们对应的大型
`Stress_*.dsmscene` 只保存在本地工作树，不提交到 GitHub。

`.gitignore` 直接忽略以下目录和文件，因此本地保留了这些资产时也不会出现在
`git status` 中：

```text
Projects/*/Content/External/Bistro/
Projects/*/Content/External/EmeraldSquare/
Projects/*/Content/External/OSM2World/
Projects/*/Content/External/Plateau/
Projects/RenderLab/Content/Scenes/Stress_Bistro.dsmscene
Projects/RenderLab/Content/Scenes/Stress_EmeraldSquare.dsmscene
Projects/RenderLab/Content/Scenes/Stress_OSM2World.dsmscene
Projects/RenderLab/Content/Scenes/Stress_Plateau.dsmscene
```

仓库不提供大型资产的打包、下载或安装脚本。需要这些场景时，直接把素材放在上述
路径即可；克隆仓库后若没有这些文件，对应的压力场景不可用，默认 Sponza、Kenney
City 和普通构建不受影响。

## 仓库大文件门禁

`python Engine/Tools/dsm.py check-repository` 按 GitHub 的门槛检查普通 Git blob：

- 超过 50 MiB：提醒，不阻断。
- 超过 100 MiB：阻断，退出码为 1。
- Git LFS pointer、tree、commit 和子模块 gitlink 不按普通大文件处理。

检查暂存内容：

```powershell
python Engine\Tools\dsm.py check-repository --staged
```

检查一段提交历史：

```powershell
python Engine\Tools\dsm.py check-repository --range origin/main..HEAD
```

可选安装本地 hook：

```powershell
python Engine\Tools\dsm.py install-git-hooks
```

`.github/workflows/repository-hygiene.yml` 会在 PR 和 push 时对变更范围执行同一个
`check-repository --range` 门禁（以 PR base 或 push 前的提交为起点）。

## Streamline 运行库例外

`Engine/Source/ThirdParty/Streamline/bin/x64` 下经过确认的 6 个 DLL 与
`lib/x64/sl.interposer.lib` 是普通 Git 跟踪例外，用于保证干净克隆能按默认配置
构建和运行 DLSS。`.gitignore` 逐文件放行，该例外不扩展到其他 DLL/LIB，也不表示
改用 LFS。

`nvngx_dlss.dll` 超过 50 MiB，因此仓库门禁会给出提醒；它低于 100 MiB 阻断阈值，
不会阻止提交或推送。不要为了消除提醒关闭门禁或把它改为 LFS。

## `.tmp` 目录约定

`.tmp/` 被 `.gitignore` 忽略，只能保存可清理的本地中间产物，不能作为事实来源。

- 日志、smoke 输出、临时构建目录、截图、GPU 捕获和检查用副本在结论写入
  ExecPlan、Review 或知识文档后即可删除。
- 第三方 SDK 优先保留一份压缩归档在 `vendor-cache/`；使用完后删除重复的
  归档、解压目录、符号和示例。
- 无法进入仓库的唯一本地资产或补丁必须尽量小，并在相关计划或知识文档里写明
  位置和保留原因；其余副本不要长期堆放。
- 一次性诊断脚本仍放 `.tmp/`，用完删除。会被多个任务重复使用的能力才提升到
  `Engine/Tools/`，并在 `Engine/Tools/README.md` 和对应知识文档中登记。

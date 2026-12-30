# 将 Streamline 最小运行子集纳入普通 Git

状态：completed | 最后更新：2026-12-19
当前里程碑：修改与验证全部完成
下一步：无
阻塞与待确认：无
最近一次有效验证：远端提交 `1b4b13d` 的全新 clone 默认 Release 构建、DLSS/TAA smoke 和三项 CPU 测试全部通过
本轮需要先读的文件：`.gitignore`、`Engine/ThirdParty/Streamline/README.md`、`.github/workflows/ci.yml`、`README.md`、`Docs/Knowledge/DynamicLinking.md`、`Docs/ExecPlans/TechDebtTracker.md`

## 摘要 (Summary)

将 NVIDIA Streamline SDK `2.14.16` 当前实际使用的最小运行子集直接纳入普通 Git，
使干净克隆在默认启用 `dsm_streamline` 时也能完成 RenderLab 构建并部署 DLSS 所需 DLL。

范围内只包含 6 个运行 DLL 和 `sl.interposer.lib`。不引入 Git LFS，不增加独立
`SHA256SUMS.txt`，不提交完整 SDK、PDB、示例或额外插件；不修改现有 Streamline 版本。

## 背景 (Context)

- 头文件、README 与两份许可证已跟踪。
- `bin/x64/*.dll` 与 `lib/x64/*.lib` 被通用 `.gitignore` 规则排除。
- 默认 Xmake/CMake 配置启用 Streamline，缺少 `sl.interposer.lib` 时会在链接阶段失败。
- 当前最小运行文件合计约 58.5 MiB；`nvngx_dlss.dll` 约 56 MiB，会触发超过 50 MiB
  的提醒，但低于 GitHub 100 MiB 阻断阈值。
- Assimp Debug CRT 不匹配是独立问题，不在本次范围。

## 实施计划 (Implementation Plan)

1. 在 `.gitignore` 增加逐文件例外，只放行 6 个运行 DLL 与
   `lib/x64/sl.interposer.lib`。
2. 在 `Engine/ThirdParty/Streamline/README.md` 登记实际版本化文件和普通 Git 策略。
3. 将 CI 的 Release 配置恢复为默认启用 Streamline，验证干净检出可直接链接和部署。
4. 更新 `README.md`、`Docs/Knowledge/DynamicLinking.md` 和
   `Docs/Knowledge/RepositoryHygiene.md`，移除“干净克隆缺少运行库”的旧说明。
5. 更新 `Docs/ExecPlans/TechDebtTracker.md`，关闭 Streamline 运行库缺失事项。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

1. 运行 `git check-ignore`，7 个目标文件均不应再被忽略。
2. 运行 `git status --short`，确认 6 个 DLL 和导入库作为新增文件出现。
3. 运行 `xmake f -m release -y` 与 `xmake build RenderLab`，确认默认 Streamline 配置可以链接。
4. 检查 `Projects/RenderLab/Binaries/Release/` 中存在 `sl.interposer.dll`、`sl.common.dll`、
   `sl.dlss.dll`、`sl.pcl.dll`、`NvLowLatencyVk.dll` 和 `nvngx_dlss.dll`。
5. 使用 Release 二进制分别验证默认 DLSS Quality smoke 与 TAA/`--no-streamline` smoke。
6. 运行 `TestRepositoryHygiene.ps1` 与 `CheckRepositoryHygiene.ps1 -Staged`；
   `nvngx_dlss.dll` 只应产生 50 MiB 提醒，不阻断。

## 进展 (Progress)

- [x] 读取项目规则、相关技能与现有构建/部署文档。
- [x] 完成 `.gitignore`、文档、CI 和技术债修改。
- [x] 确认精确白名单只放行 6 个 DLL 和 `sl.interposer.lib`，额外 DLL/LIB 仍被忽略。
- [x] 完成默认 Streamline Release 构建、DLL 复制校验与 DLSS/TAA 运行验证。
- [x] 完成仓库卫生测试及 7 文件临时索引门禁验证。
- [x] 已随 `1b4b13d` 提交并推送，从 GitHub 全新递归 clone 后复验构建、运行和测试。

## 意外与发现 (Surprises & Discoveries)

- `.gitignore` 的目录级通配例外会顺带放行目录内未来新增文件，因此最终改为逐文件白名单。
- DLSS Quality smoke 日志确认 Streamline `2.14.16` 初始化成功，`sl.common.dll`、
  `sl.dlss.dll`、`sl.pcl.dll` 的 NVIDIA 签名验证通过，实际执行为 1067x683 到
  1600x1024 的超分。

## 决策记录 (Decision Log)

- 决策：最小运行子集直接放普通 Git。
  - 原因：约 58.5 MiB，低于 GitHub 100 MiB 阻断阈值；干净克隆无需 LFS 或联网下载。
- 决策：不提交完整 SDK，不增加 `SHA256SUMS.txt`。
  - 原因：构建只需要 7 个文件；Git 已固定精确内容，README 足以记录来源与版本。

## 结果与复盘 (Outcomes & Retrospective)

- 已将 Streamline 最小运行子集配置为普通 Git 白名单，共 7 个文件、61,358,840 字节
  （58.52 MiB）；完整 SDK、PDB、示例和额外插件保持不入库，不使用 Git LFS。
- 默认 `xmake f -m release -y` 与强制重建成功，耗时约 82.5 秒；Release 目标目录
  中的 6 个 DLL 与源文件 SHA-256 完全一致。
- DLSS Quality smoke 和 TAA/`--no-streamline` smoke 均返回 0。
- 临时索引门禁结果为 7 个 blob、1 个 50 MiB 提醒、0 个阻断项；提醒仅来自约
  56.23 MiB 的 `nvngx_dlss.dll`，符合预期。
- 修改已随 `1b4b13d` 提交并推送到 `origin/main`。从 GitHub 重新执行递归
  `git clone` 后，确认 7 个 Streamline 文件存在、大型外部资产不存在；默认
  Release 构建耗时约 86.4 秒，6 个 DLL 自动部署，DLSS Quality smoke、TAA
  回退 smoke、`VirtualFileSystemTests`、`SceneBoundsTests` 和
  `RenderGraphCompilerTests` 全部通过。
- 验证日志保存在本地 `.tmp/verification/remote-clone-1b4b13d/`，临时 clone
  目录已清理。Assimp Debug CRT 不匹配仍是独立后续事项。

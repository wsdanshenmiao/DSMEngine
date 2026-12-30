# 修复 ImGui 项目切换后的 Dock 布局丢失

状态：completed

## 摘要 (Summary)

修复从项目门或编辑器菜单打开项目后，ImGui 窗口只恢复位置、不恢复 Dock 关系的问题。
目标是在保留项目 `Saved/imgui.ini` 布局落点的前提下，保证跨项目切换时旧布局先保存、
新布局在 ImGui 上下文首帧前自动加载，并避免旧项目布局串入新项目。

本次不持久化主题、颜色或面板显示状态，也不自动修复当前已经丢失 `DockId` 的本地布局。

## 背景 (Context)

当前工作区把 ImGui 布局从工作目录 `imgui.ini` 迁移到
`Projects/<项目>/Saved/imgui.ini`。项目门加载项目后会在 `EditorUI::OnGUI()` 内直接调用
`ImGui::LoadIniSettingsFromDisk`，但此时 ImGui 已处于 `NewFrame()` 和 `Render()` 之间。
加载设置会清理并重建 DockNode，导致窗口位置可以恢复，但窗口的 `DockId` 被清空。

相关约束：

- ImGui 官方生命周期要求布局文件在首次 `NewFrame()` 前设置，单个上下文内不进行帧内重载。
- 项目门、`File > Open Project` 和保存到新项目根目录都可能改变布局路径。
- 同一项目根下的多个 `.dsmproj` 共享 `Saved/imgui.ini`。
- 当前工作树已有大量未提交修改，实施时不得回退无关改动。

## 实施计划 (Implementation Plan)

1. 重构 `EditorUI` 布局路径生命周期。
   - 构造时记录项目根目录，并用成员 `std::string` 保存稳定的 `io.IniFilename`。
   - 删除带 `loadExisting` 参数的布局加载函数。
   - 禁止在 `OnGUI()` 内调用 `LoadIniSettingsFromDisk`。
   - 项目根变化时由 `NeedsProjectLayoutRebuild()` 统一报告。
   - 项目门加载成功后阻止当前帧继续绘制业务面板，避免默认布局闪烁。

2. 在 `DSMEditor` 帧边界重建 EditorUI。
   - 在 `m_Engine->Update()` 前检查项目根变化。
   - 先保存旧布局，再等待 GPU 空闲，销毁并重建 `EditorUI`。
   - 新 ImGui 上下文在首帧前绑定新项目 `Saved/imgui.ini`，由 ImGui 自动加载。
   - 目标布局不存在时保留全新默认布局，不复制旧项目 Dock 状态。

3. 收敛行为和日志。
   - 项目加载失败或项目根未变化时不重建。
   - 布局保存失败不阻止项目切换，并记录警告。
   - 重建完成后记录旧根目录、新根目录和目标布局路径。

4. 补全验证和收口。
   - 构建 RenderLab 并执行项目检查、运行时路径验证和 `git diff --check`。
   - 人工验证项目门、`--project` 和 RenderLab/RayTracing 互切路径。
   - 完成验证后更新本计划并移动到 `Docs/ExecPlans/Completed/`。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

```powershell
xmake build RenderLab
.\Tools\dsm.ps1 check Projects\RenderLab\RenderLab.dsmproj
xmake run RenderLab --validate-runtime --project Projects\RenderLab\RenderLab.dsmproj
git diff --check
```

人工验证：

1. 从项目门加载 RenderLab，重新停靠业务窗口并正常关闭。
2. 确认 `Projects/RenderLab/Saved/imgui.ini` 中存在对应窗口的非零 `DockId` 和 DockNode 数据。
3. 再次从项目门加载 RenderLab，确认窗口位置和停靠关系同时恢复。
4. 使用 `--project` 直接启动，确认布局正常加载。
5. 在 RenderLab 与 RayTracing 之间切换，确认旧布局已保存、新布局独立加载，且无残留 Platform Viewport。

执行结果：

- `xmake build RenderLab`：通过。
- `xmake build RayTracing`：通过。
- `xmake run RenderLab --validate-runtime --project Projects\RenderLab\RenderLab.dsmproj`：标题、布局路径和日志路径全部通过。
- `git diff --check`：退出码 0；只有仓库既有的 CRLF 转换警告。
- 项目门加载日志：`<disabled> -> Projects/RenderLab/Saved/imgui.ini`，确认跨根目录重建。
- 手动停靠 Hierarchy 并等待 7 秒后，`imgui.ini` 写入
  `Viewport/DockId=0x00000001,0` 和 `Hierarchy/DockId=0x00000001,1`。
- `--project` 直接重启后，Hierarchy 的 Dock tab 正常恢复。
- 项目门再次加载后 Dock tab 正常恢复，说明重建后的首帧加载生效。
- RenderLab 切换到 RayTracing 时日志显示旧路径保存并切换到
  `Projects/RayTracing/Saved/imgui.ini`，两个项目未串用布局。
- `Tools\dsm.ps1 check Projects\RenderLab\RenderLab.dsmproj` 因现有项目描述 `name` 为空而失败；
  这是既有项目数据问题，不属于本次布局修复。

## 进展 (Progress)

- [x] 静态定位帧内 `LoadIniSettingsFromDisk` 为 DockId 丢失根因。
- [x] 确认保留 `Saved/imgui.ini` 布局落点是必要迁移。
- [x] 确认采用帧边界重建 EditorUI，而不是帧前手动重载设置。
- [x] 确认不自动恢复当前已丢失的 Dock 布局。
- [x] 实现 EditorUI 和 DSMEditor 改动。
- [x] 完成 RenderLab/RayTracing 构建与运行时路径验证。
- [x] 完成项目门、Dock 保存、直接启动和跨项目切换人工验证。
- [x] 已完成计划归档。

## 意外与发现 (Surprises & Discoveries)

- 旧跟踪文件 `Projects/RenderLab/imgui.ini` 包含完整 DockId/DockNode 数据，而当前
  `Projects/RenderLab/Saved/imgui.ini` 已没有任何 DockId，证明问题不是位置保存失败。
- 原验证只检查 `io.IniFilename` 路径，没有检查 DockId，因此未覆盖真实回归。
- ImGui 菜单在当前桌面自动化环境下只能通过坐标操作；项目切换已验证成功，
  但没有保留可重复的自动化 UI 脚本。
- `Tools\dsm.ps1 check` 对 RenderLab 的失败来自项目描述 `name` 为空，与本次 C++ 改动无关。

## 决策记录 (Decision Log)

- 保留布局文件落到项目 `Saved`，避免依赖进程 CWD 和修改跟踪文件。
- 项目根变化时重建 ImGui/EditorUI 上下文，严格遵循 ImGui 首帧加载生命周期。
- 接受项目切换时临时 UI 状态重置，以换取布局隔离和 Dock 恢复可靠性。
- 不自动迁移当前已损坏布局；修复后由用户重新停靠一次。
- 不修改 `Project` 的数据保存语义，不恢复 `Imguiini` 构建规则。

## 结果与复盘 (Outcomes & Retrospective)

修复完成。布局路径仍在每个项目自己的 `Saved/imgui.ini`，项目根变化会在帧边界保存旧布局、
等待 GPU 空闲并重建 EditorUI，新上下文随后由 ImGui 自动加载 Dock 设置。

用户可见结果：

- 从项目门加载项目不再清空 DockId。
- `--project` 启动继续正常恢复布局。
- 跨项目切换会分别保存和加载各项目布局。
- 目标布局不存在时从全新默认布局开始，不继承旧项目 Dock 状态。

剩余事项：

- 当前已经损坏的布局不自动恢复；需要用户重新停靠一次并正常退出。
- `Projects/RenderLab/RenderLab.dsmproj` 的 `name` 为空，导致严格的项目检查入口不可用；
  这是独立的项目描述数据问题。

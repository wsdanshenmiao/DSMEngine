# Framework Behaviour 命名整理

状态：completed | 最后更新：2026-12-31
当前里程碑：已完成
下一步：无
阻塞与待确认：无
最近一次有效验证：DSMFramework 与 DSMRuntime Debug 构建退出码 0
本轮需要先读的文件：Engine/Source/Runtime/Framework/Private/Gameplay/BehaviourSystem.cpp、Engine/Source/Runtime/Framework/Private/Gameplay/GameplayState.h、Engine/Source/Runtime/Framework/Public/Ecs/Diagnostics.h

## 摘要 (Summary)

删除只承担反向转发的 `BehaviourSystem`，把其实现文件归名为 `GameplayState.cpp`，并让
`GameplayState::RunPhase` 直接驱动当前阶段调用列表。把只描述 Behaviour 故障的
`Public/Ecs/Diagnostics.h` 改名为 `Public/Gameplay/BehaviourDiagnostics.h`。

## 背景 (Context)

`BehaviourSystem.cpp` 的绝大部分内容是 `GameplayState` 的成员实现；`BehaviourSystem`
只保存未使用的 `m_Types` 和指回 `GameplayState` 的指针，`GameplayState::RunPhase`
又回调 `BehaviourSystem::RunPhase`，形成没有实际职责的往返。`Diagnostics.h` 只包含
`BehaviourCallback`、`BehaviourFailure` 和 `BehaviourFailureSink`，文件名和所在目录不能
表达真实归属。

## 实施计划 (Implementation Plan)

1. 将 `Public/Ecs/Diagnostics.h` 移到 `Public/Gameplay/BehaviourDiagnostics.h`，更新
   Framework 与 EngineRuntime 的直接包含路径，不保留旧路径转发头。
2. 删除 `BehaviourSystem.h`，将 `BehaviourSystem.cpp` 改名为 `GameplayState.cpp`；
   从 `GameplayState.h` 删除 `BehaviourSystem` 成员、友元和对应初始化。
3. 在 `GameplayState::RunPhase` 中直接遍历 `m_Invocations.Current()` 并调用
   `InvokePhase`，删除 `BehaviourSystem` 的两个无实际价值的方法。
4. 搜索确认不存在旧文件名和类名引用，构建 `DSMFramework` 与 `DSMRuntime` 验证包含边界。

## 验证 (Validation)

- 在工作树根目录执行 `rg -n "BehaviourSystem|Diagnostics\\.h|BehaviourDiagnostics" Engine Projects`，
  确认目标模块内无旧引用。
- 执行 `cmake --build build\cmake\engine --config Debug --target DSMFramework DSMRuntime -- /m`，
  完整日志写入 `.tmp/verification/framework-behaviour-naming-build.log`，退出码必须为 0。
- 对本次修改文件执行 `git diff --check`。

验证结果：

- 旧 `BehaviourSystem` 与 `Diagnostics.h` 在目标运行时模块中无残留引用。
- 首次构建因 Visual Studio 生成器仍使用重命名前的 glob 清单而失败；CMake 已自动重新配置，
  重试同一命令退出码为 0。
- `git diff --check` 对本次修改文件通过。

## 进展 (Progress)

- [x] 移动并更新 BehaviourDiagnostics 头文件。
- [x] 删除 BehaviourSystem 并改名为 GameplayState.cpp。
- [x] 搜索与构建验证。

## 意外与发现 (Surprises & Discoveries)

- Visual Studio 生成器在文件增删后的首次构建不会自动重启以使用新的源文件清单，需重试一次。

## 决策记录 (Decision Log)

- 不保留 `Diagnostics.h` 兼容转发头，避免继续保留误导性的公共入口。
- 不修改公开类名和行为，只删除无职责的私有中间层。

## 结果与复盘 (Outcomes & Retrospective)

- `GameplayState` 已直接执行阶段调用循环，不再经过无职责的 `BehaviourSystem` 中间层。
- Behaviour 故障类型已归入 `Public/Gameplay/BehaviourDiagnostics.h`，Ecs 目录不再包含泛化的
  `Diagnostics.h`。
- 未保留旧头文件转发路径，调用方统一使用新名称。

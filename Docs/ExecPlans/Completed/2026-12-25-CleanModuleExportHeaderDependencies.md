# 清理模块导出头文件的冗余依赖

## 恢复摘要 (Resume)

状态：completed | 最后更新：2026-12-25
当前里程碑：M3 完成并归档
下一步：无
阻塞与待确认：无
最近一次有效验证：RenderLab Debug 定向构建、RenderLab Host/Runtime/Editor/插件验证与头文件依赖扫描全部通过
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、`Docs/Verification.md`、`Engine/Source/Contracts/DSM/Engine/DSMEngineRuntimeApi.h`、`Engine/Source/Contracts/DSM/Engine/ModuleExport.h`

## 摘要 (Summary)

清理 `DSMEngineRuntimeApi.h` 被批量插入公共头文件造成的错误直接依赖：

- 需要 `DSM_*_API` 导出宏的头文件改为直接包含 `ModuleExport.h`。
- 既不使用导出宏也不使用 Runtime API 版本号的头文件删除该 include。
- 保留的 include 按局部现有风格放入正常包含区，不再位于 `#pragma once` 与旧 `#ifndef` 包含守卫之间。
- `RuntimeHostSupport.cpp` 直接包含其使用的 `DSM_RUNTIME_API_MAJOR` 定义来源。

## 背景 (Context)

`DSMEngineRuntimeApi.h` 只包含 `ModuleExport.h` 并定义 `DSM_RUNTIME_API_MAJOR/MINOR`。
当前 33 个头文件包含它，其中 10 个使用 `DSM_*_API` 导出宏，23 个两者均不使用。
批量插入还使 23 个包含位于 `#pragma once` 与旧 `#ifndef` 守卫之间。

## 实施计划 (Implementation Plan)

- M0：冻结 10 个替换为 `ModuleExport.h`、23 个删除、1 个 `.cpp` 补直接包含的清单。
- M1：按文件现有格式调整 include 位置，不改动无关代码。
- M2：运行 PowerShell 语法不需要；配置并定向构建 Runtime、Editor、项目 Host 与测试目标。
- M3：确认没有头文件包含 `DSMEngineRuntimeApi.h`（除契约自身与直接使用版本宏的 `.cpp`），更新计划并归档。

## 验证 (Validation)

默认工作目录为仓库根目录。

- 扫描 33 个原包含路径：需要导出宏的头文件只包含 `ModuleExport.h`，其余不再包含。
- 扫描 `#pragma once` 与 `#ifndef` 之间不存在包含。
- `cmake --preset renderlab`
- `cmake --build build/cmake/renderlab --config Debug --target DSMEngineHost DSMEditorHost RenderLabModule RenderLabTools --parallel 8`
- `.\Engine\Tools\dsm.ps1 validate Projects\RenderLab\RenderLab.dsmproj`
- `git diff --check`

## 进展 (Progress)

- [x] 已读取仓库规则与验证入口。
- [x] 已确认 33 个头文件的宏使用分类和位置异常。
- [x] M0：确认 10 个头文件替换为 `ModuleExport.h`，23 个头文件删除错误依赖。
- [x] M1：完成 33 个头文件、`DSMEngine.h` 连带依赖和 `RuntimeHostSupport.cpp` 的直接包含调整。
- [x] M2：RenderLab Debug 定向构建通过，Runtime/Editor Host、RenderLabModule 和 RenderLabTools 均成功。
- [x] M3：完成静态依赖扫描、RenderLab validate 并归档。

## 意外与发现 (Surprises & Discoveries)

- 清理 `CpuTimer.h` 对 Runtime API 头的错误依赖后，`DSMEngine.h` 暴露出原本通过 `CpuTimer.h`
  间接获得 `DSM_RUNTIME_API` 定义的问题；已为 `DSMEngine.h` 补上 `ModuleExport.h` 直接依赖。

## 决策记录 (Decision Log)

- 决策：保留既有 `#pragma once` 与旧 `#ifndef` 守卫，只调整 include 位置。
  - 原因：本次只修正错误直接依赖，不顺带移除历史包含守卫。

## 结果与复盘 (Outcomes & Retrospective)

已完成清理：

- 23 个不使用导出宏和版本宏的头文件不再包含 `DSMEngineRuntimeApi.h`。
- 使用 `DSM_*_API` 的 10 个头文件改为直接包含 `ModuleExport.h`；`DSMEngine.h` 也补齐了自身直接依赖。
- `RuntimeHostSupport.cpp` 直接包含其使用的 `DSM_RUNTIME_API_MAJOR` 定义头。
- 头文件中不再引用 `DSMEngineRuntimeApi.h`，`#pragma once` 与该头文件的旧 `#ifndef`
  守卫之间也不再有导出头包含。

验证结果（默认目录 `E:\Code\DSMEngine`）：

- `cmake --preset renderlab` 通过。
- `cmake --build build/cmake/renderlab --config Debug --target DSMEngineHost DSMEditorHost RenderLabModule RenderLabTools --parallel 8` 通过。
- `.\Engine\Tools\dsm.ps1 validate Projects\RenderLab\RenderLab.dsmproj` 通过。
- 26 个 Runtime 公共/私有头文件中使用 `DSM_*_API` 的文件均直接包含 `ModuleExport.h`；
  头文件对 `DSMEngineRuntimeApi.h` 的引用数为 0。

剩余风险：本次未重复执行 Release/Capture 全矩阵；Debug Runtime/Editor/项目与 Host 链路已覆盖本次头文件影响。

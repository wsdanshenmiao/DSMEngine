# 统一使用 CMake 构建 DSMEngine

## 恢复摘要 (Resume)

状态：completed | 最后更新：2026-12-21
当前里程碑：C5 完整验证与归档
下一步：无（计划已完成并归档）
阻塞与待确认：无
最近一次有效验证：`engine-debug`、`renderlab-debug`、`renderlab-capture-debug` 构建通过；7 个测试 EXE、3 个 Host 验证、2 个插件验证、SDK 样例与 `dumpbin` 边界检查全部通过（2026-12-21）
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、`Docs/Verification.md`、`Engine/CMakeLists.txt`、`Engine/BuildSystem/DSMEngineTargets.cmake`、`Engine/Tools/StageRuntimeClosure.ps1`

## 摘要 (Summary)

把仓库从 Xmake/CMake 双构建收敛为 CMake-only。每个 Engine 模块在自己的目录用
`CMakeLists.txt` 声明源码、依赖、include、define 和外部系统；CMake 目标图成为唯一事实来源。
`.dsmproj` 与插件源码 manifest 继续描述项目，由 CMake 在配置阶段直接生成项目模块、插件、
Tools 和 Tests 目标。

完成后：

- 仓库不再包含项目级 Xmake 构建入口、Xmake 适配器或生成 Lua 文件。
- 不再维护中央 `Modules.json`；模块构建信息回到各自模块目录。
- CMake 生成模块图元数据供 staging 与校验使用，但该文件位于构建目录，不是源码真源。
- CMake Presets、`Engine/Tools/dsm.ps1`、验证脚本、CI 和文档只使用 CMake。

不在范围内：

- 不修改运行时模块职责、公共 ABI、插件协议和项目模块行为。
- 不实现 M8 热重载，也不引入正式发布打包。
- 不修改 `Engine/Source/ThirdParty/imgui` 的既有 dirty 内容或 vendor 源码；该子模块随目录迁移保留原有未提交修改。

## 背景 (Context)

当前构建由 Xmake 与 CMake 各自实现一遍，并通过 `Engine/BuildSystem/Modules.json`、
`generated_modules.lua`、`generated_projects.lua` 和多个适配脚本同步。重复实现已经导致
CMake 与 Xmake 的外部库、生成流程和故障模式出现差异，也增加了理解成本。

现状关键文件：

- `Engine/CMakeLists.txt`：集中创建全部 Runtime/Editor/Host target。
- `Engine/BuildSystem/Root.cmake`：全局配置、模块图收口与 staging 辅助。
- `Engine/BuildSystem/DSMProjects.cmake`：扫描 `.dsmproj` 与插件 manifest 创建项目 target。
- `Engine/BuildSystem/Modules.json`：集中保存全部 Engine 模块信息。
- `Engine/BuildSystem/xmake/` 与仓库根 `xmake.lua`：待退役的 Xmake 适配层。

## 实施计划 (Implementation Plan)

### C0：基线冻结与依赖固定

- 确认现有 CMake `renderlab`/`renderlab-capture`、Host、插件和 SDK 行为作为迁移基线。
- 让本地 DXC 1.8.2405 kit 可从 `-DDSM_DXC_KIT_DIR` 或 `build/dependencies/dxc-1.8.2405`
  解析，不再依赖 Xmake 包缓存。
- 新增 `Engine/Tools/InstallDxc.ps1`，为干净环境提供确定性下载和 SHA-256 校验入口。

完成标准：不调用 Xmake 即可配置现有 CMake 工程。

### C1：每模块 CMake 声明与目标图

- 新增 `Engine/BuildSystem/DSMEngineTargets.cmake`：
  - `dsm_add_engine_module()` 创建 OBJECT/STATIC 模块 target、传播依赖和公共设置。
  - 记录模块 ID、类型、role、依赖、外部系统和输出名到 CMake 全局属性。
  - 校验重复模块、未知 target、非法产品静态依赖和循环依赖。
  - 在 `${CMAKE_BINARY_DIR}/generated/dsm_modules.json` 生成部署/staging 使用的元数据。
- 为十个 Runtime 模块和 `DSMEngineRuntime`、`DSMImGui`、`DSMEditor`、两个 Host 添加本地
  `CMakeLists.txt`。
- 目录名不使用 `DSM` 前缀；每个模块目录同时拥有实际源码和 `CMakeLists.txt`。
  目标包括 `Runtime/Math`、`Core`、`Platform`、`Graphics`、`RenderCore`、`Assets`、
  `Scene`、`Render`、`Project`、`EngineRuntime`、`Facade`、`Launch`，以及
  `Editor/CMakeLists.txt`、`Editor/ImGui` 和 `Editor/Launch`。
- 第三方依赖整体迁入 `Engine/Source/ThirdParty/`，同步 `.gitmodules`、submodule gitfile 路径、CMake 引用、忽略规则与文档。
- `Engine/CMakeLists.txt` 只负责按依赖顺序 `add_subdirectory()` 和调用模块图收口函数。
- 删除 `Engine/BuildSystem/Modules.json` 与 `DSMModules.cmake`。

完成标准：每个 Engine 模块目录拥有自己的目标声明；`StageRuntimeClosure.ps1` 使用构建目录中
生成的 `dsm_modules.json`，不再读取源码中央清单。

### C2：项目、插件、测试与 staging 迁移

- 更新 `DSMProjects.cmake`，通过 CMake target 属性校验 `testedModules` 和访问 include。
- 更新 `Engine/Tests/CMakeLists.txt` 注册测试 target 并继续调用统一 closure staging。
- `dsm_stage_target_closure()` 显式传入 CMake 生成的模块元数据文件。
- 验证 `.dsmproj`、Engine/项目插件 manifest 仍可生成相同 DLL、manifest 与输出目录。

完成标准：CMake 可独立生成并构建 Host、项目模块、插件、工具和测试。

### C3：退役 Xmake 与工具入口收敛

- 删除根 `xmake.lua`、`Engine/xmake.lua`、`Engine/Source/ThirdParty/xmake.lua`、
  `Engine/Tests/xmake.lua`、`Engine/BuildSystem/xmake/` 及 Xmake 数据生成脚本。
- `Engine/Tools/dsm.ps1` 移除 `-BuildSystem`，`build` 固定调用 CMake。
- `Engine/Tools/Verify.ps1` 移除 Xmake gate，增加/保留 CMake 与项目验证 gate。
- `VerifyModuleGraph.ps1` 改为校验项目/插件声明，并可校验 CMake 生成的模块图 JSON。
- 更新 `CMakePresets.json` 与 `.gitignore` 中仅服务 Xmake 的入口。

完成标准：仓库文本中不再存在作为当前构建入口的 Xmake 命令或文件。

### C4：CI、规则和文档同步

- 更新 `AGENTS.md`、`README.md`、`Docs/Verification.md`、`Docs/Guides/VerificationWorkflows.md`。
- 更新 `Docs/Knowledge/DynamicLinking.md`、`RenderDocCapture.md`、`Engine/Tools/README.md` 和三份架构契约。
- 更新 GitHub Actions：Windows CI 安装固定 DXC kit，使用 CMake 配置、构建和测试。
- 在 `Docs/ExecPlans/Completed/2026-12-20-PluginReadyEngineArchitecture.md` 记录后续构建系统决策指向本计划。

完成标准：文档、脚本与 CI 只指导 CMake 构建。

### C5：完整验证与归档

- 清理生成目录后，用 VS 18 内置 CMake 配置并构建：
  - `engine-debug`
  - `renderlab-debug`
  - `renderlab-capture-debug`
  - `PluginContractTests`
  - `DSMSamplePlugin`
- 运行全部 Engine 单元、契约和 GPU 测试。
- 运行 RenderLab Runtime/Editor Host 验证、RenderLabTools/SamplePlugin 验证和 SDK 独立样例验证。
- 用 `dumpbin` 复核 Runtime/Editor/Host/项目模块/插件依赖与导出。
- 检查 `Projects/*/Binaries` 无项目 EXE 和旧运行库残留。
- 执行 `git diff --check`、JSON/PowerShell 语法检查和旧 Xmake 引用扫描。
- 更新本计划验证证据并归档到 `Docs/ExecPlans/Completed/`。

完成标准：所有验证退出码为 0，或对无法执行的检查记录明确原因和剩余风险。

## 验证 (Validation)

默认工作目录：仓库根目录。

CMake 使用 VS 18 自带版本：

```powershell
$cmake = 'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
& $cmake --preset engine
& $cmake --build --preset engine-debug
& $cmake --preset renderlab
& $cmake --build --preset renderlab-debug
& $cmake --preset renderlab-capture
& $cmake --build --preset renderlab-capture-debug
```

行为验证：

```powershell
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --validate-runtime
.\Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json
.\Engine\Binaries\Debug-Capture\DSMEngine.exe --no-streamline --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug-Capture\RenderLab.runtime.json --validate-runtime
```

测试与边界：

- `VirtualFileSystemTests`、`SceneBoundsTests`、`RenderGraphCompilerTests`、`PluginContractTests`
- `ShaderCacheTests`、`RenderGraphTests`、`TemporalAATests`
- `Engine\Tools\StageSdk.ps1`、`Engine\Tools\VerifySdkSample.ps1`
- `dumpbin /dependents` 与 `/exports`
- `git diff --check`

## 进展 (Progress)

- [x] 已读取 `AGENTS.md`、`PLANS.md` 与 `Docs/Verification.md`。
- [x] 已冻结 CMake-only 目标与不在范围内事项。
- [x] C0：CMake 独立 DXC 解析与安装入口。
- [x] C1：每模块 CMake 声明、CMake 模块图生成、删除中央清单与空壳目录。
- [x] C2：项目/插件/测试/staging 迁移；测试 target 注册到 CMake 模块图。
- [x] C3：退役 Xmake 与工具入口；删除根、Engine、ThirdParty、Tests 的 `xmake.lua`、Xmake 适配目录、中央清单和生成脚本。
- [x] C4：CI、AGENTS、README、验证与架构文档同步为 CMake-only；项目/编辑器 Skills 中的 Xmake 项已移除。
- [x] C5：完整验证与归档。

## 意外与发现 (Surprises & Discoveries)

- 现有 CMake 虽可直接解析 `Modules.json`，但集中清单仍把模块职责从模块目录抽走；用户期望的长期形态是模块本地构建声明。
- `generated_projects.lua` 的职责不是生成项目 EXE，而是为 Xmake 展开项目 DLL、插件、Tools 和 Tests；切换到 CMake 后由 CMake 直接扫描 `.dsmproj` 即可删除。
- Xmake 使用内置包缓存提供 DXC；CMake-only 后必须切断该隐式依赖，改用显式 kit 目录或校验下载。
- 让每个逻辑模块拥有本地 CMake 声明时，初版曾创建只有 `CMakeLists.txt` 的 `DSMRenderCore`、`DSMAssets`、`DSMScene`、`DSMRender`、`DSMEngineRuntime` 空壳目录。用户指出后已把真实源码移动到对应目录，并去掉目录名中的 `DSM` 前缀。
- `DSMGraphics` 若把源码目录自身加入私有 include，会遮蔽 Windows SDK `<d3d12.h>`；已移除该私有 include，仅保留 `Engine/Source` 公共根。
- 仓库原有第三方依赖位于 `Engine/ThirdParty/`。用户确认迁入 `Engine/Source/ThirdParty/`；8 个 submodule 通过 `git mv` 迁移，`imgui` 中已有的 `backends/imgui_impl_dx12.cpp` 未提交修改保持不变。
- 仅使用 CMake 后，`Engine/BuildSystem/cmake/` 子目录也没有保留价值；`Root.cmake`、`DSMEngineTargets.cmake` 和 `DSMProjects.cmake` 已直接移到 `Engine/BuildSystem/`。

## 决策记录 (Decision Log)

- 决策：项目最终只保留 CMake，不保留 Xmake 兼容入口。
  - 原因：双构建重复维护同一目标图，且没有外部兼容要求；CMake 的 IDE、CI、调试和未来跨平台支持更适合引擎长期发展。
- 决策：每个 Engine 模块目录拥有自己的 `CMakeLists.txt`，只调用公共 `dsm_add_engine_module()`/target helper。
  - 原因：兼顾模块本地所有权与统一规则，避免每个模块重复处理工具链、导出和 staging 细节。
- 决策：项目目录继续不保存 CMake/Xmake 构建文件，`.dsmproj` 与插件 manifest 由 `DSMProjects.cmake` 直接消费。
  - 原因：Engine 与项目独立；项目只声明逻辑目标和归属，具体构建由 Engine 工具链实现。
- 决策：CMake 生成的 `dsm_modules.json` 放在构建目录，仅作为 staging 元数据，不作为源码清单。
  - 原因：CMake target 图才是单一事实来源；生成 JSON 只用于构建后脚本读取。
- 决策：源码目录名不带 `DSM` 前缀，目标名、DLL 名和公共 ABI 保留 `DSM` 前缀。
  - 原因：目录只需表达职责；避免出现“为了放 CMakeLists 而新建空壳模块目录”，同时保持目标图可识别。
- 决策：第三方依赖存放在 `Engine/Source/ThirdParty/`。
  - 原因：用户希望采用 UE 风格的统一源码根；所有编译输入集中在 `Engine/Source/` 下，第三方仍通过独立 CMake 目标隔离。
- 决策：CMake 公共构建脚本直接位于 `Engine/BuildSystem/`，不再保留 `cmake/` 子目录。
  - 原因：仓库已经只有一种构建系统，目录层级应表达真实职责而不是重复工具名。
- 决策：DXC 固定为 1.8.2405，通过 `DSM_DXC_KIT_DIR`、生成依赖目录或 `InstallDxc.ps1` 获取，不再读取 Xmake 包缓存。
  - 原因：统一构建后不能再隐式依赖被退役工具链的缓存布局。

## 结果与复盘 (Outcomes & Retrospective)

已于 2026-12-21 完成：

- 仓库已收敛为 CMake-only。根目录、`Engine/`、`Engine/Source/ThirdParty/`、`Engine/Tests/` 的 Xmake 入口，Xmake 适配目录、生成 Lua、中央 `Modules.json` 与数据生成脚本均已删除；有效源码、脚本、CI 和文档中不再存在 Xmake 构建入口。
- Engine 模块直接位于不带 `DSM` 前缀的源码目录并各自持有 `CMakeLists.txt`：`Runtime/{Math,Core,Platform,Graphics,RenderCore,Assets,Scene,Render,Project,EngineRuntime,Facade,Launch}` 与 `Editor/{CMakeLists.txt,ImGui,Launch}`。真实源码已迁入对应模块，不再存在 CMake 空壳目录。
- 第三方依赖整体位于 `Engine/Source/ThirdParty/`；`.gitmodules` 和 8 个 submodule 路径已迁移，保留原提交和 `imgui` 既有未提交修改。公共 CMake 模块直接位于 `Engine/BuildSystem/`。
- CMake target 图是唯一事实源，配置期生成 `build/cmake/<preset>/generated/dsm_modules.json`；项目目标继续由 `.dsmproj` 和插件源码 manifest 直接生成。

验证证据：

- VS 18 内置 CMake：`engine-debug`、`renderlab-debug`、`renderlab-capture-debug` 全部退出 0；`renderlab-capture` 是在最终目录布局下从空构建目录完成的全量构建。
- 测试：`VirtualFileSystemTests`、`SceneBoundsTests`、`ShaderCacheTests`、`RenderGraphCompilerTests`、`RenderGraphTests`、`TemporalAATests`、`PluginContractTests` 全部退出 0。
- Host：RenderLab Runtime Host `--validate-runtime`、EditorHost `--headless --validate-project`、Capture Runtime Host `--validate-runtime` 全部退出 0，加载 484 个对象与 Sponza100Lights 场景。
- 插件与 SDK：RenderLabTools、SamplePlugin 插件验证退出 0；`StageSdk.ps1` 与 `VerifySdkSample.ps1` 通过，样例不依赖 Runtime/Editor/ImGui。
- 边界：`dumpbin` 检查通过。Runtime Debug 导出 641 个显式符号且无 Assimp/pugixml/stb；Capture Runtime 不依赖 Streamline；Editor 导出 11 个符号；RenderLabModule 与两个插件各仅导出 1 个固定 C 入口；Runtime Host 不依赖 Editor/ImGui；项目输出目录无 EXE。
- 工具与仓库：`VerifyModuleGraph.ps1` 有效图和循环依赖反例检查通过；`Verify.ps1`、`dsm.ps1`、`TestVerify.ps1`、`TestRepositoryHygiene.ps1` 通过；PowerShell 语法、JSON 解析、`git diff --check`、`git diff --cached --check` 和新文件空白检查通过；旧 Xmake/中央清单引用扫描无命中。

剩余限制：当前仍只支持 Windows/MSVC。后续兼容性修复已将默认 preset 调整为 `Visual Studio 17 2022` + MSVC 14.44，并使用普通 PATH 中的 CMake 重新完成 `renderlab-capture-debug` 全量构建；GitHub Actions 继续使用同一 generator。

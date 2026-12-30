# 清理 Editor 内部访问并删除测试体系

状态：completed | 最后更新：2026-12-25
当前里程碑：M3 验证与归档
下一步：无；后续构建由用户按需启动
阻塞与待确认：最终 Scene 句柄引用计数调整后，按用户要求停止剩余 Release/Capture 重编译
最近一次有效验证：Engine Debug/Release、最终 RenderLab Debug 构建通过；Debug Runtime/Editor 场景加载验证退出 0；完整 Debug/Release/Capture 矩阵及运行验证在此之前已全部通过
本轮需要先读的文件：AGENTS.md、PLANS.md、Docs/Verification.md、Engine/BuildSystem/DSMEngineTargets.cmake、Engine/BuildSystem/Root.cmake、Engine/BuildSystem/DSMProjects.cmake、.github/workflows/ci.yml

## 摘要 (Summary)

本计划解决三个已确认的问题：

1. 删除 `DSMEngineEditorInternalAccess`，清除 Engine 模块之间的 `Private/` include 依赖；Editor、Host、Project、Render、Assets 和 EngineRuntime 只通过所属模块的 `Public/` 接口协作。
2. 删除 `Engine/Tests/` 全部测试代码，以及 CMake、schema、脚本、CI 和文档中的测试目标与测试校验逻辑。
3. 在收尾阶段补跑 Debug/Release 与 Capture 构建矩阵，并记录真实命令、退出码和日志路径。

本计划不实现 M8 的模块热重载，不改变项目/插件 ABI，不修改 `Engine/Source/ThirdParty/` 中的 vendor 源码。

## 背景 (Context)

- `Engine/BuildSystem/DSMEngineTargets.cmake` 定义了一个 `DSMEngineEditorInternalAccess` INTERFACE 目标，向 Editor、EditorHost 和测试一次性暴露多个 Runtime 模块的 Public/Private include 路径及第三方头文件。
- `Assets`、`RenderCore`、`Render`、`Project` 和 `EngineRuntime` 当前还通过 `PRIVATE_INCLUDES` 直接包含其他 Runtime 模块的 `Private/`。
- `Engine/Tests/` 保存旧单元、契约、fixture 与外部项目验证脚本；`DSMProjects.cmake`、`dsmproj.schema.json`、`VerifyModuleGraph.ps1` 和 CI 仍包含项目测试支持。
- `Docs/Verification.md` 要求构建与验证保留日志，验证失败时优先读取 `status.raw.json`。
- `Engine/Source/ThirdParty/imgui` 存在无关的既有 dirty 状态，不触碰 vendor 内容。

## 实施计划 (Implementation Plan)

### M0：公开契约与依赖边界

- 将 Engine host、Editor 运行时桥接和插件管理器头文件移到 `Engine/Source/Runtime/EngineRuntime/Public/`。
- 在 Scene 模块 Public 层提供：
  - 场景创建、激活、复制、更新和 GUI 分发；
  - 场景文件路径与脏状态访问；
  - 按组件类型遍历对象；
  - 基于公开 `GameObject`/组件句柄的场景空间 BVH；
  - MeshRenderer 的网格/模型/材质资源访问。
- 将 HRESULT 文本格式化移到 Platform 模块 Public API。
- 在 Graphics 模块 Public API 中提供 DDS 纹理加载和 RHI 描述符/交换链格式辅助方法；D3D12 头文件仍只存在于 Graphics Private。
- 将 Scene 序列化改为只依赖 Scene 公开句柄和组件公开接口；`DSMProject` 不再包含 Scene Private。
- 修改 Render 的渲染资源、阴影和 Pass，使其只消费公开的场景/组件句柄。
- 删除 `DSMEngineEditorInternalAccess`，移除所有跨模块 `Private/` include 声明。

完成标准：

- 全仓源码与 CMake 中不再出现 `DSMEngineEditorInternalAccess`。
- 非测试模块的 CMake 不再把其他 Engine 模块的 `Private/` 目录加入 include 路径。
- Editor 与 EditorHost 编译时只依赖各模块 `Public/` 接口。

### M1：删除测试代码与测试构建支持

- 删除 `Engine/Tests/` 整个目录及其全部单元、契约、fixture、工具脚本和外部项目脚本。
- 删除 `DSM_BUILD_VALIDATION` 选项、`Engine/Tests` 子目录入口、`DSMProjectTests` 聚合目标和 `build.tests`/`testedModules` 构建逻辑。
- 从项目描述与 schema 删除 `build.tests` 和 `testedModules`。
- 更新 `VerifyModuleGraph.ps1`、CI 和工具文档，只保留模块、项目、插件、SDK 样例与构建校验。

完成标准：

- 仓库源码和可执行配置中不再出现 `Engine/Tests/`、测试 target、`DSM_BUILD_VALIDATION`、`build.tests`、`testedModules` 或 CTest 入口。
- 正常配置只生成 Engine、Editor、项目模块、项目插件和项目 Tools。

### M2：文档与工具收口

- 同步 `AGENTS.md`、`Docs/Verification.md`、`Docs/Guides/VerificationWorkflows.md`、`Engine/Tools/README.md`、架构说明和根 README 中的构建/验证命令。
- 删除本轮产生的过时引用和无效开关描述。
- 检查所有修改文件的行尾空白和文档路径。

完成标准：

- 文档中的普通构建与验证构建命令可直接执行。
- 不再把测试描述为普通构建的默认部分。

### M3：完整验证矩阵

从仓库根目录执行并保存日志：

- Engine Debug/Release 与 RenderLab Debug/Release；
- RenderLab Capture Debug/Release；
- `dsm.ps1 check/build/validate`；
- SDK 示例与模块图校验；
- `git diff --check`。

完成标准：

- 每项命令记录实际退出码、日志路径和首个可操作错误（如有）。
- Release/Capture 的真实结果写入本计划；未执行或失败项明确说明。

## 验证 (Validation)

默认工作目录：仓库根目录。

计划使用的核心命令：

```powershell
cmake --preset engine
cmake --build --preset engine-debug
cmake --build --preset engine-release

cmake --preset renderlab
cmake --build --preset renderlab-debug
cmake --build --preset renderlab-release

cmake --preset renderlab-capture
cmake --build --preset renderlab-capture-debug
cmake --build --preset renderlab-capture-release

.\Engine\Tools\dsm.ps1 check Projects\RenderLab\RenderLab.dsmproj
.\Engine\Tools\dsm.ps1 build Projects\RenderLab\RenderLab.dsmproj
.\Engine\Tools\dsm.ps1 validate Projects\RenderLab\RenderLab.dsmproj
.\Engine\Tools\StageSdk.ps1 -Configuration Debug
.\Engine\Tools\VerifySdkSample.ps1 -Configuration Debug
```

构建与运行输出重定向到 `.tmp/verification/` 下的任务目录；只向对话保留退出码、摘要和日志路径。

## 进展 (Progress)

- 2026-12-25：完成依赖盘点并创建本计划；尚未开始修改。
- 已确认 `DSMEngineEditorInternalAccess` 使用点为 Editor、EditorHost、Engine 单元测试和 ImGuiInputTests。
- 已确认 `DSM_BUILD_VALIDATION` 当前默认开启，测试尚未接入 CTest。
- 2026-12-25：用户追加要求删除全部测试代码与相关 CMake；原 CTest 隔离方案取消。
- 2026-12-25：已删除 `Engine/Tests/`，并移除 `DSM_BUILD_VALIDATION`、`DSMProjectTests`、`build.tests`/`testedModules` 的当前构建逻辑。
- 2026-12-25：完成 EngineRuntime/Scene/Project/Render/Graphics 的 Public 边界替换；Editor、Host、Project、Render、Assets、RenderCore 不再包含其他 Runtime 模块的 `Private/`。
- 2026-12-25：Scene 场景注册改为显式句柄引用计数，最后一个 `Scene` 句柄释放时销毁内部场景；Engine 关闭时在渲染器释放前清空场景注册表。
- 2026-12-25：更新 CI、schema、模块图脚本、AGENTS、README、Verification、ModuleGraph、ProjectModuleContract 与 DynamicLinking 文档，移除当前测试入口。

## 意外与发现 (Surprises & Discoveries)

- `Project` 的场景序列化和 `Render` 的阴影/资源更新直接依赖 Scene 的多组实现头文件，仅把 include 路径删掉无法保持功能，需要公开场景遍历、状态和组件资源接口。
- `RendererDX12` 只通过 Graphics 私有头的少量描述符和格式转换功能访问 D3D12，适合由 `IDevice` 的公开方法承接，而不必公开 D3D12 实现头。
- `DSM_MODULE_PUBLIC_INCLUDES` 原属性只记录额外路径，没有包含模块自身 `Public/`；现已补全。
- Scene 句柄最初只由注册表持有强引用，验证时发现进程退出会晚于 GPU 设备释放场景资源；现已改为句柄引用计数并在 Engine 关闭前显式清空。
- 带 Streamline 的 Runtime 进程会留下继承的输出句柄，导致某些外层重定向等待；运行验证使用直接进程调用或 `--no-streamline`，不影响功能结果。

## 决策记录 (Decision Log)

- 不使用“把 `SceneImpl`、`LightImpl` 等实现头移到 Public”的方式规避编译错误；真正共享的能力以公开句柄和窄接口表达。
- 不新增外部 SDK 可见的 Internal 目录；保持既有 Public/Private 约定。
- D3D12 类型继续留在 Graphics Private，Render/Assets 通过 Graphics Public 与通用 RHI 接口调用。
- 场景 BVH 归属 Scene 模块，但只保存公开 `GameObject` 句柄；Render 读取公开场景资源。
- 按用户最新要求删除测试体系，不再保留测试 target 例外；所有非静态产品 target 均不得直接依赖内部静态模块。
- Scene 公开句柄不可平凡复制；复制/移动通过导出的引用计数函数维护内部场景生命周期，避免全局强引用造成泄露和退出顺序错误。
- 删除测试后不保留 `DSM_BUILD_VALIDATION`、`DSMProjectTests`、`build.tests` 或 `testedModules` 兼容分支。

## 结果与复盘 (Outcomes & Retrospective)

已完成。

实际验证结果：

- 配置：`engine`、`renderlab`、`renderlab-capture`、`project` 全部退出 0。
- 构建：在最终句柄引用计数调整前，`engine-debug`、`engine-release`、`renderlab-debug`、`renderlab-release`、`renderlab-capture-debug`、`renderlab-capture-release` 全部退出 0；调整后重新通过 `engine-debug`、`engine-release` 与 `renderlab-debug`。
- 运行：Debug/Release/Capture 的 Runtime `--validate-runtime` 与 EditorHost `--headless --validate-project` 全部退出 0，项目对象数 484；最终引用计数调整后再次通过 Debug Runtime/Editor、RenderLab Debug 和 Engine Release 构建。
- 项目入口：`dsm.ps1 check`、`dsm.ps1 build` 与 `dsm.ps1 validate` 通过；`VerifyModuleGraph.ps1` 通过（15 个 Engine 模块、1 个项目、2 个插件）。
- SDK：`StageSdk.ps1 -Configuration Debug` 与 `VerifySdkSample.ps1 -Configuration Debug` 通过。
- 日志：`.tmp/verification/editor-access-matrix/`、`.tmp/verification/editor-access-final/`、`.tmp/verification/editor-access-debug/`。

剩余风险：最终 Scene 引用计数修改后，RenderLab Release 与 Capture 配置没有按用户要求重新编译；但这些配置在功能等价的边界改造后已完整通过一次，且最终修改已通过 Engine Release 编译和 RenderLab Debug 运行验证。

# DSMEngine 动态链接工程改造

- 状态：completed
- 创建日期：2026-12-11
- 目标仓库：`E:\Code\DSMEngine`

## 摘要 (Summary)

本计划将 DSMEngine 中适合跨项目复用、且需要共享进程级状态的组件改为 Windows DLL，同时保留不应机械动态化的第三方组件。改造覆盖 Xmake 与 CMake、MSVC 导出/导入、运行库和 PDB staging、RenderLab 默认及无 Streamline 捕获构建，并在完成后记录动态链接决策与剩余限制。

用户可见结果是：RenderLab 可执行文件启动时从自身的 `Binaries/<配置>` 目录加载同一套引擎、编辑器、第三方兼容层、DXC 和可选 Streamline DLL，不再依赖当前工作目录或构建树中的偶然搜索路径。

明确不在范围内：

- 不修改 `Engine/ThirdParty/` 下 vendor 源码，除非编译宏或构建目标配置可在仓库自有脚本中完成。
- 不把纯头文件库、模板库或 ABI 不稳定且没有共享状态需求的小型 vendor 强制改为 DLL。
- 不改变 RenderLab Capture 使用原生 D3D12、且不链接 `sl.interposer` 的行为。
- 不把 Editor 改造成独立 Editor Host 可执行程序。

## 背景 (Context)

当前构建图：

- Xmake：`EngineThirdParty`、`DSMEngine`、`DSMEditor` 均为 static；RenderLab 直接链接 `DSMEngine` 和 `DSMEditor`。
- CMake：`EngineGLFW`、`EngineImGui`、`EngineImGuizmo`、`EngineDDSTextureLoader` 等由独立 static/interface target 表示，`DSMEngine` 和 `DSMEditor` 为 static。
- RenderLab 默认构建链接 Streamline 并输出到 `Projects/RenderLab/Binaries/<Config>`；关闭 `dsm_streamline`/`DSM_ENABLE_STREAMLINE` 时输出到 `<Config>-Capture`。
- DXC 构建使用 `dxcompiler`；Xmake 由 `directxshadercompiler` 包提供，CMake 当前从 Windows SDK staging。
- Streamline 以导入库 `sl.interposer.lib` 和一组外部 DLL 接入，不属于仓库内可重编译 target。

关键约束：

- RenderLab 和 DSMEditor 都直接使用 Dear ImGui。若把 `DSMEngine` 与 `DSMEditor` 分别改成 DLL 而继续各自静态链接 ImGui，会产生多个 `GImGui`/`ImGuiContext`，表现为 DLL 边界两侧上下文不一致。
- 大量 C++ 类、静态成员和 inline static 数据跨目标边界使用；仅设置 `SHARED` 或 `BUILD_SHARED_LIBS` 必然产生 unresolved external 或状态副本。
- Windows 默认 DLL 搜索不包含父目录或任意构建目录，RenderLab 必须与所有运行时 DLL 同目录部署。
- 当前 MSVC 运行库应统一为 `/MDd`（Debug）和 `/MD`（Release），避免跨 DLL 分配/释放不一致。

本计划使用的术语：

- 运行时 DLL：`EngineThirdParty.dll`、`DSMEngine.dll`、`DSMEditor.dll`。
- 外部动态依赖：`dxcompiler.dll`、`dxil.dll`、Streamline DLL 组。
- 静态边界：不产生独立 DLL，但仍由目标图传递 include/link 要求。
- Capture：`dsm_streamline=OFF` / `DSM_ENABLE_STREAMLINE=OFF` 的 RenderLab 原生 D3D12 构建。

## 实施计划 (Implementation Plan)

### 里程碑 1：对齐目标图和动态链接决策

- 审查 Xmake 与 CMake 的 target/kind、目标目录、依赖传递和运行库目录。
- 在 ExecPlan 决策记录中明确 `EngineThirdParty`、`DSMEngine`、`DSMEditor`、Assimp、GLFW、ImGui、ImGuizmo、DDSTextureLoader、DXC、Streamline 的边界。
- 成功标准：每个候选组件都有 shared/static/header-only/外部 DLL 的结论和理由。

### 里程碑 2：实现 Xmake 动态目标与 staging

- 将 `EngineThirdParty`、`DSMEngine`、`DSMEditor` 改为 shared，统一输出到按配置划分的引擎运行库目录。
- 为 `EngineThirdParty` 定义 GLFW/ImGui/ImGuizmo/DDS 的导出策略；纯头文件和 Assimp 继续保持静态边界。
- 为 `DSMEngine`、`DSMEditor` 增加自动导出 C++ 符号和必要的数据导入/导出宏。
- 增加统一 runtime staging，将三个运行时 DLL、PDB、DXC DLL、可选 Streamline DLL 复制到每个依赖其运行的可执行目标目录。
- 成功标准：`xmake build RenderLab` 和 Capture 配置均可完成编译、链接，并生成相邻的完整 DLL 集合。

### 里程碑 3：实现 CMake 对等目标

- 以相同名称和运行库配置实现 shared `EngineThirdParty`、`DSMEngine`、`DSMEditor`。
- 使用 MSVC 自动导出和必要显式导出处理数据符号。
- 统一 `ARCHIVE_OUTPUT_DIRECTORY`、`RUNTIME_OUTPUT_DIRECTORY`、`PDB_OUTPUT_DIRECTORY`。
- 增加 CMake runtime staging helper，保证 RenderLab、测试和验证可执行目标拥有相同 DLL/PDB 布局。
- 增加 Capture preset；保留默认 RenderLab 的 Streamline/DLSS。
- 成功标准：CMake 默认与 Capture 配置均可配置、构建并生成可启动的 RenderLab。

### 里程碑 4：修复 ABI 与进程级状态

- 为直接跨 DLL 使用的引擎静态状态增加 `dllimport`/`dllexport`。
- 消除 `Project` 等 header-only singleton 在 EXE 与 Editor DLL 中产生多个实例的风险。
- 校验 ImGui context、allocator 和 ImGuizmo 只存在于 `EngineThirdParty.dll`。
- 成功标准：链接无 unresolved external；RenderLab 启动并完成现有 runtime validation，不出现重复 ImGui 上下文或项目单例分裂。

### 里程碑 5：验证、记录和归档

- 执行 Xmake 默认、Xmake Capture、CMake 默认、CMake Capture 的配置/构建矩阵。
- 运行 RenderLab 启动检查和相关运行库依赖检查。
- 将关键命令、时间、结果、产物路径和失败排查记录到本计划。
- 更新动态链接决策、剩余限制和必要技术债；完成后将计划移动到 `Docs/ExecPlans/Completed/`。

## 验证 (Validation)

默认工作目录均为 `E:\Code\DSMEngine`。验证输出放在 `build/verification/dynamic-linkage/`，不覆盖用户已有场景和资源。

验证矩阵：

1. Xmake 默认构建
   - `xmake f -m debug --dsm_streamline=y`
   - `xmake build RenderLab`
   - 检查 `Projects/RenderLab/Binaries/Debug` 中存在 `DSMEngine.dll`、`DSMEditor.dll`、`EngineThirdParty.dll`、`dxcompiler.dll`、`dxil.dll` 和 Streamline DLL。
2. Xmake Capture 构建
   - `xmake f -m debug --dsm_streamline=n`
   - `xmake build RenderLab`
   - 检查 `Projects/RenderLab/Binaries/Debug-Capture` 中存在运行时 DLL，且不存在 `sl.interposer.dll` 链接依赖。
3. CMake 默认构建
   - `cmake --preset renderlab`
   - `cmake --build --preset renderlab-debug`
   - 检查 Debug 输出目录中的 DLL/PDB 集合。
4. CMake Capture 构建
   - `cmake --preset renderlab-capture`
   - `cmake --build --preset renderlab-capture-debug`
   - 检查 `Debug-Capture` 输出，不链接 `sl.interposer`。
5. 运行验证
   - `xmake run RenderLab --validate-runtime --project Projects/RenderLab/RenderLab.dsmproj`
   - 通过 `dumpbin /dependents` 或等价工具检查 RenderLab、DSMEngine、DSMEditor、EngineThirdParty 的 DLL 依赖。
   - 记录启动目录、窗口标题、`Saved/imgui.ini` 和项目日志检查结果。
6. 文档与差异检查
   - `git diff --check`
   - 检查目标名称、输出目录、DLL staging 列表在 Xmake/CMake 中一致。

执行结果（2026-12-11）：

- Xmake 默认配置 `dsm_streamline=y`：`xmake` 全量构建通过，包含 DSMEngine、DSMEditor、RenderLab、RayTracing、GaussianSplatting 和全部测试目标。
- Xmake Capture 配置 `dsm_streamline=n`：`xmake build RenderLab` 通过。
- CMake 默认配置：`renderlab` + `renderlab-debug` 通过，CMake Debug 全目标构建也通过。
- CMake Capture 配置：`renderlab-capture` + `renderlab-capture-debug` 通过。
- Xmake 与 CMake 的默认 RenderLab runtime validation 均通过；Streamline 2.14.16 初始化并加载 DLSS Feature。
- Xmake 与 CMake 的 Capture RenderLab runtime validation 均通过；未加载 Streamline。
- `dumpbin /dependents`：
  - 默认 `DSMEngine.dll` 依赖 `sl.interposer.dll`、`dxcompiler.dll`、`EngineThirdParty.dll`。
  - Capture `DSMEngine.dll` 不依赖 `sl.interposer.dll`。
  - RenderLab 默认/Capture 均依赖 `DSMEngine.dll`、`DSMEditor.dll`、`EngineThirdParty.dll`。
- `xmake run VirtualFileSystemTests` 通过，验证 staging 后的 DLL 可由非 RenderLab 测试目标加载。
- `git diff --check` 退出码为 0；仅有 Git 对工作区既有 LF/CRLF 策略的提示。
- 验证摘要：`build/verification/dynamic-linkage/status.raw.json`。

失败排查优先读取：

- `build/verification/dynamic-linkage/` 下的命令日志。
- Xmake/CMake 链接器错误和 `dumpbin /dependents` 输出。
- RenderLab 启动日志和 `Projects/RenderLab/Saved/Logs/`。

## 进展 (Progress)

- [x] 已读取 `AGENTS.md`、`PLANS.md`、`Docs/Verification.md`、`Docs/Guides/VerificationWorkflows.md`。
- [x] 已盘点 Xmake 与 CMake 当前静态目标图。
- [x] 已确认 ImGui 全局上下文、singleton 和引擎静态数据是动态化的主要 ABI 风险。
- [x] 完成动态链接决策并写入决策记录。
- [x] 完成 Xmake 改造。
- [x] 完成 CMake 改造。
- [x] 完成默认与 Capture 验证。
- [x] 完成文档归档。

下一步：无。后续扩展 Editor Host 或公开 SDK 时，再收敛当前自动导出边界。

## 意外与发现 (Surprises & Discoveries)

- 当前 Xmake 配置处于 `dsm_streamline=n`，因此 `xmake show -t RenderLab` 显示输出为 `Debug-Capture`；后续验证必须显式恢复默认 Streamline 配置，不能把 Capture 成功误当成默认构建成功。
- 当前工作区已有大量未提交改动，且构建文件本身已被修改。实施时必须以当前工作树为基线，只做必要增量，不回退既有 Streamline/Capture 逻辑。
- Dear ImGui 官方 `imconfig.h` 明确提示 DLL 边界不共享堆和全局变量。仅动态化引擎层不够，必须让所有 ImGui 调用共享同一个实现 DLL。
- Xmake 的 `utils.symbols.export_all` 可通过 `export_classes = true` 导出 C++ 符号；CMake 的 `WINDOWS_EXPORT_ALL_SYMBOLS` 仍需对数据符号补显式导入/导出。
- `Project` 的 `Singleton<T>::GetInstance()` 是 header-only 实现，跨 EXE/DLL 会产生多个本地 static 实例，必须改为 DLL 内唯一的导出入口。
- MSVC 对含 `std::unique_ptr`/引用成员且不可复制的类直接使用类级 `dllimport` 会触发隐式拷贝赋值实例化错误；最终改为只导出跨边界的静态数据和 singleton 入口。
- Xmake 自动导出曾从 `dumpbin` 输出中生成非法符号 `=`；增加导出过滤器后解决。
- Xmake 3.0.4 的项目脚本沙箱中，依赖多个独立 `after_build` 回调或把配置布尔值跨回调判断不可靠；最终使用单个回调并显式传入待 staging 文件表。
- CMake 的 `target_compile_definitions` 会把 `__declspec(dllexport)` 括号拆成列表；ImGui 导入/导出改用强制包含的 `DsmImguiConfig.h`。
- PATH 中的 CMake 4.1.2 不支持 `Visual Studio 18 2026`；VS 18 内置 CMake 4.3.1-msvc1 可正常使用现有 preset。
- 全量 Xmake 构建暴露了两个既有 API 漂移：`FrameContext` 视口字段和 `TransformComponent::GetLocalToWorld()`。已按当前 API 对齐验证代码和 ReSTIR 场景适配代码。

## 决策记录 (Decision Log)

- 决策：`EngineThirdParty` 改为 shared，承载 GLFW、ImGui、ImGuizmo 和 DDSTextureLoader。
  - 原因：DSMEngine 与 DSMEditor 都直接使用 ImGui/ImGuizmo，需要共享 `GImGui`、context、allocator 和 same-CRT 生命周期；集中为一个兼容 DLL 比拆成多个小型 vendor DLL 更容易部署和验证。
- 决策：Assimp 保持静态，并链接进 `DSMEngine.dll`。
  - 原因：Assimp 只由运行时模型导入层使用，`Model` 公共接口不暴露 `aiScene` 所有权；相对导入库无需新增部署项，第三方 CMake/Xmake 配置差异最小。
- 决策：entt、nlohmann/json、spdlog、stb_image 保持 header-only/interface 边界。
  - 原因：这些库主要以模板和 header-only 方式使用，动态化不会形成稳定 ABI，反而增加 DLL 数量。
- 决策：DXC 与 Streamline 继续作为外部 DLL 依赖，不改成仓库内自定义 shared target。
  - 原因：它们是 vendor 发布物，已有明确导入库和运行库集合；项目职责是正确链接、按条件启用和 staging。
- 决策：采用自动导出 C++ 符号，补显式数据 API 宏。
  - 原因：当前项目大量内部类型被 RenderLab/Editor 直接使用，逐函数手工导出会产生高遗漏风险；自动导出用于函数，进程级静态数据仍需显式 `dllimport`/`dllexport`。
- 决策：运行库按 `Debug`/`Debug-Capture`、`Release`/`Release-Capture` 分目录。
  - 原因：避免默认与 Capture 动态目标在同一 Xmake 配置或输出目录中互相覆盖，并让依赖检查具有确定性。
- 决策：每个可执行目标复制完整运行库 bundle，而不是依赖 PATH、父目录搜索或启动脚本。
  - 原因：Windows 不会默认搜索 EXE 父目录；邻近部署同时覆盖 `xmake run`、直接双击和 CMake 构建产物。
- 决策：Xmake 与 CMake 使用相同 DLL 文件名和相对 staging 契约，但允许 DXC 默认来源不同。
  - 原因：Xmake 使用版本锁定的 `directxshadercompiler` 包，CMake 默认使用 Windows SDK；可通过 `DSM_DXC_RUNTIME_DIR` 强制统一二进制。

## 结果与复盘 (Outcomes & Retrospective)

改造完成。最终边界为：

- `EngineThirdParty.dll`：GLFW、ImGui、ImGuizmo、DDSTextureLoader。
- `DSMEngine.dll`：Runtime；Assimp 静态链接，DXC 和可选 Streamline 外部动态链接。
- `DSMEditor.dll`：Editor；与 Runtime 共享 `EngineThirdParty.dll` 的 ImGui/ImGuizmo 实例。
- entt、json、spdlog、stb_image：header-only/interface。

默认与 Capture 的 Xmake/CMake 构建、RenderLab 启动、DLSS 初始化和依赖检查均通过。稳定的边界、部署目录和限制记录在 `Docs/Knowledge/DynamicLinking.md`。

剩余限制：

- 当前不是稳定公开 SDK ABI，DLL 与使用方必须由同一 MSVC/STL/编译配置构建。
- 自动导出暴露面较大，后续 Editor Host/插件阶段应收敛为 facade。
- Xmake 与 CMake 默认 DXC 版本来源不同，但 staging 文件名和目录契约一致。
- 仍无独立 Editor Host 可执行程序。

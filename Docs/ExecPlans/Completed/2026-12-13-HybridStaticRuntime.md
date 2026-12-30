# DSMEngine 混合静态运行时改造

- 状态：completed
- 创建日期：2026-12-13
- 目标仓库：`E:\Code\DSMEngine`

## 摘要 (Summary)

将当前集中的 `DSMEngine` shared target 拆成两个层次：

- `DSMEngineCore`：静态库，承载 `Engine/Source/Runtime/**` 的全部热路径实现。
- `DSMEngine`：shared facade，只提供 DLL 模块入口，完整链接 `DSMEngineCore`，并继续导出 RenderLab、Editor 和测试所需的符号。

用户可见结果：

- `RenderLab.exe`、`DSMEditor.dll` 和现有测试继续只加载一个 `DSMEngine.dll`。
- Graphics、Render、RenderGraph、具体 Pass 和 Runtime 非 inline 实现编译进静态库。
- 不会把同一份 Runtime 静态代码同时链接进多个 PE，从而避免跨模块重复实例。
- Xmake 与 VS 2026 CMake 构建保持相同边界。

明确不在本次范围：

- 不删除 `DSMEngine.dll`。
- 不把 RenderLab、RayTracing 或 GaussianSplatting 改成静态可执行文件。
- 不重写现有 RenderLab/Editor 公共头文件接口。
- 不在本次启用 LTO；静态库先建立稳定边界，LTO 和自动导出收敛另行验证。

## 背景 (Context)

当前 Xmake/CMake 都把整个 Runtime 直接编译进 shared `DSMEngine`。这保证了进程级状态唯一，但热路径和 DLL 边界没有分层。

直接把 `DSMEngine` 改成 static 不可行：

- `RenderLab.exe` 和 `DSMEditor.dll` 都直接使用 Runtime 头文件和实现。
- 两边分别链接 static Runtime 会产生独立静态状态。
- 当前 RenderLab 仍需要大量 Runtime C++ 类型，尚未收敛到窄 C++/C ABI。

因此采用混合方案：

```text
DSMEngineCore (STATIC)
    Core / Framework / Graphics / Render / RenderGraph / Passes
        |
        v
DSMEngine.dll (SHARED facade, whole-archive link)
        ^
        |
RenderLab.exe / DSMEditor.dll / tests
```

关键约束：

- `DSMEngineCore` 只允许链接进 `DSMEngine.dll`。
- `DSMEngine.dll` 必须使用 whole-archive 语义，防止未被 Facade 直接引用的 Pass 或 RTTI 对象被静态链接器丢弃。
- `DSMEngine.dll` 必须从静态库对象生成完整导出表，现有 RenderLab/Editor 不需要逐个增加 `DSMENGINE_API`。
- `EngineThirdParty`、Streamline、DXC、ImGui 和运行库 staging 行为保持不变。
- 当前工作树有大量用户和其他任务的未提交改动，必须增量修改，不回退已有内容。

## 实施计划 (Implementation Plan)

### 里程碑 1：Xmake 静态核心与 Facade

- 新增 `DSMEngineCore` static target，承载当前 `Source/Runtime/**.cpp` 和头文件。
- 保留同名 `DSMEngine` shared target，只编译一个模块入口翻译单元并链接 `DSMEngineCore`。
- 使用 `/WHOLEARCHIVE:DSMEngineCore` 保留全部静态对象。
- 从 `DSMEngineCore` 对象生成 `.def`，继续导出原有 C++ 类和显式数据符号。
- 成功标准：`xmake build RenderLab` 通过，`RenderLab.exe` 仍导入 `DSMEngine.dll`。

### 里程碑 2：CMake 对等边界

- 在 CMake 中创建 `DSMEngineCore` STATIC target。
- `DSMEngine` SHARED target只编译模块入口并链接静态核心。
- 生成等价导出定义文件，使用 `/WHOLEARCHIVE:$<TARGET_FILE:DSMEngineCore>`。
- 成功标准：VS 2026 CMake Debug 可生成 `DSMEngine.dll`、`DSMEditor.dll` 和 `RenderLab.exe`。

### 里程碑 3：运行与 ABI 验证

- 使用导入表确认 `RenderLab.exe` 不静态包含 Runtime，仍导入 `DSMEngine.dll`。
- 使用导出表确认 `DSMEngine.dll` 保留关键类、静态状态和 Render 符号。
- 运行 RenderLab 单帧 smoke，覆盖 TAA 与默认 Streamline。
- 单例、ImGui context、RenderResource 和 Editor 项目状态必须保持唯一。

### 里程碑 4：文档与归档

- 更新构建文档中对活动链接边界的描述。
- 将验证结果、剩余风险和后续 LTO/Facade 建议写入本计划。
- 完成后移动到 `Docs/ExecPlans/Completed/`。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

验证命令：

```powershell
xmake build RenderLab
& 'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build build\cmake\renderlab --config Debug --target RenderLab
```

运行验证：

```powershell
Projects\RenderLab\Binaries\Debug\RenderLab.exe --project Projects\RenderLab\RenderLab.dsmproj --smoke-frames 1 --upscaler=taa --no-streamline
Projects\RenderLab\Binaries\Debug\RenderLab.exe --project Projects\RenderLab\RenderLab.dsmproj --smoke-frames 1 --upscaler=taa
```

二进制检查：

- `llvm-readobj --coff-imports RenderLab.exe`：仍从 `DSMEngine.dll` 导入引擎符号。
- `llvm-readobj --coff-exports DSMEngine.dll`：包含 `DSMEngine`、`RenderGraph`、`Shadows`、`TaaPass` 等关键符号。
- 检查 `DSMEngine.dll` 大于仅 Facade 的规模，确认静态核心被完整链接。

产物：

- `build/verification/static-runtime/` 保存导入/导出摘要和 smoke 日志。
- `git diff --check` 检查本次触达文件。

通过标准：

- Xmake 与 CMake 构建均成功。
- 两个 smoke 命令退出码为 `0`。
- `RenderLab.exe` 不内嵌 Runtime 实现。
- 没有新增缺符号、DLL 初始化或重复单例问题。

## 进展 (Progress)

- [x] 已读取 `AGENTS.md`、`PLANS.md`、`Docs/Verification.md`。
- [x] 已确认当前 Runtime 是单一 shared target，直接静态化会污染多个 PE。
- [x] 已确定采用 `DSMEngineCore` static + `DSMEngine.dll` facade。
- [x] 完成 Xmake 改造。
- [x] 完成 CMake 改造。
- [x] 完成构建和运行验证。
- [x] 完成文档归档。

执行结果：

- `xmake build RenderLab`：通过。
- Xmake 默认配置 RenderLab smoke：退出码 `0`，Streamline/DLSS 正常加载和卸载。
- Xmake Capture 配置 RenderLab：构建通过，smoke 退出码 `0`。
- VS 2026 CMake `RenderLab` Debug：构建通过。
- `TemporalAATests`：构建和运行通过，退出码 `0`。
- `RenderGraphTests`：构建和运行通过，退出码 `0`。
- `RayTracing` 与 `GaussianSplatting`：Xmake Debug 构建通过。
- `DSMEngine.dll` 导出表包含 28875 个符号，并保留 `RenderGraph`、`TaaPass`、`Shadows` 和 `sm_GlobalContext`。
- Xmake 链接输入检查：`RenderLab` 和 `DSMEditor` 不链接 `DSMEngineCore.lib`；只有 `DSMEngine.dll` 使用 `/WHOLEARCHIVE` 链接该库。
- Capture 的 `DSMEngine.dll` 不导入 `sl.interposer.dll`；默认配置会导入。

下一步：无。LTO 和 Pipeline Facade 收敛已记录到技术债。

## 意外与发现 (Surprises & Discoveries)

- Xmake 的 `utils.symbols.export_all` 只扫描 shared target 自身对象，不扫描 static dependency 对象，因此需要为 Facade 生成静态核心导出定义。
- CMake 的 `WINDOWS_EXPORT_ALL_SYMBOLS` 同样不能直接覆盖所有外部静态库成员，Facade 需要显式生成完整 `.def`。
- 当前 RenderLab 仍在可执行文件内实例化 Forward/Deferred Pipeline 和部分 header-only Pass 代码；本次先消除 Runtime 非 inline 实现的多 PE 复制，后续应把 Pipeline 创建收回到 Engine/Editor Facade。
- Xmake 默认会继承 target dependency 的链接项；若只设置 `/WHOLEARCHIVE` 而不设置 `inherit = false`，`DSMEngineCore.lib` 会被 RenderLab、Editor 和测试再次链接。最终通过私有不可继承依赖解决。
- 静态库符号中包含伪符号 `==`，生成 `.def` 时必须过滤所有包含 `=` 的符号。
- CMake 多配置构建需要按 `$<CONFIG>` 分离 `.def` 输出，避免 Debug/Release 互相覆盖。

## 决策记录 (Decision Log)

- 决策：保留 `DSMEngine.dll`，新增 `DSMEngineCore` static，而不是直接把 `DSMEngine` 改成 static。
  - 原因：RenderLab 与 Editor 都直接消费 Runtime 类型，直接把 static 核链接给两者会产生重复运行状态。
- 决策：`DSMEngine` 通过 whole-archive 链接完整静态核心。
  - 原因：自动导出和 RTTI 需要所有对象参与最终 DLL，不能让链接器按引用裁剪 Pass 或工厂对象。
- 决策：本次不启用 LTO。
  - 原因：当前仍依赖自动导出大量 C++ 符号；LTO 与 `.def` 符号提取需要单独验证，先保证边界和运行行为。
- 决策：不改变现有 RenderLab/Editor C++ 调用面。
  - 原因：本次目标是链接拓扑，不是 Facade API 重构，避免把构建改造和业务接口改造耦合。
- 决策：`DSMEngineCore` 作为 `DSMEngine` 的不可继承私有依赖。
  - 原因：Core 只应由 Facade DLL 链接一次；下游目标只能依赖 `DSMEngine.dll`，否则会重新引入静态状态副本。
- 决策：使用 PowerShell 从静态库实际对象符号生成 `.def`，不依赖 shared target 自身对象的自动导出规则。
  - 原因：Xmake 和 CMake 的默认自动导出都不能覆盖通过静态依赖链接进来的全部对象。
- 决策：导出定义按配置和 Capture 后缀分目录生成。
  - 原因：Debug/Release、默认/Capture 的符号集合和导入依赖不同，不能共享同一个中间文件。

## 结果与复盘 (Outcomes & Retrospective)

改造完成。最终边界为：

- `DSMEngineCore.lib`：Runtime 全部非 inline 实现，静态库。
- `DSMEngine.dll`：Facade，whole-archive 链接完整静态核心并导出兼容 C++ 符号。
- `DSMEditor.dll`、RenderLab、RayTracing、GaussianSplatting 和测试：只链接 `DSMEngine.dll`，不链接静态核心。

本次达到以下结果：

- Graphics、Render、RenderGraph 和 Pass 实现已经进入静态核心。
- Runtime 代码不会同时进入 EXE 和 Editor DLL。
- 默认与 Capture 的依赖差异保持正确。
- 现有 RenderLab、Temporal AA、RenderGraph 和示例项目构建保持通过。

剩余风险：

- 尚未启用 LTO，当前收益主要是链接边界和构建结构，而不是跨 TU 内联。
- Runtime 仍自动导出大量 C++ 符号，ABI 仍要求使用方与 Engine 使用同一 MSVC/STL/配置构建。
- RenderLab 和示例项目仍直接实例化 Render Pipeline；后续需要收敛到 Engine/Editor Facade。

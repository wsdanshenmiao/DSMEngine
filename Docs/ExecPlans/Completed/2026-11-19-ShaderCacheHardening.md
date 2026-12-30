# Shader 编译与缓存边界加固

**状态**: completed
**创建日期**: 2026-11-19
**关联实现**: `Engine/Source/Runtime/Render/Shader/`
**关联验证**: `Tests/ShaderCache/ShaderCacheTests.cpp`、`Tools/CheckShaderIncludes.ps1`

## 摘要 (Summary)

本轮继续审查并加固已拆分的 Shader 编译与缓存模块，重点收敛运行时契约，而不是重复目录迁移。

目标结果：

- 运行时 include handler 与静态检查采用同一套虚拟根契约。
- 引擎 shader 不得 include `/GameShaders/...`；项目 shader 可 include 引擎和项目 shader。
- 同一缓存条目被多线程首次请求时，只创建一次 `IShader`。
- 项目 generation 在编译或 shader 创建期间变化时，不发布旧项目结果。
- 磁盘缓存临时文件不会因不同进程使用相同计数器而发生命名冲突。
- 磁盘缓存拒绝 payload 后的尾随字节和超限 payload。
- DXC 编译工具链身份包含 commit hash，而不仅是 major/minor 版本。
- 自动化测试覆盖上述新增边界。

## 背景 (Context)

当前 Shader 代码已集中在 `Engine/Source/Runtime/Render/Shader/`：

- `ShaderTypes.h` 定义编译描述、选项、错误和不可变字节码结果。
- `ShaderCompiler` 负责 DXC 编译和结构化错误。
- `ShaderCache` 负责内存条目、项目 generation、in-flight 合并、磁盘缓存和生命周期。
- `Detail/ShaderIncludeHandler` 负责 DXC include 回调。
- `Detail/ShaderDiskCache` 负责磁盘格式、校验和原子发布。

现有缓存 key 已包含 canonical virtual path、编译选项、DXC major/minor 版本、依赖树 hash 和格式版本。
现有测试已覆盖项目切换、Debug/Release key 隔离、损坏文件回退和同 key 并发编译合并。

本轮审查发现以下边界仍有缺口：

1. `ShaderCache::Get` 在条目只含 bytecode、尚无 `IShader` 时，会释放全局缓存锁后再创建
   `IShader`。多个线程可同时观察到空 handle，并重复调用 `IDevice::CreateShader`。
2. include handler 在虚拟根匹配失败后仍接受任意绝对路径和相对主文件目录的路径；
   引擎 shader 也可读取 `/GameShaders/...`。这与 `Tools/CheckShaderIncludes.ps1`
   和缓存依赖范围不一致。
3. 磁盘缓存临时名只包含进程内原子计数器，不同进程可能生成相同临时文件。
4. 磁盘缓存读取 payload 后没有确认文件结束，带合法头和 payload 的尾随数据仍会被接受。
5. `IDxcVersionInfo` 只提供 major/minor；同一版本号内更换 DXC 构建仍可能复用错误产物。

约束：

- 保留当前工作树中的用户改动，不回退无关文件。
- `ShaderByteCode::m_Desc` 保持 `const`，不通过赋值写回结果。
- include 约定保持：引擎 `/EngineShaders/...`，项目 `/GameShaders/...`，项目可引用引擎。
- 不把异常作为新增错误传播方式。
- 不在本轮实现 shader 热重载、异步 Worker、LRU、include closure 增量依赖图或 PSO library。

## 实施计划 (Implementation Plan)

### M1：运行时 include 边界

- 在 `Detail/ShaderIncludeHandler.h/.cpp` 增加可测试的 include 解析函数。
- 从请求路径最后一个 `/EngineShaders/` 或 `/GameShaders/` 标记提取 canonical virtual path。
- 没有虚拟根、路径段非法、目标不存在或越过挂载根时返回明确诊断。
- 根据主 shader 来源限制允许的 include 根：
  - 引擎主 shader：只允许 `/EngineShaders/...`
  - 项目主 shader：允许 `/EngineShaders/...` 和 `/GameShaders/...`
- DXC 回调只使用该函数结果，不再回退任意物理绝对路径或主文件目录相对路径。

完成判据：合法引擎/项目 include 编译不变；越权或裸相对路径在运行时被拒绝。

### M2：ShaderHandle 创建去重与 generation 发布

- 为 `CacheEntry` 增加仅保护 `IShader` 创建的互斥状态。
- `ShaderCache::Get` 在持有条目创建锁时再次检查 handle，确保同一 bytecode 条目只创建一次。
- 创建前后检查条目项目 generation；变化时返回 `StaleGeneration` 并重新获取当前 generation。
- 在公开统计中增加 `shaderCreations`，使创建去重可观测。
- `GetByteCode` 不因该统计触发 `IShader` 创建。

完成判据：8 线程首次 `Get` 同一 shader 时，统计为 `compilations=1`、`shaderCreations=1`，
其余请求命中内存条目或等待同一 handle。

### M3：磁盘缓存并发与格式收口

- 临时文件名加入当前进程 ID，与进程内原子计数器共同保证跨进程唯一。
- Store 在写入前拒绝空 payload 和超过读取上限的 payload。
- Load 校验 header 后确认 payload 之后没有额外字节。
- 检查文件系统错误，不让 `exists/create/rename/remove` 的失败被静默忽略。
- 保持已有 magic、格式版本、key hash、长度和 checksum 校验。

完成判据：尾随字节文件被删除并回退 miss；并发/重复 Store 不破坏正式文件。

### M4：DXC 工具链身份

- `ShaderCompiler::GetVersion` 优先查询 `IDxcVersionInfo2::GetCommitInfo`。
- 版本字符串包含 major/minor、commit count 和 commit hash。
- 接口不可用时保留现有 major/minor 回退，不让编译失败。

完成判据：缓存 key 的 `compilerVersion` 能区分同 major/minor 的不同 DXC 构建。

### M5：测试与文档

- 扩展 `Tests/ShaderCache/ShaderCacheTests.cpp`：
  - include canonical path、来源权限、裸路径拒绝。
  - 尾随数据缓存回退。
  - 并发 `Get` 的 `shaderCreations` 去重。
- 保持 `Tools/CheckShaderIncludes.ps1` 通过。
- 更新本 ExecPlan 的进展、发现、决策和验证证据。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

```powershell
xmake build ShaderCacheTests
xmake run ShaderCacheTests
.\Tools\CheckShaderIncludes.ps1
git diff --check
```

必要时补充：

```powershell
xmake build RenderLab
xmake run RenderLab --smoke-frames 8 --debug-layer --project Projects\RenderLab\RenderLab.dsmproj
```

验证产物：

- 自动化测试日志位于终端输出；测试临时数据位于
  `build/verification/shader-cache/data/`。
- 不手工覆盖 `Projects/` 下的场景或资源。

通过标准：

- `ShaderCacheTests` 退出码为 0，新增边界断言全部通过。
- include 静态检查退出码为 0。
- `git diff --check` 无空白错误。
- Shader 编译/缓存改动若影响运行，RenderLab debug-layer smoke 的 D3D12 验证错误为 0。

## 进展 (Progress)

- [x] 读取仓库规则、计划协议和验证入口。
- [x] 确认当前工作树包含大量用户改动，本轮仅修改 Shader 模块、测试、计划和必要文档。
- [x] 基线 `xmake build ShaderCacheTests`：通过。
- [x] 基线 `xmake run ShaderCacheTests`：通过，日志为 `compile=1 memory=7 disk=0 failures=0`。
- [x] 基线 `Tools/CheckShaderIncludes.ps1`：通过。
- [x] M1：运行时 include 边界。
- [x] M2：ShaderHandle 创建去重与 generation 发布。
- [x] M3：磁盘缓存并发与格式收口。
- [x] M4：DXC 工具链身份。
- [x] M5：测试与最终验证。

最终验证结果：

- `xmake build ShaderCacheTests`：通过。
- `xmake run ShaderCacheTests`：通过；并发统计为
  `compile=1 memory=7 disk=0 shader=1 failures=0`。
- `.\Tools\CheckShaderIncludes.ps1`：通过。
- `xmake build RenderLab`：通过。
- RenderLab 冷跑：57 次编译、10 次内存命中、0 次磁盘命中；debug-layer 错误 0。
- RenderLab 热跑：0 次编译、10 次内存命中、57 次磁盘命中；debug-layer 错误 0。
- `xmake build RayTracing`：通过。
- RayTracing 25 帧 editor validation：通过；`exit_code=0`，D3D12/DXGI 消息为空。
- `xmake build`：通过。
- `git diff --check`：通过，仅有工作树既有 LF/CRLF 提示。

## 意外与发现 (Surprises & Discoveries)

1. 现有同 key 并发测试只证明 DXC 编译合并，没有证明 `IDevice::CreateShader` 合并；
   当前实现确实存在多线程重复创建 `IShader` 的窗口。
2. include 静态检查已禁止裸路径和引擎引用项目 shader，但运行时 handler 仍保留两条绕过路径，
   静态 gate 与运行行为不一致。
3. 磁盘缓存已使用原子 rename，但临时名只有进程内计数器，仍不足以支持多进程。
4. DXC 的 `IDxcVersionInfo` 只给出 major/minor，无法单独表达同一版本号内的构建差异。
5. RenderLab smoke 已实际覆盖多层 `/EngineShaders/` include，说明收紧 handler 后 DXC 传入的嵌套路径
   仍可由最后一个虚拟根标记正确提取。
6. RayTracing 首次用 4 帧验证返回退出码 6，但 `status.raw.json` 显示渲染、UI、截图和
   debug layer 均正常，只是验证逻辑固定在第 20 帧检查相机移动；改用文档规定的 25 帧后通过。

## 决策记录 (Decision Log)

### D1：运行时 include 采用强制虚拟根

决定：移除任意绝对路径和主文件目录相对路径回退，只接受 canonical virtual include。

原因：缓存依赖 hash 只覆盖挂载的引擎/项目 shader 树；允许额外物理路径会突破缓存身份边界，
也会让静态检查与实际编译行为分叉。

### D2：`IShader` 创建按缓存条目串行

决定：同一条目持有独立创建锁，而非使用全局锁保护设备调用。

原因：设备 shader 创建仍可跨条目并行；只有同一 bytecode 条目的首次 handle 发布需要串行。

### D3：generation 变化返回结构化 stale 错误

决定：项目代次在条目创建前后变化时，不保存旧 handle，也不返回旧 generation 结果。

原因：旧编译结果不能跨项目发布；返回 `StaleGeneration` 可让当前请求按新上下文重试。

### D4：磁盘临时名加入进程 ID

决定：临时文件名为正式文件名 + PID + 原子计数器。

原因：计数器只在单进程内唯一；PID 可避免常见多进程编译场景中的临时文件碰撞。

### D5：DXC 身份优先使用 commit hash

决定：能查询 `IDxcVersionInfo2` 时把 commit count/hash 纳入缓存 key。

原因：major/minor 不保证唯一标识实际编译器构建，缓存失效不应依赖人工记得提升格式版本。

### D6：RayTracing editor validation 使用至少 25 帧

决定：后续项目侧 editor validation 采用 25 帧，而不是为缩短时间降到 4 帧。

原因：验证流程固定在第 20 帧检查相机移动；帧数不足会产生退出码 6，与 shader 编译正确性无关。

## 结果与复盘 (Outcomes & Retrospective)

最终结果：

- 运行时 include handler 已与静态 gate 对齐，只接受 canonical virtual include，并执行
  “引擎只能引用引擎、项目可引用项目/引擎”的来源权限。
- 同一缓存条目的 `IShader` 创建已按条目合并；8 线程并发首次 `Get` 只创建 1 个 handle。
- 项目 generation 在 bytecode 获取、设备 shader 创建和条目发布阶段均有复核；
  `StaleGeneration` 由公开请求自动重试，不计入失败统计。
- 磁盘缓存临时文件加入 PID，Store 限制 payload 大小，Load 拒绝尾随字节并检查文件系统错误。
- DXC 缓存身份加入 commit count/hash；使用新身份后的 RenderLab 冷/热缓存行为符合预期。
- Shader include 知识文档和总计划中过时的“物理相对路径回退”说明已同步更新。

验证结论：

- 自动化测试不仅覆盖 key 和文件格式，还覆盖 include 权限与设备 shader 创建去重。
- RenderLab 覆盖引擎侧多层 include 和磁盘缓存。
- RayTracing 覆盖项目侧 `/GameShaders/` include 与真实 DXR 管线运行。

遗留风险：

- `ShaderCompiler` 仍是 per-cache 单实例，当前没有证据必须串行化不同 key 的 DXC 调用；
  若后续正式引入多线程批量编译，应单独验证 `IDxcCompiler3` 并发契约。
- include 依赖仍使用来源树整体 hash，改动任一项目 shader 会使项目侧缓存整体失效；
  该策略正确但精度不足，等热重载或 Worker 落地后再实现 include closure。
- 磁盘缓存 generation/容量淘汰仍未实现，继续保留在技术债跟踪中。

计划中的明确后续项：

- include closure 增量依赖图仍延期；当前继续使用来源树整体 hash，正确性优先于精度。
- 磁盘缓存 generation/容量淘汰仍保留在 `Docs/ExecPlans/TechDebtTracker.md`。

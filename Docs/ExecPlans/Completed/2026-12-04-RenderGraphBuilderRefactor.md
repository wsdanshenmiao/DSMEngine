# RenderGraph Builder 职责收敛

日期：2026-12-04
状态：completed

## 摘要 (Summary)

将 `RenderGraphBuilder` 从只转发 `passIndex` 的薄壳改造成真正的 Pass 作用域声明构建器。
Builder 在 `Setup` 期间独立收集资源访问、Render Target、显式依赖、剔除标志和输出请求，
随后一次性提交给 `RenderGraph`。`RenderGraph` 只保留全局资源注册、编译、分配和执行职责。

用户可见结果：

- Pass 声明逻辑集中在 Builder，不再散落在 `RenderGraph` 的 `passIndex` 重载中。
- `RenderGraphBuilder` 拥有真实的 Pass 声明状态。
- `MarkExternalOutput` 不再被 Compile 初始化阶段误清除。
- 现有 Forward、Deferred、RayTracing 和测试 Pass 的使用方式保持不变。

## 背景 (Context)

当前 `RenderGraphBuilder` 只持有 `RenderGraph&` 和 `passIndex`。它的所有资源创建、
访问声明、Render Target、依赖和输出接口都会转发到 `RenderGraph` 中带 `passIndex`
参数的内部方法，因此实现上接近 Facade/Proxy，而不是真正的 Pass Builder。

这种结构存在两个问题：

1. Pass 声明状态归 `RenderGraph` 所有，Builder 无法独立校验和整理声明。
2. `MarkExternalOutput` 写入的 Pass/Texture 根标记会在 Compile 初始化时被清空。

相关文件：

- `Engine/Source/Runtime/Render/RenderGraph/RenderGraphBuilder.h`
- `Engine/Source/Runtime/Render/RenderGraph/RenderGraphTypes.h`
- `Engine/Source/Runtime/Render/RenderGraph/RenderGraph.h`
- `Engine/Source/Runtime/Render/RenderGraph/RenderGraph.cpp`
- `Tests/RenderGraph/RenderGraphCompilerTests.cpp`
- `Docs/Architecture/RenderGraph.md`

明确不做：

- 不引入 UE `_RDG_` 参数反射。
- 不实现多线程并行 Setup、Async Compute 自动 Fork/Join 或资源别名。
- 不改变现有 Pass 的 Setup/Execute 对外调用方式。
- 不重构 Forward/Deferred 业务 Pass。

## 实施计划 (Implementation Plan)

### 里程碑 1：声明数据结构与 Builder 所有权

- 在 `RenderGraphTypes.h` 新增 `RGPassDeclaration`。
- 让 `RenderGraphBuilder` 持有声明、当前 Pass 索引和最终提交状态。
- 把 Read/Write、Render Target、依赖、NeverCull、外部输出和 Extraction 声明移入 Builder。
- 资源创建接口仍向 `RenderGraph` 注册资源，但由 Builder 本地记录“已有声明”。

完成判据：

- `RenderGraphBuilder` 不再调用 `AddTextureAccess(passIndex, ...)` 等转发接口。
- 编译通过，现有 Builder 调用点无需修改。

### 里程碑 2：RenderGraph 提交与编译适配

- `RenderGraph::AddPass` 在 `Setup` 完成后取得 Builder 的声明并提交到 `PassNode`。
- 删除 `RenderGraph` 中只为 Builder 服务的 `passIndex` 资源/访问/依赖转发接口。
- 编译、Barrier、Framebuffer 和 Execute 改为读取 `PassNode::declaration`。
- 修复 `MarkExternalOutput` 的声明根在 Compile 初始化阶段丢失的问题。

完成判据：

- `RenderGraphCompilerTests` 覆盖 Builder 无资源 NeverCull 和外部输出根。
- 现有依赖、剔除、Barrier 和命令批次行为不变。

### 里程碑 3：文档与完整验证

- 更新 `Docs/Architecture/RenderGraph.md` 的 Builder 职责和生命周期说明。
- 运行 RenderGraph 编译测试、GPU 测试和 RenderLab Forward/Deferred Debug Layer smoke。
- 记录验证结果到本计划。

完成判据：

- `RenderGraphCompilerTests`、`RenderGraphTests` 通过。
- RenderLab Forward/Deferred Debug Layer 为零 ERROR。
- `git diff --check` 通过。

## 验证 (Validation)

默认工作目录：`E:\Code\DSMEngine`。

```powershell
xmake build RenderGraphCompilerTests
xmake run RenderGraphCompilerTests
xmake build RenderGraphTests
xmake run RenderGraphTests
xmake run RenderLab --project Projects\RenderLab\RenderLab.dsmproj --smoke-frames 3 --debug-layer
xmake run RenderLab --project Projects\RenderLab\RenderLab.dsmproj --deferred --smoke-frames 3 --debug-layer
git diff --check
```

人工检查：

- Forward 和 Deferred 均能启动并完成 smoke。
- 日志中 RenderGraph Pass 序列完整。
- Framebuffer、Transient 池和最终输出没有回归。

## 进展 (Progress)

- [x] 读取项目规则、ExecPlan 协议和现有 RenderGraph 计划。
- [x] 确定采用 Unity 式 Pass-scoped Builder 分层，不引入 UE 参数反射。
- [x] 里程碑 1：新增 `RGPassDeclaration`，Builder 独占 Setup 阶段的临时声明。
- [x] 里程碑 2：RenderGraph 只接收最终声明，并删除按 `passIndex` 编辑 Pass 的转发接口。
- [x] 里程碑 3：修复外部输出根、补充回归测试并更新架构文档。

验证结果：

- `RenderGraphCompilerTests: PASS`。
- `RenderGraphTests: PASS`，`debugErrors=0`。
- RenderLab Forward 3 帧 Debug Layer：`0` 条错误。
- RenderLab Deferred 3 帧 Debug Layer：`0` 条错误。
- `git diff --check`：通过。

## 意外与发现 (Surprises & Discoveries)

1. `MarkExternalOutput` 当前的 Pass/Texture 根标记会在 `BuildDependenciesAndCull`
   初始化时被清除，因此 Builder 只转发调用并不能保证外部输出根生效。

2. `PassNode` 同时保存声明输入和编译派生状态会让清理逻辑容易误删输入。本次通过
   `RGPassDeclaration` 与 `producers/culled/externalOutput` 分离解决。

## 决策记录 (Decision Log)

1. 采用 Pass 作用域 Builder 持有临时声明，注册结束时一次性提交。
   原因：避免 `RenderGraph` 同时承担全局图和单 Pass 编辑器职责。

2. 保留现有 `Read/Write/SetRenderTargets` 接口。
   原因：本次目标是修正职责边界，不迁移 Forward/Deferred 调用面。

3. 不引入 Shader 参数反射。
   原因：DSMEngine 当前没有 UE 级参数元数据基础设施，显式 Setup 更可控。

4. `PassNode::externalOutput` 只保存本轮 Culling 的派生结果。
   原因：避免 Compile 初始化覆盖 Builder 提交的外部输出声明。

## 结果与复盘 (Outcomes & Retrospective)

完成结果：

- `RenderGraphBuilder` 现在拥有真实的 `RGPassDeclaration`，资源访问、Render Target、
  显式依赖、输出和 `NeverCull` 均在 Builder 内收集。
- `RenderGraph::AddPass` 在 Setup 结束后一次性提交声明。
- `RenderGraph` 的 Pass 声明编辑接口已收敛为 `CommitPassDeclaration`。
- `MarkExternalOutput` 的根声明不再被 Compile 初始化清除。
- Forward、Deferred 和 RenderGraph GPU 测试均无回归。

剩余风险：

- 当前 Builder 已拥有声明和基础校验，但尚未实现 Unity 级别的资源版本分支校验、
  随机写入附件校验和 Pass 类型专用 Builder。
- Buffer Barrier 仍由既有 State Tracker 处理，本次未扩展图级 Buffer Barrier。

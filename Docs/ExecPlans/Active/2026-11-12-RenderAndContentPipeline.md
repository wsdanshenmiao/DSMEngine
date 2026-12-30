# 渲染与内容管线架构演进（对照 UE）

```text
状态：active | 最后更新：2026-12-19
当前里程碑：P1 完成；P2 编排层完成但资源所有权迁移未完成；P3/P4 部分完成。
下一步：推进 P2 资源所有权迁移与同队列合并录制，再完成 P3 材质资产和 P4 GPU 上传、实例化与遮挡剔除。
阻塞与待确认：无实现阻塞；材质落盘需先完成 `MaterialInstance`，`forceSRGB` 需与 Tone Mapping 和同机位画面验证一起处理。
最近一次有效验证：RenderLab/RayTracing 构建与 smoke、TemporalAATests、shader include/项目检查均通过（2026-11-15 记录）。
本轮需要先读的文件：本计划「进展 > 下一步」、`Docs/ExecPlans/Active/2026-11-13-RenderGraph.md`、受影响模块源码。
```

**创建日期**: 2026-11-12
**作者**: WorkBuddy

> 2026-12-06 更新：RenderGraph Pass 已改为回调注册，`IRenderPass` 和
> `IRenderGraphPass` 已删除。下文涉及这两个接口的内容属于历史迁移记录。

## 摘要 (Summary)

把当前引擎从"每个 pass 自己编译 shader、自己建 PSO、自己提交 command list、资源靠全局单例槽位、材质内嵌在场景 JSON、资产全同步加载"的状态，演进到"统一的 shader 编译缓存 + 帧图调度 + 资产句柄与异步加载 + 材质资产化"。

范围：`Engine/Source/Runtime/Render/`、`Engine/Source/Runtime/Graphics/D3D12/`、`Engine/Source/Runtime/Core/`（VFS 与新增资产管理器）、`Engine/Source/Editor/`（序列化与材质编辑 UI）。

用户可见结果：

- 冷启动的 shader 编译次数从约 68 次降到与文件数同量级，重复编译消失。
- 第二次启动直接命中磁盘缓存，不再重编。
- 材质可以存成独立资产并反复编辑，模型实例的材质改动不再丢失。
- 新增 pass 只改一处注册代码。

明确不做：多后端 RHI、资源别名（aliasing）、Mesh Shader / 虚拟几何 / 光追扩展、UObject 式反射与蓝图、Pak 打包。

## 背景 (Context)

### 渲染骨架

| 事实 | 位置 |
|---|---|
| `IRenderPass` 只有 `Render(renderer, dt) -> uint64_t` 和 `OnResize` | `CommonPass/RenderResource.h:16-21` |
| pass 集合在构造函数里硬编码 `push_back` | `ForwardRenderPipeline.h:36-45`、`DeferredRenderPipeline.h:37-48` |
| Forward 用下标强转枚举对齐 fence 槽，Deferred 另写映射表 | `ForwardRenderPipeline.h:64-68`、`DeferredRenderPipeline.h:102-119` |
| pass 间共享全靠 `RenderResource` 单例 | `RenderResource.h:23-36, 52-67, 139-171` |
| 每个 pass 自己 Create/Close/Execute，约 10 次提交/帧 | `GeometryPass.h:69/137`、`GBufferPass.h:82/158`、`SSAOPass.h:99/137`、`LightingPass.h:141/192` |
| 跨队列靠 pass 内手写 `QueueWaitForCommandList` + fence 表 | `SSAOPass.h:133-136`、`LitPass.h:181-185`、`FinalPass.h:16-19` |
| 单线程，`ThreadPool` 存在但无引用 | `DSMEngine.cpp:82-108`、`Utils/ThreadPool.h` |
| 每 submesh 一次 `DrawIndexed`，`DrawIndirect` 无调用点 | `GeometryPass.h:99-132`、`D3D12-CommandList.cpp:735-755` |

### Shader 链

| 事实 | 位置 |
|---|---|
| `sm_CompiledShaders` / keyword / `GetPass` 整层是**死代码**：`GetPass` 只被 `Material::FindPass` 调用，而 `FindPass` 全仓 0 调用点 | `Shader.cpp:8-35`、`Material.h:31-35` |
| 所有 pass 绕开该层，构造时直接 `new ShaderByteCode` 编译 | `GeometryPass.h:39-54`、`LitPass.h:286-301`、`TaaPass.h:53-69` |
| Forward 管线一次构造约 **68 次 DXC 编译**；`LitPass` 因实例化两次（不透明 + 透明）编译 20 次 | `ForwardRenderPipeline.h:40,42`、`LitPass.h:64` |
| 编译参数硬编码 `-Zi -Qembed_debug -Od -WX -Ges`，release 不例外 | `ShaderCompiler.cpp:45-51` |
| include 走 DXC 默认 handler，绕过项目 VFS；只有主文件经 `ContentPaths::ResolveShader` | `ShaderCompiler.cpp:42-43, 138` |
| 无磁盘缓存、无 `ID3D12PipelineLibrary`、无 `.cso` 产物 | 全仓未找到 |
| 构建系统零 shader 步骤，100% 运行时编译 | `xmake.lua`、`Engine/xmake.lua`、`CMakeLists.txt` |
| 无热重载；`Shader::ClearCache` 0 调用点 | `Shader.cpp:47-52` |
| 15 个 `.hlsl` + 6 个 `.hlsli`；permutation 是手写循环 + `AddDefine` | `Engine/Shaders/`、`TaaPass.h:54-69` |

### 材质系统

| 事实 | 位置 |
|---|---|
| `Material` = 1 个 shader + 6 个贴图槽 + 7 个标量，无 ID / 名字 / 路径 | `Material.h:65-75` |
| 序列化只有 7 个字段，**不含纹理、不含 shader 路径** | `Serializer.h:467-477` |
| 带 `assetPath` 的模型实例完全不序列化材质，每次从模型重建 | `Serializer.h:555-565, 584-633` |
| 无材质资产、无 `MaterialInstance`、无参数覆盖（全仓 0 匹配） | 未找到 |
| 材质级 keyword 实际改的是共享 `Shader` 的全局状态 | `Material.h:25-30`、`Shader.cpp:37-45` |
| 编辑器只画 `GetMaterial(0)`，多材质模型其余子网格不可见 | `MeshRendererDrawer.h:129` |
| 材质按指针去重，但 `sm_ModelCache` 共享材质对象，改一个实例会串改同模型所有实例 | `RenderResource.cpp:130-156`、`Model.h:48` |
| `ShadowPass.hlsl:46` 用 `gObjectIndex` 索引 material buffer，混用了两个索引 | `ShadowPass.hlsl:46` |

### 资源加载

| 事实 | 位置 |
|---|---|
| 纹理同步加载；DDS 保留自带 mip，stbi 分支只出单 mip，**加载路径不生成 mip** | `TextureManager.cpp:108-168`、`Texture.h:80` |
| 加载失败也会被永久缓存（`ready = true` 照写） | `TextureManager.cpp:228-234` |
| `forceSRGB` 全仓无调用点传 `true`，`_SRGB` 分支是死路径 | `TextureManager.h:26` |
| `Model::LoadModel` 有缓存但**无锁**，并发首载存在竞态 | `Model.h:48`、`Model.cpp:313-316` |
| `Shader::sm_Shaders` 无锁，`Model::ProcessMaterial` 在 `std::async` 里调 `Shader::Find` | `Model.cpp:31`、`Shader.h:50` |
| 网格 GPU 上传发生在工作线程，每网格一次命令列表提交 | `Model.cpp:293`、`Mesh.cpp:196-212` |
| 无统一资产管理器、无卸载、无 Pak / DDC | 全仓未找到 |
| 启动四段全同步：StartEngine（7 张默认纹理）→ SetRenderPipeline（68 次 DXC + 6 张 skybox PNG）→ LoadProject → 381 个模型 | `DSMEngine.cpp:16-31`、`ForwardRenderPipeline.h:32-45`、`Project.cpp:121-163` |

### 与 UE 的对照

| UE 的机制 | 当前项目 | 判断 |
|---|---|---|
| RHI 抽象 | `IDevice` / `ICommandList` / `BindingLayout`+`BindingSet` | 已够用 |
| RDG | 无 | 主要缺口 |
| ShaderCompileWorker + DDC + 全局着色器/材质着色器分离 | 运行时同步编译，无缓存分层 | 主要缺口 |
| FMaterialShaderMap（按材质 × 顶点工厂的稀疏矩阵） | 手写 `AddDefine` 组合 | 规模不到，不照搬 |
| 材质资产 + 材质实例 + 材质表达式 | 内嵌 JSON 的扁平对象 | 缺口，但表达式图不做 |
| AssetManager + StreamableManager + AssetBundles | 三张各自为政的静态缓存 | 缺口 |
| GPUScene + FMeshDrawCommand 缓存 | 每帧全量重建 + per-submesh draw | 缺口 |
| HZB 遮挡剔除 | 只有视锥 | 缺口 |

### 借鉴范围与引用

借鉴：RDG 的"声明读写 → 编译成屏障与顺序"；ShaderCompileWorker 的"异步编译 + 按内容哈希做磁盘缓存"；材质实例的"共享父材质、只覆盖参数"；AssetManager 的"主资产句柄 + 异步加载 + 引用持有"。

不照搬：材质表达式图（需要节点图编辑器与代码生成）、`FMaterialShaderMap` 的稀疏矩阵（本项目 permutation 只有几十个）、UObject 反射、AssetBundles 的蓝图元标签。

对应链接：

- [UE 官方：渲染依赖图（RDG）](https://dev.epicgames.com/documentation/zh-cn/unreal-engine/render-dependency-graph-in-unreal-engine)
- [UE 官方：网格体绘制管道](https://dev.epicgames.com/documentation/zh-cn/unreal-engine/mesh-drawing-pipeline-in-unreal-engine)
- [UE 官方：着色器开发](https://dev.epicgames.com/documentation/zh-cn/unreal-engine/shader-development-in-unreal-engine)
- [UE 官方：材质](https://dev.epicgames.com/documentation/zh-cn/unreal-engine/unreal-engine-materials)
- [UE 官方：资产管理](https://dev.epicgames.com/documentation/zh-cn/unreal-engine/asset-management-in-unreal-engine)

## 实施计划 (Implementation Plan)

### P0：冻结项（1.5 天）

1. `ShaderCompiler.cpp:45-51` 按配置分流：`ShaderCompileDesc` 增 `bool debugInfo`，release 只留 `-WX -Ges`。
2. `DescriptorHeap.cpp:144` 的 `std::max` 改 `std::min`，`requireSize > maxSize` 真正报错。
3. `EditorMenuBar.cpp:152-167` 的管线切换包 try/catch。
4. 修 `ShadowPass.hlsl:46` 的索引混用（`gObjectIndex` → `gMaterialIndex`）。

完成判据：`xmake build RenderLab` 与 `xmake build RayTracing` 通过；Release 画面与改动前一致；写坏一个 shader 后编辑器不崩。

### P1：Shader 编译链（约 1 周）

这是性价比最高的一段：启动卡顿每天都能感知，改动局限在 `ShaderCompiler` 与各 pass 的构造处。

1. **统一编译缓存**。新增 `ShaderCache`：`unordered_map<ShaderCompileDesc, ShaderHandle, std::hash<ShaderCompileDesc>>`，key 用已有的 `ShaderCompileDesc::operator==` 与哈希特化（`ShaderCompiler.h:119-147`）。各 pass 改为经 `ShaderCache::Get(desc)` 取 shader，同一文件同一 entry 同一 defines 只编译一次。直接消灭 `LitPass` 的 20 次重复。
2. **删除死代码层**。`Shader::GetPass` / `ShaderPass` / keyword 体系当前零调用，选择删除而不是接入——它没有调用方，接入等于维护第二套 key。材质 keyword 的正确位置在 P3 的材质实例上。
3. **磁盘缓存**。按 `(文件内容哈希 + entry + target + defines)` 生成 key，把 DXIL 落盘到 `Projects/<Name>/Intermediate/ShaderCache/`。先自建 blob 缓存；`ID3D12PipelineLibrary` 能把 PSO 创建开销一并省掉，但它与 D3D12 强绑定且序列化格式不可控，留到验证收益后再评估。
4. **include 走 VFS**。实现自定义 `IDxcIncludeHandler`，用 `ContentPaths::GetFileSystem()` 解析，替换 `CreateDefaultIncludeHandler`（`ShaderCompiler.cpp:42-43`）。磁盘缓存 key 必须包含所有 include 的内容哈希，走 VFS 才能一次拿全。
5. **热重载**（可选，最后做）。监听 shader 目录的 `last_write_time`，变化时清 key 并重建 PSO。

完成判据：

- 统计启动阶段 `ShaderByteCode` 构造次数，从约 68 降到「唯一 (文件, entry, defines) 组合数」。
- 第二次启动命中磁盘缓存，DXC 编译次数为 0（加计数器验证）。
- RenderLab 与 RayTracing 画面一致。

### P2：帧图（约 2–3 周）

> **状态修正（2026-11-13）**：本节第 1–5 步已交付，但那只是编排层（pass 顺序 + 队列分段
> + 跨队列 wait），不含 builder、culling、transient 池、屏障推导等核心能力。
> 当时错误地标了「P2 完成」。真正的 RenderGraph 核心以
> `Docs/ExecPlans/Active/2026-11-13-RenderGraph.md` 为准，该文档通过评审后才算 P2 有完整计划。

新目录 `Engine/Source/Runtime/Render/RenderGraph/`，全仓无同名符号。

**关键约束**：`IRenderPass` 被 12 个 pass 实现，直接换签名会让仓库进入不可编译状态。因此按下面 7 步走，每步结束都必须能 `xmake build RenderLab` + `--validate-project`。

1. **新增 `FrameContext`**（相机、视口、jitter、view/proj/projInv、frameIndex、deltaTime），由 pipeline 每帧填充。pass 从它读，不再直接调 `renderer.GetCamera()`。此步不动资源与提交。
2. **新增 `RenderGraph`，先只管 cmdlist 与 pass 顺序**，不引入 `ResourceID`。此时它等价于"一条 Graphics cmdlist + 有序 pass 列表"。
3. **`IRenderPass` 增加 `RenderTo(GraphicsRenderer&, ICommandList&, float)`**，默认实现转调旧 `Render`。此步仍全走旧路径，编译通过但收益为零。
4. **逐个 pass 覆写 `RenderTo`**，顺序按复杂度：`Taa` → `Skybox` → `Geometry` → `Lit` → `SSAO` → `Lighting` → `MotionVector` → `Shadows` → `PostEffect` → `GBuffer` → `DeferredLighting`。每个 pass 迁移后立刻编译 + 跑 validate-project，通过再下一个。
5. **删除旧 `Render`**，pipeline 只保留 `RenderTo`，`RenderPass` 枚举与 `m_RenderPassFinishFence` 一并删除，跨队列等待由 `RenderGraph` 按队列切 batch 时插入。
6. **引入 `ResourceID` + transient 池**，`CommonTextureSlot` 降级为具名 imported 表。
7. **两管线合并**：`AddCommonPasses(graph)` 抽公共 pass，Forward/Deferred 只留差异。

接口草案（第 2 步引入）：

```cpp
using ResourceID = uint32_t;

class RenderGraph {
public:
    void Begin(GraphicsRenderer&, FrameContext&);
    ResourceID CreateTexture(const TextureDesc&, const char* name);   // transient
    ResourceID ImportTexture(ITexture*, ResourceStates init, const char*);
    void AddPass(const char* name, Queue,
                 std::function<void(RenderGraphBuilder&)> setup,
                 std::function<void(RenderGraphContext&)> execute);
    void MarkOutput(ResourceID);
    void Compile();   // 拓扑排序 → 死 pass 剔除 → 屏障推导 → 池分配
    void Execute();   // 切 batch → 取 cmdlist → 录制 → 提交 → 跨队列等待
};
```

配套改造：

1. `IRenderPass` 改成 `Setup(RenderGraphBuilder&)` + `Execute(RenderGraphContext&)`，不再自己 Create/Execute，不再返回 fence。（第 5 步完成）
2. 拆 `RenderResource`：`FrameContext`（第 1 步）、`RenderScene`（物体、BVH、剔除结果、buffer）、`ImportedResources`（`CommonTextureSlot` 的 11 个槽，枚举保留）。
3. 屏障复用 `StateTracking.RequireTextureState`（语义就是"请求终态"），帧图只算 after 状态。
4. Device 层加延迟释放队列，替换 `CommandListInstance::refResources` 的手工登记。
5. `AddCommonPasses(graph)` 抽公共 pass，Forward/Deferred 各自只追加差异。

完成判据：两个 pipeline 文件各降到约 20 行；`rg "RenderResource::GetInstance"` 与 `rg "m_RenderPassFinishFence"` 均为 0；两条管线画面一致；帧图能打印 pass 依赖表供人工核对。

### P3：资产系统与材质（约 3 周）

1. **最小资产层**。新增 `AssetManager`：以虚拟路径为 key 的句柄表、引用计数、`LoadAsync(path) -> AssetHandle`、按引用归零进入延迟卸载队列。先接管纹理与模型，把 `TextureManager::s_Textures`、`Model::sm_ModelCache` 收到它下面，顺带修掉两处无锁竞态（`Model.h:48`、`Shader.h:50`）。
2. **材质资产化**。定义 `.dsdmat`（JSON）：shader 路径 + 7 个标量 + 6 个贴图虚拟路径 + keyword 列表。`Material` 增加 ID 与资产路径，序列化从"内嵌 7 字段"改为"引用资产路径"。
3. **材质实例**。`MaterialInstance` 持有父材质引用 + 参数覆盖表，共享父材质的 shader。keyword 从 `Shader` 上移到实例，修掉"改一个材质影响所有共享 shader 的材质"这个设计错误。
4. **编辑器**。`DrawMaterialUI` 支持多子网格（去掉 `GetMaterial(0)` 限制）、可指定/清除贴图、补上 `BothSide` / `Transparent`；材质改动走资产保存而不是只改内存。
5. **纹理管线**（顺带）：非 DDS 分支生成 mip，失败不缓存空句柄（`TextureManager.cpp:228-234`），`forceSRGB` 接到材质槽（baseColor / emissive 走 sRGB）。

完成判据：新建一个材质资产、改参数、保存、重启后值仍在；两个模型实例引用同一父材质但参数不同，互不影响；纹理加载失败时回退到默认纹理而不是空句柄。

### P4：GPU 场景几何（约 2 周）

1. primitive 数组常驻，脏标记增量上传，去掉每帧全量重建与整块 `CopyBuffer`（`RenderResource.cpp:219`）。
2. 同 mesh 同材质合并 instance，先把 `DrawArguments.instanceCount` 用起来。
3. `ExecuteIndirect` 聚合 draw。
4. `Frustum::Intersects` 缓存 6 个平面（`Frustum.h:156-165`）。
5. HZB 遮挡剔除（依赖 P2 的帧图加深度预通道）。

完成判据：每帧 `DrawIndexed` 调用次数从「物体数 × submesh 数」降到个位数；`UpdateRenderResource` 的 CPU 耗时用 `Instrumentor` 记录前后数值。

## 验证 (Validation)

命令工作目录一律是 `E:\Code\DSMEngine`。

```text
xmake build DSMEngine
xmake build RenderLab
xmake build RayTracing
xmake run RenderLab
# 编辑器内 Render → Deferred 观察 GBuffer 路径
```

结构性检查（不依赖人眼）：

| 检查 | 命令 | 期望 |
|---|---|---|
| shader 重复编译 | 启动时加计数器打印 | P1 后等于唯一 (文件, entry, defines) 组合数 |
| 磁盘缓存命中 | 二次启动看 DXC 调用计数 | 0 |
| 单例残留 | `rg "RenderResource::GetInstance" Engine/Source` | P2 后为 0 |
| fence 表残留 | `rg "m_RenderPassFinishFence" Engine/Source` | P2 后为 0 |
| 材质落盘 | 改材质 → 保存 → 重启 | 值保持 |
| 资产引用 | 删掉一个被引用的模型 | 报明确错误而非崩溃 |

画面回归：每个阶段前后同机位截图比对，截图放 `.tmp/`，不进版本库。

## 进展 (Progress)

### 已完成

- [x] 读取 `AGENTS.md`、`PLANS.md`、`Docs/ExecPlans/` 现有计划。
- [x] 勘察渲染骨架、资源绑定、场景数据流。
- [x] 勘察 shader 管理链、材质系统、资源加载与 VFS。
- [x] 核实五条 UE 官方文档链接。
- [x] 本计划写入 `Docs/ExecPlans/Active/2026-11-12-RenderAndContentPipeline.md`。
- [x] **P0 四项全部完成**：shader 参数分流、`DescriptorHeap` 上限、管线切换异常保护、`ShadowPass` 索引修复。
- [x] **P1.1 完成**：新增 `ShaderCache`（现位于 `Engine/Source/Runtime/Render/Shader/ShaderCache.{h,cpp}`），按规范化 `ShaderCompileDesc` 去重，带编译/内存命中/磁盘命中计数。
- [x] **P1.2 完成**：全部 12 个 pass 已迁移到 `ShaderCache::Get`，不再各自 `new ShaderByteCode`。
- [x] **P1.3 完成**：DXIL 磁盘缓存，key = 全 shader 源文件合并哈希 + 主文件内容 + `ShaderCompileDesc`，落盘到 `<repo>/Intermediate/ShaderCache/`。
- [x] **P1.4 完成**：引擎和项目 shader 的 include 全部迁移为虚拟挂载路径。引擎使用 `/EngineShaders/...`，项目使用 `/GameShaders/...`；项目引用引擎公共文件时使用 `/EngineShaders/...`。运行时 handler 只接受虚拟根并执行来源权限校验，不再回退物理相对路径或裸文件名。
- [x] **P2 帧图完成**：`RenderGraph.{h,cpp}` 接管 pass 集合、执行顺序与跨队列同步；`RenderPipelineBase.h` 收拢两条管线公共帧循环；`CommonPassRegistry.h` 抽公共 pass 注册。删除 `RenderPass` 枚举、`m_RenderPassFinishFence` 表、Forward 的 `RenderPass(index)` 下标强转、Deferred 的 `GetRenderPassEnum` 映射表与 GBuffer→Geometry 兼容写入，以及 5 处手写 `QueueWaitForCommandList`。
- [x] **P3 部分完成**：修复 `Model::sm_ModelCache` / `Shader::sm_Shaders` 两处无锁数据竞争；删除 `Shader::Find` 里清共享 keyword 的串改逻辑；纹理加载失败不再缓存空句柄并回退洋红默认纹理；非 DDS 分支生成完整 mip 链（CPU 2x2 box filter，逐级 `WriteTexture`）。
- [x] **P4 部分完成**：`Frustum::GetPlanes()` 按脏标记缓存 6 个平面，三个 `Intersects` 改为 const 引用；BVH 剔除循环与阴影 pass 不再重复构造矩阵与平面。
- [x] **修复「越跑越卡」（原有 bug，非本轮引入）**：`D3D12-CommandList.cpp:1656` 把有副作用的
  `InternalCommandList::ReleaseCommandList()` 写进了 `assert(...)`；release 构建下
  `NDEBUG` 使整个表达式不求值，命令列表永不归还复用池。实测 500 帧内池从 0 涨到
  **10999**、`retired/avail` 恒为 0、每帧新建 D3D12 allocator，帧时间 22 → 37 ms。
  移出 assert 后池稳定在 **48**，帧时间稳定在 **3.4–3.7 ms**（基线也快约 5 倍）。
- [x] **修复天空盒显示异常**：非 DDS 贴图生成完整 mip 链后，`SkyboxPass` 沿用源
  `GetDesc()` 的 `mipLevels` 创建 cubemap，但只拷 mip0，导致各向异性采样命中未初始化
  的高 mip。显式 `SetMipLevels(1)` 解决。用户确认画面已恢复正常。
- [x] **P4.1 CPU 侧部分完成**：`UpdateRenderResource` 三处语义严格等价的优化——
  函数内局部 `vector/map` 改为成员并 `clear()` 复用容量；`m_LastFrameObjectIndex`
  由整表赋值改为 `swap`（避免每帧复制 381 项）；BVH 差集由「按值复制整张叶子表
  再 erase」改为「存活集合 + 收集待删节点」，消除每帧 381 项 map 拷贝。
  验证：连续 200 帧 BVH 叶 381 / 存活 381 / 待删 0 / 视锥内 76 / meshData 381 /
  matData 25 全部稳定，剔除语义等价。

### 验收数据（2026-11-13 补）

| 项 | 结果 |
|---|---|
| `xmake build RenderLab` / `RayTracing` | 通过 |
| `RenderLab.exe --validate-project` | exit 0，对象 383 / 有效网格 381 |
| Forward 管线 shader 编译次数 | 67 → **57** → 二次启动 **0** |
| 内存缓存命中 | **10**；磁盘缓存首次写出 **57** 个 `.dxil`，二次启动命中 **57** |
| release 编译参数 | 确认带 `-DNDEBUG` |
| 帧图队列分段 | Forward/Deferred 各 **4** 处跨队列切换，与原 5 处手写 wait 语义对应 |
| 新增验证入口 | `RenderLab.exe --smoke-frames N [--deferred] [--debug-layer]`，真正渲染 N 帧 |
| Forward / Deferred smoke | 各 6–8 帧，exit 0，GPU 空闲，无 device removed |
| 结构性残留 | `SetRenderPassFinishFence` / `RenderPass::` / 手写 wait 均为 **0** |
| pipeline 文件 | 189 / 127 行 → **33 / 34** 行 |

### 验收数据（2026-11-15 补）

- `ShaderIncludeHandler` 冷跑 RenderLab：DXC 编译 **57** 次，磁盘命中 0；同目录二跑编译 **0** 次，磁盘命中 **57**。
- 临时 RayTracing 项目冷跑：项目侧生成 **6** 个 DXIL，25 帧 editor validation 通过，D3D12/DXGI 消息为空。
- `RenderLab --validate-runtime --project Projects\RenderLab\RenderLab.dsmproj`：项目标题、布局路径、项目日志全部通过。
- `RenderLab --validate-runtime --project Projects\RayTracing\RayTracing.dsmproj`：项目标题、布局路径、项目日志全部通过；运行后只更新 RayTracing 的 `Saved/imgui.ini`，RenderLab 布局文件时间与哈希不变。
- RayTracing `Sponza.dsmscene` 已迁移到稳定 `meshKey` 格式（401 个网格键，保留原 Light），项目加载与 1 帧 smoke 通过。
- `TemporalAATests` 已改用 RenderGraph 执行 TAA/MotionVector，并覆盖 barrier 合并；数值与 D3D12 debug layer 双通过。
- `Tools/CheckShaderIncludes.ps1` 与 `Tools/dsm.ps1 check`：所有 shader include 均为合法虚拟根，目标文件存在且不越界。
- 虚拟 include 冷跑 RenderLab：编译 **57** 次；同目录二跑编译 **0**、磁盘命中 **57**。
- 虚拟 include 临时 RayTracing 项目：生成 **6** 个项目侧 DXIL，25 帧 editor validation 通过，D3D12/DXGI 消息为空。
- Forward 8 帧 / Deferred 4 帧 debug-layer smoke 通过，渲染期 D3D12 ERROR 0；TemporalAATests 全部数值与 debug layer 通过。

### 下一步

- [ ] P2 未完成判据：pass 目录仍有 **38** 处 `RenderResource::GetInstance`、**47** 处 `GetCommonTexture`。自动屏障与 transient 池已有基础设施，但真实 pipeline 纹理尚未完成所有权迁移；资源别名仍未做。详见 `2026-11-13-RenderGraph.md` 的 RG-4。
- [ ] P2 后续：合并同队列连续 pass 到共享 cmdlist 以减少提交次数。当前每个 pass 仍独立提交，因为 `CommandList::Close()` 会做 state cache 清理与 volatile buffer 释放，合并录制需画面级验证。
- [ ] P3 剩余：`AssetManager`、`.dsdmat` 材质资产、`MaterialInstance`、编辑器多子网格材质 UI、`forceSRGB` 接材质槽。
- [ ] P4 剩余：GPU 侧增量上传（去掉每帧 `WriteBuffer` 全量上传）、instancing / `ExecuteIndirect`、HZB 遮挡剔除。
  **GPU 侧增量上传有前置约束**：`m_LastFrameMeshBuffer` 是 MotionVector 的输入，
  `UpdateRenderResource` 每帧先 `CopyBuffer(meshBuffer → lastFrame)` 再写本帧数据。
  若按「内容未变则整帧跳过」实现，lastFrame 会停在旧值并产生虚假运动矢量；
  只能保留每帧 CopyBuffer、单独跳过 WriteBuffer，收益有限且时序更复杂，
  需要与 MotionVectorPass 一起重新设计。CPU 侧部分已完成，见上。
- [ ] **材质落盘不能单独补**：`Serializer.h` 的 `assetPath` 分支不序列化材质，但材质是通过 `sm_ModelCache` 共享的 `shared_ptr<Material>`。只补序列化会把"改一个模型实例的材质影响全部实例"（发现 #4）固化到磁盘。必须先做 `MaterialInstance` / 按实例克隆材质，再改序列化，否则是负收益。
- [ ] **`forceSRGB` 不能单独接**：`LitPass.hlsl:78` 与 `GBufferPass.hlsl:83` 采样 `baseColor` 后直接当线性值用，全链没有 `SRGBToLinear`。给 `kBaseColor` / `kEmissive` 传 `forceSRGB` 会让画面整体变暗，且与 `ToneMapping.hlsl:78` 的 `LinearToSRGB` 耦合，属于需要同机位肉眼比对的调色决策。`TextureManager` 侧的格式选择已打通，待与色调映射一起定。

### 当前阻塞

无。当前改动可编译可运行，尚未提交。

### P2 实现取舍（重要）

原计划的"全帧合并成少数 command list"没有照字面实现。原因是 `LightingPass`（内含 `Shadows` 的 3 次 Graphics 提交）与 `PostEffectManager`（内部多次 Compute 提交）不是纯录制 pass，无法并入共享 cmdlist；且 `--validate-project` 不渲染帧，合并录制的资源状态错误无法自动验证。因此本阶段选择**零行为变化的编排层重构**：帧图接管顺序与同步，每个 pass 仍独立提交。收益是删掉整张 fence 表与两张下标映射表、消除两条管线 80% 重复，而非减少提交次数。

## 意外与发现 (Surprises & Discoveries)

1. **整套 shader 缓存层是死代码**。`Shader::GetPass` 只被 `Material::FindPass` 调用，而后者全仓零调用点；`sm_CompiledShaders`、`ShaderPass`、`EnableKeyword` 全部从未执行。
2. **同一文件被重复编译**。`LitPass` 在不透明与透明两处各实例化一次，各自编译 10 个变体，`LitPass.hlsl` 实际编译 20 次。
3. **模型实例的材质改动不落盘**。带 `assetPath` 的分支根本不序列化材质（`Serializer.h:555-565`），重启即丢。
4. **改一个材质会串改所有同模型实例**，因为 `sm_ModelCache` 让它们共享 `shared_ptr<Material>`。
5. **两处数据竞争**：`Model::sm_ModelCache` 与 `Shader::sm_Shaders` 都是无锁 `unordered_map`，而 `Model::ProcessMaterial` 在 `std::async` 里调用 `Shader::Find`。
6. **纹理加载不生成 mip**。stbi 分支只出 1 级 mip，`MipmapPass` 只被后处理使用，导入路径完全不经过它。
7. `Docs/ExecPlans/Active/2026-06-27-DeferredRenderPipeline.md` 状态写 `completed` 却仍在 `Active/`，未归档。
8. **去掉 `-Od` 立刻暴露一个隐藏依赖**：`TaaPass.hlsl:54` 把 `offset` 当函数参数传给 `SampleLevel`，而硬件 offset 要求调用点是立即数。`-Od` 下 DXC 内联后碰巧能过，开优化后直接编译失败，连带 17 个 PSO 创建失败。改为 uv 偏移后解决。
9. **迁移 `LitPass` 时把 tangent / no-tangent 变体映射写反**，自查时发现：原代码 `LitPS` 带 `USE_TANGENT`、`LitPSNoTangent` 不带，第一版迁移整个反了。若未发现会导致有切线网格的法线贴图失效。
10. **手写跨队列 wait 恰好等于队列切换点**。两条管线各 4 处（`SSAO` / `Lit` 或 `DeferredLighting` / `PostEffect` / `Final`），正好对应 `G→C→G→C→G` 的 4 次切换，因此帧图自动推导是等价替换，不需要额外依赖声明。
11. **`--validate-project` 不渲染帧**，只能验证加载与 PSO 创建，P0 的 TaaPass 编译失败就是在这里暴露的；但资源状态、跨队列同步错误抓不到。为此新增 `RenderLab.exe --smoke-frames N [--deferred] [--debug-layer]`，可真正渲染 N 帧并等待 GPU 空闲。
12. **非 DDS 分支原有数据布局错误**：`stbi_load(...,4)` 恒返回 4 通道 8-bit（4 B/px），`stbi_is_hdr` 却切到 `RGB32_FLOAT`（12 B/px），`WriteTexture` 会按 12 B/px 读源数据而越界。项目内无 `.hdr` 贴图故未暴露，生成 mip 时一并修正为 `RGBA8_UNORM` / `SRGBA8_UNORM`。
13. **D3D12 验证消息未进 stdout**：`Device` 只调用 `EnableDebugLayer()` + `SetEnableGPUBasedValidation(true)`，没有注册 `ID3D12InfoQueue` 消息回调，验证消息走调试器。因此 `--debug-layer` 的"零错误"实际含义是「无崩溃、无 device removed」，不是「零验证错误」。
14. **smoke 首版 Segfault**：直接调 `renderer->Render()` 会跳过 `editor.StartEditor()`，ImGui 上下文未建立，而 `RenderUI` 无条件调 `ImGui::Begin`。改为走 `DSMEditor::RunFrame()`，且不调 `ShutDownEditor` 以免验证过程写回项目文件。
15. **`assert` 里放有副作用的调用是致命的**。`Executed()` 把
    `ReleaseCommandList()` 放进 `assert`；release 下 `NDEBUG` 让表达式不求值，命令列表
    泄漏。排查方法是逐层分段计时：CPU 更新段稳定 → 帧图段劣化 → 逐 pass 计时发现
    **所有**创建 cmdlist 的 pass 同步变慢、唯独不创建 cmdlist 的 `FinalPass` 稳定
    （0.05 ms），据此锁定命令列表池而非某个具体 pass。
    **全仓排查（139 处原生 assert）后确认同类共 2 处**：另一处是
    `PlacedResourceAllocator::ReleaseResource` 里的 `assert(page->ReleaseResource(...))`
    （release 下资源永不从 page 释放、page 永不回收），已同样修复。该类是全仓无调用方
    的死代码，暂无实际影响；`DSM_ASSERT` / `DSM_CORE_ASSERT` 宏永远求值，无此问题。
16. **给贴图加 mip 会波及所有复用 `GetDesc()` 的下游**。`SkyboxPass` 用第一张源贴图的
    desc 构造 cubemap，`mipLevels` 被连带改成完整链但只拷 mip0。以后改 `TextureDesc`
    默认值要先 grep 所有 `GetDesc()` 复用点。
17. **`Project::LoadProject()` 会无条件 `SaveProject()`**（`Project.cpp:155`），
    因此 `--validate-project` / smoke 每次运行都会把场景重新序列化写盘，改变
    `meshKey` 与 `localBounds`。本轮据此污染过 `Untitled.dsmscene`，已恢复；
    备份在 `.workbuddy/backup/Untitled.dsmscene.{before-p41,after-smoke}-*.dsmscene`。
    **以后跑验证前先备份场景文件，跑完检查 `git diff` 并恢复**。
18. **GPU 侧增量上传不能简单按「内容未变跳过整帧」**：`m_LastFrameMeshBuffer`
    由每帧 `CopyBuffer(meshBuffer → lastFrame)` 维护，跳过会让 lastFrame 停在旧值，
    MotionVector 产生虚假运动矢量。需与 `MotionVectorPass` 一起重新设计。
19. **旧 RayTracing Sponza 已混入无法可靠恢复的 `meshIndex` 数据**：当前模型枚举顺序变化后，
    `ResolveLegacyMeshIndex` 会正确拒绝名称与局部包围盒指向不同网格的场景。修复方式是重新保存带稳定
    `meshKey` 的场景，而不是放宽校验；本轮已在保留原 Light 的前提下完成迁移。
20. **DXC 会在调用 include handler 前改写以 `/` 开头的 include 路径**：它会先把虚拟路径拼到当前
    shader 所在目录后面，嵌套 include 时甚至会出现多个 `/EngineShaders/` 段。handler 必须从路径中
    最后一个虚拟根标记开始截取，再交给 VFS。
21. **DXC 编译失败不一定返回空 `IDxcBlob`**：必须显式检查 `IDxcResult::GetStatus`。之前只打印
    `DXC_OUT_ERRORS` 仍可能拿到非空字节码，形成“日志报错但项目验证通过”的假阳性；本轮已修复。

## 决策记录 (Decision Log)

### D1：先做 Shader 链，后做帧图

决定：P1 排 P2 前面。

原因：Shader 链改动局限在 `ShaderCompiler` 与 pass 构造处，不依赖结构改造；且它同时改善启动时间与运行性能，是唯一"改完立刻能感知"的一段。帧图是更大的结构工程，放在它后面不影响收益兑现。

### D2：删除 keyword 体系而不是接入

决定：删除。只保留 `ShaderCache`。

原因：`GetPass` / `ShaderPass` / keyword 全仓零调用，接入等于同时维护两套 key 体系。材质 keyword 的正确位置是材质实例（P3），不是共享的 `Shader`。

### D3：磁盘缓存先自建 blob，后考虑 pipeline library

决定：先按内容哈希存 DXIL 到 `Intermediate/ShaderCache/`。

原因：`ID3D12PipelineLibrary` 能把 PSO 创建开销一并缓存，但它与 D3D12 强绑定、序列化格式不可控，且需要处理 driver 版本失效。先用简单 blob 验证收益，再决定是否升级。

### D4：材质不做表达式图

决定：不做。

原因：表达式图需要节点编辑器、图到 HLSL 的代码生成、以及材质的 shader 侧生成接口。这三项的工作量超过本计划其余部分总和，而当前 6 个贴图槽 + 7 个标量的表达能力对一个自研引擎足够。

### D5：资产层从纹理与模型起步，不一步接管全部

决定：`AssetManager` 先接管 `TextureManager::s_Textures` 与 `Model::sm_ModelCache`。

原因：这两处已经有静态缓存与引用语义，收编成本最低；shader 缓存走 P1 的独立路径，不必挤进同一套句柄体系。

### D6：依赖顺序不可打乱

1. P1 的 shader 统一缓存必须先于 P2 帧图的 pass 迁移，否则每迁移一个 pass 都带一份重复编译。
2. P2 的延迟释放队列必须先于 P3 的资产卸载，否则卸载时机不安全。
3. P3 的资产层必须先于材质资产的序列化改造，否则材质路径无处保存。

### D7：`TaaPass` 用 uv 偏移替代硬件 offset

决定：`SampleColor` 去掉 `int2 offset` 参数，3×3 邻域改为 `uv + float2(i,j) * gTexelSize`。

原因：硬件 offset 要求立即数，而它经过函数参数传递后不满足；用整纹素 uv 偏移语义等价，且不再受编译优化级别影响。这是去掉 `-Od` 后必须做的配套修复。

## 结果与复盘 (Outcomes & Retrospective)

预期结果：

1. 冷启动 shader 编译从约 68 次降到与文件数同量级，二次启动为 0 次。
2. 新增 pass 从改 4 处降到改 1 处。
3. 材质可以存成资产、可以实例化、改动能跨会话保留。
4. 资产有统一句柄与引用计数，卸载与并发加载有明确语义。
5. 绘制调用从 per-submesh 降到 per-batch。

遗留风险：

- P3 的材质序列化改造会改变场景 JSON 结构，需要处理旧场景的兼容读取（一次性迁移，不保留长期 fallback）。
- 磁盘 shader 缓存的 key 必须包含全部 include 的内容哈希，漏一个就会出现"改了 hlsli 但缓存没失效"的问题。这是 P1.4 必须先做的原因。
- P2 迁移期间两条管线可能画面不同，需要逐 pass 比对。

后续建议（不在本计划范围）：

- 归档 `2026-06-27-DeferredRenderPipeline.md`。
- GBuffer 可视化调试模式。
- 材质参数的自动布局（当前靠 `ResourceData.h` 手工对齐 C++ 与 HLSL）。

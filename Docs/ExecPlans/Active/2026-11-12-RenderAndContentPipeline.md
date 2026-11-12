# 渲染与内容管线架构演进（对照 UE）

**状态**: active
**创建日期**: 2026-11-12
**作者**: WorkBuddy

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

完成判据：`xmake build PBR` 与 `xmake build RayTracing` 通过；Release 画面与改动前一致；写坏一个 shader 后编辑器不崩。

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
- PBR 与 RayTracing 画面一致。

### P2：帧图（约 2–3 周）

新目录 `Engine/Source/Runtime/Render/RenderGraph/`，全仓无同名符号。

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

1. `IRenderPass` 改成 `Setup(RenderGraphBuilder&)` + `Execute(RenderGraphContext&)`，不再自己 Create/Execute，不再返回 fence。
2. 拆 `RenderResource`：`FrameContext`（相机、视口、jitter、矩阵、frameIndex）、`RenderScene`（物体、BVH、剔除结果、buffer）、`ImportedResources`（现有 `CommonTextureSlot` 的 11 个槽，枚举保留）。
3. 屏障复用 `StateTracking.RequireTextureState`（语义就是"请求终态"），帧图只算 after 状态。删掉 `RenderPass` 枚举与 `m_RenderPassFinishFence`。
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
xmake build PBR
xmake build RayTracing
xmake run PBR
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

### 下一步

- [ ] 执行 P0 四项。
- [ ] P1 完成后回填编译次数与缓存命中的实测数值。

### 当前阻塞

无。计划已落盘，尚未修改任何源码。

## 意外与发现 (Surprises & Discoveries)

1. **整套 shader 缓存层是死代码**。`Shader::GetPass` 只被 `Material::FindPass` 调用，而后者全仓零调用点；`sm_CompiledShaders`、`ShaderPass`、`EnableKeyword` 全部从未执行。
2. **同一文件被重复编译**。`LitPass` 在不透明与透明两处各实例化一次，各自编译 10 个变体，`LitPass.hlsl` 实际编译 20 次。
3. **模型实例的材质改动不落盘**。带 `assetPath` 的分支根本不序列化材质（`Serializer.h:555-565`），重启即丢。
4. **改一个材质会串改所有同模型实例**，因为 `sm_ModelCache` 让它们共享 `shared_ptr<Material>`。
5. **两处数据竞争**：`Model::sm_ModelCache` 与 `Shader::sm_Shaders` 都是无锁 `unordered_map`，而 `Model::ProcessMaterial` 在 `std::async` 里调用 `Shader::Find`。
6. **纹理加载不生成 mip**。stbi 分支只出 1 级 mip，`MipmapPass` 只被后处理使用，导入路径完全不经过它。
7. `Docs/ExecPlans/Active/2026-06-27-DeferredRenderPipeline.md` 状态写 `completed` 却仍在 `Active/`，未归档。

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

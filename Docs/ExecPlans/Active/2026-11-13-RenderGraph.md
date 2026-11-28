# RenderGraph 实现设计（重做 P2 核心）

日期：2026-11-13
状态：active（RG-0 至 RG-3 已落地，RG-4 资源所有权迁移未完成）
关联：本计划替代 `2026-11-12-RenderAndContentPipeline.md` 的 P2 章节第 6 步及以后的内容。
该文档 P2 的第 1–5 步已交付（FrameContext、队列分段执行、删 fence 表），但那是**编排层**，
不含本文档定义的任何核心能力。本文档是欠账部分的完整设计。

## 0. 背景：当前实现缺什么

现有 `Engine/Source/Runtime/Render/Renderer/RenderGraph.{h,cpp}` 的实质：
`vector<unique_ptr<IRenderPass>>` + 顺序遍历 + 队列切换处插 fence wait。
没有资源模型，pass 之间通过 `RenderResource::GetCommonTexture(slot)` 单例隐式耦合，
屏障手写在各 pass 内部。

对照工业界 FrameGraph（Frostbite）/ RDG（UE5），缺失的核心能力：

| 能力 | 现状 | 本文档对应章节 |
|---|---|---|
| 三阶段 Setup/Compile/Execute | 只有 Execute | §3 |
| RenderGraphBuilder（声明读写） | 无 | §3.2 |
| 图结构（资源为边、pass 为节点） | 线性数组 | §2、§3.3 |
| Pass 剔除（culling） | 无 | §3.4 |
| Transient 资源池 / 复用 | 全部常驻，`RenderResource` 统一创建 | §3.6 |
| 屏障自动推导 | 手写在 10+ 个 pass 内 | §3.7 |

## 1. 目标与完成判据

**目标**：pass 只声明「读什么、写什么、用什么队列」，资源的创建、复用、状态转换、
生命周期、pass 存活性全部由 RenderGraph 推导。

**总判据**（全部满足才算完成，不允许收窄后标完成）：

1. `RenderResource::GetCommonTexture` / `CommonTextureSlot` 在 pass 代码中的调用点为 0
   （`grep -rn "GetCommonTexture" Engine/Source/Runtime/Render/Renderer --include="*.h" --include="*.cpp" | grep -v RenderResource` 为空）。
2. 每个 pass 的读写通过 `RenderGraphBuilder` 声明，图可按引用计数剔除无消费者 pass
   （有自动化测试证明剔除发生，见 §6 RG-1 判据）。
3. 帧内 transient 纹理由池分配，`ITexture::Create` 每帧调用次数显著下降（有统计对比）。
4. pass 间的手写 `SetTextureState` 全部删除，屏障由 graph 按声明推导；
   双管线 smoke + debug layer（**含 info queue 回调**）零 ERROR 消息。
5. 双管线（Forward / Deferred）功能不回退，画面由用户同机位确认。

## 2. 资源模型

### 2.1 三类资源

| 类别 | 含义 | 例 | 生命周期 |
|---|---|---|---|
| transient | 帧内创建、帧内消费 | Normal、SSAO、后处理中间纹理 | [firstUse, lastUse]，帧内 |
| persistent | 跨帧存活，内容跨帧有效 | TAA history、阴影贴图缓存 | 跨帧，resize 时重建 |
| imported | 由外部创建，graph 只引用 | backbuffer、上传完毕的贴图 | 外部管理 |

现状的 `CommonTextureSlot` 共 10 项：Color / Depth / Normal / Noise / SSAO /
DirectionalShadowMap / OtherShadowMap / MotionVector / AlbedoMetallic / MaterialAttributes。
收编映射：Normal、SSAO、MotionVector、AlbedoMetallic、MaterialAttributes → transient；
Color、Depth → transient（每帧全尺寸重建无损失，且可被池化）；
Noise → imported（加载后不变）；阴影贴图 → transient（每帧重渲）；
TAA 的 `m_HistoryColorTex`（现为 TaaPass 成员）→ persistent，收归 graph 持有，
pass 通过句柄引用。

### 2.2 句柄

```cpp
struct RGTextureHandle { uint32_t id = UINT32_MAX; };   // 帧内资源表索引
struct RGBufferHandle  { uint32_t id = UINT32_MAX; };
```

帧内资源表每帧清空重建（声明关系本来就是每帧的）；物理资源由池跨帧持有。
句柄只在帧内有效，跨帧持久引用用 `PersistentResourceID`（字符串名，如 "TAA.History"）。
不做 generation 计数——句柄生命周期被帧边界严格限制，误用风险低。

### 2.3 资源节点

```cpp
struct RGTextureNode {
    std::string name;
    TextureDesc desc;
    TextureHandle physical;        // Compile 阶段由池填充
    RGResourceKind kind;           // transient / persistent / imported
    int producer = -1;             // 写它的 pass 序（-1 = imported/外部）
    int firstUse = INT32_MAX, lastUse = -1;  // 存活 pass 序区间
    uint32_t readCount = 0;        // culling 用引用计数
};
```

## 3. 三阶段

### 3.1 总流程

```cpp
// RenderPipelineBase::Render()，每帧
graph.NewFrame(frameContext);
graph.ImportExternalResources();      // backbuffer 等，每帧 re-import
for (auto& pass : m_Passes)           // pass 列表仍由管线按序注册
    graph.AddPass(*pass);             // 内部调 pass->Setup(builder)
graph.Compile();
graph.Execute();
```

### 3.2 Setup 阶段：Builder API

```cpp
class RenderGraphBuilder {
public:
    RGTextureHandle CreateTexture(const TextureDesc&, const char* name);          // transient
    RGTextureHandle ImportTexture(TextureHandle, const char* name);               // imported
    RGTextureHandle GetPersistent(const char* name, const TextureDesc&);          // 不存在则建
    void Read(RGTextureHandle, ResourceStates);      // 声明读 + 期望状态
    void Write(RGTextureHandle, ResourceStates);       // 声明写 + 期望状态
    void NeverCull();                                 // 有外部副作用（present、写 imported）
};
```

pass 侧接口演进：

```cpp
struct IRenderPass {
    // 新接口。默认空 Setup = 「不透明节点」：不参与 culling、不参与自动屏障，
    // 走旧的独立提交路径——这是逐 pass 迁移期间的兼容回退。
    virtual void Setup(RenderGraphBuilder&) {}
    virtual void ExecutePass(RenderGraphContext& ctx) = 0;   // 录制命令
    virtual CommandQueueType GetQueueType() const { return CommandQueueType::Graphics; }
    virtual void OnResize(GraphicsRenderer&, uint32_t, uint32_t) {}
};
```

`RenderGraphContext` 传给 ExecutePass：`ICommandList&`、
`GetTexture(RGTextureHandle) -> TextureHandle`（解析物理资源）、`FrameContext`。
pass 在 ExecutePass 里**只许**用声明过的句柄解析资源——builder 记录声明集，
ExecutePass 里解析未声明句柄时 assert。这把「声明与使用一致」变成可检查的不变量。

旧的 `uint64_t Render(GraphicsRenderer&, float)` 在 RG-4 全量迁移完成后删除。

### 3.3 图结构

不建显式邻接表。pass 数组即节点序列（注册顺序 = 执行顺序，与 FrameGraph/RDG 一致，
**不做拓扑排序**——理由见 §8）。边隐含在资源节点里：`producer` + `readCount` +
每个资源的 reader 列表。culling、生命周期、屏障推导所需信息全部可从这两张表
（pass 表、资源表）推导，邻接表是冗余表示。

### 3.4 Compile 阶段：culling

```
1. 遍历全部 pass 的声明：read → 资源 readCount++；write → 记录 producer。
2. imported / persistent 资源 readCount 视为无穷大（外部或下一帧必然消费）。
3. 逆序遍历 pass：若 pass 无 NeverCull 标记，且其写集中所有资源 readCount == 0
   → 剔除；剔除时将其读集中资源的 readCount--（可能级联剔除上游）。
4. 输出存活 pass 列表 + 剔除名单（日志）。
```

验证要点：剔除名单必须可见（`--smoke-frames` 时打印），否则「culling 生效」无法断言。

### 3.5 Compile 阶段：生命周期

```
正序遍历存活 pass：对每个声明资源，
    firstUse = min(firstUse, pass序); lastUse = max(lastUse, pass序)
persistent / imported 不参与。
```

### 3.6 Compile 阶段：transient 池

第一轮**只同 desc 精确匹配复用**，不做堆级 aliasing（`ID3D12Heap::CreatePlacedResource`
级别的内存重叠）——后者要处理放置对齐与状态继承，且 `PlacedResourceAllocator`
目前是死代码，启用它是独立工作项。

```
池键 = hash(TextureDesc)（尺寸/格式/mip/array/flags 全字段）
分配：按帧序处理资源，从对应桶取一个「lastUse < 本资源 firstUse」的空闲物理纹理；
     无则 CreateTexture。
释放：帧末全部归还池（不析构），池容量上限防膨胀（超限按 LRU 淘汰）。
```

收益预期：当前 Bloom 的中间纹理、SSAO 的 tmp、MotionVector 等每帧/每次 resize
分散创建；池化后跨帧复用。统计口径：池命中率、每帧 `CreateTexture` 次数、
池持有总字节——`--smoke-frames` 结束时打印，作为 RG-3 判据。

### 3.7 Compile 阶段：屏障推导

**粒度决策：graph 只管 pass 边界的状态，pass 内部的多步读写自理。**
理由：Bloom 的迭代链、GaussianBlur 的乒乓、Shadows 的多次提交都在 pass 内部
交替 UAV/SRV，把它们拆成 graph 节点是 RG-4 之后的独立重构（拆细 pass），
不混入本轮。因此 pass 的声明语义是：

- `Read(h, state)`：进入本 pass 时资源须处于 `state`。
- `Write(h, state)`：进入本 pass 时资源须处于 `state`（如 RenderTarget /
  UnorderedAccess / DepthWrite），离开时也保持该状态。
- pass 内部手写屏障只允许把资源临时切到别的状态，**退出前必须切回声明的最终
  状态**——迁移每个 pass 时人工核对这一点，列入 checklist。

推导规则（逐存活 pass，维护「资源 → 当前状态」表，初始 = imported 的初始状态 /
transient 首用无需 barrier）：

| 上一状态 | 目标状态 | barrier？ |
|---|---|---|
| 同 | 同 | 否 |
| 读类（SRV/DepthRead/CopySource） | 读类 | 否 |
| 任意 | 写类（RT/DSW/UAV/CopyDest） | 是 |
| 写类 | 任意 | 是 |

执行侧：pass 录制前，graph 对其声明集逐个 `SetTextureState(物理纹理, 目标状态)`。
本引擎 `ICommandList::SetTextureState` 是延迟提交模型（`CommitBarriers` 才生成
D3D12 barrier），且 cmdlist 内部有状态跟踪去重——同 cmdlist 内重复声明零开销。
跨队列段切换时 cmdlist 状态缓存被 `Close()` 清掉，所以每段首 pass 全量重新声明即可，
语义自然正确。

### 3.8 Execute 阶段

沿用现有的队列分段执行器（连续同队列 pass 分段、段间 fence wait——
这是上一轮已验证有效的部分，保留）：段内逐存活 pass：
`应用屏障 → ExecutePass(ctx) → 段末提交`。被剔除 pass 不执行。

## 4. 与现有代码的对接

### 4.1 RenderResource 收编

`RenderResource` 目前混合了四类职责：公共纹理表（收编进 graph）、GPUScene 缓冲
（meshData/materialData/lightBuffer，per-frame 结构化缓冲）、采样器表、BVH/对象索引。
本轮只收编公共纹理表与 TAA history；GPUScene 缓冲的 graph 化（RGBuffer）放后续，
采样器/BVH 不属于资源调度，不动。

`RenderResource::CreateCommonTextures()` 当前的统一创建逻辑改为：transient 部分删除
（graph 池管），Noise 改为加载后 import。

### 4.2 FrameContext 扩展

补充：jitter（当前 TAA 内部自己算）、`viewProj` / `prevViewProj`（MotionVector、TAA
共用，现在各 pass 各自从 camera 抓）。pass 迁移时逐个改从 FrameContext 读。

### 4.3 阴影与 LightingPass 的边界

`LightingPass` 内含 `Shadows`（Graphics 队列写阴影贴图）+ 自身 Compute 光照剔除。
迁移时 Shadows 拆为独立 graph pass（它本来就是独立提交），声明写 DirectionalShadowMap /
OtherShadowMap；LightingPass 声明读之。这是队列分段里唯一的「段内跨队列」特例
（Lighting 段内部嵌 Graphics 工作），迁移顺序上 Shadows 必须先于 LightingPass。

### 4.4 PostEffectManager

Bloom/ToneMapping 的内部链本轮不拆。PostEffectManager 作为单个 pass 声明
`Read(Color as SRV) / Write(Color as UAV)`——进入和退出状态分明，内部乒乓自理。
`IPostEffect` 接口不动。

## 5. 前置工作：D3D12 验证消息接进日志

当前 `Device` 只 `EnableDebugLayer()` + GPUBasedValidation，没有注册
`ID3D12InfoQueue` 回调，「零错误」无从断言。RG-2 之前必须完成：

- `ID3D12InfoQueue1::RegisterMessageCallback` 注册回调，Severity ≥ Warning 转发到
  `DSM_CORE_ERROR` / `DSM_CORE_WARN`；
- `--smoke-frames` 结束时断言本帧运行期零 ERROR 消息；
- 已知噪音消息按 ID 白名单过滤（白名单写在代码里，逐条注明原因）。

## 6. 迁移计划与每步判据

每步结束必须：`xmake build PBR` + `xmake build RayTracing` 通过 +
双管线 smoke（含 debug-layer）无回归。**判据一律是功能性的，不接受「exit 0」
作为唯一判据。**跑验证前备份 `Projects/PBR/Content/Scenes/Untitled.dsmscene`，
跑完 `git diff --quiet` 检查并恢复。

### RG-0 前置：info queue 回调（§5）

判据：人为制造一个状态错误（临时代码，验完删除）能在日志看到 D3D12 ERROR 消息。

### RG-1 基础设施 + 单 pass 试点

内容：资源表/句柄/builder/culling/生命周期/三阶段骨架；现有队列分段执行器并入
Execute；**不引入自动屏障**（声明只喂 culling 与生命周期，屏障仍手写）；
不透明节点回退机制。试点：`SkyboxPass`（读写 Color/Depth，无内部链，最简单）+
`MotionVectorPass`（读 Depth 写 MotionVector，验证跨 pass 资源边）。

判据：
1. 人为加一个「写出但无人读」的临时 pass，Compile 后日志显示其被剔除；
   临时 pass 的输出被另一 pass 读后，不再剔除。双向断言后删临时代码。
2. 打印全资源生命周期表，与 §7 读写矩阵人工核对一致。
3. 双管线 smoke 无回归。

### RG-2 自动屏障

内容：§3.7 推导逻辑；按依赖序逐个 pass 迁移（迁移一个删一处手写屏障）：
Shadows → MotionVector → SSAO → GBuffer/Geometry → Lighting → Lit → Skybox →
DeferredLighting → TAA → PostEffect。

判据：每迁一个 pass，debug-layer smoke 零 ERROR；全部迁完后 pass 代码内
`SetTextureState` 调用点仅剩 pass 内部乒乓类（逐条列出清单人工确认）。

### RG-3 transient 池

内容：§3.6；Normal/SSAO/MotionVector/GBuffer 两张/后处理中间纹理收编为 transient；
TAA history 收编为 persistent。

判据：池统计打印（命中率、每帧 CreateTexture 次数、池字节数）且命中率在
第二帧起 ≈100%；resize 后无泄漏（池随 resize 失效重建，字节数稳定）；
双管线 smoke 无回归。

### RG-4 全量迁移 + 清理

内容：删 `IRenderPass::Render` 旧接口与不透明回退；删 `CommonTextureSlot` /
`GetCommonTexture`；`RenderResource` 瘦身为 GPUScene + 采样器 + BVH；
FrameContext 补齐。

判据：总判据 §1 全部满足。

### 迁移期纪律

- 每步单独可编译、可运行、可回退（git 粒度按 pass）。
- pass 迁移 checklist：声明覆盖全部 `GetCommonTexture`/framebuffer 取纹理点；
  内部乒乓退出状态核对；framebuffer desc 里的纹理来源改为 builder 句柄
  （当前 SSAOPass 从 `GetFramebuffer()->GetDesc().depthAttachment` 拿 depth，
  这类隐式耦合全部改为显式声明）。

## 7. 读写声明矩阵（初版，迁移时以实际代码为准复核）

Forward 管线（Deferred 差异在备注）：

| Pass | 队列 | 读 | 写 | 备注 |
|---|---|---|---|---|
| GeometryPass | G | — | Normal(RTV), Depth(DSV) | Deferred 用 GBufferPass |
| GBufferPass | G | — | AlbedoMetallic, Normal, MaterialAttributes(RTV), Depth(DSV) | Deferred 专有 |
| MotionVectorPass | G | Depth(SRV) | MotionVector(RTV) | |
| SSAOPass | C | Normal, Noise, Depth(SRV) | SSAO(UAV) | 内部 GaussianBlur 乒乓自理；depth 当前取自 framebuffer desc（隐式耦合，须改） |
| Shadows（从 LightingPass 拆出） | G | — | DirShadowMap, OtherShadowMap(DSV→SRV) | 多次提交，内部自理 |
| LightingPass | C | Depth, DirShadowMap, OtherShadowMap(SRV) | 光照 cull buffer（GPUScene 侧，本轮不 graph 化） | |
| LitPass opaque | G | SSAO, DirShadowMap, OtherShadowMap(SRV) | Color(RTV), Depth(DSV) | Forward 专有 |
| DeferredLightingPass | G | AlbedoMetallic, Normal, MaterialAttributes, Depth, SSAO, 阴影×2(SRV) | Color(RTV), Depth | Deferred 专有 |
| SkyboxPass | G | 天空盒 cubemap（pass 成员，import） | Color(RTV), Depth | |
| LitPass transparent | G | 同 opaque | Color(RTV), Depth(DSV read) | Forward 专有 |
| TaaPass | G | Color, MotionVector, Depth(SRV), History(persistent 读) | Color(回写), History(写) | 内部 curr/history 拷贝自理 |
| PostEffectManager | C | Color(SRV) | Color(UAV) | 内部 Bloom/ToneMapping 链自理 |
| FinalPass | G | — | — | 仅 GC；NeverCull |

## 8. 明确不做（及理由）

1. **不做拓扑排序**：注册顺序即执行顺序。FrameGraph/RDG 同样保持声明序；
   当前 pass 链是手工排好的正确顺序，重排只引入风险。
2. **不做堆级 aliasing**：第一轮同 desc 复用；`PlacedResourceAllocator` 是死代码，
   启用并验证它是独立工作项。
3. **不做多线程录制**：命令列表池持全局锁，多线程无收益；先无此需求。
4. **不做 async compute 自动提取**：队列仍由 pass 显式声明；自动提取需要
   资源粒度的不变量分析，超出现有 10 个 pass 的收益。
5. **不拆 PostEffect 内部链 / GPUScene 缓冲不 graph 化**：见 §4.3/§4.4，后续独立项。
6. **不接 Vulkan**：本引擎只有 D3D12 后端，抽象按 D3D12 语义设计，不预留空接口。

## 9. 风险

| 风险 | 缓解 |
|---|---|
| pass 声明与内部实际读写不一致（漏声明 → 错误屏障/错误剔除） | ExecutePass 里解析未声明句柄即 assert（§3.2）；迁移 checklist 逐项核对 |
| pass 内部乒乓的退出状态漂移 | RG-2 迁移时逐 pass 人工核对 + debug layer 兜底 |
| 池复用导致内容残留（上一使用者的像素被采样到） | transient 语义本就如此（与 UE transient 一致）；TAA history 等需保内容的用 persistent |
| culling 误剔有副作用 pass | NeverCull 显式标记；FinalPass、写 imported 的 pass 默认 NeverCull；剔除名单日志可见 |
| resize 时 persistent 资源尺寸失效 | graph 统一处理 OnResize：desc 变化 → persistent 重建，pass 不再各自处理 |

## 10. 交付物

1. `Engine/Source/Runtime/Render/RenderGraph/` 新目录（句柄/节点/builder/池/图本体），
   现有 `Renderer/RenderGraph.{h,cpp}` 的队列分段执行器并入 Execute 阶段后删除旧文件。
2. 本文档判据对应的验证输出（日志/统计）样例附在实施记录。
3. 旧计划 `2026-11-12-RenderAndContentPipeline.md` P2 章节标注：编排层已交付，
   核心能力以本计划为准。

## 11. 实施记录（2026-11-13 实际执行）

### 11.1 落地清单

| 项 | 状态 | 说明 |
|---|---|---|
| RG-0 验证消息接日志 | 完成 | `ID3D12InfoQueue1::RegisterMessageCallback`；`PBR --debug-layer` 故意造一次非法资源证明通路，再断言渲染期 0 条 |
| RG-1 三阶段 + builder + culling + 生命周期 | 完成 | `RenderGraphTypes/Builder/Context/RenderGraph`；`--rg-culling-test` 双向验证（死 pass 被剔除、被读者引用的 pass 存活） |
| RG-2 自动屏障 + pass 迁移 | 完成（2 个 pass 保持不透明，见 11.3） | 迁移：Geometry/GBuffer/MotionVector/SSAO/LightCull/Lighting/Lit(opaque+transparent)/DeferredLighting/Skybox/TAA/Final |
| RG-3 transient 池 + persistent | 基础设施完成 | `RGTexturePool`：desc 精确匹配复用 + 奇偶双桶（隔帧复用）+ 统计；`--rg-culling-test` 实测第 3 帧起帧命中 100%，常驻稳定 4 张 |
| RG-4 全量迁移 + 清理 | 部分完成 | 见 11.3；`CommonTextureSlot` 的删除未做 |

### 11.2 实现过程中发现并修掉的三处真实缺陷

1. **LightingPass 内嵌 Shadows 缺跨队列等待**：Shadows 在 Graphics 队列提交，
   而 LightingPass 声明为 Compute，原实现直接读阴影图，靠帧末全局 fence 兜住。
   拆分后由 graph 的队列分段自动插入等待。
2. **退出状态必须推导，不能只用声明状态**：pass 的「进入状态」与「退出状态」常常不同
   （GBuffer 写 RT，下一个 pass 读 SRV）。只按声明状态归一会让 compute 列表去执行
   `RENDER_TARGET -> SRV`，而 compute 队列的 `filterComputeQueueStates` 会把
   `RENDER_TARGET` 掩成 `COMMON`，GPU 实际状态与 `ResourceStateTracker` 记录分叉，
   下一次 graphics 侧转换即以错误的前置状态报验证错误。现在 Compile 阶段按
   「之后最近一个访问该资源的存活 pass 的期望状态」推导 `exitState`，转换落在生产者队列上。
3. **compute 侧无法表达的退出状态要跳过**：`PIXEL_SHADER_RESOURCE` / `RENDER_TARGET` /
   `DEPTH_*` 等状态位在 compute 列表上不可表达，若强行发 barrier 会被掩码剥掉。
   现在 compute pass 的退出转换遇到这些状态直接跳过，交给下游 graphics pass 用正确的
   前置状态完成（`RenderGraph.cpp: IsGraphicsOnlyState`）。

### 11.3 与计划的偏差（明确说明，不当作"已完成"）

1. **ShadowsPass 保持不透明节点**（不声明写出阴影图）。原因：`Shadows::Render` 内部
   自行创建并提交多条 command list，而 graph 的声明屏障录制在外层 list、在 pass 返回后
   才提交，两者顺序错位会让屏障前置状态与 GPU 实际状态不符。声明式托管要求
   「一个 pass 一条 list」，Shadows 的多提交需要在后续把它拆成三个节点才可能托管。
   为避免污染，`LightingPass` 被拆成 `LightCullPass -> ShadowsPass -> LightingPass` 三段
   （原实现是一个 pass 内部顺序），阴影槽位分配因此能排在阴影渲染之前。
2. **PostEffectManager 保持不透明节点**。原因同上：`IPostEffect::Render` 的契约是
   「自己 Open/Close 并提交」。要托管必须先把 `IPostEffect` 改成「只录制、由调用方提交」，
   并同步改 Bloom/GaussianBlur/Mipmap/ToneMapping 四个内部链。这一步没做，属于独立工作项。
   代价：TAA 的 Color 退出状态无法被推导，用 `builder.SetExitState(Color, Common)`
   显式交出——跨队列交接先落 `COMMON` 是标准做法，两边队列都能从 COMMON 出发。
3. **`CommonTextureSlot` 未删除**。原因：管线级公共纹理目前由 `RenderResource` 持有，
   在 `OnResize` 里创建，而各 pass 的 BindingSet 也在 `OnResize` 里用这些指针构建并缓存；
   把它们迁成 graph 托管的 transient/persistent，需要 pass 改为在 ExecutePass 里解析物理
   纹理（或监听 graph 的物理纹理变化重建 BindingSet）。这属于「资源所有权迁移」，
   与「自动屏障」正交，且会牵动全部 BindingSet 构建路径，故单列。
   现状的收益损失为零：这些纹理本来就只在 resize 时创建，没有每帧分配。
4. **persistent 只落地了机制，没有真实使用者**。TAA 的 curr/history 仍是 pass 成员，
   原因同 3（BindingSet 在 OnResize 构建）。

### 11.4 Barrier 1008 警告处理

2026-11-15 发现 TAA 单 pass 测试会因为同一批 barrier 内重复描述同一子资源而触发 D3D12 1008。
已在 `D3D12-CommandList::CommitBarriers` 合并同纹理、同子资源的 pending transition：
保留 first-before 与 last-after，中间无 Commit 的重复转换不再提交。`TemporalAATests`
随后从数百条 warning 降为 D3D12 debug layer **PASS**。

### 11.5 验证数据（2026-11-13）

```
# 前向管线，25 帧，debug layer + GPU-based validation
[0]GeometryPass [1]MotionVectorPass [2]SSAOPass [3]LightCullPass [4]ShadowsPass
[5]LightingPass [6]LitPass [7]SkyboxPass [8]LitPass [9]TaaPass [10]PostEffectManager [11]FinalPass
渲染期间 D3D12 验证错误：0 条

# 延迟管线，25 帧，同上
[0]GBufferPass [1]MotionVectorPass [2]SSAOPass [3]LightCullPass [4]ShadowsPass
[5]LightingPass [6]DeferredLightingPass [7]SkyboxPass [8]LitPass [9]TaaPass
[10]PostEffectManager [11]FinalPass
渲染期间 D3D12 验证错误：0 条

# culling 测试（--rg-culling-test）
RenderGraph 剔除 1 个 pass（存活 14 个）: RgTestDeadPass
RGTest.Kept life=[12,13] reads=1   → 被读者引用，存活

# transient 池（--rg-culling-test 逐帧统计）
帧1 Acquire 2 命中 0/未命中 2
帧2 Acquire 2 命中 0/未命中 4
帧3 Acquire 2 命中 2/未命中 4   ← 隔帧复用生效，此后每帧 100% 命中
常驻 4 张 / 4 KB

# 性能（--smoke-timing，200 帧，无 debug layer，CPU 侧 RunFrame）
前向：1.89 ~ 2.16 ms/帧（稳态约 1.95）
延迟：1.92 ~ 2.04 ms/帧（稳态约 1.95）
对比 RG 之前同路径 3.4 ~ 3.7 ms/帧
```

### 11.6 2026-11-15 复核

- `PBR --smoke-frames 25 --debug-layer` 与 Deferred 8 帧 smoke 均通过，渲染期 ERROR 为 0。
- `PBR --rg-culling-test`：死 pass 被剔除，Kept pass 被读者引用后存活；transient 池第 3 帧起继续命中。
- `TemporalAATests` 已迁移到 RenderGraph 路径，TAA 数值、MotionVector 天空速度、全部 shader 选项和 D3D12 debug layer 全部通过。
- 当前结构性残留：`RenderResource::GetInstance` **38** 处、pass 目录 `GetCommonTexture` **47** 处、旧 fence API **0** 处。
- RG-4 仍未完成：真实 pipeline 的 Color/Depth/GBuffer/阴影/TAA history 尚未由 graph 持有；当前 transient 池主要由 culling 测试使用。ShadowsPass 与 PostEffectManager 仍是透明回退节点，原因见 §11.3。

# Pass 参数、Shader 反射与 RenderGraph 自动绑定实施计划

```text
状态：active | 最后更新：2027-01-01
当前里程碑：第一部分已冻结为开发说明与 AI 强制执行合同，尚未开始实现
下一步：执行者按第二部分 M0 核对边界，再进入 M1 Reflection 与缓存 v3
阻塞与待确认：无；任何需要修改 RHI 公共接口或 D3D12 后端的需求都必须停止并另立计划
最近一次有效验证：尚未执行；本轮仅编辑和检查文档
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、本计划第一部分、第二部分「执行者硬约束」
```

日期：2027-01-01

关联计划：

- [RenderGraph V2](2026-11-13-RenderGraph.md)
- [渲染与内容管线架构演进](2026-11-12-RenderAndContentPipeline.md)

本计划分为两个部分：

1. **第一部分：目标实现**。既是开发者设计说明，也是执行 AI 的规范性合同。说明最终要得到什么系统、
   为什么这样设计、Pass 如何编写，以及每个目标文件必须承担的职责、类、函数和接口。
2. **第二部分：具体实施步骤**。供执行 AI 使用，强调修改顺序、允许范围、禁止事项、退出条件和验证证据。

## 第一部分：目标实现 (Target Implementation)

> **规范性声明：**
> 本部分不是背景资料。除明确标注为“示例”“说明”的代码片段外，本部分规定的模块边界、文件路径、
> 类型/函数接口、所有权、生命周期、行为契约和禁止事项都是执行 AI 的硬性约束。第二部分的执行步骤
> 不得弱化、绕过或重新解释这些约束。

### 规范性规则与执行优先级 (Normative Rules)

以下规则适用于本计划的全部实现工作：

1. **第一部分高于第二部分。** 第二部分只规定施工顺序；若步骤与第一部分冲突，以第一部分为准并停止施工。
2. **禁止自行修改合同。** AI 不得自行删除、弱化、改名或重解释第一部分的硬约束来让实现更容易。
   文件/类型改名、职责合并、增加 RHI 依赖或改变语义，必须先得到用户明确批准，并同步更新本计划与决策记录。
3. **示例服从文字。** 代码片段用于说明接口形状和调用关系；若示例与规范化文字不一致，以规范化文字为准。
4. **无法满足即停止。** 如果实现必须修改 RHI、引入 Material 反向依赖、跳过反射校验或伪造验证，
   AI 必须停止相关子任务，并在“进展/阻塞”和“意外与发现”中记录，而不是提交近似实现。
5. **验证与合同绑定。** 每个里程碑退出条件必须同时证明对应硬约束未被破坏，不能只以“项目能编译”作为通过。

#### 硬约束索引 (Non-Negotiable Constraints)

| 编号 | 硬约束 |
|---|---|
| `RHI-01` | 不得为参数/绑定系统新增或重写 `DSMGraphics` 公共 RHI 接口；唯一允许的 RHI 修正是 `ResourceStates` 的 Pixel/NonPixel 对齐（见 2.6），且必须独立提交、独立验证；不得新增瞬态描述符、静态采样器或多根常量块 RHI API |
| `DEP-01` | 依赖只能向下；`DSMRenderCore` 不得依赖 Assets、Material、RenderResource 或 DSMRender 具体 Pass |
| `SHADER-01` | Reflection 必须与 DXIL 来自同一个编译结果并成对缓存；缓存 v3 必须校验 key、schema、checksum 和摘要 |
| `PARAM-01` | Pass 参数必须由聚合结构、PFR 字段名和字段 Traits 描述；Register/Space 由 Reflection 提供；禁止用 RTTI 名作稳定身份 |
| `LAYOUT-01` | Reflection 与参数结构必须完整校验；等价格式必须共享 canonical `IBindingLayout*`；每 Program 最多一个 `RootConstants<T>` |
| `BIND-01` | 只使用现有 `IDevice::CreateBindingSet`；必须采用有界 LRU/预算和 `trackLiveness=true`；不得让 Pool 拥有图资源生命周期 |
| `RG-01` | RenderGraph 核心只处理逻辑访问、依赖、剔除、生命周期和 Barrier；普通 Path 由 Graph 协调 Barrier，并支持 Buffer/UAV |
| `PASS-01` | 保留持久 Pass 对象与 Setup/Execute；普通 Pass 迁移后必须删除旧 Layout/BindingSet/组合缓存，禁止双轨 |
| `ESCAPE-01` | 只有明确列出的特殊路径可以使用旧显式绑定/状态接口；新增 Escape 必须先得到用户确认并更新合同 |
| `VERIFY-01` | 不得跳过关键测试或伪造验证；验证失败必须记录证据，只有满足对应里程碑退出条件才能继续 |

### 摘要 (Summary)

实现完成后，新增普通 Compute Pass 或全屏 Graphics Pass 时：

- 开发者只写 HLSL、一个类型化 C++ 参数结构和正常的 Dispatch/Draw 代码。
- Shader 的资源名、类型、数组长度和 CBV 大小由 DXC Reflection 描述并校验。
- Pass 不再手写 `BindingLayoutDesc`、`BindingSetDesc`、Root Signature 约定和物理资源组合缓存。
- RenderGraph 根据参数类型自动知道读写关系、依赖、剔除、生命周期和 Barrier。
- 底层仍使用当前 `DSMGraphics` 的 `IBindingLayout`、`IBindingSet`、Pipeline 和 CommandList；
  **不要求修改 RHI 或 D3D12 后端**。

这里的“参数结构”只描述一次 Pass 使用哪些资源和数据，不负责提交命令；“自动绑定”只是把参数
转换为现有 RHI BindingSet 并交给现有 `GraphicsState`/`ComputeState`，不引入另一套 RHI。

### 2. 整体渲染架构

#### 2.1 分层与依赖方向

```text
┌──────────────────────────────────────────────────────────────────────┐
│ DSMRender                                                            │
│                                                                      │
│ ForwardRenderPipeline / DeferredRenderPipeline                       │
│ Pass 类：GeometryPass、LitPass、SSAOPass、LightingPass 等              │
│                                                                      │
│ 每个普通 Pass 持有：                                                 │
│   - PassProgram<T>                                                   │
│   - T PassParameters                                                 │
│   - 必要的 PSO 变体、InputLayout、算法状态                            │
└──────────────────────────────────┬───────────────────────────────────┘
                                   │
                                   ▼
┌──────────────────────────────────────────────────────────────────────┐
│ DSMRenderCore                                                        │
│                                                                      │
│ Shader 层                                                            │
│   ShaderCompiler → ShaderCache → ShaderStageReflection                │
│                                                                      │
│ Parameter 层                                                         │
│   ParameterSchema<T> → ParameterBindingModel<T> → PassProgram<T>      │
│   ParameterBindingPool：复用现有 IBindingSet                          │
│   RenderGraphParameterBinding：Declare/Bind/AddComputePass/AddRasterPass│
│                                                                      │
│ RenderGraph 层                                                       │
│   逻辑访问 → 依赖/剔除 → 生命周期 → Barrier Plan → Command Batch       │
└──────────────────────────────────┬───────────────────────────────────┘
                                   │ 只使用公开 RHI 接口
                                   ▼
┌──────────────────────────────────────────────────────────────────────┐
│ DSMGraphics（公共接口不变）                                          │
│ IDevice / ICommandList / IBindingLayout / IBindingSet                │
│ IGraphicsPipeline / IComputePipeline / RootSignature                  │
└──────────────────────────────────┬───────────────────────────────────┘
                                   ▼
┌──────────────────────────────────────────────────────────────────────┐
│ D3D12 实现（本计划不修改）                                           │
└──────────────────────────────────────────────────────────────────────┘
```

依赖必须保持单向：

- `DSMRender` 可以使用 `DSMRenderCore` 和 `DSMGraphics`。
- `DSMRenderCore` 只能依赖 `DSMCore`、`DSMPlatform`、`DSMGraphics` 和私有 `EngineDXC`。
- `DSMRenderCore` 不得包含 `Material.h`、`RenderResource.h` 或具体 Pass 类型。
- Material 系统位于更高层，未来可以复用 Shader Reflection 和参数工具，但不能成为 RenderGraph 的依赖。
- D3D12 实现不知道参数结构、Reflection 或 RenderGraph，只接收已有的 RHI 对象和命令。

#### 2.2 每一层负责什么

**Shader 层**解决“Shader 真正需要哪些资源”。

- 编译阶段从同一个 DXC 结果同时取得 DXIL 和 Reflection。
- Reflection 被转换为不依赖 D3D12/DXC COM 接口的纯 C++ 数据。
- 内存缓存和磁盘缓存同时保存 DXIL 与 Reflection，并保证两者来自同一个编译 key。
- 多阶段 Shader（例如 VS+PS）可以合并成 Program Reflection。

**Parameter 层**解决“Pass 打算怎样使用这些资源”。

- `PassParameters<T>` 使用字段类型表达 SRV、UAV、CBV、根常量、采样器、RenderTarget、Optional 等。
- `ParameterSchema<T>` 用 PFR 取得字段顺序和名称，用字段 Traits 取得语义。
- `ParameterBindingModel<T>` 将 Schema 与 Reflection 对齐，验证类型/大小/数组/visibility，并生成现有
  `BindingLayoutDesc`。
- `ParameterBindingPool` 负责把一帧解析后的物理资源转换为现有 `IBindingSet`，并控制缓存上限。

**RenderGraph 层**解决“执行顺序和资源状态”。

- `DeclareParameters()` 只把参数结构转换成现有 Builder 的读写声明。
- Graph 不知道 PFR、Reflection 或 BindingSet，只处理资源访问、Producer/Consumer、Culling 和 Barrier。
- 普通类型化 Pass 不填写 `ResourceStates`；状态由逻辑用途和队列类型映射。
- 显式 `Read/Write/SetRenderTargets` 继续存在，供 Escape Pass 精确控制。

**DSMRender 层**解决“这个 Pass 的业务与 Pipeline”。

- 持有 Program、参数结构、PSO 变体和算法状态。
- 在 Setup 中填入本帧图句柄，在 Execute 中更新常量并记录命令。
- 仍管理 InputLayout、Blend/Depth/Raster State、permutation 和特殊资源。
- 不管理 BindingLayout、常规 BindingSet 缓存和普通资源 Barrier。

#### 2.3 对象所有权与生命周期

- `PassProgram<T>` 由 Pass 持有，从管线构造期存活到 Pipeline 销毁。
  - 保存编译后的 Shader、Reflection、`ParameterBindingModel<T>`、canonical BindingLayout 和 Pipeline。
- `PassParameters<T>` 由 Pass 持有，跨帧存在但在每帧 Setup/Execute 中重写。
  - 只保存 RG Handle、CPU 常量、Sampler 选择、Optional 标记等，不长期保存图内物理 RHI 指针。
- RenderGraph 持有本帧 Texture/Buffer 节点、物理资源和编译结果。
- `ParameterBindingPool` 持有 BindingSet 的“可淘汰缓存引用”。
- CommandList 在录制时通过现有 `BindingSetDesc::trackLiveness=true` 和 `refResources` 持有“在途引用”。
  - 因此 Pool 可以淘汰缓存项；GPU 尚未完成的 BindingSet 不会提前释放。
- `RenderResource` 继续持有图外长期资源：全局 Bindless DescriptorTable、Scene Buffer、BVH 等。
  - 这些资源通过 `GlobalBindlessTable`、`ImportedResource` 或 `PersistentResource` 显式进入 Pass 参数。

#### 2.4 一次普通 Pass 的完整数据流

**构造期**

```text
ShaderCompileDesc
  → ShaderCompiler 编译 DXIL 并从同一结果提取 Reflection
  → ShaderCache 保存并缓存 DXIL + Reflection
  → PassProgram<T> 读取每个 Stage 的 Reflection
  → ParameterSchema<T> 读取 C++ 字段
  → ParameterBindingModel<T> 校验并生成 BindingLayoutDesc
  → 现有 IDevice::CreateBindingLayout 创建 canonical IBindingLayout
  → 现有 IDevice::CreateGraphicsPipeline/CreateComputePipeline 创建 PSO
```

**每帧 Setup**

```text
Pass::Setup(builder, parameters)
  → 创建/取得 RG Handle
  → 将 Handle 填入字段
  → DeclareParameters(builder, parameters)
  → RenderGraph 得到与现有 Read/Write/SetRenderTargets 相同的 PassDeclaration
```

**每帧 Compile**

```text
RenderGraph::Compile()
  → 建立 Producer/Consumer 版本和依赖
  → 反向剔除无用 Pass
  → 生成生命周期
  → 生成 Texture/Buffer Transition 和 UAV Hazard
  → 保持现有 Command Batch 与跨队列等待
```

**每帧 Execute**

```text
RenderGraph::Execute()
  → 进入 Pass 前应用 Graph 生成的 prologue Barrier
  → ExecutePass(context, parameters)
      → 更新 CPU 常量
      → BindParameters(context, program, parameters)
          → 解析 RG Handle 对应的物理资源
          → 在 ParameterBindingPool 中按完整组合查找/创建 BindingSet
          → 返回 BindingSetHandle 和 RootConstants
      → 使用现有 GraphicsState/ComputeState 绑定
      → Draw / Dispatch / Clear
  → Pass 结束后应用 epilogue Barrier
```

#### 2.5 RHI 边界与后果

现有 RHI 已提供：

- `IDevice::CreateBindingLayout` / `CreateBindlessLayout`。
- `IDevice::CreateBindingSet` 和 `BindingSetDesc`。
- `IDevice::CreateGraphicsPipeline` / `CreateComputePipeline`。
- D3D12 Device 内部把多个 BindingLayout 合并为 RootSignature 并缓存。
- `BindingSetDesc::trackLiveness` 与 CommandList `refResources` 提供在途保活。
- `VolatileConstantBuffer` 根 CBV 和 `ICommandList::WriteBuffer`。
- 单个 `SetPushConstants` 根常量块。
- `SetTextureState` / `SetBufferState` 的显式状态请求。

因此本计划采用以下边界：

- **不新增瞬态描述符 API**。BindingSet 首次创建成本仍存在，但由上层有界缓存复用。
- **不增加静态采样器**。Sampler 继续通过描述符表绑定。
- **不新增第二套 Access 枚举**。Compute Shader Read 按 2.6 对齐 NVRHI 的 Pixel/NonPixel 规则；若本轮坚持不改 RHI，则临时使用 `Common` 并登记技术债。
- **不让一个 Program 含多个根常量块**。布局生成阶段直接拒绝第二个 `RootConstants<T>`。
- **不替换现有 BindingLayout/BindingSet/RootSignature 机制**。新系统只生成它们的描述并缓存对象。
- **不把 D3D12 类型暴露给 RenderCore 公共头**。Reflection 提取和转换留在私有实现中。

#### 2.6 ResourceStates 与 NVRHI 的对齐

RenderGraph 的逻辑访问（Read/Write/RenderTarget/DepthWrite/UnorderedAccess/Copy 等）不是第二套 RHI Access 枚举。它只在 Graph 编译期描述依赖、剔除和 Barrier；进入 RHI 时统一映射为现有 `ResourceStates`。RHI 层以 NVRHI 的状态模型为参考，不新增 `ERHIAccess`。

NVRHI 的做法可以拆成四步：

1. 公共状态是一个后端中立的位掩码，但保留 D3D12 需要的读粒度：

```cpp
enum class ResourceStates : uint32_t
{
    PixelShaderResource    = 0x00000020,
    NonPixelShaderResource = 0x00000040,
    ShaderResource         = PixelShaderResource | NonPixelShaderResource,
    // ...
};
```

2. BindingSet 不直接携带状态；`setResourceStatesForBindingSet` 根据 BindingLayout 的 visibility 推导 SRV 状态：

```cpp
ResourceStates getShaderResourceStateForBindingLayout(IBindingLayout* layout)
{
    bool hasPixel = (layout->getDesc()->visibility & ShaderType::Pixel) != 0;
    return hasPixel ? ResourceStates::ShaderResource
                    : ResourceStates::NonPixelShaderResource;
}
```

Compute Layout 的 visibility 只有 `Compute`，因此只要求 `NonPixelShaderResource`；Graphics Layout 含 `Pixel`，才要求完整的 `ShaderResource`。这样 Compute 队列不会请求 Pixel 位，资源跨队列使用时状态跟踪也能记录精确差异。

3. 状态跟踪器按资源/子资源比较“当前状态”和“要求状态”，不同则向当前线程的 pending barrier 列表追加 `{stateBefore, stateAfter}`；UAV 在连续使用之间自动插入 UAV Barrier；`commitBarriers()` 在 draw/dispatch 前把累积的 Barrier 发到原生命令列表。跨 CommandList 通过 `beginTrackingTexture/BufferState`、`keepInitialState` 或 permanent state 提供入口/出口状态。

4. 各后端只做翻译，不改变语义：

- D3D12：`PixelShaderResource -> D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE`，`NonPixelShaderResource -> D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE`，其余位一一对应；Enhanced Barrier 再映射到 sync/access/layout。
- Vulkan：每个位映射到 `PipelineStageFlags2 + AccessFlags2 + ImageLayout`；`ShaderResource -> eShaderReadOnlyOptimal`，`NonPixelShaderResource -> eAllCommands + eShaderRead`，`PixelShaderResource -> eFragmentShader + eShaderRead`；合并时断言 layout 不冲突，深度 SRV 与 DepthRead 的组合特判为 `eDepthStencilReadOnlyOptimal`。

当前 DSM 的差异：

- `Graphics/Public/GraphicsCommon.h` 的 `ResourceStates` 原先只有一个 `ShaderResource = 0x20`；现已按 NVRHI 对齐为 `PixelShaderResource = 0x20`、`NonPixelShaderResource = 0x40`、`ShaderResource = PixelShaderResource | NonPixelShaderResource`，其后枚举值同步顺延。
- `Graphics/Private/D3D12/D3D12-CommandList.cpp::SetResourceStatesForBindingSet` 按 `BindingSet::GetLayout()->GetDesc()->visibility` 选择 `ShaderResource` 或 `NonPixelShaderResource`，与 NVRHI 的 `getShaderResourceStateForBindingLayout` 一致。
- `CommitBarriers` 在 Compute 队列上过滤 Pixel/RT/Depth 等位；状态跟踪器现在记录精确的单侧状态，不再依赖 `Common` 折中。

目标修正（`RHI-01` 允许的唯一 RHI 小改）：

1. `ResourceStates` 按 NVRHI 对齐：`PixelShaderResource = 0x20`、`NonPixelShaderResource = 0x40`、`ShaderResource = PixelShaderResource | NonPixelShaderResource`，后续枚举值顺延；同步更新 `IsValidResourceState`、只读掩码、D3D12 转换和未来 Vulkan 映射。枚举值变化，所有模块必须全量重编译。
2. `SetResourceStatesForBindingSet` 按 `BindingSet::GetLayout()->GetDesc()->visibility` 选择 `ShaderResource` 或 `NonPixelShaderResource`，与 NVRHI 一致。
3. RenderGraph 的逻辑访问映射：Graphics Read -> `ShaderResource`，Compute Read -> `NonPixelShaderResource`，跨队列先转到 `Common` 并保留 QueueWait；删除普通路径的 `Common` 降级。
4. 不再保留 `Common` 作为普通 SRV 读取的临时降级；`Common` 只用于跨队列转换或明确的初始化状态。

### 3. 期望的编程模型

#### 3.1 开发者需要做什么

新增普通 Pass 的标准流程是：

1. 编写 HLSL，声明实际使用的资源名。
2. 编写 C++ `Parameters` 结构，字段名与 HLSL 资源名一致，字段类型表达用途和策略。
3. 构造期用 `CreateCompute<Parameters>()` 或 `CreateGraphics<Parameters>()` 取得 Program。
4. Setup 中填写 RG Handle，并调用 `DeclareParameters()`。
5. Execute 中更新 CPU 常量，调用 `BindParameters()`，然后使用现有状态接口提交。
6. 如果 Pass 属于 Shadows、DLSS、SBT、多阶段 PostEffect 等特殊路径，则继续使用旧 API。

开发者不再需要：

- 手写每个 SRV/UAV/CBV/Sampler 的 `BindingLayoutItem`。
- 在 C++ 重复填写 HLSL 的 register 或 space。
- 为每个 Pass 写 `BindingCacheEntry` 和按物理资源指针查找的缓存。
- 在普通 Pass 中填写 `ShaderResource`/`UnorderedAccess`/`RenderTarget` 等状态。
- 维护 RootSignature；它仍由 D3D12 Device 根据 canonical BindingLayout 生成。

#### 3.2 Shader 与参数结构

HLSL：

```hlsl
Texture2D<float2> gNormalTex : register(t0);
Texture2D<float>  gDepthTex  : register(t1);
RWTexture2D<float> gSSAOOutput : register(u0);

ConstantBuffer<ShaderResource::SSAOConstants> gSSAOConstants : register(b0);
SamplerState gPointClampSampler : register(s0);
```

C++：

```cpp
struct SSAOParameters
{
    rg::TextureSRV2D gNormalTex;
    rg::TextureSRV2D gDepthTex;
    rg::TextureUAV2D<rg::WriteOnly> gSSAOOutput;
    rg::RootConstants<ShaderResource::SSAOConstants> gSSAOConstants;
    rg::CommonSampler gPointClampSampler;
};
```

字段类型决定逻辑语义：

- `TextureSRV2D` / `BufferSRV`：这是一个读资源。
- `TextureUAV2D` / `BufferUAV`：默认是读写资源；`WriteOnly` 明确为纯写。
- `RootConstants<T>`：通过现有 `SetPushConstants` 提交。
- `DynamicCBV<T>`：每个命令可更新，映射到现有 `VolatileConstantBuffer`。
- `ConstantBuffer<T>`：普通或持久的 CBV。
- `ColorTarget` / `DepthTarget`：RenderGraph 附件，不会成为 Shader Resource，也不参与名称匹配。
- `Optional<T>`：允许为空；空时跳过图访问和对应绑定。
- `GlobalBindlessTable`：引用已有全局 Bindless Layout/DescriptorTable。

首版要求 HLSL 继续显式写 `register/space`。C++ 不重复这些信息；Reflection 给出真实 register/space，
Schema 只给出字段名、逻辑类型和策略。

#### 3.3 构造 Program

```cpp
m_Program = renderer.GetPassPrograms().CreateCompute<SSAOParameters>(
    ShaderCompileDesc{}
        .SetType(ShaderType::Compute)
        .SetMode(ShaderMode::SM_6_6)
        .SetFilename("/EngineShaders/Common/Passes/SSAO.hlsl")
        .SetEnterPoint("SSAOCS"));
```

构造过程失败时，错误必须说明：

- 哪个 Shader virtual path、entry、stage。
- 哪个 C++ 字段与哪个 Shader 资源不匹配。
- 实际类型、期望类型、数组长度、CBV 大小或 visibility 差异。

普通 Pass 只需保存返回的 `m_Program`；不应再保存单独的 `BindingLayoutHandle`。

#### 3.4 Setup：声明资源

```cpp
void SSAOPass::Setup(RenderGraphBuilder& builder, SSAOParameters& p)
{
    m_Normal = m_Geometry.GetNormalHandle();
    m_Depth = m_Geometry.GetDepthHandle();
    m_SSAO = builder.CreateTexture(
        TextureDesc{}
            .SetWidth(m_Width)
            .SetHeight(m_Height)
            .SetFormat(Format::R32_FLOAT)
            .SetIsUAV(true),
        "SSAO.Output");

    p.gNormalTex = m_Normal;
    p.gDepthTex = m_Depth;
    p.gSSAOOutput = m_SSAO;
    p.gPointClampSampler = rg::SamplerSlot::PointClamp;

    DeclareParameters(builder, m_Parameters);
}
```

`DeclareParameters()` 内部只调用当前 Builder 已有能力：

```text
TextureSRV2D     → builder.Read(handle, Graphics→ShaderResource / Compute→NonPixelShaderResource)
TextureUAV2D     → builder.Write/ReadWrite(handle, UnorderedAccess)
BufferSRV        → builder.Read(handle, 映射状态)
BufferUAV        → builder.Write/ReadWrite(handle, UnorderedAccess)
ColorTarget      → 自动组成 RGRenderTargetInfo
DepthTarget      → 自动组成 RGRenderTargetInfo，按 readOnly 决定 DepthRead/DepthWrite
CommonSampler    → 不产生图访问
RootConstants    → 不产生图访问
GlobalBindless   → 不产生图访问，属于图外资源
```

非普通资源边界仍可显式声明：

- `ImportTexture`/`PersistentTexture` 仍由 Pass 调用 Builder 创建图节点，外部初末状态由接口参数保留。
- Transient 资源不再要求普通 Pass 推断 `initialState`/`finalState`；由首次/末次用途决定。
- Escape Pass 继续直接调用 `builder.Read/Write/SetRenderTargets`。

#### 3.5 Execute：绑定并提交

```cpp
void SSAOPass::ExecutePass(RenderGraphContext& context, SSAOParameters& p)
{
    p.gSSAOConstants = BuildSSAOConstants(
        context.GetRenderer(),
        context.GetFrame());

    BoundPassParameters binding =
        BindParameters(context, m_Program, p);

    auto& cmd = context.GetCommandList();
    cmd.SetComputeState(
        ComputeState{}
            .SetPipeline(m_Program.Pipeline)
            .AddBindingSet(binding.bindingSet));
    cmd.SetPushConstants(
        binding.rootConstants.data(),
        binding.rootConstants.byteSize);
    cmd.Dispatch(
        Math::DivideByMultiple(m_Width, 16u),
        Math::DivideByMultiple(m_Height, 16u),
        1);
}
```

`BindParameters()` 对开发者隐藏的工作：

1. 遍历参数结构字段。
2. 把 RG Handle 通过现有 `context.GetTexture/GetBuffer` 解析为物理资源。
3. 根据字段的格式、子资源、BufferRange 和 Layout 生成 `BindingSetItem`。
4. 根据完整组合生成稳定 key，在 `ParameterBindingPool` 查找。
5. 命中时复用 BindingSet；未命中时调用现有 `IDevice::CreateBindingSet`。
6. 把 `RootConstants<T>` 的数据地址/大小返回给 Pass，继续使用现有 `SetPushConstants`。
7. 对 `DynamicCBV<T>` 使用现有 `VolatileConstantBuffer` 绑定路径。

它不会修改 Pass 的 PSO，不会自动决定 Draw 数量，也不会替代现有 `GraphicsState`/`ComputeState`。

#### 3.6 Graphics Pass 和逐 Draw 参数

全屏 Graphics Pass 与 Compute Pass 使用同一种参数结构，只是增加附件字段。

```cpp
struct DeferredLightingParameters
{
    rg::TextureSRV2D gAlbedoTex;
    rg::TextureSRV2D gNormalTex;
    rg::TextureSRV2D gMaterialAttribTex;
    rg::TextureSRV2D gDepthTex;
    rg::TextureSRV2D gSSAOTex;

    rg::DynamicCBV<ShaderResource::PassConstants> gPassConstants;
    rg::CommonSampler gAnisoWrapSampler;
    rg::ColorTarget gColor;
};
```

Setup：

```cpp
p.gColor = builder.GetSceneOutput();
DeclareParameters(builder, p); // gColor 自动成为 RenderTarget，其余成为 SRV 读取
```

Execute：

```cpp
p.gPassConstants = BuildPassConstants(renderer, context.GetFrame());
BoundPassParameters binding = BindParameters(context, m_Program, p);

GraphicsState state =
    GraphicsState{}
        .SetPipeline(m_Program.Pipeline)
        .SetFramebuffer(context.GetFramebuffer())
        .AddBindingSet(binding.bindingSet, 0)
        .SetViewport(...);

context.GetCommandList().SetGraphicsState(state);
context.GetCommandList().SetPushConstants(
    binding.rootConstants.data(),
    binding.rootConstants.byteSize);
context.GetCommandList().Draw(DrawArguments{}.SetVertexCount(3));
```

对于 `GeometryPass`、`GBufferPass`、`LitPass` 这类逐对象绘制 Pass，使用两级参数：

- Pass 级参数：Mesh/Material Buffer、全局 Bindless、SSAO、Shadow、Light Buffer、Sampler、Pass CB。
- Draw 级参数：object index、material index、tile size 等根常量或动态 CBV。

PSO 变体继续由 Pass 管理：

- InputLayout；
- Tangent/NoTangent；
- Reverse-Z；
- PCF 3x3/5x5/7x7；
- Transparent/BothSide；
- Blend/Depth/Raster State。

自动系统只保证这些 Pipeline 使用同一套兼容 BindingLayout。它不负责生成材质、不负责决定 Draw 拓扑、
不负责替换现有 PSO 缓存策略。

#### 3.7 什么时候不使用参数模型

以下路径明确保留现有接口：

- `Shadows`：单 Graph Pass 内按光源/cascade 切 Viewport、动态选 Framebuffer、清深度和 alpha-clip bindless。
- `PostEffectManager`：一个 Graph Pass 内多阶段 Dispatch、反复切换 PSO/状态和临时纹理。
- TAA 中的 DLSS/Streamline 外部入口。
- Mipmap 逐 mip 子资源绑定，直到 RenderGraph 子资源状态完全覆盖。
- 全局 Bindless 写入、Ray Tracing SBT/local RootSignature。
- 有图外副作用、必须 `NeverCull`/`SideEffect` 的 Pass。
- 需要非常规动态描述符、手动 CommandList 状态或增量移植的特殊代码。

Escape 不是临时 fallback，而是长期允许的接口。普通 Pass 不允许使用 Escape 绕过可自动化的参数和 Barrier。

### 4. 新架构文件蓝图与接口

以下文件路径、新增/修改标记、核心类、函数和接口语义属于 `PARAM-01`、`LAYOUT-01`、`BIND-01`、`RG-01`
的强制交付内容。执行 AI 不得自行删减接口、合并职责或改变模块归属；确需调整时必须先停止并请求用户批准。

#### 4.1 Shader Reflection 与 ShaderCache

**`Engine/Source/Runtime/RenderCore/Public/Shader/ShaderReflection.h`（新增）**

用途：定义公开、稳定、无 D3D12/DXC COM 类型的 Reflection 数据。

需要提供的核心类型：

```cpp
enum class ShaderReflectionResourceKind
{
    TextureSRV,
    TextureUAV,
    TypedBufferSRV,
    TypedBufferUAV,
    StructuredBufferSRV,
    StructuredBufferUAV,
    RawBufferSRV,
    RawBufferUAV,
    ConstantBuffer,
    Sampler,
    RayTracingAccelStruct
};

struct ShaderReflectionBinding
{
    std::string name;
    ShaderReflectionResourceKind kind;
    ShaderType visibility;
    uint32_t bindPoint;
    uint32_t bindCount;
    uint32_t registerSpace;
    uint32_t flags;
    TextureDimension dimension;
    Format format;
};

struct ShaderReflectionConstantBuffer
{
    std::string name;
    uint32_t bindPoint;
    uint32_t registerSpace;
    uint32_t byteSize;
    // 首版可只保存变量范围摘要，不必保存完整成员树。
};

struct ShaderStageReflection
{
    ShaderType stage;
    std::string entryPoint;
    std::string virtualPath;
    std::vector<ShaderReflectionBinding> bindings;
    std::vector<ShaderReflectionConstantBuffer> constantBuffers;
};

struct ShaderProgramReflection
{
    std::vector<ShaderStageReflection> stages;
    std::vector<ShaderReflectionBinding> mergedBindings;
    std::vector<ShaderReflectionConstantBuffer> mergedConstantBuffers;
    StableHash128 reflectionHash;
};
```

需要提供的函数：

- `ShaderProgramReflection MergeShaderStageReflections(std::span<const ShaderStageReflection*>)`
- `std::expected<ShaderProgramReflection, ShaderReflectionError> ValidateAndMerge...`
- `StableHash128 ComputeReflectionHash(...)`
- 序列化/反序列化函数，供磁盘缓存 v3 使用：
  - `EncodeShaderStageReflection(...)`
  - `DecodeShaderStageReflection(...)`

行为约束：

- 公共头不能 `#include <dxcapi.h>` 或 `<d3d12shader.h>`。
- 同一 `(registerSpace, bindingClass, bindPoint)` 在同阶段只能有一种形状。
- 多阶段相同形状可以合并 visibility；不兼容时默认报错。
- `bindCount` 为无界数组时必须保留 `unbounded` 语义，不能截断为任意上限。

**`Engine/Source/Runtime/RenderCore/Public/Shader/ShaderTypes.h`（修改）**

增加：

- `CompiledShader`：同时包含 `ShaderHandle` 与 `std::shared_ptr<const ShaderStageReflection>`。
- Reflection 错误上下文，或扩展 `ShaderCompileError`：
  - `stage`
  - `entryPoint`
  - `resourceName`
  - `diagnostic`

保持当前 `ShaderCompileDesc` 和 `ShaderByteCode` 的身份规则不变。

**`Engine/Source/Runtime/RenderCore/Public/Shader/ShaderCache.h`（修改）**

保留：

- `Get(const ShaderCompileDesc&) -> ShaderHandle`
- `GetOrThrow(...)`
- `GetByteCode(...)`

新增：

- `GetCompiled(const ShaderCompileDesc&) -> expected<CompiledShader, ShaderCompileError>`
- `GetReflection(const ShaderCompileDesc&) -> expected<shared_ptr<const ShaderStageReflection>, ...>`

缓存行为：

- 第一次编译：DXIL 和 Reflection 一起进入内存 CacheEntry，并一起存入磁盘产物。
- 内存命中：直接返回同一 ShaderHandle 和 Reflection。
- 磁盘命中：读取并校验 DXIL 与 Reflection，再创建 CacheEntry；不得只恢复 DXIL 后重新反射出可能不同版本的数据。

**`Engine/Source/Runtime/RenderCore/Private/Shader/ShaderCompiler.h/.cpp`（修改）**

扩展 `CompileTracked` 返回值，使其包含 `ShaderStageReflection`。

新增私有实现：

- `ExtractShaderStageReflection(IDxcResult*, ...)`：
  - 读取 `DXC_OUT_REFLECTION`；
  - 使用 `IDxcUtils::CreateReflection` 或 `IDxcContainerReflection` 获取 `ID3D12ShaderReflection`；
  - 读取 `D3D12_SHADER_DESC`、`D3D12_SHADER_INPUT_BIND_DESC`、CBV Desc；
  - 转为公开 `ShaderStageReflection`。
- `ExtractLibraryReflection(...)`：为光追/库 Shader 预留，不进入普通 Pass Layout。
- `BuildBytecodeDigest(...)`：记录 DXIL 摘要，保证 Reflection 与字节码一致。

**`Engine/Source/Runtime/RenderCore/Private/Shader/ShaderCache.cpp`（修改）**

修改 `CacheEntry`：

```cpp
ShaderCacheDetail::ShaderCompileKey key;
ShaderByteCode byteCode;
std::shared_ptr<const ShaderStageReflection> reflection;
ShaderHandle shader;
```

`AcquireEntry()`/`FindOrPublishEntry()` 必须保证：

- `byteCode` 与 `reflection` 来自同一个编译结果。
- 内存/磁盘命中时二者成对恢复。
- 损坏 Reflection 与损坏字节码使用相同回退策略，但不能返回半套数据。

**`Engine/Source/Runtime/RenderCore/Private/Shader/Detail/ShaderCacheKey.*`（修改）**

增加：

- `kShaderCacheFormatVersion = 3`
- `kShaderReflectionSchemaVersion`
- `kParameterLayoutAlgorithmVersion` 或 `kBindingLayoutAlgorithmVersion`

这些版本值必须进入编译 key/产物校验，使 Reflection 结构或自动布局算法变化时旧缓存自动失效。

**`Engine/Source/Runtime/RenderCore/Private/Shader/Detail/ShaderDiskCache.*`（修改）**

修改 `ArtifactHeader`/负载格式：

- 保存 DXIL 字节。
- 保存序列化 Reflection。
- 保存 bytecode digest、reflection digest。
- 保存 Reflection schema 版本。

读取校验：

- magic/format/key/checksum；
- Reflection 长度与 schema；
- bytecode digest；
- Reflection digest 与负载一致。

旧 v2 缓存直接 miss，不尝试根据 DXIL 自动猜测 layout 策略。

#### 4.2 Pass Parameter Schema 与字段包装

**`Engine/Source/Runtime/RenderCore/Public/Parameter/PassParameterTypes.h`（新增）**

定义供 Pass 使用的字段类型。首版至少包含：

- `TextureSRV<TextureDimension>` / `TextureSRV2D`
- `TextureUAV<TextureDimension, Access>` / `TextureUAV2D`
- `BufferSRV<T>` / `BufferUAV<T>`
- `RootConstants<T>`
- `DynamicCBV<T>`
- `ConstantBuffer<T>`
- `CommonSampler`
- `ColorTarget` / `DepthTarget`
- `Optional<Field>`
- `FixedArray<Field, N>` / `ArrayView<Field>`
- `SubresourceRange`
- `GlobalBindlessTable`
- `ImportedResource` / `PersistentResource`

每种字段需要对应的 `ParameterFieldTraits<T>`，至少描述：

```cpp
enum class ParameterFieldKind
{
    TextureSRV,
    TextureUAV,
    BufferSRV,
    BufferUAV,
    RootConstants,
    DynamicCBV,
    ConstantBuffer,
    Sampler,
    ColorTarget,
    DepthTarget,
    BindlessTable,
    GraphOnly,
    Imported,
    Persistent
};

template <typename T>
struct ParameterFieldTraits;
```

Traits 需要提供：

- `kind`
- 默认逻辑读写类型
- 是否允许空
- 是否参与 Shader Reflection 匹配
- BindingLayout 策略（descriptor table、root constants、root CBV）
- 运行时如何转成 `BindingSetItem`
- 如何转成 RenderGraph 访问

明确禁止：

- 不在字段类型中保存持久 `ITexture*`/`IBuffer*`。
- 不在字段类型中隐式创建 RHI 对象。
- 不允许字段包装类型与 Material 相关。

**`Engine/Source/Runtime/RenderCore/Public/Parameter/ParameterSchema.h`（新增）**

用途：把聚合参数结构变为稳定、可比较、可哈希的字段描述。

核心接口：

```cpp
struct ParameterFieldDescriptor
{
    std::string name;
    ParameterFieldKind kind;
    uint32_t fieldIndex;
    uint32_t arraySize; // dynamic 用 0 表示
    bool optional;
    TextureDimension dimension;
    // 其余策略摘要
};

template <typename T>
class ParameterSchema
{
public:
    static const ParameterSchemaBase& Get();
    static StableHash128 GetHash();

    template <typename Visitor>
    static void Visit(T& value, Visitor&& visitor);
};
```

实现方式：

- 使用 `boost::pfr::tuple_size_v<T>`。
- 使用 `boost::pfr::get<Index>()` 访问字段。
- 使用 `boost::pfr::get_name<Index, T>()` 取得字段名。
- 通过 `ParameterFieldTraits<Field>` 生成描述。

Schema hash 必须包含：

- 字段顺序；
- 字段名；
- 字段 kind；
- 数组/optional 策略；
- Trait 中影响布局/执行的策略；
- Schema 版本。

不能使用：

- `typeid(T).name()`
- 编译器 mangled 名称
- 进程内地址

**`Engine/Source/Runtime/RenderCore/Private/Parameter/ParameterSchema.cpp`（新增）**

负责非模板部分：

- 字段描述序列化；
- 稳定 hash 计算；
- Schema 版本常量；
- 公共错误文本构造。

**`Engine/Source/Runtime/RenderCore/Public/Parameter/ParameterBindingModel.h`（新增）**

用途：把 `ParameterSchema<T>` 和 `ShaderProgramReflection` 合并，生成现有 RHI Layout。

核心类型：

```cpp
struct ParameterBindingError
{
    ShaderType stage;
    std::string shaderPath;
    std::string entryPoint;
    std::string fieldName;
    std::string resourceName;
    std::string message;
};

struct ParameterFieldBinding
{
    ParameterFieldDescriptor field;
    ShaderReflectionBinding reflected;
    uint32_t layoutSlot;
    uint32_t bindingSlot;
};

class ParameterBindingModelBase
{
public:
    virtual ~ParameterBindingModelBase() = default;
    virtual const BindingLayoutVector& GetBindingLayouts() const = 0;
    virtual const std::vector<ParameterFieldBinding>& GetFields() const = 0;
    virtual StableHash128 GetKey() const = 0;
};

template <typename T>
class ParameterBindingModel final : public ParameterBindingModelBase
{
public:
    static std::expected<
        std::shared_ptr<ParameterBindingModel<T>>,
        ParameterBindingErrors>
        Build(const ShaderProgramReflection& reflection);
};
```

需要执行的校验：

- 每个 Reflection binding 都能在 Schema 中找到字段，除非它由显式 Global/External 规则处理。
- 每个需要绑定的字段都能在 Reflection 中找到。
- 资源 kind、dimension、array size、CBV byteSize 匹配。
- `visibility` 与阶段集合一致。
- 只允许一个 `RootConstants<T>`。
- `GlobalBindlessTable` 只用于 unbounded/明确声明的绑定。
- `Optional` 可允许缺失，但存在时必须类型正确。

需要生成的 Layout：

- 仍使用 `BindingLayoutDesc` / `BindlessLayoutDesc`。
- `RootConstants<T>` → `BindingLayoutItem::PushConstants(slot, sizeof(T))`。
- `DynamicCBV<T>` → `BindingLayoutItem::VolatileConstantBuffer(slot)`。
- `ConstantBuffer<T>` → `BindingLayoutItem::ConstantBuffer(slot)`。
- Texture/Buffer/SRV/UAV/Sampler 按 Reflection 的 register/space 映射到现有 Item 类型。
- 生成顺序固定，保证相同输入得到相同 Layout key。

**`Engine/Source/Runtime/RenderCore/Private/Parameter/ParameterBindingModel.cpp`（新增）**

实现：

- `BuildCanonicalLayoutKey(...)`
- `BuildLayoutDescs(...)`
- `BindingLayoutCache::GetOrCreate(...)`
- `ValidateReflectionAgainstSchema(...)`
- `MakeBindingDiagnostic(...)`

`BindingLayoutCache` 是 RenderCore 内的上层缓存，只调用 `IDevice::CreateBindingLayout` / `CreateBindlessLayout`，
不访问 D3D12 私有类型。

它必须保证：

- 等价 Layout 只保留一个 `IBindingLayout*` 对象。
- 该对象由 Program/模型共享持有，直到 Device 或关联 Program 生命周期结束。
- 这样现有 D3D12 Device 的 RootSignature 指针缓存可以复用，而无需改 RHI。

#### 4.3 PassProgram 与 Pipeline

**`Engine/Source/Runtime/RenderCore/Public/Parameter/PassProgram.h`（新增）**

用途：把“编译 Program”变成 Pass 可直接持有的稳定对象。

建议类型：

```cpp
template <typename Parameters>
struct ComputePassProgram
{
    std::shared_ptr<const ParameterBindingModel<Parameters>> bindingModel;
    ComputePipelineHandle pipeline;
    ShaderCompileDesc shaderDesc;
};

template <typename Parameters>
struct GraphicsPassProgram
{
    std::shared_ptr<const ParameterBindingModel<Parameters>> bindingModel;
    ShaderCompileDesc vertexDesc;
    ShaderCompileDesc pixelDesc;
    // 具体 PSO 可由 Pass 用 bindingModel->GetBindingLayouts() 创建，
    // 也可由本类型保存一个默认 Pipeline。
};
```

构造入口：

- `PassProgramCache::CreateCompute<Parameters>(const ShaderCompileDesc&)`
- `PassProgramCache::CreateGraphics<Parameters>(std::span<const ShaderCompileDesc>)`

`PassProgramCache` 的职责：

- 从 `ShaderCache` 取得各阶段 `CompiledShader`。
- 合并 Stage Reflection。
- 构建 `ParameterBindingModel<Parameters>`。
- 必要时取得/创建 canonical BindingLayout。
- 创建 ComputePipeline；Graphics 变体由 DSMRender 具体 Pass 决定使用这些 Layout 创建 PSO。
- 缓存已创建的 Program，供同一参数结构的多个 Pass/不同变体复用。

**`Engine/Source/Runtime/RenderCore/Private/Parameter/PassProgram.cpp`（新增）**

实现：

- `CreateComputeProgram(...)`
- `CreateGraphicsProgramLayouts(...)`
- `GetBindingLayoutVector(...)`
- `ValidateProgramReflection(...)`

约束：

- 不能直接 include `D3D12-Device.h` 或调用 `D3D12::Device`。
- 只能使用 `IDevice` 公共接口。
- Graphics Program 不自动替 Pass 决定 Blend/Depth/Raster/InputLayout。

#### 4.4 ParameterBindingPool

**`Engine/Source/Runtime/RenderCore/Public/Parameter/ParameterBindingPool.h`（新增）**

用途：在不修改 RHI 的情况下，以有界方式复用现有 `IBindingSet`。

建议接口：

```cpp
struct BoundPassParameters
{
    BindingSetHandle bindingSet;
    std::span<const std::byte> rootConstants;
};

struct ParameterBindingPoolStats
{
    uint64_t hits = 0;
    uint64_t misses = 0;
    uint64_t creates = 0;
    uint64_t evictions = 0;
    uint64_t liveEntries = 0;
    uint64_t descriptorEstimate = 0;
};

class ParameterBindingPool
{
public:
    template <typename T>
    BoundPassParameters Resolve(
        RenderGraphContext& context,
        const PassProgram<T>& program,
        const T& parameters);

    void Trim();
    void Clear();
    ParameterBindingPoolStats GetStats() const noexcept;
};
```

缓存 key 至少包括：

- `ParameterBindingModel/Program` 的稳定 id 或 hash；
- 每个 `BindingSetItem` 的：
  - resource pointer；
  - slot；
  - arrayElement；
  - ResourceType；
  - format；
  - dimension；
  - subresource；
  - BufferRange；
  - sampler。

不能直接依赖当前不完整的 `std::hash<BindingSetDesc>` 来判断缓存身份；Pool 应构造自己的规范化 key。

缓存策略：

- 默认 `BindingSetDesc::trackLiveness = true`。
- 条目有限制；可估算描述符数量并设第二上限。
- LRU 淘汰。
- 淘汰只释放 Pool 持有的 `BindingSetHandle`；CommandList 的在途引用继续保活。
- Resize、Device 销毁、Layout 失效时清理相关/全部缓存。
- 缓存 miss 才调用现有 `IDevice::CreateBindingSet`。

**`Engine/Source/Runtime/RenderCore/Private/Parameter/ParameterBindingPool.cpp`（新增）**

实现：

- `ResolveImpl(programId, layout, fields, values)`
- `BuildBindingSetDesc(...)`
- `BuildCacheKey(...)`
- `EvictToBudget(...)`
- `ClearForDevice(...)`

预期行为：

- 普通 Compute/Graphics Pass 只需调用 `Resolve()`，不再自己定义 `BindingCacheEntry`。
- 根常量数据不被放入 BindingSet；它作为 `BoundPassParameters::rootConstants` 返回。
- `DynamicCBV<T>` 生成现有 `VolatileConstantBuffer` 条目，并通过现有 `WriteBuffer` 更新。
- 所有对 RHI 的调用都来自 `IDevice`/`ICommandList` 公共方法。

#### 4.5 RenderGraph 参数桥接

**`Engine/Source/Runtime/RenderCore/Public/Parameter/RenderGraphParameterBinding.h`（新增）**

用途：把 Parameter 层接到现有 RenderGraph，同时不污染 RenderGraph 核心。

需要提供的入口：

```cpp
template <typename T>
void DeclareParameters(RenderGraphBuilder& builder, T& parameters);

template <typename T>
BoundPassParameters BindParameters(
    RenderGraphContext& context,
    const PassProgram<T>& program,
    T& parameters);

template <typename T, typename Setup, typename Execute>
void AddComputePass(
    RenderGraph& graph,
    std::string name,
    const PassProgram<T>& program,
    T& parameters,
    RGPassFlags flags,
    Setup&& setup,
    Execute&& execute);

template <typename T, typename Setup, typename Execute>
void AddRasterPass(
    RenderGraph& graph,
    std::string name,
    const GraphicsPassProgram<T>& program,
    T& parameters,
    RGPassFlags flags,
    Setup&& setup,
    Execute&& execute);
```

实现约束：

- `DeclareParameters` 只调用现有 Builder 的 Read/Write/SetRenderTargets 等公共能力。
- `BindParameters` 只通过现有 Context 的 `GetTexture`/`GetBuffer` 和 `ParameterBindingPool` 工作。
- `AddComputePass`/`AddRasterPass` 只包装现有 `RenderGraph::AddPass`，不能另建 PassNode 调度器。
- 该头可以依赖 RenderGraph、Parameter 和 RHI 公共类型，但 RenderGraph 核心头不能反向包含它。

**`Engine/Source/Runtime/RenderCore/Private/Parameter/RenderGraphParameterBinding.cpp`（新增）**

实现辅助：

- 按字段 kind 选择 Read/Write/ReadWrite 并调用 Builder。
- 将 `ColorTarget`/`DepthTarget` 组装为 `RGRenderTargetInfo`。
- 从 `RenderGraphContext` 获取物理 Texture/Buffer。
- 处理 Optional 空字段。
- 将解析结果交给 `ParameterBindingPool`。
- 为 Graphics/Compute Shader Read 分别选择 `ShaderResource` / `NonPixelShaderResource`；
  跨队列仍使用 `Common` + QueueWait。

#### 4.6 RenderGraph 核心

**`Engine/Source/Runtime/RenderCore/Public/RenderGraph/RenderGraphTypes.h`（修改）**

增加内部逻辑访问描述：

- `RGTextureUsage`、`RGBufferUsage`。
- `RGTextureBarrier`、`RGBufferBarrier`、`RGUavBarrier`。
- `RGCompiledPass` 保存每 Pass 的 prologue/epilogue Texture、Buffer、UAV Barrier。

这些类型是 RenderGraph 内部编译模型，不暴露字段包装类型，也不依赖 Material/Reflection。

**`Engine/Source/Runtime/RenderCore/Private/RenderGraph/RenderGraph.cpp`（修改）**

需要扩展：

- 从逻辑访问生成依赖和 Culling 根；
- 对 Texture/Buffer 建立状态表；
- Texture 子资源状态；
- Buffer Barrier Plan；
- UAV WAW/RAW Hazard；
- 语义状态到现有 `ResourceStates` 的映射；
- 跨队列转换到 `Common` 并保留 QueueWait；
- 在正常类型化 Pass 执行范围内可关闭 RHI BindingSet 的隐式状态请求，保证 Graph 是唯一协调者；
- Escape Pass 仍保持当前自动 Barrier 行为。

**`Engine/Source/Runtime/RenderCore/Public/RenderGraph/RenderGraphBuilder.h/.cpp`（最小修改）**

现有公共接口保留：

- `Read` / `Write` / `ReadWrite`
- `Copy` / `Resolve`
- `SetRenderTargets`
- `CreateTexture` / `CreateBuffer` / `Import*` / `GetPersistent*`

只为类型化桥接提供必要的公共/受控访问，不把 PFR、Schema 或 Shader Reflection 引入 Builder 头文件。

**`Engine/Source/Runtime/RenderCore/Public/RenderGraph/RenderGraphContext.h/.cpp`（最小修改）**

现有：

- `GetCommandList`
- `GetTexture` / `GetBuffer`
- `GetFramebuffer`
- `GetFrame` / `GetRenderer`

保持不变。参数绑定桥接优先用自由函数配合现有公共入口实现；没有必要不要在 Context 类里增加 Shader/参数概念。

#### 4.7 DSMRender 中的具体改动

Pass 仍是普通类。迁移普通 Pass 时：

- 增加 `PassProgram<T>` 成员；
- 增加 `T m_Parameters{}`；
- 删除手工 `BindingLayoutHandle`、`BindingSetHandle`、资源组合缓存；
- Setup/Execute 改为接收 `T&`；
- 保留 PSO 变体、算法状态和 Escape 成员。

| 文件 | 迁移目标 | 保留内容 |
|---|---|---|
| `Render/Public/Renderer/CommonPass/LightingPass.h` | 首个试点；参数化 Texture SRV、Buffer SRV/UAV、Dynamic CBV；删 Layout/BindingSet/缓存 | tile-size permutation、PSO 选择、`NeverCull` 语义 |
| `Render/Public/Renderer/CommonPass/SSAOPass.h` | 主 SSAO 可参数化 | Blur 子阶段、内部状态切换、临时纹理在选择拆 Pass 前继续显式 |
| `Render/Public/Renderer/DeferredRenderer/DeferredLightingPass.h` | 全屏 SRV/CBV/Sampler/ColorTarget 参数化；删 BindingSet cache | PCF permutation、PSO 变体 |
| `Render/Public/Renderer/CommonPass/SkyboxPass.h` | Imported Texture、Dynamic CBV、Sampler、Color/DepthTarget 参数化 | Cubemap 初始化命令、Reverse-Z PSO |
| `Render/Public/Renderer/CommonPass/MotionVectorPass.h` | SRV/CBV/Sampler/Buffer 参数化；逐 Draw 常量单独定义 | InputLayout/PSO、历史矩阵 |
| `Render/Public/Renderer/ForwardRenderer/GeometryPass.h` | Pass 级参数化 Mesh/Material/Bindless/Sampler/RT；Draw index 使用 DrawParameters | InputLayout、材质过滤、Draw 循环 |
| `Render/Public/Renderer/DeferredRenderer/GBufferPass.h` | MRT/DepthTarget 和 Pass 资源参数化 | Tangent/Reverse-Z/BothSide PSO 变体 |
| `Render/Public/Renderer/ForwardRenderer/LitPass.h` | 全局 Bindless/Shadow/Light/SSAO/Sampler/Pass CB 参数化；Draw 常量单独定义 | 透明/不透明实例、PCF/Tangent/BothSide/Reverse-Z Pipeline |
| `Render/Public/Renderer/CommonPass/TaaPass.h` | 可普通化部分参数化 | DLSS/Streamline、历史切换和外部资源路径 |
| `Render/Public/Renderer/CommonPass/PostEffect/PostEffectManager.cpp` | 暂作 Escape；后续拆 Pass 再迁移 | 单 Pass 多阶段 Dispatch 和动态效果链 |
| `Render/Private/Renderer/CommonPass/Shadows.cpp` | 长期 Escape | 多光源、cascade、viewport、Framebuffer、alpha-clip Bindless |
| `Render/Private/Renderer/CommonPass/RenderResource.cpp` | 继续图外长期资源/Bindless 所有者；未来通过 Global/Imported 字段暴露 | DescriptorTable、Scene Buffer、Sampler、BVH 生命周期 |

#### 4.8 测试与文档

新增测试：

- `Engine/Source/Runtime/RenderCore/Tests/ShaderReflectionTests.cpp`
- `Engine/Source/Runtime/RenderCore/Tests/ParameterLayoutTests.cpp`
- `Engine/Source/Runtime/RenderCore/Tests/ParameterBindingPoolTests.cpp`
- `Engine/Source/Runtime/RenderCore/Tests/RenderGraphBarrierTests.cpp`

文档：

- 更新 `Docs/Architecture/RenderGraph.md`，增加“类型化参数”和“自动 Barrier”说明。
- 新增 `Docs/Architecture/PassParameters.md`，说明字段类型、Reflection 校验、Layout、BindingSetPool 和预算。

构建：

- 普通源码在现有 `GLOB_RECURSE` 覆盖内，不因新增 `.cpp` 修改 CMake。
- 新增测试目标时，才在 `RenderCore/CMakeLists.txt` 的 `DSM_BUILD_TESTS` 分支中加入目标和 `add_test`。

### 5. 关键行为契约

#### 5.1 Reflection 是事实，参数类型是策略

- Reflection 告诉系统 Shader 实际声明了哪些资源、在哪个 stage/space/register、是什么类型/大小。
- C++ 字段类型告诉系统 Pass 打算怎样使用它：读、写、根常量、Dynamic CBV、Optional、Bindless、附件。
- 两者不匹配必须构造期失败，不得在运行时静默退回旧 BindingSet，也不得忽略错误字段。

#### 5.2 BindingLayout 必须规范化

- 内容等价的 `ParameterBindingModel<T>` 只生成一个 canonical Layout 对象。
- PSO 和 RootSignature 共享该 LayoutHandle。
- 不能为每个 Pass 实例重新创建一个内容相同但地址不同的 Layout，否则现有指针缓存会重复创建 RootSignature。
- Layout 生成顺序必须确定：按 register space、resource class、bind point、policy 稳定排序。

#### 5.3 BindingSetPool 不能改变资源所有权

- Pool 只缓存 `IBindingSet`，不拥有图 Texture/Buffer。
- BindingSet 内部已保存所需资源句柄；Pool 淘汰只释放自身引用。
- CommandList 的 `refResources` 负责 GPU 在途保活。
- Pool 不修改资源状态；状态由 RenderGraph Barrier Plan 决定。
- Pool 不在每帧清空；只在预算、Resize、Device 重建、Layout/Program 失效时淘汰。

#### 5.4 RenderGraph 是 Barrier 的唯一协调者（普通路径）

- 类型化 Pass 的资源状态由 `DeclareParameters` 推导。
- BindingSet 绑定不能在普通类型化 Pass 中偷偷引入与 Graph 计划不一致的状态转换。
- Escape Pass 可以继续使用现有 RHI 自动状态，但必须在代码/注释/迁移清单中明确标记。
- 跨队列边界仍保持 `Common` 转换和 fence wait。

#### 5.5 不把特殊路径伪装成普通路径

- 只读/写明确的普通 Shader Pass 使用参数模型。
- 单 Pass 多 Viewport、多阶段、动态 Framebuffer、外部 Upscaler、SBT 和全局副作用使用显式接口。
- Escape 不新增普通 Pass 的缓存复制逻辑；它只是保留特殊情况所需的最小显式控制。

### 6. 目标完成判据

满足以下条件时，第一部分的目标架构才算真正完成：

- 新增普通 Compute/Graphics Pass 不再手写 BindingLayout、BindingSet、资源组合缓存和常规状态。
- Shader Reflection 与参数结构在构造期完成完整校验，错误可定位到 stage/entry/field/resource。
- 等价 Layout/Program 被复用，RootSignature 不会因相同描述重复创建。
- RenderGraph 可以生成 Texture、Buffer、UAV 和保守子资源 Barrier，同时保留显式 Escape。
- BindingSetPool 在长帧、Resize、场景切换后保持有界，Debug Layer 无描述符生命周期错误。
- RenderCore 不依赖 Material；RHI 公共接口与 D3D12 后端没有被修改。

## 第二部分：具体实施步骤 (Implementation Steps)

### 实施计划 (Implementation Plan)

以下内容供执行 AI 按顺序执行。每个里程碑必须同时满足“允许修改范围”“禁止事项”和“退出条件”，
不得跳步或把后续里程碑的设计提前实现到当前步骤中。

第一部分“规范性规则与执行优先级”和硬约束编号是本部分的前置合同。下面各步骤只能细化施工动作，
不能扩大允许修改范围，也不能替换第一部分定义的接口和行为。

#### 执行者硬约束 (AI Constraints)

必须遵守，优先级高于实现便利：

1. **禁止修改 RHI**。不得修改 `Graphics/Public/Device.h`、`CommandList.h`、`ResourceBindings.h` 或
   `Graphics/Private/D3D12/**`。需要新增 RHI API、静态采样器、瞬态描述符、ResourceStates 时，停止该子任务，
   在本计划“阻塞/发现”记录并另立计划。
2. **禁止把 Material 引入 RenderCore**。RenderCore 不得 include `Material.h`、`RenderResource.h` 或
   `Renderer/` 下具体 Pass。Material 只能未来复用公共 Shader/Parameter 接口。
3. **不得以 Escape 为借口绕过普通 Pass 迁移**。只有第一部分 3.7 列出的特殊路径可使用旧 API；迁移中若发现新的
   Escape，先更新第一部分清单和原因，再写实现。
4. **不得保留双轨**。同一普通 Pass 迁移完成后，删除它的旧 `BindingLayoutHandle`/`BindingSetHandle`/缓存和手工
   状态声明；不能新旧两套同时运行。
5. **不得静默回退**。Reflection/Schema/Layout 错误必须返回错误或断言失败；不能捕获错误后创建旧 BindingSet。
6. **不得伪造验证**。每个里程碑只运行新增信息所需的验证；日志写 `.tmp/verification/`，在“进展”记录真实结果。
7. **不得擅自修改第一部分接口语义**。AI 不能自行改名、删减、合并或弱化 `RHI-01` 至 `VERIFY-01`；
   确需调整时必须停止，等待用户明确批准后先更新第一部分和决策记录，再改代码。
8. **保留用户改动**。编辑已修改文件前先读；不得回滚或覆盖与任务无关的未提交改动。

#### 背景 (Context)

**当前起点：**

- RenderCore 已有 RenderGraph、ShaderCache、私有 DXC；ShaderCache v2 只有 DXIL。
- Render 下 14 个文件有 16 处 `CreateBindingLayout`、22 处 `CreateBindingSet`，各自维护缓存。
- RenderGraph 当前由 Pass 显式填写 `ResourceStates`；Buffer Barrier/UAV Hazard 不完整。
- `BindingSet` 默认 `trackLiveness=true`，CommandList 会保活；上层可做有界缓存而无须改 RHI。
- `ShaderResource` 是 `PixelShaderResource | NonPixelShaderResource` 的组合别名；Compute 读取使用 `NonPixelShaderResource`，不再用 `Common`。
- 当前无 RHI 静态采样器、瞬态描述符环、多根常量块。

#### M0 基线冻结

输入：本计划第一部分。
适用硬约束：`RHI-01`、`DEP-01`、`PASS-01`、`ESCAPE-01`。

动作：

1. 将第一部分文件蓝图中的路径/类型名登记为实施基线；若发现必须改名，停止并请求用户确认，
   不得自行更新合同后再实现。
2. 枚举 `DSMRender` 现有手工绑定文件并标为 `迁移 / 全局 / Escape`。
3. 固定首个试点：`LightingPass`。
4. 固定公开合同：`PassProgram<T>`、`ParameterBindingModel<T>`、`BoundPassParameters`、`ParameterBindingPool`。
5. `ResourceStates` 已按 NVRHI 对齐：`PixelShaderResource = 0x20`、`NonPixelShaderResource = 0x40`、`ShaderResource = Pixel | NonPixel`，后续枚举值顺延；后续里程碑不得退回单一位。

禁止：不得先改 RHI 验证便利性；不得先大规模迁移 Pass。

退出：边界、文件、接口和迁移清单无歧义。

#### M1 Reflection + Cache v3

输入：第一部分 4.1。
适用硬约束：`RHI-01`、`DEP-01`、`SHADER-01`。

动作：

1. 新增 `ShaderReflection.h` 的公开数据/merge/hash/序列化接口。
2. 修改 `ShaderCompiler` 从同一 `IDxcResult` 取 `DXC_OUT_OBJECT` + `DXC_OUT_REFLECTION`。
3. 实现 `ID3D12ShaderReflection` 提取并转成公开结构；同阶段冲突/跨阶段不兼容返回错误。
4. 修改 `ShaderCache::CacheEntry`、`ShaderCache::GetCompiled/GetReflection`，保证内存/磁盘成对返回。
5. 升级 key/disk artifact 到 v3；schema/layout algorithm 版本进入 key；校验 checksum + digests。
6. 新增 `ShaderReflectionTests`。

禁止：不得把 D3D12/DXC COM 类型放进公共头；不得读取旧 v2 时猜测 Reflection；不得忽略反序列化失败。

退出：单阶段/多阶段/permutation/数组/CBV/unbounded/损坏缓存测试通过；旧缓存 miss。

#### M2 Schema + BindingModel + Layout

输入：第一部分 4.2。
适用硬约束：`DEP-01`、`PARAM-01`、`LAYOUT-01`。

动作：

1. 实现字段包装和 `ParameterFieldTraits`。
2. 实现 PFR `ParameterSchema<T>`、稳定描述和 hash；禁止 RTTI/typeid 作为身份。
3. 实现 `ParameterBindingModel<T>::Build` 的完整校验：name/kind/dimension/array/CBV byteSize/visibility。
4. 实现根常量单块限制；拒绝第二个 `RootConstants<T>`。
5. 生成确定顺序的 `BindingLayoutDesc`/`BindlessLayoutDesc` 和 canonical layout cache。
6. 新增 `ParameterLayoutTests`。

禁止：不得直接按 C++ 字段名硬编码寄存器；不得让 Reflection 决定 Root constants/Dynamic CBV 策略；不得复用不完整 hash。

退出：等价 Layout 共享同一 `IBindingLayout*`；所有不匹配在创建 Pipeline 前报错。

#### M3 PassProgram + BindingSetPool

输入：第一部分 4.3/4.4。
适用硬约束：`RHI-01`、`LAYOUT-01`、`BIND-01`。

动作：

1. 实现 `PassProgram`/`ComputePassProgram`/`GraphicsPassProgram` 布局创建和现有 Pipeline API 调用。
2. 实现 `ParameterBindingPool`：完整 key、LRU、条目/描述符预算、stats、clear、trackLiveness=true。
3. Miss 才调用 `IDevice::CreateBindingSet`；只使用 RHI 公共接口。
4. 实现 `DynamicCBV<T>` → `VolatileConstantBuffer` + `WriteBuffer`；实现 RootConstants 返回。
5. 新增 `ParameterBindingPoolTests`。

禁止：不得新增 `IDescriptorArena`/借用 BindingSet RHI API；不得每帧清空 Pool；不得让 Cache 拥有图资源生命周期。

退出：稳态命中、预算稳定、淘汰后无资源释放错误；未修改 `DSMGraphics`。

#### M4 Typed RenderGraph + Barrier

输入：第一部分 4.5/4.6、5.4。
适用硬约束：`RHI-01`、`DEP-01`、`RG-01`。

动作：

1. 实现 `DeclareParameters`，只调用现有 Builder Read/Write/SetRenderTargets。
2. 增加逻辑访问到状态的映射；Graphics Read→`ShaderResource`，Compute Read→
   `NonPixelShaderResource`，跨队列→`Common` + QueueWait。
3. 增加 Buffer Barrier、Texture 子资源状态、UAV WAW/RAW Hazard；保留跨队列 Common+wait。
4. `AddComputePass<T>/AddRasterPass<T>` 仅包装现有 `AddPass`，不改 PassNode/Batch 模型。
5. 普通类型化 Pass 使用 Graph Barrier；Escape 保留现有自动 Barrier。
6. 新增 `RenderGraphBarrierTests`。

禁止：不得改变注册顺序语义或自动拓扑重排；不得删 `Read/Write` 显式 API；不得让 RenderGraph include Material/Parameter Schema。

退出：类型化声明与手工声明产生等价依赖/剔除；Buffer/UAV/子资源测试通过；旧 Escape 无回归。

#### M5 首个试点 LightingPass

输入：第一部分 3/4.7，M1-M4 完成。
适用硬约束：`PASS-01`、`RG-01`、`BIND-01`、`ESCAPE-01`、`VERIFY-01`。

动作：

1. 为 Lighting 定义 `LightingParameters`/必要 Draw 常量。
2. 构造期创建 `ComputePassProgram<LightingParameters>`。
3. Setup 只填句柄并 `DeclareParameters`；Execute 更新常量并 `BindParameters`。
4. 删除 `m_BindingLayout`、`m_BindingSet`、缓存字段和手工状态。
5. 保留 tile-size 3 个 PSO 变体与 `NeverCull`。

禁止：不得连带重构其他 Pass；不得把 3 个 PSO 变成每帧新建。

退出：Lighting 无手工 Layout/BindingSet；Forward/Deferred 25帧 Debug Layer 画面一致；无错误。

#### M6 分批迁移

输入：M5 证据。
适用硬约束：`RHI-01`、`PASS-01`、`ESCAPE-01`、`VERIFY-01`。

动作顺序固定：

1. `SSAOPass` 主阶段（Blur 可暂留 Escape）、`DeferredLightingPass`、`SkyboxPass`、`MotionVectorPass`。
2. `GeometryPass`、`GBufferPass`、`LitPass`：Pass 级参数+Draw 参数，保留全部 PSO 变体。
3. 评估 `GaussianBlurPass`/`BloomPass`/`ToneMappingPass`/`TaaPass` 可普通化部分。
4. 每个 Pass 完成后只删除自身旧缓存，并运行该批最小验证。

禁止：不得把 Shadows/PostEffectManager/TAA-DLSS/SBT 强行迁移；不得提前清理未迁移 Escape；不得修改全局 Bindless 资源所有权。

退出：普通路径不再新增 `CreateBindingSet`；Escape 清单与第一部分一致；无无界缓存增长。

#### M7 文档与收尾验证

适用硬约束：`RHI-01`、`DEP-01`、`VERIFY-01`（验证动作前先核对全部硬约束是否在实现中被弱化）。

动作：

1. 更新 `Docs/Architecture/RenderGraph.md`，新增 `PassParameters.md`。
2. 更新本计划进展/发现/验证路径与统计。
3. 跑完整验证矩阵；记录所有未验证原因。
4. 逐条核对第一部分“目标完成判据”。

退出：代码/文档/验证一致，计划可标记 completed。

### 验证 (Validation)

本计划创建时未执行构建/测试。

RenderCore 单测（配置 `DSM_BUILD_TESTS=ON`）：

```powershell
ctest --test-dir <render-core-test-build> -C Debug --output-on-failure -R "ShaderReflection|ParameterLayout|ParameterBindingPool|RenderGraphBarrier"
```

RenderLab（仓库根目录，日志写 `.tmp/verification/`）：

```powershell
cmake --preset renderlab
cmake --build --preset renderlab-debug
python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --smoke-frames 25 --debug-layer
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --deferred --smoke-frames 25 --debug-layer
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --smoke-frames 300
cmake --build --preset renderlab-release
```

涉及 Shader include/路径约定时增加：

```powershell
python Engine\Tools\dsm.py verify --gate shader-includes --task pass-parameters
```

必须观察：Debug Layer error=0；Forward/Deferred 画面无回归；BindingSetPool entries/descriptorEstimate 不随帧数线性增长；Resize/场景切换后无残留描述符。

### 进展 (Progress)

- 2027-01-01：完成只读代码审计和两版方案细化。
- 2027-01-01：第一部分已改为可读的目标架构/编程模型/逐文件接口蓝图；第二部分改为 AI 执行约束和里程碑。
- 2027-01-01：完成 `ResourceStates` Pixel/NonPixel 单侧状态、BindingSet visibility 推导、
  Compute Pass 直接状态修正和 RenderGraph Compute Read 映射；最终按 NVRHI 对齐枚举值，
  所有模块需全量重编译。
- 2027-01-01：Forward、Deferred、原生 TAA 各 10 帧 smoke 通过，Debug Layer 无 error/warning。
- 其余 M0-M7 尚未执行。
- 阻塞：无。

### 意外与发现 (Surprises & Discoveries)

- RenderCore 已包含 RenderGraph、ShaderCache、DXC，可承载 Reflection/Parameter；无需新模块。
- `BindingSet` 的 `trackLiveness` 与 CommandList `refResources` 可在不改 RHI 的情况下支持上层有界缓存。
- D3D12 RootSignature 缓存按 BindingLayout 指针哈希，必须在 Parameter 层做 canonical layout。
- DSM 曾把 NVRHI 的 `PixelShaderResource` / `NonPixelShaderResource` 折叠成单个 `ShaderResource`，
  且 `SetResourceStatesForBindingSet` 未按 Layout visibility 区分；现已按 NVRHI 对齐为
  `Pixel = 0x20`、`NonPixel = 0x40`、`ShaderResource = Pixel | NonPixel`，并通过 visibility
  推导和 RenderGraph Compute Read 映射修正状态跟踪。
- `SetPushConstants` 是单块模型，参数系统必须限制 `RootConstants<T>` 数量。
- Shadows、PostEffect、TAA-DLSS、Bindless 全局表和 SBT 需要保留 Escape，不应统一强行参数化。

### 决策记录 (Decision Log)

- **除 `ResourceStates` 的 NVRHI 对齐外无 RHI 改动**：`Pixel/NonPixel/ShaderResource` 采用
  NVRHI 数值布局，其他 RHI 接口保持现有 CreateBindingLayout/CreateBindingSet/Pipeline/CommandList；
  接受 cache miss 成本。
- **保留 Pass 对象和 Setup/Execute**：不照搬 UE 无状态函数/每帧 AllocParameters。
- **PFR + 字段 Traits**：不写每字段宏，不复制 register/space，不依赖 RTTI 名称。
- **Reflection 校验 + C++ 类型决定策略**：根常量/动态 CBV/静态采样器/Bindless/附件由字段类型决定。
- **复用现有 BindingLayout→RootSignature 路径**：不生成第二套 RootSignature 系统。
- **RenderGraph 核心不依赖 Material/Reflection**：依赖、剔除和 Barrier 只处理逻辑访问。
- **普通 Pass 单一路径，特殊 Pass 显式 Escape**：避免双轨和错误抽象。

### 结果与复盘 (Outcomes & Retrospective)

已完成 `ResourceStates` 对齐子集，其余参数/绑定重构尚未实施。完成后预期：

- 普通 Pass 不再手写 BindingLayout、BindingSet、物理资源组合缓存和常规 ResourceStates。
- Reflection 与参数结构构造期校验，错误可定位。
- RenderGraph 自动生成依赖和屏障，同时保留显式扩展点。
- RenderCore 不依赖 Material；除 `ResourceStates` 对齐外，RHI 公共接口和 D3D12 后端不变。

后续 RHI 允许修改时再单独立项：瞬态描述符分配/借用 BindingSet、静态采样器、多根常量块、光追库反射/SBT。

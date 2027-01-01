# UE 5.7.4 Shader 系统源码分析

**源码版本**: UE 5.7.4，Branch `UE5`，Compatible Changelist `47537391`
**分析日期**: 2026-11-20
**源码根目录**: `E:\Unreal\UnrealEngine`

## 摘要

UE 的 Shader 系统不是“把 HLSL 文件交给 DXC 然后把 DXIL 存起来”的单层缓存，
而是一套围绕 ShaderMap 构建的资源编译、分布构建、序列化和运行时加载系统。

核心对象关系可以概括为：

```text
FShaderType
  +- source file / entry point / frequency / permutation policy
  +- FShader instances

FShaderMap
  +- FShaderMapContent
       +- FShader instances
       +- FShaderPipeline instances
  +- FShaderMapResource
       +- lazy FRHIShader objects
  +- serialized cache / cooked archive

FShaderCompilerInput
  +- FShaderCompilerEnvironment
  +- FShaderType / VertexFactory / target / permutation
  +- preprocess
  +- per-shader job cache / DDC
  +- ShaderCompileWorker
  +- IShaderFormat backend
  +- FShaderCompilerOutput
```

UE 的关键设计不是某一个类，而是以下四条边界同时成立：

1. Shader 身份由类型、平台、frequency、permutation、源码依赖和编译环境共同定义。
2. ShaderMap 是缓存、序列化、加载和渲染线程发布的主要单位。
3. 单 Shader 编译任务还有独立的 input hash、dedupe、内存/DDC job cache 和异步状态机。
4. Shader code、RHI shader、PSO 是三个独立缓存层，不能用同一个 key 和生命周期混在一起。

## 1. 源码分层

### 1.1 RenderCore

`Engine/Source/Runtime/RenderCore` 提供与具体引擎资源无关的基础设施：

- `Public/Shader.h`
  - `FShader`
  - `FShaderType`
  - `FShaderMapContent`
  - `FShaderMapBase`
  - `FShaderMapResource`
  - `FShaderPipeline`
- `Public/ShaderCore.h`
  - `FShaderTarget`
  - `FShaderCompilerEnvironment`
  - `FShaderParameterMap`
- `Public/ShaderCompilerCore.h`
  - `FShaderCompilerInput`
  - `FShaderCompilerOutput`
- `Public/ShaderPermutation.h`
  - 编译期 permutation domain
- `Public/ShaderParameterStruct.h`
  - C++ 参数结构到 shader metadata/binding 的宏系统
- `Public/ShaderCodeLibrary.h`
  - cooked shader code 库
- `Public/ShaderSource.h`
  - shader source 和 include dependency
- `Private/ShaderCore.cpp`
  - 虚拟 shader 路径、源码缓存、include 扫描、预处理器、源码 hash
- `Private/Shader.cpp`
  - `FShaderType` 注册、参数绑定组装、shader type layout
- `Private/ShaderMap.cpp`
  - ShaderMap 查找、序列化和过期判断
- `Private/ShaderCodeLibrary.cpp`
  - cooked shader library 的加载和 IoStore 接入

### 1.2 Engine/Material

`Engine/Source/Runtime/Engine` 负责更高层的资源语义：

- `Public/GlobalShader.h`
  - `FGlobalShaderType`
  - `FGlobalShaderMap`
  - `FGlobalShader`
- `Public/MaterialShaderType.h`
  - `FMaterialShaderType`
- `Public/MeshMaterialShaderType.h`
  - `FMeshMaterialShaderType`
- `Public/MaterialShared.h`
  - `FMaterial`
  - `FMaterialShaderMap`
  - `FMaterialShaderMapId`
- `Private/Materials/HLSLMaterialTranslator.cpp`
  - 材质图和表达式图翻译为 HLSL
- `Private/Materials/MaterialShader.cpp`
  - Material ShaderMap DDC key、DDC 加载、保存、结果处理
- `Private/ShaderCompiler/ShaderCompiler.cpp`
  - `FShaderCompilingManager`
  - global shader 编译
  - 异步任务协调
- `Private/ShaderCompiler/ShaderCompilerJobCache.cpp`
  - 单 shader job cache、DDC、dedupe、in-flight 合并
- `Private/ShaderCompiler/ShaderCompilerThreadRunnable.cpp`
  - worker 进程管理、文件协议、本地回退

### 1.3 ShaderCompileWorker

- `Engine/Source/Programs/ShaderCompileWorker/Private/ShaderCompileWorker.cpp`
- `Engine/Source/Runtime/RenderCore/Private/ShaderCompileWorkerUtil.cpp`

主要职责：

- 读取 Editor/Cooker 写出的 worker input。
- 加载平台 `IShaderFormat` 模块。
- 执行预处理和平台编译。
- 把 `FShaderCompilerOutput` 写回 worker output。

### 1.4 平台 ShaderFormat

Windows D3D 后端位于：

- `Engine/Source/Developer/Windows/ShaderFormatD3D/Private/ShaderFormatD3D.cpp`
- `D3DShaderCompiler.cpp`
- `D3DShaderCompilerDXC.cpp`

`IShaderFormat` 是平台编译器的抽象入口，不是简单 DLL wrapper。它负责：

- shader format version
- platform-specific compiler flags/defines
- preprocessing
- DXC/FXC/Metal/Vulkan/etc. backend 调用
- reflection、parameter map、used attributes
- output hash、debug symbols、platform statistics

## 2. Shader 源码层

### 2.1 .usf 和 .ush

UE 约定：

- `.usf`：shader 文件，通常是实际编译入口。
- `.ush`：include 文件。

仓库中实际存在大量：

```text
Engine/Shaders/Private/*.usf
Engine/Shaders/Private/*.ush
Engine/Shaders/Public/*.ush
Engine/Shaders/Shared/*.h
```

`ShaderCompileWorker` 只接受 `.usf` 作为 primary source，`.ush` 只作为 include。

### 2.2 虚拟 shader 目录

UE 不直接依赖物理路径。`AddShaderSourceDirectoryMapping` 把一个虚拟根映射到一个真实目录：

```text
/Engine -> <Engine>/Shaders
/Plugin/<Name> -> <Plugin>/Shaders
/Project -> <Project>/Shaders
```

源码中的关键函数：

- `GetShaderSourceFilePath`
- `LoadCachedShaderSourceFile`
- `AddShaderSourceDirectoryMapping`
- `AllShaderSourceDirectoryMappings`

真实映射在 C++ 启动阶段建立。`/Engine/Generated` 被保留给 C++ 生成内容，
不允许真实目录抢占该虚拟路径。

### 2.3 源码缓存和 include 扫描

`Engine/Source/Runtime/RenderCore/Private/ShaderCore.cpp` 中的 `GShaderFileCache`
缓存：

- 原始源码
- 去注释后的源码
- include dependency 信息

源码 hash 由独立的 shader source/hash cache 路径计算并缓存。

`InternalGetShaderIncludes` 会递归扫描：

- 绝对虚拟 include
- 相对 include
- 平台专用 include
- generated include

对于 MaterialTemplate 有特殊处理：

- `/Engine/Generated/Material.ush` 在依赖扫描中替代为
  `/Engine/Private/MaterialTemplate.ush` 的模板 hash。
- 平台生成的 `VertexFactory.ush`、`UniformBuffers/*.ush` 等 generated include
  不作为普通文件依赖，而是由对应模板、metadata、layout 和编译环境参与 key。

这解决了一个重要问题：不能在每次材质变化时把整个项目 shader 树重新 hash。

### 2.4 源码 hash

`FShaderType::GetSourceHash` 不是只 hash 主 `.usf`：

```text
source hash = source file + recursive include closure
```

平台替换后的文件也参与对应平台的 hash。

`AppendShaderDependencies` 进一步把以下内容加入 ShaderMap DDC key：

- shader type name
- permutation id
- ray tracing payload type/size
- source hash
- root parameter metadata
- shader type layout hash
- referenced uniform buffers
- shader pipeline stage source hashes
- vertex factory source hash
- vertex factory 每个 frequency 的参数布局 hash
- vertex factory 引用的 uniform buffer

这意味着 UE 的 DDC key 不是“文件名 + defines”，而是完整的 shader map
编译依赖图。

## 3. Shader 对象模型

### 3.1 FShader

`FShader` 表示一个已经编译出来的 shader 实例，包含：

- `FShaderType*`
- `FVertexFactoryType*`
- `FShaderTarget`
- `ResourceIndex`
- `SourceHash`
- `VFSourceHash`
- `OutputHash`
- `SortKey`
- `FShaderParameterBindings`
- `FShaderParameterMapInfo`
- uniform buffer parameter 列表

它不是 RHI shader。`FShader` 是渲染层对象，负责类型、参数和资源索引；
真正的 `FRHIShader` 由 `FShaderMapResource` 延迟创建。

### 3.2 FShaderType

`FShaderType` 是 shader 类的静态描述和工厂：

- name
- source filename
- function name
- frequency
- permutation count
- type layout
- root parameter metadata
- `ConstructSerializedInstance`
- `ConstructCompiledInstance`
- `ShouldCompilePermutation`
- `ShouldPrecachePermutation`
- `ModifyCompilationEnvironment`
- `ValidateCompiledResult`
- `GetSourceHash`

`DECLARE_SHADER_TYPE`/`IMPLEMENT_SHADER_TYPE`、`DECLARE_GLOBAL_SHADER`/
`IMPLEMENT_GLOBAL_SHADER` 通过宏注册静态 `FShaderType` 对象。

注册发生在静态初始化阶段，因此 UE 可以在不加载实际材质的情况下知道：

- 引擎中有哪些 shader 类型
- 每个类型使用哪个 `.usf`
- 每个类型有多少 permutation
- 哪些 shader 需要进入 global shader map

### 3.3 FShaderMap

`FShaderMapContent` 是“不同 shader type 的集合”：

- shader type hashed name
- permutation id
- `FShader*`
- `FShaderPipeline*`
- platform

`FShaderMapBase` 管理：

- `FShaderMapContent`
- `FShaderMapResource`
- frozen memory image
- serialization
- `FShaderMapPointerTable`

`FShaderMapResource` 负责运行时 RHI shader：

- 按 shader index 查 `FRHIShader*`
- 第一次访问时创建 RHI shader
- 通过 atomic pointer + critical section 做 double-checked locking
- 如果必需 shader 创建失败，直接 fatal

因此 `FShaderMap` 是“逻辑编译结果”，`FShaderMapResource` 是“运行时资源包装”，
两者生命周期不同。

### 3.4 Shader pipeline

`FShaderPipelineType` 表示由多个 stage 组成的 shader pipeline，例如 VS + PS。
它不是 D3D12 PSO：

- 它描述 shader stage 组合。
- 它可以选择把多个 stage 一起编译。
- 它支持“前一 stage 的可使用输出传给后一 stage”，减少插值器输出。
- 最终仍然由 RHI/PSO cache 创建真正的 graphics pipeline state。

`FShaderPipelineCompileJob` 还包含多个 `StageJobs`，负责 pipeline 内的依赖编译。

## 4. Permutation

`ShaderPermutation.h` 定义了编译期 permutation domain：

- `FShaderPermutationBool`
- `TShaderPermutationInt`
- `TShaderPermutationSparseInt`
- `TShaderPermutationDomain`

用户通常写：

```cpp
using FPermutationDomain = TShaderPermutationDomain<
    FUseLightingDim,
    FShadowQualityDim>;
```

domain 通过混合进制把多个维度压缩成单个 `PermutationId`。

每个 shader type 的 `ShouldCompilePermutation` 决定该组合是否合法。
`ModifyCompilationEnvironment` 会把 domain 中的取值写成预处理 define。

关键流程：

```text
PermutationVector
  -> ToDimensionValueId()
  -> PermutationId
  -> FShaderTarget + type dependencies
  -> ShouldCompilePermutation
  -> ModifyCompilationEnvironment
  -> FShaderCompilerInput
```

这样避免了“每个排列都写一个 C++ shader 类”的爆炸，同时保留强类型维度。

## 5. Global Shader

### 5.1 定义

Global shader 不依赖材质或 Vertex Factory，典型用于：

- post process
- compute pass
- clear/copy/mipmap
- ray tracing global shaders
- RDG utilities

典型声明：

```cpp
class FMyComputeCS : public FGlobalShader
{
    DECLARE_GLOBAL_SHADER(FMyComputeCS);
    SHADER_USE_PARAMETER_STRUCT(FMyComputeCS, FGlobalShader);

    using FPermutationDomain = TShaderPermutationDomain<FMyDim>;

    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<float>, Output)
    END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(
    FMyComputeCS,
    "/Engine/Private/MyCompute.usf",
    "MainCS",
    SF_Compute);
```

### 5.2 GlobalShaderMapId

`FGlobalShaderMapId` 保存：

- shader platform
- target platform/layout
- 每个 source filename 对应的 `FShaderTypeDependency`
- shader pipeline dependencies
- editor-only permutation flags

Global ShaderMap 的 DDC 请求是按 source filename 分组的。
`FGlobalShaderMap` 内部使用 `SectionMap` 保存 source filename 对应的 sections。

### 5.3 CompileGlobalShaderMap

`CompileGlobalShaderMap(Platform, TargetPlatform, bRefreshShaderMap)` 的主流程：

1. 创建 `FGlobalShaderMap`。
2. 尝试读取 cooked global shader cache。
3. Editor 下构造 `FGlobalShaderMapId`。
4. 按 source filename 构造 DDC requests。
5. 并行查询 DDC。
6. 命中：`FGlobalShaderMapSection::CreateFromCache`。
7. 未命中：调用 `VerifyGlobalShaders`，提交 global shader compile jobs。
8. 完成后将编译结果加入 global shader map。
9. 根据配置立即创建全部 RHI shaders。
10. 需要时创建 recursive shaders。

这条路径保证引擎启动时能够在不渲染的情况下准备 global shader；
cook/shipping 则优先加载 cooked cache。

## 6. Material Shader

### 6.1 FMaterial 的三重职责

`MaterialShared.h` 明确说明 `FMaterial` 同时承担：

1. 材质编译输入和扩展点。
2. 渲染器访问材质属性的接口。
3. 保存异步编译中的 ShaderMap 和编译错误。

这不是单一数据对象，而是材质编译域的核心聚合根。

### 6.2 MaterialShaderMapId

`FMaterialShaderMapId` 包含：

- `BaseMaterialId`
- `QualityLevel`
- `FeatureLevel`
- `Usage`
- `UsageCustomOutput`
- static switch/component mask/terrain layer 参数
- material layer ID
- referenced material functions
- parameter collections
- shader type dependencies
- shader pipeline dependencies
- vertex factory dependencies
- texture references hash
- expression includes hash
- base property overrides hash
- external code references hash
- HLSL generator version
- preferred shader code format
- Substrate compilation config
- platform type layout parameters

它是“这个材质、这个平台、这个质量级别、这个静态参数组合需要的一张 ShaderMap”
的完整静态身份。

### 6.3 材质图到 HLSL

材质图的编译不是直接把节点交给 DXC，而是先经过：

```text
UMaterial graph
  -> FMaterial
  -> FHLSLMaterialTranslator
  -> generated HLSL
  -> /Engine/Generated/Material.ush
  -> BasePassPixelShader.usf / BasePassVertexShader.usf / ...
```

`BasePassPixelShader.usf`、`BasePassVertexCommon.ush` 等真实 shader 会：

```hlsl
#include "/Engine/Generated/Material.ush"
#include "/Engine/Generated/VertexFactory.ush"
```

`MaterialTemplate.ush` 中拥有大量模板占位符，例如：

- `material_declarations`
- `pixel_material_inputs`
- `custom_functions`
- `evaluate_material_attributes`
- `calc_pixel_material_inputs_*`

`FHLSLMaterialTranslator::GetMaterialShaderCode()` 使用模板解析器填充这些占位符。

`FMaterial::Translate_Legacy` 将生成结果加入共享编译环境：

```cpp
OutMaterialEnvironment->IncludeVirtualPathToContentsMap.Add(
    TEXT("/Engine/Generated/Material.ush"),
    MoveTemp(MaterialShaderCode));
```

这意味着一个材质 shader 的实际源码 =
基础 `.usf` + 公共 `.ush` + Material 生成 HLSL + VertexFactory 生成 HLSL。

### 6.4 Material ShaderMap

`FMaterialShaderMapContent` 保存：

- 通用 material shader
- material shader pipeline
- 每个 Vertex Factory 对应的 `FMeshMaterialShaderMap`
- `FMaterialCompilationOutput`
- uniform expression 信息
- debug source/friendly name

`FMaterialShaderMap` 按 `FMaterialShaderMapId` 查找和注册。
`CacheShaders` 会：

1. 在内存中查找相同 ShaderMapId。
2. 如果已有 in-flight map，挂到已有的 compiling map。
3. 尝试 `BeginLoadFromDerivedDataCache`。
4. DDC miss 后执行 material translation。
5. 为 shader type / vertex factory / permutation 生成 compile jobs。
6. 异步或同步等待编译。
7. 编译成功后生成 finalized clone。
8. 将结果注册并发布给材质资源。

一个 Material ShaderMap 可能包含几十到几千个 shader，而不是一个 shader 文件。

### 6.5 Vertex Factory

`FMeshMaterialShaderType` 是 material shader 和 vertex factory 的交叉点：

- `FVertexFactoryType::ModifyCompilationEnvironment`
- `FVertexFactoryType::ShouldCache`
- 每个 frequency 的 shader parameter layout
- `FVSourceHash`

`FMaterialShaderMapContent` 按 `VertexFactoryType` 保存独立的 mesh shader map。
这也是 UE 中“材质 × 顶点工厂”稀疏矩阵的来源。

## 7. Cache Key

UE 至少有三层缓存 key，不能混为一谈。

### 7.1 ShaderMap DDC key

Global shader map key 包含：

- `GSM` 前缀和 global DDC GUID
- shader format
- shader format version
- platform key
- shader type dependencies
- pipeline dependencies
- vertex factory dependencies
- source hashes
- parameter metadata/layout hashes
- compile environment hash

Material shader map key 包含：

- `MATSM` 前缀和 material DDC GUID
- shader format/version
- global shader map/platform key
- `FMaterialShaderMapId`
- `FMaterialShaderParameters`
- material shader type compile environment hashes
- vertex factory compile environment hashes
- material attribute map key
- GBuffer DDC key
- HLSL translation version
- material template hash
- project name

最终 key 再用 `FIoHash::HashBuffer` 转成 Derived Data Cache key。

### 7.2 Per-shader job input hash

`FShaderCompileJob::GetInputHash()` 的参与字段非常关键：

- `UE_SHADER_CACHE_VERSION`
- shader format version
- preferred shader code format
- `FShaderTarget`
- entry point
- 是否 pipeline 编译
- bindless 开关
- 合并后的 `FShaderCompilerEnvironment` 的编译依赖
- 预处理过程中出现的 `UESHADERMETADATA_*` directives
- 预处理后的 stripped source
- secondary preprocessed source
- root parameter layout signature

这说明 UE 的 per-shader cache 并非只看 include hash，而是看“预处理后的最终输入”。

### 7.3 Output hash

`FShaderCompilerOutput::GenerateOutputHash()` hash：

- 非 optional shader code bytes
- `FShaderParameterMap`

optional debug data、source text、symbols 不进入 output hash。
这样多个 shader permutation 即使来源不同，只要最终 bytecode 和 parameter map
相同，就可以共享同一个 cooked shader code。

## 8. DDC 与 Per-Shader Job Cache

### 8.1 Material ShaderMap DDC

主要流程在 `MaterialShader.cpp`：

- `GetMaterialShaderMapKeyString`
- `GetMaterialShaderMapKey`
- `BeginLoadFromDerivedDataCache`
- `SaveToDerivedDataCache`

DDC 记录包含：

- ShaderMapId
- ShaderMap content
- shader code resources
- parameter metadata
- debug/editor data

加载后会用 `ShaderMap->GetShaderMapId()` 和当前 material parameters 重新计算 key，
并与请求 key 比较。如果不一致会报错，避免错误 DDC 命中污染运行时。

### 8.2 Per-shader Job Cache

UE 5.7 中还有独立于 Material ShaderMap 的 `FShaderJobCache`：

- 以 `FShaderCompilerInputHash` 为 key。
- 先查进程内 `InputHash -> FShaderJobData`。
- 再查 per-shader DDC。
- 相同 hash 的多个 job 只编译一次，其他 job 进入 duplicate queue。
- 输出按 `OutputHash` 去重。
- 内存预算默认 16 GiB 和物理内存 5% 取更小值。
- 溢出时按占用清理旧输出。

状态机包括：

- Unset
- Ready
- Skipped
- Cancelled
- PendingDDC
- Queued
- PendingDistributedExecution
- PendingLocalExecution
- CompleteDistributedExecution
- CompleteFoundInCache
- CompleteFoundInDDC
- CompleteLocalExecution

### 8.3 Editor ODSC

UE 5.7 的 On Demand Shader Compilation 让 Editor 可以只编译当前需要使用的
shader permutation。`IsMaterialMapDDCEnabled` 在 job cache DDC 开启的 Editor 路径下
可以关闭完整 Material ShaderMap DDC，转而使用 per-shader job cache。

Cook 仍然使用完整 material shader map 路径，因为它需要确定性的完整 shader 集合。

这说明 UE 同时保留：

- 完整 ShaderMap 缓存，适合 cook 和大量资源交付。
- 单 Shader Job 缓存，适合 Editor 的按需编译和跨材质共享。

## 9. 编译调度和 Worker

### 9.1 任务层次

```text
FShaderType / FMaterialShaderType / FMeshMaterialShaderType
    -> Prepare FShaderCompileJob
    -> FShaderCompilingManager::SubmitJobs
    -> FShaderJobCache::SubmitJobs
    -> preprocess on UE::Tasks
    -> input hash
    -> cache / duplicate / DDC
    -> priority queue
    -> FShaderCompileThreadRunnable
    -> ShaderCompileWorker or direct DLL
    -> FShaderCompilerOutput
    -> FShaderMap finalize
```

### 9.2 Worker 文件协议

`FShaderCompileThreadRunnable` 写一个临时 UUID 文件，写入完成后 rename 为
`WorkerInputOnly.in`，避免 worker 读取半文件。

然后通过：

```text
ShaderCompileWorker.exe
  <working directory>
  <parent process id>
  <thread id>
  WorkerInputOnly.in
  WorkerOutputOnly.out
  -communicatethroughfile
  -TimeToLive=...
```

启动 worker。worker 加载 `IShaderFormat` 模块，读取 job，执行
`PreprocessShader` + `CompilePreprocessedShader`，写 output。

Editor 线程读取 output 并删除，避免重复消费。

如果 worker 崩溃且 output 不存在，系统记录错误并回退到直接 DLL 编译。

### 9.3 Async result

`FShaderCompilingManager::ProcessAsyncResults`：

1. 按 time slice 从 worker 收集结果。
2. 更新每个 ShaderMap 的 pending count。
3. 合并 finished jobs。
4. 在 game thread 按预算处理 completed maps。
5. 将 finalized shader maps 发布给材质/global map。
6. 清理已经过期的编译 ID。

Player/Editor 渲染线程不会直接拿半完成 ShaderMap。

## 10. Preprocess 与平台编译

### 10.1 IShaderFormat

`IShaderFormat` 的主要接口：

- `GetVersion`
- `GetSupportedFormats`
- `ModifyShaderCompilerInput`
- `PreprocessShader`
- `RequiresSecondaryCompile`
- `CompilePreprocessedShader`
- `CompressShaderCode`
- `OutputDebugData`

`FShaderCompileJob` 先经过格式后端预处理器，再调用平台编译器。

### 10.2 D3D format

D3D ShaderFormat 根据输入决定：

- `PCD3D_SM5`
- `PCD3D_SM6`
- `PCD3D_ES3_1`
- DXIL preferred format
- SM5 使用 FXC 或兼容路径
- SM6/SM6.6/SM6.8 使用 DXC

`ModifyShaderCompilerInput` 会设置：

- `COMPILER_FXC`
- `COMPILER_DXC`
- `PLATFORM_SUPPORTS_SM6_0_WAVE_OPERATIONS`
- `PLATFORM_SUPPORTS_REAL_TYPES`
- `PLATFORM_SUPPORTS_INLINE_RAY_TRACING`
- shader target major/minor
- bindless/root constants/diagnostic buffer 相关定义

### 10.3 DXC 输出

DXC 编译后 UE 读取：

- DXIL object
- reflection blob
- error blob
- optional PDB/symbols
- DXC shader hash

Reflection 用于生成：

- `FShaderParameterMap`
- resource bindings
- stride/type/UAV/SRV validation

编译成功后：

- `GenerateOutputHash`
- `CompressOutput`
- `ShaderCodeResource`
- cache

### 10.4 Secondary compile

某些平台/格式需要 secondary compile，例如特定精度或后端要求。
`IShaderFormat::RequiresSecondaryCompile` 决定是否需要第二套预处理和输出；
最终把 primary/secondary code 打包并校验 used attributes。

## 11. 参数反射与绑定

### 11.1 C++ 参数结构

UE 用宏声明 shader 参数结构：

```cpp
BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
    SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<float>, Output)
    SHADER_PARAMETER(FVector4f, Params)
END_SHADER_PARAMETER_STRUCT()
```

这些宏生成：

- C++ 字段
- `FShaderParametersMetadata`
- 成员 offset/type/name
- layout hash/signature
- HLSL struct declaration 所需信息
- static validation 信息

`SHADER_USE_PARAMETER_STRUCT` 把 `FParameters::FTypeInfo` 绑定到 shader 的 root metadata。

### 11.2 编译期和运行时校验

编译时：

- root parameter metadata 进入 `FShaderCompilerInput`
- metadata/layout hash 进入 cache key
- 参数结构生成 shader binding layout

编译后：

- DXC reflection 产生 parameter map
- `FShaderParameterMap::VerifyBindingsAreComplete` 检查未绑定参数

运行时：

- `FShader` 构造时调用 `BuildParameterMapInfo`
- 自动绑定 uniform buffer 参数
- 保存 SRV/sampler/uniform buffer/loose parameters 的 binding 信息
- `ParameterMapInfo.Hash` 提供稳定的绑定布局摘要

这比“所有参数都靠手写字符串和 BaseIndex”更安全，但也显著增加编译、序列化和版本管理复杂度。

## 12. Serialization / RHI / Cooked library

### 12.1 FShaderMapResourceCode

`FShaderMapResourceCode` 保存：

- `ShaderHashes`
- `ShaderCodeResources`
- `ResourceHash`
- editor debug/symbol/statistics 数据

`AddShaderCompilerOutput` 通过 `LowerBound` 按 `OutputHash` 插入：

- 相同 output hash 的 shader code 只存一份
- editor-only warnings/symbols 可以合并到已有 entry

因此 UE 在 ShaderMap 内已经做了一层 bytecode 去重。

### 12.2 RHI shader

`FShaderMapResource`：

- `RHIShaders` 是 `std::atomic<FRHIShader*>[]`
- `GetShader` 使用 acquire load
- 未创建时进入 `CreateShaderOrCrash`
- critical section 防止同 index 被多线程重复创建

`FShaderMapResource_InlineCode` 处理 inline code；
`FShaderMapResource_SharedCode` 处理 cooked shader library。

### 12.3 ShaderCodeLibrary

Cook 时：

- `FShaderLibraryCooker`
- `AddShaderCode`
- `SaveShaderLibraryChunk`
- `FinishPopulateShaderLibrary`

运行时：

- `FShaderCodeLibrary::OpenLibrary`
- `FShaderCodeArchive::CreateShader`
- `FIoStoreShaderCodeArchive`

关键设计：

- 多个 ShaderMap 引用同一个 unique shader code。
- shader code 按 group 分块，可压缩、可 IoStore 异步加载。
- runtime 先映射/预加载 group，再按需要创建 `FRHIShader`。
- 未使用 shader 可以延迟创建或跳过。

`FShaderMapResource_SharedCode::CreateRHIShaderOrCrash` 会把 ShaderMap 的 local index
映射到 library shader index，再调用 `LibraryInstance->GetOrCreateShader`。

## 13. Global Shader 与 Cooked/ODSC 加载矩阵

| 场景 | Global shader | Material shader |
|---|---|---|
| Editor cold | 源码验证 -> DDC -> Worker/Direct compile | Material translate -> DDC/JobCache -> Worker/Direct compile |
| Editor warm | Global shader map DDC sections | Material map DDC 或 per-shader job cache |
| Editor ODSC | 可能只加载/编译需要部分 | 只编译需要 permutation |
| Cook | 生成完整 global shader map | 生成完整 material shader map |
| Shipping | 加载 cooked global cache/library | 加载 cooked material shader/library |

UE 的目标不是“永远运行源码编译”，而是让 source、DDC、cook artifact 和 runtime
资源之间有可替代、可验证的路径。

## 14. PSO 缓存

Shader code cache 与 PSO cache 必须分开理解。

- Shader code cache 解决：HLSL/材质 -> DXIL。
- PSO cache 解决：DXIL + input layout + raster/blend/depth/RT formats ->
  平台 pipeline state。

`PipelineStateCache.h` 提供：

- `GetAndOrCreateGraphicsPipelineState`
- `GetAndOrCreateComputePipelineState`
- `GetAndOrCreateRayTracingPipelineState`
- `PrecacheGraphicsPipelineState`
- `PrecacheComputePipelineState`
- `CheckPipelineStateInCache`
- 按时间驱逐
- runtime PSO hitch tracking
- driver cache unhealthy 统计

这层缓存不能塞进 Shader 文件缓存，因为 PSO key 还包含大量 render state 和资源格式。

## 15. UE Shader 系统为什么这么复杂

复杂度来自以下相互冲突的目标：

1. **正确性**：任何源码、include、平台、参数布局、编译器版本变化都必须使旧产物失效。
2. **增量性**：不能因为一个材质变化而重编译整个引擎 shader。
3. **规模**：Ultimate 项目可能有数十万到数百万 permutation，不能全部驻留内存。
4. **多平台**：不同 RHI 需要不同 bytecode、reflection、compression 和格式版本。
5. **Editor 体验**：材质编辑需要按需、异步、可取消、可热更新，并避免主线程卡顿。
6. **Cook 确定性**：cook 必须得到完整、可复现、可打包的 shader 集合。
7. **Shipping 体积**：需要通过 output hash 去重、ShadeLibrary、压缩和分块控制包体。
8. **调试**：需要 DDC key、输入 hash、symbol、编译统计、Worker crash 日志和稳定 key。

因此，UE 的“完整 Shader 系统”不是可以一次照搬的类，而是一组渐进演化的边界。

## 16. DSMEngine 当前实现（2026-12-25 重构后）

当前 DSMEngine 的 Shader 代码位于 `Engine/Source/Runtime/RenderCore`：

```text
Public/Shader/
  Shader.h                     # 材质/资源引用的文件身份
  ShaderCache.h                # 主线程 Shader 服务门面
  ShaderTypes.h                # 编译描述、选项、错误和字节码

Private/Shader/
  Shader.cpp
  ShaderCache.cpp
  ShaderCompiler.h/.cpp
  Detail/
    ShaderCacheKey.h/.cpp
    ShaderDependency.h/.cpp
    ShaderDiskCache.h/.cpp
    ShaderIncludeHandler.h/.cpp
```

当前实现要点：

- `ShaderCache` 是主线程同步组件，由 `GraphicsRenderer` 独占持有；不再保留并发请求队列、
  `promise`/`shared_future` 或锁。
- 每次请求开始时根据 `ContentPaths` generation 构建不可变上下文，固定项目、缓存根和预算。
- 主文件和 DXC 实际读取的 include 字节进入 `ShaderSourceSet`；依赖记录 canonical 虚拟路径、
  大小和内容 hash，条件 include 与传递 include 由 DXC 的真实读取结果决定。
- 根请求指纹包含 canonical 主路径、类型、模式、入口、defines、编译选项、编译器版本和主文件
  hash，用于定位依赖清单；格式版本 2 编译 key 用于定位内容寻址 DXIL 产物。
- 同一 generation 内缓存根请求到编译 key 的解析；`InvalidateSources()` 清空内存状态并让下一次
  请求重新校验依赖内容，不依赖 mtime。
- 引擎 Shader 产物/清单位于 `%LOCALAPPDATA%/DSMEngine/ShaderCache`，项目 Shader 位于
  `<project>/Intermediate/ShaderCache`；两者都使用 `artifacts/` 和 `manifests/` 分片目录。
- 文件头包含 magic、格式版本、key、长度和 checksum；损坏项通过 Windows 文件句柄标记删除后
  回退 miss。缓存有高低水位淘汰、孤儿清理、过期临时文件清理和旧平铺文件清理。
- DXC 源名使用稳定虚拟路径，跨工作树复用引擎 DDC 时不会把物理路径写入调试信息。

与 UE 的当前差距：

| 维度 | UE 5.7.4 | DSMEngine 当前 |
|---|---|---|
| shader 身份 | FShaderType + permutation + platform + dependency graph | ShaderCompileDesc + 根请求指纹 + 依赖清单闭包 |
| 缓存单位 | ShaderMap + per-shader job | 单个 Shader key |
| include dependency | 递归 closure + platform/template 特化 | DXC 实际读取路径 + 内容 hash + 持久清单 |
| 参数绑定 | metadata/reflection/generated layout | RHI 手写 binding |
| 编译调度 | 异步任务 + Worker 进程 | 主线程同步 DXC |
| DDC | Global/Map/per-shader DDC + ODSC | 本地文件 DXIL cache（按内容寻址） |
| cooked 交付 | ShaderCodeLibrary/IoStore 分组 | 无 |
| PSO | 独立 precache/cache | 无统一 PSO cache |
| 错误模型 | 结构化 compile output + job status | expected + 字符串诊断（错误码映射仍待完善） |
| 热更新 | ShaderMap/ODSC/重新编译路径 | 显式 `InvalidateSources()` 已具备，文件监视/自动热重载尚未接入 |

这不意味着 DSMEngine 应该直接照搬 UE；当前规模下，异步 Worker、材质图和完整 UObject/DDC
体系仍应按实际需求逐步引入。

## 17. DSMEngine 当前实现：已完成与剩余项

### 已完成

- **请求上下文与项目切换**：删除 `OnProjectChanged` 和可变磁盘配置；主线程请求入口按
  `ContentPaths` generation 重建不可变上下文，内存条目和根请求解析随上下文清空。
- **真实依赖闭包**：主文件和 DXC 实际读取的 include 进入 `ShaderSourceSet`，持久依赖清单
  保存 canonical 虚拟路径、大小和内容 hash；无关 Shader 不再使其他缓存失效。
- **源码刷新契约**：`InvalidateSources()` 清空内存和根请求解析，下一次请求按内容 hash
  重新校验清单，不依赖文件时间。
- **磁盘生命周期**：`artifacts/` 与 `manifests/` 分片存储，文件头边界/checksum 校验，
  Windows 句柄级损坏删除，90%/75% 高低水位淘汰，24 小时临时/孤儿宽限期，旧平铺文件清理。
- **主线程契约**：当前没有后台编译调用方，删除 promise/shared_future、锁和 in-flight 表；
  调试构建校验调用线程。

### 仍待独立计划处理

- **GetOrThrow 与初始化失败传播**：`GetOrThrow` 仍只记录日志并返回空 handle，pass/pipeline
  初始化也尚未统一返回结构化失败；这属于 API 和调用链改造。
- **错误码映射**：`IncludeNotFound`、`DeviceUnavailable`、`CacheCorrupt`、`CacheIoFailed`
  仍主要是预留错误码；缓存损坏和 IO 失败按既定的 miss/告警策略恢复。
- **异步并发编译**：若未来引入 ShaderCompileWorker，需要重新设计 `ContentPaths` 并发契约、
  项目切换屏障、DXC 实例所有权和 job cache；不能直接恢复本次删除的 future 逻辑。
- **热重载自动化**：显式刷新入口已经存在，但文件监视、编辑器自动保存触发和 pass handle
  自动替换尚未接入。
- **Cooked ShaderLibrary、PSO cache 和参数元数据**：仍未实现，继续独立设计。

## 18. 推荐的演进路线

### 阶段 1：缓存正确性（已完成）

- 不可变 `ShaderCacheContext` 按 `ContentPaths` generation 重建，固定项目、缓存根和预算。
- `PreparedRequest` 固化主文件、根请求指纹、磁盘目标和本次依赖集合。
- 删除并发 in-flight 逻辑，明确主线程组件契约。
- 仍待独立计划：结构化错误传播、空 handle 防护和失败初始化测试。

### 阶段 2：建立 ShaderProgram / Permutation 抽象

当前 `ShaderCompileDesc + defines` 可以继续保留，但应提升为：

```text
ShaderProgramType
  +- canonical source
  +- entry point
  +- frequency
  +- permutation domain
  +- compiler environment policy
```

这样调用点只描述“哪个 shader 和哪个 permutation”，不需要直接拼 define。

### 阶段 3：实际 include closure 与依赖清单（已完成）

当前实现：

- 主文件和 include handler 实际读取的字节进入 `ShaderSourceSet`。
- 依赖清单保存 canonical 虚拟路径、大小和内容 hash，不使用正则或猜测式扫描。
- 根请求指纹定位可替换清单，依赖 hash 定位内容寻址产物。
- `InvalidateSources()` 提供显式源码 generation 刷新。
- 后续若接入文件监视器，只需要由监视事件触发同一刷新入口；平台模板 override 仍可后续扩展。

### 阶段 4：Per-shader async job cache

吸取 UE `FShaderJobCache`：

- `ShaderJobKey = input hash`
- `ShaderJobStatus = Ready/PendingDDC/Queued/Compiling/Complete/Failed/Cancelled`
- 同 input hash dedupe
- memory job cache
- disk job cache（可先沿用 ShaderDiskCache）
- worker/thread pool
- game thread publish

初始可以只做本地线程池，不引入独立 SCW 进程；接口保留 process backend。

### 阶段 5：参数结构和反射

为 DSMEngine 建立简化版：

- `BEGIN_SHADER_PARAMETER_STRUCT`
- root parameter metadata
- layout hash
- HLSL declaration 生成
- reflection validation
- binding completeness check

这比手工维护每个 pass 的 binding slot 更可靠，但应在 shader 数量增加后再做。

### 阶段 6：Cooked ShaderCodeLibrary 和 PSO cache

Cook 时：

- 按 output hash 去重 DXIL。
- 生成 shader map -> shader index 表。
- 支持压缩和分组。

运行时：

- 加载 shader library header。
- 按需预加载/创建 RHI shader。

PSO cache 独立于 Shader code cache，使用完整 pipeline state signature。

## 19. 对 DSMEngine 的建议结论

UE 已经证明必要的三个基本前提中，DSMEngine 已补齐两项：

1. **单一缓存上下文**：已完成；请求按 `ContentPaths` generation 使用不可变上下文。
2. **精确依赖闭包**：已完成；记录 DXC 实际读取文件并持久化依赖清单。
3. **结构化错误和初始化失败**：仍未完成；`GetOrThrow`、错误码映射和 pass 初始化传播需要独立改造。

后续按需求推进：

- per-shader async job
- parameter metadata
- cooked shader library
- PSO cache

UE 的 Shader 系统复杂，是因为它同时覆盖 Editor、Cook、Shipping、多平台、
大材质规模和异步编译。DSMEngine 当前应该借鉴其边界和数据流，而不是一次性复制其
所有机制。

## 20. 源码证据索引

### Shader 核心

- `RenderCore/Public/Shader.h`
  - `FShader`
  - `FShaderType`
  - `FShaderMapContent`
  - `FShaderMapBase`
  - `FShaderMapResource`
  - `FShaderMapResourceCode`
- `RenderCore/Public/ShaderCore.h`
  - `FShaderTarget`
  - `FShaderCompilerEnvironment`
  - `FShaderParameterMap`
- `RenderCore/Public/ShaderCompilerCore.h`
  - `FShaderCompilerInput`
  - `FShaderCompilerOutput`
- `RenderCore/Public/ShaderPermutation.h`
  - `FShaderPermutationBool`
  - `TShaderPermutationDomain`
  - `FShaderPermutationParameters`

### Global / Material

- `RenderCore/Public/GlobalShader.h`
  - `FGlobalShaderMapId`
  - `FGlobalShaderMap`
  - `FGlobalShader`
- `Engine/Public/MaterialShaderType.h`
  - `FMaterialShaderType`
- `Engine/Public/MeshMaterialShaderType.h`
  - `FMeshMaterialShaderType`
- `Engine/Public/MaterialShared.h`
  - `FMaterial`
  - `FMaterialShaderMapId`
  - `FMaterialShaderMap`
  - `FMeshMaterialShaderMap`
- `Engine/Private/Materials/HLSLMaterialTranslator.cpp`
  - `FHLSLMaterialTranslator`
  - `AppendVersion`
  - `GetMaterialShaderCode`
- `Engine/Shaders/Private/MaterialTemplate.ush`
  - material template placeholders

### DDC / Job / Worker

- `Engine/Private/Materials/MaterialShader.cpp`
  - `GetMaterialShaderMapKeyString`
  - `BeginLoadFromDerivedDataCache`
  - `SaveToDerivedDataCache`
- `Engine/Private/ShaderCompiler/ShaderCompilerJobCache.cpp`
  - `FShaderJobCache`
  - `SubmitJobs`
  - `FindOrAdd`
  - output dedupe
- `Engine/Private/ShaderCompiler/ShaderCompiler.cpp`
  - `FShaderCompilingManager`
  - `CompileGlobalShaderMap`
  - `ProcessAsyncResults`
  - `ProcessCompiledShaderMaps`
- `Engine/Private/ShaderCompiler/ShaderCompilerThreadRunnable.cpp`
  - worker input/output protocol
  - worker launch and local fallback
- `Programs/ShaderCompileWorker/Private/ShaderCompileWorker.cpp`
  - worker process loop

### Platform / Runtime / PSO

- `Developer/Windows/ShaderFormatD3D/Private/ShaderFormatD3D.cpp`
  - D3D ShaderFormat
- `D3DShaderCompilerDXC.cpp`
  - DXC compile, reflection, output
- `RenderCore/Public/ShaderCodeLibrary.h`
- `RenderCore/Private/ShaderCodeLibrary.cpp`
- `RenderCore/Public/ShaderCodeArchive.h`
- `RenderCore/Private/ShaderCodeArchive.cpp`
- `RHI/Public/PipelineStateCache.h`

## 21. 外部阅读

- [UE Shader Development](https://dev.epicgames.com/documentation/zh-cn/unreal-engine/shader-development-in-unreal-engine)
- [UE Materials](https://dev.epicgames.com/documentation/zh-cn/unreal-engine/unreal-engine-materials)
- [UE Mesh Drawing Pipeline](https://dev.epicgames.com/documentation/zh-cn/unreal-engine/mesh-drawing-pipeline-in-unreal-engine)


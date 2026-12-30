# Shader 编译与缓存模块审查

**状态**: 已实施并归档。
**实施计划**: `Docs/ExecPlans/Completed/2026-11-15-ShaderCompilationCacheRefactor.md`

## 范围

- `Engine/Source/Runtime/Render/ShaderCompiler.{h,cpp}`
- `Engine/Source/Runtime/Render/ShaderCache.{h,cpp}`
- `Engine/Source/Runtime/Render/Shader.{h,cpp}`
- `Engine/Source/Runtime/Render/Material.h`
- `Engine/Source/Runtime/Render/Renderer/RendererDX12.cpp`
- `Engine/Source/Runtime/Core/ContentPaths.{h,cpp}`
- shader include 约定与静态检查脚本

## 架构判断

总体分层合理：

- `ShaderCompiler` 负责 DXC、include 解析、编译参数和诊断。
- `ShaderCache` 负责进程内 shader handle 去重与磁盘 DXIL 缓存。
- pass 通过 `ShaderCompileDesc` 描述编译身份，不直接依赖 DXC。
- include 路径通过 VFS 虚拟根表达来源，静态检查禁止裸文件名和物理相对路径。
- 引擎与项目派生数据分别落到用户 DDC 和项目 `Intermediate`，符合外部交付边界。

当前不满足生产级缓存的要求，主要问题是“缓存身份”和“生命周期”没有形成单一、完整的契约。

## 问题

### P1：内存缓存没有项目代次

`ShaderCache.cpp:25` 的 `s_Cache` 只按 `ShaderCompileDesc` 作为 key。编辑器切换项目时，
同名 `/GameShaders/...`、相同 entry/type/defines 会命中上一个项目的 `ShaderHandle`。
磁盘路径虽然会计算项目源码哈希，但内存缓存完全不知道项目根已经改变。

影响：项目 A 与项目 B 存在同名 shader 时，项目 B 可能使用项目 A 的 shader。

建议：

- 引入单调递增的 shader source generation，在 `SetProjectRoot`/`ClearProjectRoot` 时递增。
- 内存 key 至少包含 `projectGeneration + canonicalVirtualPath + type + mode + defines`。
- 或明确要求项目切换时调用 `ShaderCache::Shutdown/Init`，并从渲染器生命周期强制保证。

### P1：磁盘 key 不包含构建配置和工具链身份

`ShaderCache.cpp:22` 只有手工维护的 `kCacheVersion`；`ShaderCompiler.cpp:161` 在 Debug/Release
使用不同参数（调试信息、优化和 `-Od`），但两者生成相同缓存 key。

影响：

- Release 运行后启动 Debug，可能读取优化版 DXIL。
- Debug 运行后启动 Release，可能读取带调试信息且未优化的 DXIL。
- DXC 包升级但未手工提升 `kCacheVersion` 时，会继续读取旧编译器产物。

建议：

- 定义结构化 `ShaderCompilerOptions`，作为编译参数唯一来源。
- 磁盘 key 哈希：编译器版本、target、编译参数、缓存格式版本、规范化路径、定义和源码依赖。
- 不再依赖“记得手工改版本号”作为主要失效机制。

### P1：缓存文件没有元数据、完整性校验和原子写入

`ShaderCache.cpp:114-135` 直接读取任意非空文件，`SaveToDisk` 直接 truncate 目标文件。

影响：

- 进程崩溃或并发写入可能留下半文件，后续仍被当成磁盘命中。
- 损坏 DXIL 只会在 `CreateShader/CreateShaderLibrary` 阶段失败，错误定位困难。
- 多个进程可能同时覆盖同一缓存文件。

建议：

- 写入临时文件后原子 rename。
- 文件头记录 magic、格式版本、key、源哈希和内容长度/校验和。
- 读取时完整校验；失败删除文件并回退重编译。

### P2：源码树哈希过粗且路径敏感

`ShaderCache.cpp:38-60` 把全目录所有 shader 文件和文件绝对 generic path 一起哈希。

影响：

- 修改任意一个 shader 会让该来源侧所有缓存失效。
- 仓库或项目移动路径会让全部缓存失效。
- 读取失败时 `continue`，可能生成“缺少依赖内容”的 key。

建议：

- 哈希相对路径和内容，不包含仓库绝对路径。
- 为每个主 shader 建立 include closure；至少先做项目/引擎相对路径闭包。
- 源码扫描失败时禁用本次磁盘缓存读写，避免错误命中。

### P2：项目源码哈希只在项目根变化时重算

`ShaderCache.cpp:68-76` 只在 `s_HashedProjectRoot` 变化时重算。

影响：同一进程内修改 `.hlsli` 后，如果主 shader 文件未变，磁盘 key 不会变化。
当前没有热重载，因此不影响普通冷启动/重启，但会阻碍后续热重载能力。

建议：

- 热重载模式显式刷新 source generation。
- 或基于文件时间戳/内容摘要维护 include closure，而不是缓存整个项目树的一次性哈希。

### P2：缓存服务生命周期未闭环

`RendererDX12.cpp:35` 调用 `ShaderCache::Init`，但析构函数没有调用 `ShaderCache::Shutdown`。

影响：

- `s_Device` 在渲染器销毁后成为悬空指针。
- `s_Cache` 继续持有 shader 对象直到下一次 `Init` 或进程退出。
- 并发或异常重启路径可能访问已销毁设备。

建议：在 `RendererDX12::~RendererDX12` 中、设备销毁前调用 `ShaderCache::Shutdown()`。

### P2：旧的 `Shader` 直编路径绕过 `ShaderCache`

`Shader.cpp:8-35` 仍维护第二套 `sm_CompiledShaders` 和 keyword 状态，并直接构造
`ShaderByteCode`。`Material::FindPass` 当前没有调用方，因此这条路径主要是死代码。

影响：

- 若未来被重新接入，会绕过统一缓存、磁盘缓存、项目代次和统计。
- 两套 keyword/cache 语义容易分叉。

建议：删除旧路径，或让 `Shader::GetPass` 只构造 `ShaderCompileDesc` 并转调 `ShaderCache`。

### P2：并发模型只有互斥，没有 in-flight 契约

`ShaderCache.cpp:158-184` 在全量 DXC 编译和磁盘 IO 期间持锁；`Get` 两个锁区之间允许
`Shutdown` 修改 `s_Device`。两个线程同时 miss 时会重复编译。

建议：

- 使用 `inflight<key, future<bytecode>>` 或等价状态机合并同 key 编译。
- 锁只保护表状态，DXC 编译和文件 IO 放在锁外。
- 生命周期使用 generation/epoch，`Shutdown` 后旧任务不得发布结果。

### P3：`GetByteCode` 没有独立的进程内字节码缓存

`ShaderCache.cpp:158` 每次 miss `s_Cache` 的裸字节码调用仍会访问磁盘或重新编译。
当前只有 DXR library 使用，调用次数少，但接口语义不完整。

建议：缓存条目统一保存 bytecode，`Get` 只在其上创建 `IShader`；增加可选 bytecode 内存缓存。

### P3：非法 shader type/mode 的断言无效

`ShaderCompiler.cpp:234` 使用 `assert("Invalid ShaderType")`；字符串字面量为真，断言不会触发。

建议：返回 `std::expected`/抛异常，并在 `BuildArguments` 前验证枚举。

### P3：源码编码与编译身份仍可收紧

`ShaderCompiler.cpp:194` 固定 `DXC_CP_ACP`。DXC 文档说明 ACP 可自动识别带 BOM 的 UTF，
但仓库 shader 约定为 UTF-8，且部分文件无 BOM。建议统一使用 `DXC_CP_UTF8` 并验证中文诊断输出。

`ShaderCompileDesc::type/mode` 也没有显式默认值。建议默认 `None/SM_6_0` 并在提交缓存前验证。

## 整合修改方案

### 目标模块边界

当前项目有 26 个 shader 文件、27 处 `ShaderCache::Get` 调用，编译仍在主线程同步执行。
此时拆成四个公开模块偏重，但把所有文件格式与 key 规则继续塞进 `ShaderCache` 也会让单类持续膨胀。

建议采用三个实际边界，而不是四个：

1. `ShaderCompiler`
   - 只接收已经规范化的编译请求。
   - 负责 DXC、include handler、诊断和字节码输出。
   - 返回 `std::expected<ShaderByteCode, ShaderCompileError>`，不再用空 vector 表示所有失败。
2. `ShaderDiskCache`
   - 负责缓存 key、文件头、完整性校验、原子写入和损坏文件回退。
   - 不持有 GPU 对象，也不持有 device。
   - 是内部实现模块，不暴露给 pass。
3. `ShaderCache`
   - 负责进程内条目、项目 generation、in-flight 合并和 `ShaderHandle` 生命周期。
   - 调用 `ShaderCompiler`、内部 dependency hash 构建函数和 `ShaderDiskCache`。

暂不拆 `ShaderDependencyResolver`：

- 当前没有热重载、异步编译或第二个依赖图消费者。
- 当前依赖计算只是整源树或 include closure 的一次性 hash，先作为 `ShaderCache.cpp` 的内部函数即可。
- 等 ShaderCompileWorker、热重载或增量缓存正式落地后，再把它提升为独立模块。

`ShaderCompileOptions`、`ShaderSourceKey`、`ShaderCompileKey` 是值类型，不等于模块，也不需要独立服务类。

### 缓存身份模型

应显式建立三层身份，避免把“文件路径”“编译配置”“项目状态”混在 `ShaderCompileDesc` 里：

```cpp
struct ShaderSourceKey {
    std::string canonicalVirtualPath;   // /EngineShaders/... 或 /GameShaders/...
    StableHash128 dependencyHash;       // include closure 的相对路径 + 内容
};

struct ShaderCompileKey {
    ShaderSourceKey source;
    ShaderType type;
    ShaderMode mode;
    std::string entryPoint;
    ShaderDefines defines;
    StableHash128 optionsHash;          // flags、Debug/Release、strict、debug info
    std::string compilerVersion;         // DXC/IDxcVersionInfo
    uint32_t cacheFormatVersion;
};

struct ShaderMemoryKey {
    uint64_t projectGeneration;
    ShaderCompileKey compile;
};
```

关键约束：

- 虚拟路径与物理路径必须在进入缓存层前统一为 canonical virtual path。
- 项目 generation 由 `ContentPaths` 提供，`SetProjectRoot/ClearProjectRoot` 时递增；
  Core 不应反向依赖 Render 模块。
- 引擎/项目项目切换时清空内存 handle 表和 in-flight 状态，但磁盘缓存仍按 dependency hash 复用。
- `std::hash` 只可用于进程内容器；磁盘 key 使用稳定的 128-bit 或更强摘要。

### 磁盘缓存格式

缓存文件建议包含二进制头：

```text
magic + cacheFormatVersion + shaderCompileKeyHash
payloadSize + payloadChecksum + payload
```

流程：

1. 读取文件头和 payload，校验 magic、版本、key、长度和 checksum。
2. 校验失败时删除缓存并回编译，不增加 disk hit 统计。
3. 写入同目录临时文件，完成 flush 后原子 rename 到正式路径。
4. 编译失败或写入失败时不发布半成品。
5. 后续增加按 generation 和最后访问时间的 LRU 清理。

### 生命周期与并发

- `RendererDX12` 构造时 `Init(device)`。
- `RendererDX12` 析构时在 device 释放前 `ShaderCache::Shutdown()`。
- `ShaderCache::Shutdown` 清空 `ShaderHandle`、bytecode、in-flight 和 device 指针。
- 锁只保护 map/状态；DXC 编译和文件 IO 在锁外执行。
- 同 key 并发 miss 使用 `shared_future`/in-flight 表合并为一次编译。
- `Shutdown` 提升 generation，旧编译任务即使完成也不能发布结果。

### 依赖追踪策略

第一阶段可以保留“来源树整体 hash”，但必须改为：

- 相对路径参与 hash，不包含仓库绝对路径。
- 扫描或读取失败时禁用磁盘缓存，不生成不完整 key。
- 使用稳定 hash，而不是 `std::hash`。

第二阶段改为 include closure：

- 从主 shader 递归解析 include。
- 每个依赖记录 canonical virtual path + content hash。
- 依赖排序后生成 `dependencyHash`。
- 任一同 include 文件变更只失效引用它的 shader。
- 缺失或越界 include 直接编译失败，不进入缓存。

### 旧路径清理

- 确认 `Material::FindPass` 保持零调用。
- 删除 `Shader::GetPass`、keyword 静态表和 `sm_CompiledShaders`，或改为 `ShaderCache` 的薄适配层。
- `Shader::Find` 若仍被材质对象使用，应只保留资产身份/文件路径，不再承担编译职责。

### 编译器契约

- `ShaderCompileDesc::type/mode` 设置明确默认值，并在提交前验证。
- 非法 stage/mode 返回错误，不使用恒真的字符串断言。
- 编译参数集中到 `ShaderCompileOptions`，由缓存 key 和 DXC 参数共同消费。
- 仓库 UTF-8 shader 使用 `DXC_CP_UTF8`，并验证中文诊断输出。
- DXC 初始化失败在引擎启动阶段直接失败，不在首次 shader 请求时才暴露。

## 修改优先级

1. **正确性基线**：canonical virtual path、项目 generation、编译 options hash、DXC 版本、Debug/Release 隔离。
2. **数据安全**：缓存文件头、校验、原子写入和损坏回退。
3. **生命周期与并发**：`Shutdown`、锁外编译、in-flight 合并。
4. **依赖精度**：相对路径稳定 hash，随后升级到 include closure。
5. **清理与测试**：删除旧直编路径，补齐缓存身份和异常场景测试。

## 验证

本轮作为审查未改变缓存行为，已执行：

- `xmake build`：通过。
- `Tools/CheckShaderIncludes.ps1`：通过。
- RenderLab Forward/Deferred debug-layer smoke：通过。
- 临时 RayTracing 项目虚拟 include 冷编译：6 个项目侧 DXIL，25 帧验证通过。
- `TemporalAATests`：数值与 D3D12 debug layer 通过。

## 剩余风险

- 当前没有自动化测试覆盖 Debug/Release 缓存互串、项目切换和损坏缓存回退。
- 当前单项目、固定构建配置、单线程启动路径功能正确；上述 P1 问题主要在多配置、项目切换和异常/并发场景触发。

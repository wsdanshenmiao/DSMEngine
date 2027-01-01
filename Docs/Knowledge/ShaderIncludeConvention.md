# Shader Include 约定

## 目标

Shader include 必须显式表达资源来源，不依赖当前工作目录、裸文件名或遍历顺序。

## 路径规则

- 引擎 shader 引用引擎文件：使用 `/EngineShaders/...`。
- 项目 shader 引用当前项目文件：使用 `/GameShaders/...`。
- 项目 shader 引用引擎公共文件：使用 `/EngineShaders/...`。
- 不使用物理绝对路径。
- 不在仓库 shader 中使用裸文件名或 `../` 跨目录引用。

示例：

```hlsl
// 引擎 shader
#include "/EngineShaders/Common/ResourceData.h"
#include "/EngineShaders/Common/Common.hlsli"

// 项目 shader
#include "/GameShaders/MyFeature/MyCommon.hlsli"
#include "/EngineShaders/Common/Common.hlsli"
```

上面的 `/GameShaders/MyFeature/...` 只是语法示例；当前 `Projects/RenderLab/Shaders/` 还没有项目 shader。

## 解析流程

入口 shader 先由 `ContentPaths::ResolveShader` 解析为物理路径。
`ShaderIncludeHandler` 随后处理 include：

1. 从 DXC 传入路径的最后一个 `/EngineShaders/` 或 `/GameShaders/` 标记开始截取虚拟路径。
2. 通过 `ContentPaths::ResolveVirtualForRead` 映射到实际文件。
3. 根据入口 shader 来源校验权限：引擎 shader 只能引用 `/EngineShaders/`，项目 shader 可引用
   `/EngineShaders/` 和 `/GameShaders/`。
4. 没有虚拟根标记的裸相对路径、物理绝对路径、`.`/`..` 路径段和越出挂载根的目标都会被拒绝。

DXC 可能在调用 handler 前把虚拟路径拼接到当前 includer 路径后。因此不得用第一个标记或简单字符串前缀判断，必须以最后一个虚拟根标记为准。

运行时 handler 与 `python Engine/Tools/dsm.py check-shader-includes` 使用相同的来源权限规则。不能以“非仓库 shader
兼容路径”为由绕过虚拟挂载，否则缓存依赖 hash 无法覆盖实际读取的源码。

## 编译失败

`IDxcResult::GetStatus` 必须为成功，并且对象字节码非空，才能返回给 shader cache。仅检查错误输出字符串不够，因为失败结果仍可能包含非空对象 blob。

## 静态检查

从仓库根目录执行：

```powershell
python Engine\Tools\dsm.py check-shader-includes
```

`python Engine/Tools/dsm.py check <project.dsmproj>` 也会自动执行该检查。检查内容包括：

- 引擎 shader 的 include 根必须是 `/EngineShaders/`。
- 项目 shader 的 include 根必须是 `/GameShaders/` 或 `/EngineShaders/`。
- 不允许 `.`、`..` 路径段。
- include 目标必须存在且不能越出虚拟挂载根。

## 缓存

`ShaderCache` 不再扫描整棵 Shader 来源树，而是记录主文件以及 DXC 实际调用 include handler
读取的文件：

- 每条依赖记录 canonical 虚拟路径、文件大小和内容 hash，不记录物理绝对路径。
- 依赖集合由 DXC 实际读取路径产生，因此条件 include 和传递 include 会自然进入闭包；不得用正则扫描源码代替。
- 同一 generation 内 `ShaderCache` 缓存根请求到编译 key 的解析结果；源码变化后由调用方显式调用 `ShaderCache::InvalidateSources()`，下一次请求逐项校验清单依赖内容。
- 根请求指纹定位依赖清单，最终编译 key 定位内容寻址的 DXIL 产物；清单缺失、损坏或任一依赖不匹配时重新编译并更新清单。

磁盘布局保持现有缓存根不变：

```text
%LOCALAPPDATA%/DSMEngine/ShaderCache/
  artifacts/<两位 hash>/<compileHash>.dxil
  manifests/<两位 hash>/<rootRequestHash>.manifest

<project>/Intermediate/ShaderCache/
  artifacts/<两位 hash>/<compileHash>.dxil
  manifests/<两位 hash>/<rootRequestHash>.manifest
```

文件头使用格式版本 2。旧的根目录平铺 `.dxil` 不再读取，由维护逻辑清理；默认预算为引擎
512 MiB、项目 256 MiB、单条 64 MiB，可在 `Engine/Config/BaseEngine.json` 和项目
`Config/DefaultEngine.json` 的 `shaderCache` 段覆盖。超过 90% 时按文件写入时间从旧到新淘汰到 75%，
并清理超过 24 小时的临时文件和孤儿项。

完整的数据流、清单校验、容量与多进程发布策略见
`Docs/ExecPlans/Completed/2026-12-25-ShaderCacheFullRefactor.md`（历史设计与验证记录，当前事实以源码为准）。

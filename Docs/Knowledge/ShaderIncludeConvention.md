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
#include "/GameShaders/RestirDI/RestirDICommon.hlsli"
#include "/EngineShaders/Common/Common.hlsli"
```

## 解析流程

入口 shader 先由 `ContentPaths::ResolveShader` 解析为物理路径。
`ShaderIncludeHandler` 随后处理 include：

1. 从 DXC 传入路径的最后一个 `/EngineShaders/` 或 `/GameShaders/` 标记开始截取虚拟路径。
2. 通过 `ContentPaths::ResolveVirtualForRead` 映射到实际文件。
3. 根据入口 shader 来源校验权限：引擎 shader 只能引用 `/EngineShaders/`，项目 shader 可引用
   `/EngineShaders/` 和 `/GameShaders/`。
4. 没有虚拟根标记的裸相对路径、物理绝对路径、`.`/`..` 路径段和越出挂载根的目标都会被拒绝。

DXC 可能在调用 handler 前把虚拟路径拼接到当前 includer 路径后。因此不得用第一个标记或简单字符串前缀判断，必须以最后一个虚拟根标记为准。

运行时 handler 与 `Engine/Tools/CheckShaderIncludes.ps1` 使用相同的来源权限规则。不能以“非仓库 shader
兼容路径”为由绕过虚拟挂载，否则缓存依赖 hash 无法覆盖实际读取的源码。

## 编译失败

`IDxcResult::GetStatus` 必须为成功，并且对象字节码非空，才能返回给 shader cache。仅检查错误输出字符串不够，因为失败结果仍可能包含非空对象 blob。

## 静态检查

从仓库根目录执行：

```powershell
.\Engine\Tools\CheckShaderIncludes.ps1
```

`Engine/Tools/dsm.ps1 check <project.dsmproj>` 也会自动执行该检查。检查内容包括：

- 引擎 shader 的 include 根必须是 `/EngineShaders/`。
- 项目 shader 的 include 根必须是 `/GameShaders/` 或 `/EngineShaders/`。
- 不允许 `.`、`..` 路径段。
- include 目标必须存在且不能越出虚拟挂载根。

## 缓存

`ShaderCache` 的源树哈希覆盖 `.hlsl`、`.hlsli` 和 `.h`。修改 include 目标会使对应来源侧的磁盘缓存失效，不需要额外维护逐文件依赖清单。

# DSMEngine 项目模块契约

本文定义 `.dsmproj`、runtime manifest、项目 Runtime 模块加载和失败回滚。

## 文件职责

### `.dsmproj`

项目作者维护的单一项目描述，按命名空间分段：

```json
{
  "schemaVersion": 1,
  "projectId": "pbr",
  "displayName": "PBR",
  "runtime": {
    "contentRoot": "Content",
    "modules": [{ "id": "pbr.runtime", "target": "PBRModule" }]
  },
  "editor": {
    "plugins": [{ "id": "pbr.editor-tools" }]
  },
  "build": {
    "tools": [],
    "tests": []
  }
}
```

Runtime Host 只读取公共身份和 `runtime`；EditorHost 额外读取 `editor`；BuildSystem 读取三段。

- `runtime.modules[].target` 是项目 Runtime 目标名；当前单 Runtime 模块项目直接使用 `Source/` 顶层源码。
- `editor.plugins[].id` 必须与 `Plugins/**/*.dsmplugin.json` 中唯一源码 manifest 对应，不能悬空或存在未声明插件。
- `build.tools`、`build.tests` 的 `source` 必须是项目根内相对目录；`testedModules` 只出现在测试条目中。
- 源码真源是 `.dsmproj` 与插件 manifest；CMake 在配置阶段直接扫描它们生成项目模块、插件、工具和测试目标，不再维护中间项目构建描述。

### `<Project>.runtime.json`

由 CMake 构建目标或未来打包器生成，包含 `projectId`、目标平台/架构、Engine 兼容信息、模块逻辑 ID、
相对 DLL 路径、模块 ABI 和构建 ID。不得包含项目设置、绝对路径或依赖当前工作目录的推断。
当前所有构建目标都通过 `Engine/Tools/GenerateRuntimeManifest.ps1` 更新该文件；多个模块目标合并进同一份
`<Project>.runtime.json`，模块路径相对 manifest 所在目录。

## 导出 ABI

项目 Runtime DLL 只固定导出：

```cpp
extern "C" const DSMProjectModuleApiV1* DSM_ProjectModule_GetApi(
    uint32_t hostAbiVersion);
```

查询函数必须无副作用。返回表至少包含：

- `structSize`、`abiMajor`、`abiMinor`、`engineBuildId`、`id`
- `registerModule(hostServices, outState)`、`startup(state)`、`shutdown(state)`，以及可选的 `validateProject(state)`

跨 DLL 参数只使用 C ABI、固定宽度整数、不透明句柄和调用方拥有内存。模块内部可使用 C++，
但不得跨边界抛异常或传递拥有所有权的 STL/第三方对象。

`DSMHostServiceTableV1` 只读提供 `engine`、`projectFile`、`runtimeManifest`、`argc/argv`、
`validationFlags` 和日志回调；所有字符串与数组所有权归 Host，并在回调期间有效。`Register` 可保存这些指针用于
`Startup`/验证阶段，但不得保留到 `Shutdown` 之后。

## 加载与回滚

1. 解析显式 `--project` 与 `--runtime-manifest`，校验 schema、平台、架构、ABI 和构建 ID。
2. 加载并查询全部 DLL；查询函数无副作用。
3. 校验 manifest 与二进制描述一致后按依赖顺序 `Register`。
4. 所有模块注册成功后按依赖顺序 `Startup`，随后进入帧循环。
5. EditorHost 在同一项目模块 `Startup` 后加载项目声明的 Editor 工具插件。
6. 退出时逆序 `Shutdown`、撤销令牌、确认无引用后 `FreeLibrary`。

任一阶段失败时，对已成功 `Register` 的模块（即使未 `Startup`）逆序调用 `Shutdown`，撤销全部令牌并
逆序卸载。令牌或异步引用未归还时不得卸载 DLL，并输出模块 ID、阶段和错误。

## 当前项目实现边界

- `PBRModule.dll` 注册 PBR 运行配置，加载项目并按命令行选择 Forward/Deferred 内置管线。
- `RayTracingModule.dll`、`GaussianSplattingModule.dll` 使用相同项目模块 ABI 和验证流程，由同一个
  `DSMEngine.exe` 选择；旧的 `PBR.exe`/`RayTracing.exe`/`GaussianSplatting.exe` 构建和入口已移除。
- 项目专用 Editor 功能只通过 `Projects/<Project>/Plugins/` 下的插件交付，不进入项目 Runtime 输出。


# DSMEngine 项目模块契约

本文定义 `.dsmproj`、runtime manifest、项目 Runtime 模块加载和失败回滚。

## 文件职责

### `.dsmproj`

项目作者维护的单一项目描述，按命名空间分段：

```json
{
  "schemaVersion": 1,
  "projectId": "renderlab",
  "displayName": "RenderLab",
  "runtime": {
    "contentRoot": "Content",
    "modules": [{ "id": "renderlab.runtime", "target": "RenderLabModule" }]
  },
  "build": {
    "tools": []
  }
}
```

Runtime Host 读取公共身份和 `runtime`；BuildSystem 读取 `runtime` 与 `build`。

- `runtime.modules[].target` 是项目 Runtime 目标名；当前单 Runtime 模块项目直接使用 `Source/` 顶层源码。
- `build.tools` 的 `source` 必须是项目根内相对目录。
- 源码真源是 `.dsmproj`；CMake 在配置阶段直接消费它生成项目模块和工具目标，不再维护中间项目构建描述。
- 所有项目可部署目标自动汇总到 `DSMProjectTargets`；Python CLI 和 preset 只调用聚合目标，不解读 `.dsmproj`。
- 项目根目录不要求位于 Engine 仓库内；仓库外项目通过 CMake 的 `DSM_PROJECT_FILE` 或 `python Engine/Tools/dsm.py` 的显式项目路径构建，Host 运行时同样接收显式 `.dsmproj` 和 runtime manifest 路径。

### `<Project>.runtime.json`

由 CMake 构建目标生成，包含 `projectId`、目标平台/架构、Engine 兼容信息、模块逻辑 ID、
相对 DLL 路径、模块 ABI 和构建 ID。不得包含项目设置、绝对路径或依赖当前工作目录的推断。
当前所有构建目标都通过 `DSMTool generate-runtime-manifest` 更新该文件；多个模块目标合并进同一份
`<Project>.runtime.json`，模块路径相对 manifest 所在目录。

## 导出 ABI

项目 Runtime DLL 只固定导出：

```cpp
extern "C" const DSMProjectModuleApiV2* DSM_ProjectModule_GetApi(
    uint32_t hostAbiVersion);
```

查询函数必须无副作用。返回表至少包含：

- `structSize`、`abiMajor`、`abiMinor`、`engineBuildId`、`id`
- `registerModule(hostServices, outState)`、`startup(state)`、`shutdown(state)`，以及可选的 `validateProject(state)`

跨 DLL 参数只使用 C ABI、固定宽度整数、不透明句柄和调用方拥有内存。模块内部可使用 C++，
但不得跨边界抛异常或传递拥有所有权的 STL/第三方对象。

`DSMHostServiceTableV2` 只读提供 `projectFile`、`argc/argv` 和版本信息，不再向项目暴露内部
`engine` 指针、runtime manifest 路径或未使用的验证状态。项目通过
`DSMEngineProjectSdk` 的 `DSM::Runtime` 生命周期接口和 `Scene`/组件公开门面访问引擎能力。
所有字符串与数组所有权归 Host，并在回调期间有效。`Register` 可保存这些指针用于
`Startup`/验证阶段，但不得保留到 `Shutdown` 之后。

## 加载与回滚

1. 解析显式 `--project` 与 `--runtime-manifest`，校验 schema、平台、架构、ABI 和构建 ID。
2. 加载并查询全部 DLL；查询函数无副作用。
3. 校验 manifest 与二进制描述一致后按依赖顺序 `Register`。
4. 所有模块注册成功后按依赖顺序 `Startup`，随后进入帧循环。
5. RuntimeHost 在项目模块 `Startup` 后进入帧循环；EditorHost 使用同一项目模块 `Startup` 后进入 Editor 验证或主循环。
6. 退出时逆序 `Shutdown`，确认无异步引用后 `FreeLibrary`。

任一阶段失败时，对已成功 `Register` 的模块（即使未 `Startup`）逆序调用 `Shutdown` 并逆序卸载。
异步引用未归还时不得卸载 DLL，并输出模块 ID、阶段和错误。

## 当前项目实现边界

- `RenderLabModule.dll` 通过 `DSMEngineProjectSdk` 选择内置管线、加载项目并验证公开 Scene/组件接口。


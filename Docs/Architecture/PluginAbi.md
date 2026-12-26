# DSMEngine 插件 ABI

本文定义项目自有 Editor 工具插件和第三方插件共用的稳定边界。

## Host 与加载阶段

插件 manifest 的 `hosts` 必须是非空数组，元素只能是 `runtime` 或 `editor`。

| Host | 允许阶段 | 扫描目录 |
| --- | --- | --- |
| `DSMEngine.exe` | `engine`、`project` | Engine 与当前项目 `Binaries/<Config>/Plugins/` |
| `DSMEditorHost.exe` | `project`、`editor` | Engine 与当前项目 `Binaries/<Config>/EditorPlugins/` |

阶段顺序固定为 `engine -> project -> editor`。同一阶段先按依赖拓扑排序，再按插件 ID 排序。

## Manifest

源码侧 `<Name>.dsmplugin.json` 手写身份与能力：

- `schemaVersion`、`id`、`displayName`、`version`
- `buildTarget`、`module`、`hosts`、`loadPhase`、`entry`
- `engineApi`、`editorApi`、`pluginAbi`
- `requires`、`provides`、`capabilities`

源码 manifest 不包含具体操作系统、架构、构建 ID 或绝对路径。BuildSystem 生成到加载目录的部署
manifest 保留上述身份字段，并把部署平台写入独立对象 `target.os`、`target.architecture`；
同时补充 `engineBuildId`、相对 `module` 路径和 `sha256` 产物摘要。源码侧的构建目标字段固定叫
`buildTarget`，不与部署 `target` 对象复用同名键。

运行时面板只管理启停和业务设置，不得改写 manifest、ABI、入口或产物信息。
当前 `engineApi=1`、`editorApi=1`、`pluginAbi=2`。

`hosts`/`loadPhase` 约束：

- `hosts: ["runtime"]`：只允许 `engine` 或 `project`。
- `hosts: ["editor"]`：只允许 `project` 或 `editor`。
- `hosts: ["runtime","editor"]`：只允许 `engine` 或 `project`，且同一 DLL 必须能处理两个 Host 传入的服务表。
- 项目插件按其 Host 声明在 `.dsmproj` 的 `runtime.plugins`、`editor.plugins` 中登记；双 Host 插件必须同时登记在两处。
- `hosts` 不允许空数组、重复值或未知值；非法组合在加载 DLL 前拒绝。

## ABI 与所有权

- 插件 DLL 只导出固定 C 入口 `DSM_GetPluginApi`，返回 `DSMPluginApiV2`。
- 所有结构包含 `structSize` 和版本；只使用固定宽度整数、POD、不透明句柄和宿主函数表。
- 不跨 DLL 传递拥有所有权的 STL 容器、异常、第三方类型或匿名布局。
- Host 传入 `DSMPluginContextV2`，插件通过 `queryService(hostContext, serviceId, minimumVersion,
  outService, outServiceSize)` 按需获取版本化服务，不再接收单个膨胀的 Host 服务大结构体。
- 首批服务为 `dsm.log.v1`、`dsm.editor.ui.v1`、`dsm.editor.commands.v1` 和
  `dsm.editor.capabilities.v1`；未知服务、版本不足和 Host 不匹配分别返回明确错误码。
- Runtime Host 只提供 Runtime 服务，EditorHost 额外提供 Editor 服务。
- Editor UI 通过 `DSMEditorUiContextV2` 与 `DSMEditorUiServiceV1` 由宿主绘制。
- 插件不得链接 `DSMEditor.dll` 或 `DSMImGui.dll`。

## 事务生命周期

1. 校验 manifest、Host、阶段、ABI、平台、依赖和能力；失败时不加载 DLL。
2. 调用无副作用的 `DSM_GetPluginApi`，校验二进制描述与部署 manifest。
3. 扫描只覆盖对应 Host 的生成加载根：RuntimeHost 看 Engine 与项目 `Plugins/`，EditorHost 看 Engine 与项目 `EditorPlugins/`。
4. 按阶段、依赖拓扑和稳定 ID 排序；`Register` 使用 `context->queryService` 获取所需服务，
   再注册面板、命令或能力并取得 `DSMPluginTokenV2`。
5. 全部注册成功后按同顺序执行 `Startup`。
6. 正常退出逆序 `Shutdown`、验证令牌全部归还并释放 DLL。

失败回滚：

- `LoadLibrary`/`GetApi` 失败：逆序释放本次已加载但未注册的 DLL。
- `Register` 失败：撤销失败插件的局部令牌，回滚更早注册插件并逆序卸载。
- `Startup` 失败：对已启动和仅注册插件逆序调用 `Shutdown`，撤销全部令牌并逆序卸载。
- 存在未归还令牌或异步引用时不得卸载对应 DLL，返回插件 ID 和阶段诊断。

## SDK 输出

```text
Engine/Binaries/<Config>/Sdk/
  Include/DSM/PluginApi/DSMPluginApi.h
  Include/DSM/Engine/DSMEngineRuntimeApi.h
  Include/Runtime/...
  Schema/
  Samples/SamplePlugin/
  sdk.json

Engine/Binaries/<Config>/ImportLibs/
  DSMEngineRuntime.lib
  DSMEditor.lib
  DSMImGui.lib
```

插件只使用 `Sdk/`；示例由 `python Engine/Tools/dsm.py verify-sdk-sample` 通过显式 `DSM_PLUGIN_BUILD`
独立编译并验证不导入 Editor/ImGui/Runtime 库。`ImportLibs/` 仅供 Host、Engine 内部工具和同构建宿主组件使用。


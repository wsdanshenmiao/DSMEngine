# StaticRegistrationInventory 与显式所有权清单

本清单记录移除 `/WHOLEARCHIVE` 和静态库符号扫描后，Runtime 中依赖链接保留或全局状态的对象如何进入
`DSMEngineRuntime.dll`。当前构建把所有 Runtime 模块的 OBJECT 目标直接作为
`DSMEngineRuntime.dll` 的源对象集合，因此不依赖“链接器可能保留”的静态注册；所有对象都进入同一物理 DLL。
上一阶段用于静态库保留的空 `ModuleAnchor.cpp` 和 `DSM_InitializeRuntimeModules()` 已删除。

| 对象/状态 | 当前来源模块 | 之前依赖整库的原因 | 当前所有者与显式路径 |
| --- | --- | --- | --- |
| `DSMEngine::sm_GlobalContext` | `DSMRuntime` | 跨 Runtime/Editor 共享窗口、Renderer、输入系统和日志状态 | 状态由 `DSMEngineRuntime.dll` 私有持有；Editor/测试通过 `GetEngineGlobalContext()` 访问，项目通过 `DSM::Runtime` 门面访问 |
| `PostEffectManager::sm_Enable` | `DSMRender` | 旧 RenderLab 入口直接控制静态后处理开关 | `DSMRender` 对象直接进入 Runtime DLL，仅由 `PostEffectManager` 内部读取（默认 `true`） |
| `Shadows::sm_Setting`、`Shadows::sm_Active` | `DSMRender` | header 静态设置和当前 Pass | `DSMRender` 对象直接进入 Runtime DLL，由阴影 Pass 使用 |
| `TaaPass::sm_Settings` | `DSMRender` | header 静态 TAA 配置 | `DSMRender` 对象直接进入 Runtime DLL，由 TAA Pass 使用 |
| `LightingPass::sm_Settings`、`SSAOPass::sm_Settings` | `DSMRender` | header 内联静态光照/SSAO 配置 | `DSMRender` 对象直接进入 Runtime DLL，由对应 Pass 读取或设置 |
| `RenderResource::GetInstance()` | `DSMRender` | 全局 GPU 资源单例 | `RenderPipelineBase` 创建/销毁，`DSMRuntime` 管线生命周期驱动 |
| `ForwardRenderPipeline`、`DeferredRenderPipeline` | `DSMRender` | 旧项目 EXE 直接实例化、工厂可能被裁剪 | `DSM::Runtime::SelectBuiltInRenderPipeline()` 显式构造并交给 Renderer |
| `Project::GetInstance()` | `DSMProject` | 旧 Project 位于 Editor DLL | `DSMEngineRuntime.dll` 私有持有；项目通过 `DSM::Runtime` 生命周期接口调用 |
| `ComponentSchemaCatalog::Get()` | `DSMRuntime` | 旧 Scene 组件注册表随静态库裁剪 | 函数内静态单例，位于 `EngineRuntime/Private/ComponentSchemaCatalog.cpp`；按 owner 保存组件 schema |
| `ComponentSchemaInstaller::Get()` | `DSMRuntime` | 组件所有者与 World 的激活状态 | 函数内静态单例，位于 `EngineRuntime/Private/ComponentSchemaInstaller.cpp`；Host 通过 `ActivateComponentOwner`/`RemoveComponentOwner` 驱动 |
| `AutoComponentRegistrar<T>`（`DSM_REGISTER_COMPONENT`） | `DSMFramework`（内建组件）与项目模块 | 构造期注册 | 每个注册 `.cpp` 生成一个匿名命名空间静态对象；owner 取编译定义 `DSM_MODULE_ID` |

## 保持规则

- 不再从静态库导出表生成 `.def`；新增跨 DLL Runtime API 必须显式标注 `DSM_RUNTIME_API`。
- 新增需要“构造期注册”的工厂、Pass 或能力表时，必须由具体所属模块的显式注册函数或对象所有权函数调用，不能依赖静态初始化顺序；不要预先添加空初始化锚点。
- 项目模块的注册状态必须由宿主生命周期管理并在卸载前撤销；不得把模块内静态对象地址作为永久宿主状态。
- `DSM_REGISTER_COMPONENT(Type, LocalName)` 必须在组件所属模块的单个 `.cpp` 中展开一次，不能放进头文件。
  宏在匿名命名空间生成静态 `AutoComponentRegistrar<Type>`，构造时调用 `RegisterComponentSchema` 把
  `ComponentSchemaDescriptor` 写入 `DSMEngineRuntime.dll` 的 `ComponentSchemaCatalog`；owner 取编译定义
  `DSM_MODULE_ID`，组件类型 ID 是 owner 与 `LocalName` 的 FNV-1a 哈希（`MakeComponentTypeId`）。
  同一头文件被多个翻译单元包含时会为每个翻译单元各生成一份，重复注册会被 `ComponentSchemaCatalog` 以
  `DuplicateType`/`DuplicateLocalName` 拒绝并记录为该 owner 的注册错误。
- 公共组件头只定义聚合数据类型和 `ComponentTraits` 特化；引擎持久化组件由 `DSMFramework` 的
  `Private/Ecs/Builtin*Registration.cpp` 登记（该模块定义 `DSM_MODULE_ID="DSMEngineRuntime"`），仅运行时的
  `Hierarchy`、`WorldTransformData` 由 `Private/Ecs/BuiltinRuntimeOnlyRegistration.cpp` 通过
  `RegisterRuntimeOnlySchema` 登记；项目自定义组件由项目模块自己的注册 `.cpp` 登记（owner 为项目模块 ID，
  如 `renderlab.runtime`）。跨 DLL 的 `inline` 副本不会被合并，因此“只在头文件中写宏”不能替代明确的
  模块归属。
- `ComponentSchemaCatalog` 以 owner 为键保存 schema；项目 DLL 卸载前 Host 必须先通过
  `RemoveComponentOwner(ownerModuleId)` 移除该 owner 的全部 schema（见 `ProjectModuleContract.md`）。
- Runtime 模块间的依赖只能沿各模块目录 `CMakeLists.txt` 声明的方向传播。

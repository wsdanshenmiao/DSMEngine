# StaticRegistrationInventory 与显式所有权清单

本清单记录移除 `/WHOLEARCHIVE` 和静态库符号扫描后，Runtime 中依赖链接保留或全局状态的对象如何进入
`DSMEngineRuntime.dll`。当前构建把所有 Runtime 模块的 OBJECT 目标直接作为
`DSMEngineRuntime.dll` 的源对象集合，因此不依赖“链接器可能保留”的静态注册；所有对象都进入同一物理 DLL。
上一阶段用于静态库保留的空 `ModuleAnchor.cpp` 和 `DSM_InitializeRuntimeModules()` 已删除。

| 对象/状态 | 当前来源模块 | 之前依赖整库的原因 | 当前所有者与显式路径 |
| --- | --- | --- | --- |
| `DSMEngine::sm_GlobalContext` | `DSMRuntime` | 跨 Runtime/Editor 共享窗口、Renderer、Scene 和日志状态 | 状态由 `DSMEngineRuntime.dll` 私有持有；Editor/测试通过 `GetEngineGlobalContext()` 访问，项目通过 `DSM::Runtime` 门面访问 |
| `PostEffectManager::sm_Enable` | `DSMRender` | 旧 RenderLab 入口直接控制静态后处理开关 | `DSMRender` 对象直接进入 Runtime DLL，由管线/验证命令修改 |
| `Shadows::sm_Setting`、`Shadows::sm_Active` | `DSMRender` | header 静态设置和当前 Pass | `DSMRender` 对象直接进入 Runtime DLL，由阴影 Pass 使用 |
| `TaaPass::sm_Settings` | `DSMRender` | header 静态 TAA 配置 | `DSMRender` 对象直接进入 Runtime DLL，由 TAA Pass 使用 |
| `RenderResource::GetInstance()` | `DSMRender` | 全局 GPU 资源单例 | `RenderPipelineBase` 创建/销毁，`DSMRuntime` 管线生命周期驱动 |
| `ForwardRenderPipeline`、`DeferredRenderPipeline` | `DSMRender` | 旧项目 EXE 直接实例化、工厂可能被裁剪 | `DSM::Runtime::SelectBuiltInRenderPipeline()` 显式构造并交给 Renderer |
| `Project::GetInstance()` | `DSMProject` | 旧 Project 位于 Editor DLL | `DSMEngineRuntime.dll` 私有持有；项目通过 `DSM::Runtime` 生命周期接口和 `DSMHostServiceTableV2` 调用 |

## 保持规则

- 不再从静态库导出表生成 `.def`；新增跨 DLL Runtime API 必须显式标注 `DSM_RUNTIME_API`。
- 新增需要“构造期注册”的工厂、Pass 或能力表时，必须由具体所属模块的显式注册函数或对象所有权函数调用，不能依赖静态初始化顺序；不要预先添加空初始化锚点。
- 项目模块的注册状态必须由宿主生命周期管理并在卸载前撤销；不得把模块内静态对象地址作为永久宿主状态。
- `DSM_REGISTER_COMPONENT` 必须在组件所属模块的单个 `.cpp` 中展开一次，不能放进头文件。当前宏在
  匿名命名空间生成动态初始化注册对象；同一头文件被多个翻译单元包含时会为每个翻译单元各生成
  一份，导致同 owner 重复注册。公共组件头只定义类型和编译期字段反射信息；引擎组件由
  `DSMEngineRuntime` 的注册 `.cpp` 登记，项目自定义组件由项目模块自己的注册 `.cpp` 登记。
  跨 DLL 的 `inline` 副本不会被合并，因此“只在头文件中写宏”不能替代明确的模块归属。
- Runtime 模块间的依赖只能沿各模块目录 `CMakeLists.txt` 声明的方向传播。

# 数据优先 Scene、Runtime 与渲染提取重构

状态：draft | 最后更新：2026-12-26
当前里程碑：计划已纳入代码生成驱动的外部纯数据组件与本地成员方法
下一步：确认剩余待确认问题中的默认选项，批准后再从 M0 开始
阻塞与待确认：AssetId 持久身份、系统命令提交策略、并行调度、SDK ABI 升级策略
最近一次有效验证：2026-12-26 文档结构、必填章节和差异检查通过；实现验证尚未开始
本轮需要先读的文件：AGENTS.md、PLANS.md、Docs/Architecture/ModuleGraph.md、Engine/Source/Runtime/Scene/Public/GameObject.h、Engine/Source/Runtime/Scene/Private/SceneImpl.h、Engine/Source/Runtime/Render/Private/Renderer/CommonPass/RenderResource.cpp

## 摘要 (Summary)

本计划把当前“EnTT 私有存储 + 公共句柄层 + 每组件 Wrapper/Impl/Operations + 全局活动场景”改造成数据优先的 Runtime 内部 ECS。目标结构由四层组成：

1. `World` 只保存实体、纯数据组件和场景元数据，EnTT 永远留在 Runtime 私有实现中。
2. `GameObject` 和场景访问只保留无状态的 POD 标识；脚本、编辑器、项目和系统通过同步作用域或 `CommandBuffer` 访问数据。
3. `SystemScheduler`、`ScriptRuntime`、`SceneManager` 和 `RuntimeContext` 显式驱动场景、固定步长、脚本生命周期及命令提交，不再使用 `g_ActiveScene`。
4. 场景提取生成连续数组形式的 `RenderWorld`，渲染器不再读取 ECS、`Scene`、`GameObject` 或组件指针，也不再直接持有场景资源对象。

完成后，内建组件只需要在一个纯数据结构旁登记一次 `ComponentDesc<T>`，由模板生成类型擦除操作、属性访问、复制和序列化所需元数据。项目外部组件使用受限 schema 加 `dsm_component_gen` 生成字段、`ComponentTypeDescV1`、属性表、默认值和注册函数；项目可以调用编译在 Project Module 内的非虚成员方法，但这些方法不进入字段布局或 Runtime 回调。公共层不再为每个组件维护 Wrapper、Impl、`Get/Set` 转发函数、固定数组项和重复类型清单。

本计划只定义实施路线，不实施代码。迁移采用可独立构建的里程碑：先建立契约和并行数据核心，再逐个迁移 Runtime、Render、Project、Editor 和 SDK 调用者，最后删除旧路径。不会长期保留两套运行时架构。

## 背景 (Context)

### 当前实现证据

最近完成的重构已经把 `GameObject` 的公开组件入口改为模板，并把 EnTT 保持在 Private 层，但内部仍是对象式包装模型：

| 领域 | 代码证据 | 与目标的差距 |
| --- | --- | --- |
| 公共组件访问 | `Engine/Source/Runtime/Scene/Public/GameObject.h` 的模板调用 `GetSceneComponentInstance`、`AddSceneComponentInstance`、`RemoveSceneComponentInstance` | 每次访问返回组件实例身份，再由组件类转发；调用者拿不到数据作用域 |
| 组件双重模型 | `Scene/Public/Component/*.h` 是句柄类，`Scene/Private/Component/*Impl.h` 是继承 `IComponent` 的虚基类对象 | 每个组件有公共包装和私有实现两套类型，部分属性仍由 `Get/Set` 函数逐个转发 |
| 固定组件清单 | `Scene/Private/Component/ComponentRegistry.cpp` 维护 `kComponentOperations` 固定 5 项；`Scene/Public/Component/ComponentTypeIds.h` 又维护 `BuiltIn` 固定 5 项 | 新增组件仍要改多个清单和多个操作函数 |
| 场景存储与复制 | `Scene/Private/SceneImpl.h` 直接持有 `entt::registry`、`unordered_map<ObjectID, shared_ptr<GameObjectImpl>>`；`Scene.cpp` 通过 `CopyRegisteredComponents` 手写复制 | 组件注册逻辑、复制逻辑和存储互相牵连；对象和组件带共享所有权包装 |
| 全局更新路径 | `SceneFacade.cpp` 定义 `g_ActiveScene`，`Scene.h` 暴露 `UpdateActiveScene`；`EngineRuntime/Private/DSMEngine.cpp` 在帧循环中调用它 | 场景归属、更新顺序和生命周期都隐式依赖单个全局场景 |
| 脚本所有权 | `NativeScriptComponentImpl.h` 直接在组件中保存 `unique_ptr<NativeScript>`；`NativeScript.h` 导出可继承 C++ 类，工厂使用跨 DLL 的 `std::function` 和 `unique_ptr` | DLL 生命期、组件移动/复制、脚本销毁与卸载顺序耦合；没有独立 `ScriptRuntime` |
| 资源引用 | `Scene/Private/Component/MeshRendererImpl.h`、`Renderer.h` 和 `SceneRenderData.h` 保存或复制 `shared_ptr<Mesh/Material/Model>` | 场景数据依赖 `DSMAssets`，资产没有稳定 ID，渲染帧与资源生命周期直接耦合 |
| 渲染边界 | `RenderResource.cpp` 调用 `GetActiveScene()` 和 `BuildSceneRenderSnapshot`，再维护以 `GameObject` 为键的映射；Pass 读取 `RenderResource` 单例 | 渲染器直接知道活动场景和场景句柄，提取没有独立帧边界 |
| 项目复制与序列化 | `Project/Private/Serializer/Component/ComponentSerializationRegistry.cpp` 维护另一份固定 5 项数组；MeshRenderer 的 JSON 直接嵌入网格和材质 | 组件职责、属性描述、复制和存档格式无法从一份元数据生成 |
| Editor 与 PIE | `EditorRuntimeApi.cpp` 用 `g_EditorInactiveScene` 和 `CopyScene` 交换活动场景；Editor Drawer 直接调用 `AddComponent`、`RemoveComponent` 和 Setter | Editor 直接修改 Runtime 场景，没有事务、Undo 或真正独立的 Play World |
| 导出与 SDK | `GameObject`、`Scene`、组件和 Runtime 函数以 C++ 符号导出；项目模块通过 `DSMEngineProjectSdk` 链接 `DSMEngineRuntime` 导入库；`RuntimeOverlay.h` 通过 C++ 虚接口跨 `DSMEngineRuntime.dll` 和 `DSMImGui.dll` | 同构建可用，但不满足版本化 POD、句柄和 C 回调的严格跨 DLL 约束，也不利于非 MSVC 平台 |
| 自动回归 | `Engine/Tests`、CTest 与测试构建支持已在 `2026-12-25-RemoveEditorInternalAccessAndTests.md` 中按用户要求删除 | 本次跨模块重构不能假定已有单元测试框架，必须先决定验证形式 |

当前 Active 目录没有与 ECS/Scene 重构重复的计划。现有 `TechDebtTracker.md` 中“尚未提供项目自定义跨 DLL ECS 组件类型系统”由本计划负责实现：V1 注册数据描述驱动的纯 POD 外部组件，并允许只在 Project Module 内调用的非虚成员方法。该技术债在生成、注册、存储、序列化、Editor 和卸载语义全部验证完成前不能标记完成。Editor 的项目内热切换是另一项独立技术债，本计划只提供多 World 基础，不扩展为项目切换功能。

### 当前依赖图与目标依赖图

当前 `Engine/Source/Runtime/Scene/CMakeLists.txt` 声明 `DSMScene` 依赖 `DSMAssets`，`Render/CMakeLists.txt` 又依赖 `DSMScene`。这使“场景组件包含资源对象、渲染器读取场景”成为编译期依赖。

目标方向如下。箭头表示“依赖”：

```text
DSMContracts
DSMMath + DSMCore
    -> DSMPlatform
    -> DSMGraphics
    -> DSMRenderCore
    -> DSMAssets

DSMContracts + DSMCore + DSMMath
    -> DSMScene

DSMScene + DSMCore + DSMContracts
    -> DSMProject

DSMGraphics + DSMRenderCore + DSMAssets + DSMContracts
    -> DSMRender

DSMScene + DSMRender + DSMAssets + DSMProject + DSMPlatform + DSMCore
    -> DSMRuntime
    -> DSMEngineRuntime.dll
```

`DSMScene` 不依赖 `DSMAssets`、`DSMRender`、`DSMProject` 或 EnTT 的公共头。`DSMAssets` 不依赖 `DSMScene`。`DSMRender` 只消费 `DSMRenderCore` 中定义的纯数据 `RenderWorld`，不依赖 `DSMScene`。`RenderExtractionSystem` 放在 Runtime 的编译单元边界内，由它读取 `DSMScene` 并写入 `RenderWorld`，因此抽取器知道 ECS，渲染器和 Pass 不知道 ECS。

### 既有可保留的基础

以下设计和基础设施继续保留，不在重构中推翻：

- Runtime 内部模块仍以静态/对象闭包私有进入 `DSMEngineRuntime.dll`，产品 DLL 不直接链接这些静态模块。
- `DSMEngineRuntime.dll`、`DSMImGui.dll`、`DSMEditor.dll`、项目 `*Module.dll` 和插件 DLL 是固定物理边界；两个 Host 仍是唯一入口。
- 项目模块固定入口 `DSM_ProjectModule_GetApi`、插件固定入口 `DSM_GetPluginApi` 和版本化服务查询模型继续使用。
- 组件类型使用显式数值 ID，不使用 RTTI、静态对象地址或初始化顺序生成身份；跨 DLL 从不暴露 EnTT。
- 项目、插件和模块的失败回滚、SDK staging、模块图校验、运行闭包 staging 和现有验证日志协议继续使用。
- 工具链保持当前三层结构：CMake 负责构建图、依赖和直接调用 Host 工具；C++ `DSMTool`（`Engine/Tools/DSMTools/`）负责 `stage-runtime`、`stage-sdk`、`stage-plugin`、`generate-runtime-manifest`、`validate-module-graph` 和 `self-test`；Python 3 标准库 CLI（`Engine/Tools/dsm.py`、`Engine/Tools/dsm/`）负责 configure/build/run/editor/validate、依赖安装、验证 gate 和日志编排。PowerShell 业务脚本不再存在，也不新增 PowerShell 薄包装。

## 目标、非目标与关键约束

### 目标

- 建立纯数据的 Runtime 内部 ECS，实体和场景都有不会因槽位复用而复活的代际身份。
- 用一次 `ComponentDesc<T>` 定义替代每组件 Wrapper、Impl 转发、固定操作数组、固定内建类型清单和专用复制函数。
- 用受限组件 schema、独立 host 生成器、`ComponentTypeRegistry`、类型擦除连续列和 SDK 模板支持项目纯 POD 外部组件，同时允许组件在所属 Project Module 内定义非虚成员方法。
- 为结构修改提供统一命令缓冲，为普通字段修改提供有明确生命周期的同步作用域。
- 建立确定性系统阶段、显式脚本行为实例和清晰的脚本销毁顺序。
- 建立稳定资源身份 `AssetId`、运行时租约 `AssetHandle` 和不接触场景的 `RenderWorld`。
- 消除全局活动场景，让 Runtime、Editor 和项目通过显式场景、世界和服务对象协作。
- 让 Editor 的事务、Undo 和 PIE 在独立世界之上工作。
- 让跨 DLL 只依赖版本化 C ABI、POD、不透明句柄和同步回调；C++ 包装只在调用方头文件内联展开。
- 保持 Forward、Deferred、TAA、DLSS、Ray Tracing、Gaussian Splatting 和 Capture 路径的现有用户行为。

### 非目标

- 本计划不实现通用脚本语言、蓝图 VM、解析任意 C++ AST 的完整反射系统或序列化任意 C++ 类型。生成器只解析受限组件 schema，不解析或生成手写成员方法。
- V1 外部组件只支持标准布局、平凡复制、平凡析构的数据体；不包含 `std::string`、`std::vector`、`shared_ptr`、裸指针、虚函数、复杂析构或项目对象引用。需要这些语义的行为继续放在 `ScriptRuntime`、脚本行为或项目子系统中。
- 第一版 `SystemScheduler` 不建设通用 Job Graph。访问声明先用于顺序校验、调试和未来并行化，不承诺多线程调度。
- 不重写 RenderGraph、具体 Pass、光照算法、DLSS 集成或编辑器 UI 风格。
- 不把 EnTT 替换成另一套第三方 ECS；EnTT 继续作为私有存储后端，但不再是 Runtime 的外部模型。
- 不恢复已删除的通用 `Engine/Tests/`、CTest 或项目测试构建系统。架构重构使用下文已确定的默认关闭 `Engine/Validation/`，它不进入产品构建和 staging。
- 不修改 `Engine/Source/ThirdParty/` 中的 vendor 源码或版本。

### 关键约束

- `Entity`、`SceneHandle`、`GameObject`、组件 ID、资源 ID、命令和 API 表跨 DLL 时必须是固定宽度 POD，不使用 `bool`、STL 所有权、异常、虚表或匿名布局。
- 所有 API 表都包含 `structSize`、主版本、次版本和 `serviceContext`；返回结构由调用方拥有，数组长度使用 `uint32_t`，字符串通过“取长度 + 写入调用方缓冲区”的两步接口传递。
- 回调是同步的。回调返回后，Runtime 不保证组件地址、属性地址、查询快照地址或上下文地址继续有效。
- 外部回调不得抛异常。C++ SDK 包装必须在进入用户 lambda 前建立跨 C 回调边界，并把异常转换为错误码。
- 所有 World 访问默认只在 Runtime 主线程发生。内部渲染提取可以以后并行化，但 V1 不把线程安全承诺写进公共 API。
- 热路径不得通过字符串查找组件。`ComponentTypeId` 直接索引稠密注册表；Editor 和序列化才走属性描述与名称查找。
- 外部组件的成员方法只在 Project Module 的代码存活时存在。生成器、Runtime descriptor、Editor、Project 和纯 C 插件都不记录成员函数指针；Runtime 卸载模块后只能继续使用深拷贝的数据与属性元数据，不能调用组件方法。

## 目标架构与核心数据

### 模块职责与依赖方向

| 目标 | 形态 | 职责 | 允许依赖 | 明确禁止 |
| --- | --- | --- | --- | --- |
| `DSMContracts` | INTERFACE/头文件模块 | 固定宽度 POD、句柄、结果码、命令描述、组件/属性描述、Registry/Visitor C ABI、版本化 API 表和 SDK C++ 内联包装 | 标准 C/C++ 固定宽度头 | EnTT、DSMMath、平台头、分配器所有权、项目函数指针 |
| `dsm_component_gen` | 独立 Host 可执行工具 | 解析受限 `.dsmcomponent` schema，生成字段宏、稳定键、属性表、默认值装载、Visitor 和模块注册代码 | Contracts 生成协议所需的自身头文件、标准库 | 任意 C++ AST、EnTT、Runtime 私有头、目标平台运行库假设 |
| `DSMMath` | Runtime 静态模块 | 向量、矩阵、四元数、包围盒和碰撞数学 | 无 | Scene、Assets、平台实现 |
| `DSMCore` | Runtime 静态模块 | 日志、配置、VFS、路径、Timer、基础容器 | Contracts、Math | Scene、Render、EnTT 语义 |
| `DSMPlatform` | Runtime 静态模块 | 窗口、输入、平台线程和文件对话框适配 | Core | Scene、Editor、ImGui |
| `DSMGraphics` | Runtime 静态模块 | RHI、D3D12、命令提交、GPU 资源 | Core、Math、Platform 私有适配 | Scene、Project、Editor |
| `DSMRenderCore` | Runtime 静态模块 | Shader、RenderGraph、帧上下文、`RenderWorld` 与渲染数据契约 | Core、Graphics、Contracts | Scene、Assets 加载器、GameObject |
| `DSMAssets` | Runtime 静态模块 | 资产注册、稳定 ID、加载状态、引用/版本、CPU/GPU 资源和 AssetService | Core、Graphics、RenderCore、Contracts | Scene、World、GameObject |
| `DSMScene` | Runtime 静态模块 | Entity/World、`ComponentTypeRegistry`、内建 ComponentDesc、外部类型擦除存储、元数据深拷贝、模块所有权、查询和复制 | Contracts、Core、Math | Assets、Render、Project、Editor、ImGui、EnTT 公共暴露 |
| `DSMRender` | Runtime 静态模块 | RenderWorld 消费、资源缓存、Forward/Deferred Pass、TAA/DLSS/RT/Splat 管线 | Graphics、RenderCore、Assets、Contracts | Scene、EnTT、GameObject、全局活动场景 |
| `DSMProject` | Runtime 静态模块 | `.dsmproj`、场景 Codec、组件属性序列化、旧格式导入、迁移和资产导入请求 | Contracts、Core、Scene | Render、Editor、ImGui、直接保存资源对象 |
| `DSMRuntime` | Runtime 静态模块，并由 `DSMEngineRuntime.dll` 吸收 | RuntimeContext、SceneManager 服务接入、ComponentRegistry 服务、模块注册 token、SystemScheduler、ScriptRuntime、RenderExtractionSystem、帧循环和服务编排 | 前述内部模块 | Editor、ImGui、第三方 UI、项目成员方法指针 |
| `DSMImGui.dll` | 独立共享库 | ImGui/ImGuizmo context、输入桥和 D3D12 overlay 实现 | Contracts、Graphics/RHI 的稳定 C 契约 | Scene、World、EnTT |
| `DSMEditor.dll` | 独立共享库 | Editor UI、事务/Undo、PIE 控制、视口和检查器 | Contracts、DSMImGui | Runtime/Scene 内部头、World 存储、项目模块实现 |
| `DSMEngineHost` / `DSMEditorHost` | 可执行文件 | 进程入口、Host 服务、模块加载和生命周期 | 公共 DLL 入口与 Contracts | 业务系统实现 |

`DSMContracts` 是新的头文件接口目标，不生成静态库或 DLL，也不进入 Runtime 对象闭包。它作为 SDK 唯一稳定头文件来源；`DSMScene`、`DSMRender` 等模块的 `Public/` 是 Runtime 内部兄弟模块间的编译边界，不再自动视为外部 SDK。

### 基础类型和所有权

| 类型 | 定义与作用域 | 归属和失效规则 | 跨 DLL 表示 |
| --- | --- | --- | --- |
| `Entity` | `{uint32_t index; uint32_t generation;}`，只在所属 Scene 内有效 | `World` 的实体记录持有当前 EnTT entity；销毁时递增 generation。达到上限后退役槽位，不把旧 generation 回绕成有效值 | 8 字节值类型 |
| `SceneHandle` | `{uint64_t value;}`，由 `SceneManager` 分配槽位与 generation | 不承担 C++ 引用计数。World 由 SceneManager 拥有，显式创建/销毁；旧句柄只用于查找并失败 | 8 字节值类型 |
| `GameObject` | `{SceneHandle scene; Entity entity;}` | 无所有权。`IsAlive` 同时验证 Scene generation 和 Entity generation；不是组件存储地址 | 16 字节 POD |
| `ComponentTypeId` | `{uint64_t value;}`，0 无效，高位为命名空间 | 只由 Runtime 的组件注册表登记和分配；内建 ID 固定，禁止 RTTI、指针地址和运行期哈希 | 8 字节值类型 |
| `AssetId` | `{uint64_t value;}` | 项目/内容层的持久身份，不编码进程地址；由资产注册表分配并检查碰撞 | 8 字节值类型 |
| `AssetHandle` | `{uint32_t slot; uint32_t generation; uint64_t revision;}` | 只对创建它的 AssetService/epoch 有效；Pin/Release 控制 CPU/GPU 资源至少存活到使用者确认 | 16 字节 POD |
| `ScriptTypeId` | `{uint64_t value;}` | 脚本类型注册时由 Runtime 分配，绑定注册模块 token；同名冲突和注销后新注册都不复用旧值 | 8 字节值类型 |
| `ScriptInstanceHandle` | 槽位与 generation | 只由当前 Runtime 的 ScriptRuntime 解释；组件删除、实体销毁、世界销毁或模块卸载后永久失效 | 8 字节值类型 |

`SceneHandle` 不再靠析构函数调用内部注册表，也不需要每个 `GameObject` 持有 `shared_ptr<GameObjectImpl>`。场景寿命由 `SceneManager` 明确管理，外部只持有不透明值。这样 Editor、脚本和项目模块可以安全保留未提交的 handle，并在对象销毁后观察 `false`。

`GameObject` 是无状态门面标识。场景和实体操作由 SceneApi 或 Runtime 内部 World 接口完成，包括存活检查、名称/tag/enabled、父子和兄弟关系、组件查询与增删；`WithComponent` 只提供调用期作用域。它不包含缓存、引用计数、组件指针或 `GameObjectImpl`，也不导出按组件分类的方法。

### `ComponentDesc<T>` 与组件存储

组件是纯数据。内建组件的候选字段如下，最终字段顺序和 ABI 属性类型在 M0 冻结：

| 组件 | 数据结构职责 | 不应包含 |
| --- | --- | --- |
| `Transform` | 局部位置、旋转、缩放 | 父级缓存指针、懒计算回查 GameObject 的 Setter、脏对象图 |
| `Camera` | FOV、近远裁剪、reversed-Z、viewport | `Transform*` 缓存 |
| `Light` | 类型、颜色、范围、角度、局部方向 | 每属性转发到 Transform 的 Setter/Wrapper |
| `MeshRenderer` | Mesh/Model/Material 的 `AssetId`、子网格材质选择、layer、阴影开关、局部 bounds | `shared_ptr<Mesh/Material/Model>`、渲染器对象 |
| `ScriptComponent` | `ScriptTypeId`、`ScriptInstanceHandle`、enabled、待绑定状态 | `NativeScript*`、`unique_ptr`、vtable、工厂对象 |

`ComponentDesc<T>` 是 Runtime 内部模板。一个内建组件只在一处定义 `T` 和一条描述，描述包括稳定数值 ID、版本化字符串键、默认构造/校验、可选 `OnAdd` 与 `CanRemove` 策略、复制/重置规则和属性表。`OnAdd` 只做确定性的数据校验或补齐依赖组件，不执行脚本等业务回调；删除和复制失败也在 MutationPlan 预检中表达。属性表直接引用成员或属性类型适配器，不声明逐属性 `Get/Set` 包装函数。模板据此生成一个 `ComponentOperations` 对象，包含：

- 存在、插入、删除、复制和重置运行时字段的类型擦除回调。
- `forEach` 所需的 EnTT 存储访问适配。
- 属性读取、写入、范围校验以及 Project 通用 JSON 编码所需的类型元数据，Scene 本身不依赖 JSON 库。
- 可选的添加后校验、删除可能性和破坏性变更通知。

`RegisterBuiltinComponents` 是唯一内建清单，按确定顺序调用 `RegisterComponent(ComponentDesc<T>)`。不再存在另一个 `BuiltIn[]`、固定 `kComponentOperations[5]` 或 Project 固定 `kSerializers[5]`。注册表用 `ComponentTypeId` 和连续小索引直接访问操作，属性名称查找不进入系统热路径。

组件描述会保留“每个组件声明哪些字段”，但不会保留“每个组件一套 Wrapper、Impl、转发和 copy 函数”。复制默认通过成员复制生成；`ScriptComponent` 等含运行时身份的组件在描述中声明重置规则。Transform 的世界矩阵由 Transform 传播系统一次计算并写入帧提取所需视图，不在 Light、Camera、MeshRenderer 的 getter 中分别沿父链重复计算。

### 内建组件与外部组件双路径

Runtime 支持两类数据组件，但两者共享 Entity、CommandBuffer、World revision、属性 Visitor、Editor 和 Project 契约：

| 路径 | 类型来源 | Runtime 存储 | 访问方式 | 典型用途 |
| --- | --- | --- | --- | --- |
| 内建组件 | 与 Runtime 一起编译的 `ComponentDesc<T>` | EnTT 强类型 pool | Runtime 内部类型化 view，公共层同步作用域或属性 ABI | Transform、Camera、Light、MeshRenderer、ScriptComponent |
| 外部项目组件 | Project Module 的受限 schema、生成描述和 Runtime 注册 | Runtime 拥有的类型擦除连续列 | 项目内生成绑定和 C++ 包装做边界转换，循环内保持强类型指针 | Health、AI 状态、项目玩法数据 |

外部组件不伪装成 EnTT 模板类型。Runtime 不会为了动态类型实例化 `entt::registry::emplace<T>`，而是把已注册 schema 的尺寸、对齐、属性和默认值保存在 `ComponentTypeRegistry`，将实例放进 Runtime 自己管理的外部组件列。内建路径继续保留 EnTT 的性能和类型安全，外部路径获得动态注册和 DLL 隔离。

### 组件声明与 `dsm_component_gen`

组件 schema 的唯一真源是受限 `.dsmcomponent` 文件。这套 `component/field` DSL 是 `DSM_COMPONENT`/`DSM_FIELD` 声明的等价形式，目的是避免把宏混进任意 C++ 方法体后再反向解析 AST。生成器只解析固定的 component、field、默认值、范围和枚举语法；手写方法放在普通 C++ 头文件和源文件中。下面是概念语法，最终词法、转义、整数边界和版本规则在 M0 冻结：

```text
component HealthComponent
    key = "game.health"
    schemaVersion = 1
{
    field int32 current      default = 100 min = 0;
    field int32 max          default = 100 min = 0;
    field bool  invulnerable default = false;
    field bool  dead         default = false transient = true;
}
```

字段属性至少支持默认值、`transient`、`editorVisible`、只读、范围、枚举表和数组/嵌套信息；稳定 POD 类型包括固定宽度整数/浮点、向量、枚举、`Entity`、`AssetId` 和嵌套 schema。布尔在 ABI 中表示为固定宽度无符号整数或生成器保证的类型，不使用跨 DLL 的 C++ `bool` 原始布局。默认值、范围检查和枚举标签都进入描述元数据；代码生成器不执行用户代码。

`dsm_component_gen` 是独立 C++ host 工具，不链接 Runtime 或 EnTT。构建系统为每个 `.dsmcomponent` 调用一次，输出到 `build/.../generated/components/<module>/<relative>/`，至少生成：

- `*.gen.h`：`kHealthComponentKey`、schema version、字段注入宏、`ComponentTypeBinding<HealthComponent>`（保存注册后取得的进程内 `ComponentTypeId`）、属性 ID 常量和模块注册函数声明。
- `*.gen.cpp`：包含手写组件头后，用目标编译器计算 `sizeof(T)`、`alignof(T)`、`offsetof(T, field)`；生成字段默认字节、`ComponentTypeDescV1` 数据、`PropertyDescV1` 数组和 schema fingerprint 验证。
- `*.gen.cpp`：生成 `RegisterHealthComponent(ComponentRegistryV1&, ComponentRegistrationTokenV1*)`，模块注册函数只调用该生成的登记入口。
- `*.gen.h/.cpp`：生成 `VisitHealthComponentProperties(T&, const PropertyVisitorV1&)`、`VisitHealthComponentProperties(const T&, const PropertyVisitorV1&)` 和字段类型化 getter/setter 适配。

生成器不尝试计算任意 C++ 类的 padding。实际尺寸、对齐和偏移由目标编译器在生成的 `.gen.cpp` 中通过 `sizeof`、`alignof` 和 `offsetof` 固化，避免 host 与 target 的 ABI 或对齐规则不同导致错误。生成代码对该类型执行编译期断言：标准布局、平凡可复制、平凡析构，且字段类型属于允许集合。

Runtime 创建的默认字节和复制临时对象必须先整块清零，再按生成字段默认值写入，避免 padding 携带不确定字节。属性 Visitor 只读取字段范围，不序列化 padding；fingerprint 也不包含 padding。这样整块复制保持平凡数据语义，同时 JSON、哈希和比较不依赖未初始化内存。

项目手写组件只使用生成宏定义数据字段，并在同一类型中声明普通成员方法：

```cpp
#include "HealthComponent.gen.h"

struct HealthComponent
{
    DSM_HEALTHCOMPONENT_FIELDS

    bool IsAlive() const noexcept { return current > 0; }
    void ApplyDamage(int32_t amount) noexcept;
    void Heal(int32_t amount) noexcept;
};
```

`ApplyDamage` 和 `Heal` 定义在 Project Module 的 `.cpp` 中，只操作 `current`、`max` 等自身字段。它们没有虚表，不增加数据成员，不出现在 `PropertyDescV1`、`ComponentTypeDescV1`、schema fingerprint 或生成注册代码中。成员方法不改变 `sizeof`、`alignof` 和字段偏移；生成 `.gen.cpp` 中的静态断言会验证这一约束。

`VisitProperties` 是生成给 Project Module 使用的类型化遍历便利函数，不是 Runtime 长期持有的回调。Runtime、Editor 和 Project 序列化只读取已深拷贝的 `PropertyDescV1` 数据和 Runtime 拥有的字节，因此模块卸载后仍可工作。若模块自己的调试工具调用生成的 Visitor，则由该模块保证调用时 DLL 仍在内存。

生成器不导出稳定数值 hash 作为组件身份。生成绑定包含字符串 `stableKey`、`schemaVersion` 和初始为无效的进程内 `ComponentTypeId`；模块注册成功后绑定保存 Registry 返回的 ID。场景文件和插件协议使用稳定 key 与版本，不使用进程内 ID。

CMake 通过专用辅助函数登记 schema 输入，不在 CMake 中解析 C++：

```text
dsm_add_component_schema(
    TARGET PBRModule
    SCHEMA Components/HealthComponent.dsmcomponent
    HEADER Components/HealthComponent.h)
```

辅助函数建立 `add_custom_command(OUTPUT ...)` 和 `add_custom_target` 依赖，把生成的头文件加入模块的 include 路径，把生成的 `.cpp` 加入 `target_sources`；生成文件标记为 `GENERATED`，重新运行生成器依赖 `.dsmcomponent`、生成工具和生成协议版本。交叉编译时先构建 host 版 `dsm_component_gen`，再用其可执行文件驱动 target 生成，不能执行目标架构工具。正常 Runtime/Editor 不依赖生成器运行期库。

### 描述、注册表与元数据所有权

`DSMContracts` 提供固定宽度、带 `structSize/abiMajor/abiMinor` 的 C 结构：

| 协议 | 主要内容 | 所有权与约束 |
| --- | --- | --- |
| `PropertyDescV1` | 字段名、`PropertyKind`、offset、字段/元素大小、数组数量、flags、默认值指针/长度、范围或枚举、嵌套属性表 | 名称、枚举标签和嵌套表在 Register 返回前由调用方拥有；Runtime 必须深拷贝 |
| `ComponentTypeDescV1` | stableKey、schemaVersion、size、alignment、flags、properties、默认字节、schemaFingerprint、可选验证/生命周期钩子 | 描述和所有指针只在 Register 调用期间借用；除显式模块绑定钩子外，Runtime 不保留指向 Project DLL 的指针 |
| `ComponentRegistryV1` | Register、Find、FindByKey、Enumerate、GetDescriptor、Attach/DetachProvider | 回调同步，数组由调用方拥有；Register 返回 token，所有返回的元数据只读且在 Registry/World 生命周期内有效 |
| `PropertyVisitorV1` | begin/read/write、嵌套开始/结束和错误回调 | Runtime 用 Visitor 驱动 Editor/Project；值以 POD 拷贝传入，不把属性地址交给调用方长期保存 |

`ComponentTypeDescV1.flags` 至少区分 `POD`、`COPYABLE`、`SERIALIZABLE`、`EDITOR_VISIBLE` 和 `MODULE_BOUND_HOOKS`。V1 只接受 `POD | COPYABLE`；`SERIALIZABLE`、`EDITOR_VISIBLE` 由字段级标志共同决定。schema fingerprint 由 Runtime 根据 stable key、schemaVersion、实际编译器尺寸、对齐、属性名称、类型、offset、flags、默认值和嵌套结构规范化计算，不信任调用方自报 hash；调用方提供值只用于快速冲突诊断。

可选验证钩子若存在，只在 Register 时调用，返回后 Runtime 不保留该函数指针。若要安装每个实例 Add/Remove 时调用的生命周期钩子，类型必须声明 `MODULE_BOUND_HOOKS` 并记录提供模块 token；这类类型不再享受“模块卸载后数据仍可独立使用”的保证。V1 推荐所有普通数据组件只使用注册期验证，不安装逐实例项目钩子。

`ComponentTypeRegistry` 是 Runtime 唯一组件身份来源：

- Register 校验 key 非空、尺寸/对齐合法且不超过限制、offset/大小不越界、属性不重叠、类型受支持、默认字节长度正确、没有指针/托管类型标志。
- 深拷贝 stable key、字段名、枚举标签、范围、嵌套属性表、默认值和所有其他元数据；复制失败时原子回滚，不留下半注册类型。
- 重复 stable key 且 schema fingerprint 相同则共享同一类型并登记另一个模块 provider；fingerprint、schemaVersion 或布局不匹配则拒绝，不覆盖旧描述。
- 进程内 `ComponentTypeId` 是稠密稳定槽位，注销 provider 后可以标记为 unavailable，但不能在仍存在数据或旧查询时复用给另一个 key。
- Find 为热路径直接返回已缓存 ID 对应的稠密描述指针；FindByKey 和 Enumerate 只用于 Editor、Project、插件和诊断。

Runtime 把每个注册类型的描述、默认字节、属性表和 provider 归属存在自己的堆上。Project Module 卸载后，已复制描述和组件字节仍由 Runtime 拥有，Editor 与 Serializer 不依赖 DLL 内静态数据。可选 `MODULE_BOUND_HOOKS` 例外必须在卸载前解除或拒绝。

### 成员方法、访问和作用域

外部组件的成员方法只在 Project Module 内调用。典型系统如下：

```cpp
context.ForEach<HealthComponent>([&](Entity entity, HealthComponent& health) {
    if (damageEvents.Contains(entity))
    {
        health.ApplyDamage(10);
    }
});
```

脚本通过模块内 SDK 包装取得同样作用域：

```cpp
object.WithComponent<HealthComponent>([&](HealthComponent& health) {
    health.Heal(5);
    const bool alive = health.IsAlive();
    // 同一回调内可以调用本地非虚方法
});
```

添加组件时，项目模板只把生成绑定中的 `ComponentTypeId`、默认值或临时 POD 数据提交给 Runtime：

```cpp
GameObjectView object = scene.CreateObject();
object.AddComponent<HealthComponent>();
object.WithComponent<HealthComponent>([](HealthComponent& health) {
    health.ApplyDamage(25);
});
```

这里的 C ABI `GameObject` 仍是 POD 句柄；`GameObjectView` 是 SDK 在 Project Module 栈上创建的通用非所有权包装，包含 SceneApi 指针和 POD 句柄，不进入 World。`AddComponent<T>` 和 `WithComponent<T>` 是通用模板，不由生成器为每个组件生成 Wrapper 类或转发 `.cpp`。生成绑定只提供类型 ID、描述查找和不透明布局校验。

`WithComponent<T>` 只有在同步回调内才能把 Runtime 传来的 `void*` 转为 `T&`。回调结束后绑定不保存地址，系统或脚本也不能把 `T*` 写入脚本成员、RenderWorld 或模块静态变量。回调内可以调用本地方法、修改自身字段或向当前 CommandBuffer 排命令；不能把方法写入描述器，也不能让 Runtime 在回调外替项目调用方法。

成员方法禁止承担跨实体或世界级行为。需要 World、SceneApi、事件、命令或多个组件的操作写成 System 或项目子系统自由函数，并显式接收 `SystemContext`/`ScriptContext`。成员方法不得保存指向其他组件的指针。需要对象身份、复杂析构、托管内存或生命周期回调时继续使用 `ScriptComponent + ScriptRuntime + NativeScript/ScriptBehaviour`，不能强行放入 POD 外部组件。

### 外部组件存储、查询和性能边界

`ExternalComponentStore` 为每个注册类型维护一个运行时列：

- 连续 Entity 数组、按 schema alignment 分配并增长的裸字节区、Entity 到行号的稀疏/稠密映射、占用位和列 revision。
- 每个实例只有 schema 尺寸的数据；默认字节、复制和 reset 都由 Runtime 根据描述执行。因为类型是平凡复制/析构，Runtime 不需要调用项目构造函数或析构函数。
- 移除组件采用列内移动或稳定行策略，并在同一次事务完成占用映射更新；所有已取出的类型化 view 在结构提交前失效。
- 每个列缓存对应 `ComponentTypeId`、descriptor 版本和 storage revision。Entity 销毁时同步清理所有外部列；SceneManager 销毁 World 时由 Runtime 释放字节区。

项目系统获取类型化查询时，SDK 在进入系统回调和查询构建阶段把 `T` 映射到已缓存的 `ComponentTypeId`，然后调用 `SceneApiV1::forEach`。混合查询使用以下策略：

1. 按每个组件的存储行数、exists map 和过滤条件选择预计最小的驱动列。
2. 全内建查询继续直接组合 EnTT 强类型 view。
3. 全外部查询直接遍历一个或多个连续列，并用稀疏映射检查其他类型。
4. 内建与外部混合时选择一个驱动列，对每个候选 Entity 做常数时间成员检查，再在回调边界把各连续列地址转换为强类型指针。

类型 ID 解析、描述校验和查询计划只在系统注册、查询创建或一次 `ForEach` 开始时做；循环内不得查字符串、RTTI、`ComponentRegistry` 或重新解析 `ComponentTypeId`。外部列比内建 EnTT view 多一层查询适配和回调查找，但仍是连续存储，不应为每个 Entity 单独分配内存或构造包装对象。

### 模块卸载、重载和存量数据

每个外部类型记录提供模块 token、消费者 token、schema version 和 fingerprint。默认安全策略是：模块卸载时若仍有由该模块注册的 type provider、未注销系统/脚本或存活的外部组件实例，拒绝正常卸载并报告 stable key、实例数和持有 World。这样不会在方法可能被调用时释放 Project Module 代码。

对于需要离线编辑或工具卸载的流程，提供显式 `DetachProvider(token)`：

1. 先注销该模块的所有系统和脚本回调，并停止新绑定。
2. Runtime 把类型标记为 provider unavailable，保留深拷贝的 descriptor、属性表和所有组件字节。
3. Editor、Project 序列化和其他纯数据 API 继续工作，但不能调用 `HealthComponent::ApplyDamage`，因为代码已不在进程中。
4. 模块重新加载并调用 Register 时，Runtime 验证 stable key、schemaVersion、实际尺寸/对齐和 fingerprint；完全一致才重新挂接原类型，恢复 `AddComponent<T>`、`WithComponent<T>` 和成员方法调用。
5. 版本或布局不一致时拒绝挂接，数据可继续以原描述和原始 JSON 保留，直到 Project 显式执行 schema migration。Runtime 不用新布局解释旧字节。

Project Module 的普通 shutdown 默认走严格卸载，因此有存活组件时验证应观察到拒绝；`DetachProvider` 只供显式热重载、无代码数据浏览或迁移工具使用，并必须留下诊断和审计计数。

### `World` 不变量

`World` 是 Runtime 内部对象，拥有以下私有数据：

- EnTT registry，以及外部 `Entity` 槽位到当前 EnTT entity 的映射。
- Runtime 拥有的 ExternalComponentStore、每个外部类型的连续列、Entity 映射和列 revision；外部列不要求 EnTT 知道项目类型。
- 场景元数据：名称、tag、enabled、父子关系、稳定兄弟顺序和可见性。名称可以含内部字符串，但不作为跨 DLL 的裸 `const char*` 长期暴露。
- Runtime `ComponentTypeRegistry`、按类型维护的存储 revision、混合查询计划和命令应用逻辑。
- 场景 revision，用于 Editor、项目和缓存判断整场景是否变化。

World 提供 `CreateEntity`、`DestroyEntity`、`IsAlive`、`Add`、`Remove`、`Has`、同步 `Get`、`ForEach`、`RegisterComponent` 和 `Apply(CommandBuffer)`。内建注册把强类型操作放进 EnTT 路径，外部注册把已深拷贝描述绑定到 ExternalComponentStore；公共 API 对两者提供相同的值语义和同步回调版本。

结构修改在 Runtime 规则上统一进入命令缓冲。内部系统可以直接使用 EnTT view 做读取和普通字段写入，但新增/删除组件、修改父关系和销毁实体也必须通过当前阶段的 CommandBuffer。Extraction 与 Asset 更新是只读阶段。

对含脚本或其他需要退出回调的 World，`Apply` 由 Runtime 分成“预检生成不可变 MutationPlan”和“无业务回调地执行提交”两步。预检在不修改存储的前提下解析 DeferredEntity、验证依赖和收集待销毁脚本；ScriptRuntime 先完成 OnDisable/OnDestroy，随后提交动作才擦除组件、递增 generation 或销毁实体。没有观察者的 World 可以使用 `Apply(CommandBuffer)` 作为一个内部封装，但语义上仍是这两步。

### 同步访问、查询和指针寿命

`WithComponent` 是唯一把组件可写地址临时交给外部代码的入口：

1. 验证 Scene、Entity、generation 和 `ComponentTypeId`，确认类型 provider 可用且 schema 已绑定。
2. 从内建 pool 或外部连续列取得当前组件地址和 revision。
3. 在同一个栈帧内同步调用回调。
4. 回调返回后丢弃地址，不缓存、不把它写入脚本实例或 RenderWorld。

组件地址只在回调返回前有效。以下行为会使此前取得的组件地址失效：通过 CommandBuffer 提交添加/删除/销毁、任何修改该组件池容量的操作、World 销毁或替换。回调内不能直接结构修改，只能写入当前组件字段或向 CommandBuffer 排入命令。V1 也不承诺并行回调中地址稳定。

`ForEach` 接受“必须具有、任选其一、不得具有”的类型 ID 集合。查询计划根据内建/外部后端和预计行数选择驱动列，并在回调边界把列内地址转换成项目或内建强类型指针。遍历期间禁止直接结构修改；命令在阶段边界统一执行。查询登记当前 World revision，若在非同步调用间 World revision 改变，迭代器或快照失效。

纯 C 调用者不接收 C++ 组件引用，只能通过 `PropertyDescV1`/Visitor 读取固定大小值和 opaque component API 操作数据。项目 C++ 模块与 Engine 同工具链构建，通用 SDK 模板可以在同步回调边界把 `void*` 转为生成的 POD 类型并调用本地成员方法；模板实例只存在于 Project Module，不导出也不传给 Runtime。成员函数地址从不写入 Registry 或命令。

### `CommandBuffer`、提交时机和阶段

`CommandBuffer` 是命令的拥有者。C ABI 提交函数只在调用期间借用调用方数组，Runtime 立即复制为内部 POD 命令，返回后不保留数组或回调指针。

V1 命令至少包括：

- 创建实体、销毁实体、设置名称/tag/enabled。
- 设置父级、移除父级、调整兄弟顺序。
- 添加、删除、复制组件；设置或重置属性。
- 绑定/解绑脚本类型，设置脚本 enabled。
- 请求加载、卸载、复制或切换场景。
- 请求资产加载/卸载；资源请求不能携带 C++ 资源对象。

对同一次提交中新建实体的后续引用使用命令局部的 `DeferredEntity`，在应用时解析成真实 `Entity`；提交批次的结果表只在下一个阶段可见。这样不会为了获得句柄提前修改 World。无效、过期或跨场景的引用只阻止依赖它的命令及其后依赖链，并在结果诊断中标明首个失败原因，不复活旧实体。预检一旦成功，最终提交不再执行用户回调，也不允许因普通验证错误部分应用。

同一缓冲按 FIFO 应用。不同系统或模块写入的缓冲按调度顺序合并。每个阶段结束后在进入下一阶段前提交一次：

```text
PreUpdate
FixedUpdate (每个固定 tick 一次，并在下一次 FixedUpdate 前提交)
Update
LateUpdate
Gui
PreRender
RenderExtract
Render
PostRender
```

`Gui` 是脚本 `OnGUI` 所需的显式阶段，位于 `LateUpdate` 与 `PreRender` 之间。它只接收宿主提供的无 UI 框架依赖的同步 UI 服务；没有 ImGui 的 Runtime Host 可以提供空实现。`Render` 是渲染器读取已经冻结的 RenderWorld，不接受结构修改。

命令在本阶段内的系统之间不可见，下一阶段可见。这一规则避免后半阶段突然扩容组件池使前半阶段的地址、视图和排序失效。Editor 在 UI 编辑安全点显式排空事务命令，规则相同。FixedUpdate 在一个渲染帧中可执行 0 到 N 次；每个 tick 都有独立的提交边界和递增的 fixed tick 序号。

### `SystemScheduler` 与 `FrameInfo`

系统在 `SystemDesc` 中声明阶段、稳定 ID、可选的 before/after 关系、读取和写入的组件类型，以及是否需要层级、脚本或渲染数据。V1 调度器按阶段构建顺序：

1. 内置生命周期和脚本系统先按明确顺序放入。
2. 项目系统按 before/after 做确定性拓扑排序。
3. 无依赖关系时按模块加载顺序和注册序号排序。
4. 循环依赖、无效类型、未知锚点或重复稳定 ID 在启动时报告并拒绝注册批次。

读写声明在第一版用于冲突诊断、顺序检查和未来并行化准备，不用于静默打乱顺序。两个未排序系统声明同类写入时，默认保持注册顺序并记录一次调度诊断，不把它们并行执行。以后启用并行调度必须另立计划并增加确定性验证。

`SystemContextV1` 在同步调用中提供 SceneHandle、FrameInfo、只读 SceneApi、当前 CommandBuffer 和事件读取器；系统可以保存配置和用户数据，不能保存 Context 或组件地址。`UpdatePhase` 是上述阶段的固定宽度枚举。`FrameInfo` 是 POD，至少包含 frame index、固定 tick index、phase、delta seconds、fixed delta seconds、unscaled delta seconds 和 scene time。FixedUpdate 使用固定步长，渲染帧使用真实 delta；累加器有最大追赶次数，过载时记录诊断并丢弃超出上限的固定 tick，避免无限追赶。

### `ScriptComponent`、`ScriptRuntime` 和 `ScriptContext`

`ScriptComponent` 只保存 `ScriptTypeId`、`ScriptInstanceHandle`、enabled 和绑定状态。真正的行为实例由 `ScriptRuntime` 保存。实例对象可以包含虚函数和项目 DLL 实现的 C++ 代码，但跨 DLL 的创建、调用和销毁全部通过项目模块登记的 C 函数表：

- 工厂接收固定宽度 Scene/Entity 和只读/可写 C ABI 服务表，返回不透明 `void*`。
- 生命周期回调只接收 `void*`、`ScriptContextV1*` 和 FrameInfo。
- 销毁回调由创建该对象的同一模块执行，因此对象始终在所属模块堆上析构。
- 注册返回 Runtime token；模块卸载前必须注销 token，Runtime 确认该类型已无实例和排队销毁回调后才允许卸载 DLL。

C++ 的 `NativeScript` 基类如保留，只能作为 SDK 头文件中的模块侧适配器，不能由 `DSMEngineRuntime.dll` 导出虚类。项目模块的 C 函数表把 `OnCreate`、`OnEnable`、`OnStart`、`OnUpdate`、`OnLateUpdate`、`OnGUI`、`OnDisable`、`OnDestroy` 适配到 C ABI。`std::function`、`unique_ptr`、异常和 vtable 都不跨 DLL。

生命周期规则固定如下：

- 组件提交绑定后，首次脚本阶段创建行为实例并调用 `OnCreate`，随后按组件和对象 enabled 状态调用一次 `OnEnable`。
- 首次实际更新前调用一次 `OnStart`；禁用期间不调用 OnUpdate/OnLateUpdate/OnGUI。
- 父子 enabled 变化在阶段边界统一计算有效启用状态，只在变化时调用 OnEnable 或 OnDisable。
- 删除组件、销毁实体、销毁世界或显式解绑时，先调用一次 OnDisable（若当前启用），再调用一次 OnDestroy。该顺序发生在新 generation 生效或组件存储真正擦除之前。
- 脚本回调从不直接在 `World::Apply` 中执行。命令提交先生成“待销毁对象”清单并校验，ScriptRuntime 在安全边界完成销毁回调，再执行结构擦除。脚本在 OnDestroy 中排入的新命令进入下一批，不能重入当前应用事务。
- World 析构前由 RuntimeContext 停止其 ScriptRuntime 工作集。模块 shutdown 不得靠析构组件里的裸对象来触发业务代码。

`ScriptContext` 在回调期间提供 SceneHandle、Entity、FrameInfo、只读 SceneApi、当前命令缓冲和事件读取器。上下文和其中的组件地址只在同步回调内有效。脚本通过 `WithComponent` 修改当前字段，通过 ForEach 查询，通过 Commands 请求结构和跨实体修改。脚本实例可以保存自己的业务数据和稳定的 GameObject handle，不能保存 Context 或组件地址。

复制世界或加载场景时不复制 `ScriptInstanceHandle`。克隆器保留 ScriptTypeId 和 enabled，把目标组件标记为待绑定，再由目标世界的 ScriptRuntime 创建独立行为实例。脚本工厂缺失时保留类型 ID 并报告可诊断的未绑定状态，不能让旧 handle 命中别的实例。

### `AssetId`、`AssetHandle` 与 `AssetService`

`AssetId` 是持久身份，不是路径哈希或对象地址。由项目资产注册表分配，加载时检查重复和碰撞；资产移动或重导入后身份保持不变。内容摘要用于完整性/去重，不替代身份。`AssetHandle` 是 Runtime 会话内的 generation 和 revision 组合，用于异步请求和 Pin 生命周期。

AssetService 负责注册表、异步状态、CPU 数据、GPU 上传请求和引用：

- 组件只保存 AssetId；渲染器和提取系统需要资源时向 AssetService 取 handle 或内部只读视图。
- 提取出的 RenderWorld 记录当前 revision，并 Pin 到 GPU 使用结束；重导入产生新 revision，可以并行保留旧 revision。
- 资产加载失败保留稳定 ID 和错误状态，渲染使用显式占位资源，不把空 `shared_ptr` 当作 ID。
- 场景加载旧 JSON 中的内嵌 Mesh/Material 时，Project 产生资产导入请求。Runtime 先导入为临时注册资产，再把 MeshRenderer 的 AssetId 写入新 World。旧文件不原地改写。
- 保存新场景只写 AssetId 和必要覆盖值，不把完整 Mesh/Material 数组复制到每个组件。把旧格式转换为新格式时先写副本，用户确认或验证通过后才把 v2 设为默认。

### `RenderWorld`、提取和现有渲染管线

`RenderWorld` 定义在 `DSMRenderCore/Public`，只包含纯数据视图：

- 连续数组或 SoA 的 Camera、Mesh、Light、Gaussian Splat 和其他可提取实例。
- 稳定渲染键 `{SceneHandle, Entity}` 或等价纯值键，用于阴影、运动向量、TAA/Temporal 历史关联。
- world/local transform、bounds、visibility、layer、cast/receive shadow。
- Mesh、Model、Material 的 AssetId、子网格选择和渲染状态覆盖值。
- 源 World revision、frame index、提取序号和视图参数。

RenderWorld 不包含 SceneApi、World、EnTT entity、GameObject、组件地址、共享所有权资源对象或 GPU 临时指针。RenderExtractionSystem 由 `DSMRuntime` 编译，只读取已经由 Transform/Visibility 系统更新的数据，不递归查询父 GameObject，不修改 ECS。它在 `RenderExtract` 阶段把结果写入按 `framesInFlight` 复用的不可变帧槽；旧帧释放前不得覆盖其资源 revision。

`DSMRender` 只接收 `RenderWorldView`。资源解析器按 AssetId/revision 从 AssetService 固化本帧资源，RenderResource 中不再出现 `GameObject` 键。Forward/Deferred、TAA、DLSS、RT 和 Gaussian Splatting 保留现有 RenderGraph 与 Pass 边界，只把输入从“活动 Scene 查询”改成 RenderWorld 视图。

### `SceneManager`、`RuntimeContext` 和帧循环

`SceneManager` 拥有所有 World 和 SceneHandle 槽位，按角色区分 Runtime、Editor 和 PIE：

- 创建、复制、卸载和替换场景只在安全点提交。
- 按句柄查询 World；旧句柄在外层检查代际，不依赖裸指针。
- 一个场景不能同时属于两个角色；克隆到 Play 世界产生新 SceneHandle。
- 卸载先阻止新引用，排空脚本和 GPU 资源 Pin，再销毁 World。

`RuntimeContext` 明确拥有 Window/Platform、Input、Log、AssetService、SceneManager、ProjectRuntime、ScriptRuntime、SystemScheduler、RenderService、RenderExtractionSystem 和可选的 AudioService。成员声明和关闭顺序由所有权表达，不再使用可空全局单例互相引用。

每次 Runtime 帧的顺序固定为：

1. 平台事件和输入更新。
2. 排空场景加载/切换命令并更新服务，执行 PreUpdate 后提交。
3. 按固定步长执行多次 FixedUpdate，每 tick 提交命令。
4. 执行 Update 和 LateUpdate，各阶段边界提交。
5. 执行脚本 Gui 和可选界面提取。
6. 执行 PreRender、RenderExtract 并冻结 RenderWorld。
7. Renderer 提交 Render，随后 PostRender 和命令提交。
8. 推进资产异步任务、上传完成回执和音频服务。
9. 帧末汇总诊断，退役已完成 GPU 帧并释放 AssetHandle。

Editor 的 Edit World 不运行游戏 FixedUpdate/Update。视口请求是一个显式 RenderViewRequest，可以提取 Edit World 或 Play World 给同一个 RenderService，不依赖设置“活动场景”。

### Project 序列化、复制与 Editor PIE

Project 同时使用内建 ComponentDesc 元数据和外部 `ComponentTypeDescV1`/`PropertyDescV1`。默认 JSON 编码由字段 Visitor 生成，组件只提供稳定键、schema 版本、字段属性、`transient` 标记和必要的旧格式迁移器。外部成员方法、函数表、module token、进程内 ComponentTypeId 和 schema fingerprint 不写进场景文件；字段默认值属于 Runtime 元数据。V2 默认显式写入全部非 transient 字段，不对默认值做稀疏省略，避免默认值变化让旧存档语义漂移。

运行时 handle、ScriptInstanceHandle、revision、缓存和 world transform 不序列化。`transient` 字段仍在 Runtime 组件字节内并可被系统读取，但不保存到场景，读取或克隆后恢复默认值。`ScriptComponent` 在文件中保存稳定的脚本类型字符串并解析为 `ScriptTypeId`，不能写进程内分配的数值类型 ID；同一 Runtime 内复制 World 时可以直接保留 ScriptTypeId。Scene 复制使用内建复制/重置规则和外部 descriptor 的字段 flags，因此“可存档字段”和“可克隆字段”由同一元数据表达，但允许分别标记。

复制 World 的流程固定为：分配新 SceneHandle 和 Entity 映射，复制场景元数据与内建/外部组件纯数据，保持父子/兄弟顺序，对存在 `transient` 字段的外部组件先复制普通字段再把 transient 字段写回 descriptor 默认字节，重置脚本实例和所有临时运行时字段，最后让目标 ScriptRuntime 绑定脚本。AssetId 保持不变。复制失败销毁新 World，不影响源 World。

读取场景时若外部组件 stable key 尚未注册，Project 保留其原始 JSON 和 schemaVersion，不根据未知尺寸创建字节实例，也不静默丢弃。对应模块注册且 schema 匹配后可以再次导入；版本不匹配时走显式 schema migration，目标布局必须由迁移后的稳定 key/schema 注册。保存时若数据来自已 detach 的 provider，Editor/Project 仍按 Runtime 深拷贝的原描述写回，不要求组件方法代码存在。

Editor 不直接链接 `DSMEngineRuntime.lib`。EditorHost 把 `RuntimeApiV1` 和 `SceneApiV1` 传给 Editor；Editor 的所有查询、修改、导入和 PIE 操作通过这两个表完成。Editor 自己拥有 UndoStack 和事务对象，运行时只提供可验证的属性值、组件复制和命令执行。

Editor Inspector 对外部组件使用 Runtime 返回的 `PropertyDescV1` 和 Visitor 自动生成基础控件，按 stableKey 扩展的特殊控件由 Editor 插件通过 C ABI 注册，不包含组件方法或类型布局。`editorVisible`、只读、范围、枚举、数组和嵌套结构都来自描述器；transient 字段可以按策略隐藏或标记为运行时不保存。Undo 保存字段 ID/路径和前后 POD 值，不保存 `HealthComponent*`；修改连续字段时合并为一条事务。

- 连续滑块编辑在首帧建立事务，期间只写当前字段或提交可描述命令，松开后形成一条 Undo 项。
- 添加/删除组件、改父子关系和创建/销毁对象通过命令事务执行；Undo 保存逆命令或足够重建的属性快照，不保存组件地址。
- Play 从 Edit World 克隆一个新的 SceneHandle 到 Play World。模拟、脚本、运行时命令和潜在销毁只作用于 Play World。
- Stop 先走 Play World 的脚本销毁和资源回收，再丢弃 Play World；Edit World 从未被修改。UndoStack 只记录 Edit World。
- 保存、序列化、层级面板和属性面板默认只针对 Edit World。运行时检查器若显示 Play World，明确标为只读或使用独立临时事务栈。

## `SceneApiV1` 与 `RuntimeApiV1`

全局 DLL 导出只保留固定 C 入口，由入口返回带大小的只读函数表。表以后只能追加字段或新增 V2，不能改变已有字段含义。所有整数、布尔和枚举使用固定宽度；不透明上下文不能解引用。

`SceneApiV1` 最少提供以下能力：

| 功能组 | 能力 |
| --- | --- |
| 身份 | Scene/Entity 存活检查，Scene 角色和 revision 查询 |
| 实体 | 读取/设置名称、tag、enabled、父子和兄弟顺序；字符串使用长度查询和目标缓冲区写入 |
| 组件 | Has、同步 WithComponent、按 QueryDesc 的 ForEach、属性读取/写入、按 ComponentTypeId 或 stable key 添加/删除、复制到调用方属性值表；内建与外部后端语义一致 |
| 修改 | 向指定 SceneHandle 提交命令批次；查询提交结果；显式 flush 只允许 Editor/runtime 安全点调用 |
| 元数据 | 枚举已注册组件和属性、查询 schema 版本和桥接状态；错误码不依赖字符串解释 |
| 脚本/系统 | 只暴露命令和查询；脚本注册与系统注册由 RuntimeApi 控制 |

属性值使用固定判别联合或“类型 + POD 载荷”，支持基础数值、向量/四元数、Entity、AssetId、枚举和固定上限内的小数组。字符串、变长资产列表等通过显式临时容器 API 或属性迭代 API 传输，不把 STL 放进 C 结构。场景文件中的任意 JSON 不进入 SceneApi。

`RuntimeApiV1` 最少提供：

- 获取 `SceneApiV1`、当前 `FrameInfo`、服务版本和能力位。
- 创建/加载/复制/卸载场景请求、切换世界角色；这些请求最终进入命令或安全点。
- 注册/注销系统并取得 token，查询调度错误。
- 注册/注销脚本类型和行为回调表并取得 token。
- 获取 `ComponentRegistryV1`，登记生成的 `ComponentTypeDescV1`，查询 stable key/ComponentTypeId，注销或显式 detach provider，并查询 schema 冲突和存活组件数。
- 获取 AssetService 的稳定 C 视图，按 AssetId 请求加载、Pin、Release、查询状态和 revision。
- 注册渲染视图请求、设置内置 Forward/Deferred 管线和项目管线回调；回调只传 POD view。
- 写入有长度上限的诊断事件，供 Host 验证入口读取。

生命周期由服务表约束：RuntimeApi 表只在对应该 RuntimeContext 存活期间有效；SceneApi 返回值只对指定调用或遍历回调有效；注册 token 必须由创建模块注销。Runtime 销毁时若仍有系统、脚本类型或未完成脚本实例，必须先失败报告并完成 shutdown，不能直接卸载代码。

项目 Runtime 模块不链接 Runtime 导入库时，由 Host 在模块 `registerModule` 的只读服务表上通过追加字段提供 `queryService`，服务 ID 使用 `dsm.runtime.v1`，返回值就是上述 RuntimeApi 表。追加字段通过结构大小和次版本协商；若 D4 选择直接提升项目模块 ABI 主版本，则在新表中固定这一入口，不保留双协议运行路径。Host 不把 RuntimeContext、World 或内部服务对象指针直接交给项目 DLL。

项目模块的生成注册函数在 `registerModule` 或 `startup` 的确定阶段取得 ComponentRegistry，并用同步 Register 调用提交描述、默认值和属性表。Runtime 在 Register 返回前深拷贝全部元数据，此后既不读取模块静态地址，也不保存生成 Visitor 或成员函数地址。模块自己的 C++ 系统通过 SDK 绑定把类型 ID 缓存到 Project Module；detach/unload 时该绑定失效，不能用过期 ID 访问新类型。

## 实施计划 (Implementation Plan)

以下里程碑均为可独立构建和评审的提交边界。每个里程碑开始前保存基线证据，完成后运行该阶段最小验证。回滚以“撤销该里程碑新增的未启用路径”或回退到上一稳定提交为默认；已经写入用户文件的格式迁移不能靠回退代码恢复，因此 v2 场景写入必须采用副本和版本门控。

### M0：基线、决策冻结与诊断入口

**改动范围**

- 冻结 `Entity`、handle、更新阶段、错误码、属性类型、命令 POD、API 表布局和平台调用约定。
- 冻结 `.dsmcomponent` 受限语法、字段类型集合、默认值/transient/Editor 标记、`PropertyDescV1`、`ComponentTypeDescV1`、schema fingerprint 规范、组件尺寸/对齐/属性上限和模块 provider/token 语义。
- 确定成员方法不属于生成描述：生成器只生成字段宏、描述、Visitor 和注册函数；普通方法由项目在同一组件类型上手写，并由生成 `.gen.cpp` 用静态断言验证不破坏标准布局和大小/偏移约束。
- 固定外部组件未注册、schema 不匹配、严格卸载和显式 detach 的诊断结果码与测试期望。
- 在现有入口记录场景规模、每帧更新、脚本数量、提取对象数、GPU 资源 Pin 和关键帧时间；不改变默认行为。
- 选定代表场景与 Release 性能基线，记录对象数、组件数、脚本数、Draw 数和帧时间分布。
- 按已批准的验证方案建立默认关闭的 `Engine/Validation/`、极简断言运行器、独立 preset 和 `python Engine\Tools\dsm.py verify --gate architecture-validation`；启用选项时至少能构建并运行核心 smoke 用例。
- 把本计划待确认项转成决策记录，并固定兼容范围：旧场景读取、v1 运行时删除条件、SDK 重建要求。

**目标文件/模块**

`Docs/Architecture/` 相关文档、组件 schema 与生成规范、`Engine/Source/Contracts/DSM/` 的规格草案、`DSMRuntime` 的只读诊断、`Engine/Validation/{Core,HostFixture,Abi}` 中的最小 `ProjectComponent` 样例规格、`Engine/Tools/dsm/verify.py` 的 `architecture-validation` gate 编排、`Engine/Tools/dsm/tests/`、`CMakePresets.json` 和现有 Runtime/Editor 验证入口。验证业务判断留在 CMake 目标和 C++ 验证程序，Python 只选择步骤、启动进程、汇总退出码和写日志。

**验收标准**

- 基线在 Debug/Release 的 engine、pbr 配置下可构建并启动。
- 记录同一场景不少于 300 帧的 CPU 提交/更新/提取时间中位数和尾部值，以及常驻实体/组件/资源计数。
- 每个 C ABI 结构有大小、对齐、版本和所有权说明。
- 成员方法示例、字段 schema、默认值/transient/范围/枚举和状态码有稳定文字规范；设计评审确认生成器不需要解析任意 C++ AST。
- 诊断关闭时热路径不新增字符串格式化或堆分配。
- 默认 preset 下 `DSM_BUILD_ARCHITECTURE_VALIDATION=OFF`，不生成验证目标、不启用 CTest、不向 staging 复制验证文件。
- 显式验证 preset 能构建极简运行器并执行一个返回非零的故意失败用例和通过用例；`python Engine\Tools\dsm.py verify --gate architecture-validation --task scene-runtime` 汇总结果，日志和 `status.raw.json` 写入 `.tmp/verification/scene-runtime/architecture-validation/<timestamp>/`。

**风险**

测量会扰动短帧；固定收集频段和输出时机。基线若因机器差异不稳定，保存同机 A/B 原始日志而不只保存绝对帧率。验证树可能重新扩张为通用测试系统，必须保持默认关闭、不引入第三方测试框架、不进入产品依赖。schema 若为了匹配任意 C++ 语法而无边界扩张，生成器会退化成另一个 C++ 编译器；必须坚持受限字段语法和单独手写方法。

**回滚与旧路径**

诊断代码和验证目标都独立于产品路径；删除验证 preset、Python gate 分支和 `Engine/Validation/` 不影响现有构建。

### M1：`DSMContracts`、组件生成器和 C ABI 壳

**改动范围**

- 建立头文件目标 `DSMContracts`，加入 Entity、SceneHandle、GameObject、组件/资源 ID、`PropertyDescV1`、`ComponentTypeDescV1`、`PropertyVisitorV1`、`ComponentRegistryV1`、结果码、FrameInfo、QueryDesc、CommandDesc、SceneApiV1 和 RuntimeApiV1 的基础定义。
- 实现独立 C++ host 工具 `dsm_component_gen`，只解析 M0 冻结的 schema。输出 `*.gen.h` 字段宏/常量/绑定/Visitor 声明和 `*.gen.cpp` 描述器、属性表、默认字节、静态断言与 `Register<Type>Component`。
- 增加 CMake `dsm_add_component_schema` 辅助函数：为每个 schema 建立 `add_custom_command`、显式 `OUTPUT/DEPENDS`、`GENERATED` 标记、生成 include 路径和 Project Module `target_sources`，并建立 host 生成工具到 target 生成的依赖。
- 明确生成函数边界：`VisitProperties` 和类型化访问代码编译在 Project Module，Runtime Register 只同步借用并深拷贝 descriptor；生成器不输出成员方法实现或函数指针表。
- 在 `DSMEngineRuntime.dll` 增加固定 C 查询入口和只实现版本、帧信息、存活查询的 API 壳。
- 为 C/C++ SDK 增加内联包装约束：不导出模板、不捕获跨 DLL 堆内存、在 C 回调边界捕获异常。
- 扩展模块图规则，使 `INTERFACE` 契约目标可被识别，但不进入 Runtime 对象闭包或 staging 的 DLL 清单。

**目标文件/模块**

新增 `Engine/Source/Runtime/Contracts` 或其等价的头文件 CMake 目标、`Engine/Source/Contracts/DSM/Scene/` 与 `Runtime/`、`Engine/Tools/ComponentGen/`、生成器协议测试数据、`DSMEngineTargets.cmake`、`DSMProjects.cmake`、`Engine/Tools/DSMTools/src/{Commands,ModuleGraph,SelfTest}.cpp`、`Engine/Tools/dsm/` 与 Python `unittest`。SDK staging 由 `DSMTool stage-sdk` 负责，由 `python Engine\Tools\dsm.py stage-sdk` 编排；SDK 样例由 `python Engine\Tools\dsm.py verify-sdk-sample` 验证，不新增或恢复 `.ps1`。

**验收标准**

- C SDK 样例只包含 Contracts 和标准 C 头即可编译，并能查询 API 主/次版本。
- C++ 样例只通过内联包装调用 API，项目 DLL 不新增任何 `DSMEngineRuntime` 导入符号。
- 一个 `ProjectComponent` schema 经 host 工具生成后参与模块构建；项目作者不手写 `ComponentDesc`、字段 offset 表、默认字节、属性 Visitor 或模块注册样板。
- 生成文件进入独立目录并具有确定的增量依赖；生成器或 schema 改动触发重新生成，普通配置不重新生成；目标架构不执行 host 工具库。
- 原生构建可在 `build/cmake/<preset>/tools/<Config>/` 直接找到生成器；模拟交叉编译时，`DSM_BUILD_HOST_TOOLS=OFF` 且未提供 `DSM_COMPONENT_GEN` 必须阻塞，提供有效原生 executable 后 custom command 只引用该路径。
- 生成头中的字段宏可以注入带 `ApplyDamage` 等普通成员方法的 C++ 类型，方法不改变生成字段集合、size、alignment 和属性表。
- `dumpbin /exports` 只增加约定的 C 入口；无 EnTT、容器模板、异常类型或内部 `Impl`。
- 模块图无环，任何共享产品 target 仍不能直接依赖 Runtime 内部静态模块。

**风险**

过早设计过大 API 会锁死无价值接口。V1 只接受 M0 列表中的标量、向量、枚举、固定数组和嵌套 POD；不读取注释反射、模板类型或任意 C++ 表达式。host 与 target 的尺寸/对齐由生成 `.gen.cpp` 在目标编译器中计算，不能由 host 工具猜测。生成输出路径和参数必须对空格、非 ASCII 源路径和并行构建安全。

**回滚与旧路径**

新 API 壳和生成器尚未被产品调用；删除 `dsm_component_gen`、生成目标与契约定义即可回到旧调用。已生成的 build 目录产物不提交；旧 C++ API 继续保留到各消费者迁移。

### M2：AssetService、AssetId 与 AssetHandle

**改动范围**

- 在 `DSMAssets` 增加资产注册表、持久 AssetId、会话 AssetHandle、加载状态、revision、异步回执和 Pin/Release。
- 把 Mesh、Material、Model、Texture 的查找改成从 AssetId 解析；现有 `shared_ptr` 加载器作为 AssetService 内部拥有者。
- 增加旧场景内嵌资源的导入请求和临时资产记录，不立即改变场景文件格式。
- 为运行时渲染资源缓存增加按 AssetId/revision 计数和退役队列。

**目标文件/模块**

`Runtime/Assets/Public`、`Assets/Private`、`RenderCore` 中需要的纯数据资源描述、`DSMRuntime` 的 AssetService 服务和项目加载适配。

**验收标准**

- 同一资产跨场景重载保持同一 AssetId；新 revision 可以与旧 GPU revision 同时存活到帧退役。
- 组件之外单独测试/诊断加载、失败、重导入、Pin 泄漏和关闭顺序；正常关帧后 Pin 计数归零。
- PBR 头模型、材质和纹理画面与基线一致，旧内嵌场景仍可读。

**风险**

64 位身份如果由路径哈希生成会产生迁移和碰撞问题。必须由持久注册表分配；若未来要求全局去重或 128 位身份，保留 AssetId 不透明语义并另升契约版本。

**回滚与旧路径**

AssetService 先并行存在，旧 Render/Scene 继续持有原资源对象。只有所有调用者迁完后才从组件中移除 `shared_ptr`。

### M3：`World`、`ComponentTypeRegistry` 和外部组件存储

**改动范围**

- 在 `DSMScene/Private` 实现 World、Entity 槽位映射、generation、场景元数据、内建强类型操作和按类型 revision。
- 实现 Runtime `ComponentTypeRegistry`：Register/Find/Enumerate、稳定 key 到进程内 ComponentTypeId、metadata 深拷贝、重复 key/schema/尺寸/对齐冲突、provider token、注册期验证钩子和 unavailable 状态。
- 实现内建 `ComponentDesc<T>` 与类型擦除操作生成，内建 Transform、Camera、Light、MeshRenderer、ScriptComponent 只定义一次。
- 实现 `ExternalComponentStore` 的连续字节列、按 alignment 分配、Entity 稀疏/稠密映射、默认/复制/reset、销毁清理和内建/外部混合查询计划。
- 将 M1 生成的 `ProjectComponent` 加入验证模块注册，提供 `AddComponent<T>`、`WithComponent<T>`、系统 ForEach 和本地非虚成员方法调用；generator 只生成字段和描述，不生成 Wrapper/Impl 类。
- `MeshRenderer` 存 AssetId；`ScriptComponent` 只存类型、handle 和状态；全部去掉 `IComponent`、虚基类、`weak_ptr<GameObjectImpl>` 和逐属性外部包装。
- 实现通用复制、重置和属性枚举；Transform 传播、Bounds 和层级 enabled 作为系统计算，不在组件 getter 中递归查询。

**目标文件/模块**

`Runtime/Scene/Private/{World,ComponentTypeRegistry,ExternalComponentStore,Query,Metadata}`、`Scene/Public` 的内建纯数据声明、Contracts 的 C ABI 实现、`Engine/Validation` 的生成 `ProjectComponent`；旧 `ComponentRegistry.cpp`、各 `*Impl.*` 和 Wrapper `.cpp` 暂不删除。

**验收标准**

- `RegisterBuiltinComponents` 是唯一内建组件清单；全仓无 `kComponentOperations` 固定内建数组和重复 BuiltIn ID 数组。
- `ProjectComponent` 的声明只写一份 `.dsmcomponent`，方法只写在项目 C++ 类型中；不手写 Wrapper、Impl、`ComponentDesc`、属性表、Serializer 分支或 Editor Drawer，不改 GameObject、SceneManager、Render。
- Registry 在 Register 返回前深拷贝所有字符串、属性、默认值和嵌套描述；故意在 Register 后覆盖源 buffer，Runtime 的 Find、默认添加、复制和序列化结果不变。
- 字段默认值、只读、范围、enum、数组、嵌套、`transient`、重复 stable key、schemaVersion/size/alignment/fingerprint 冲突和未注册类型都返回确定结果；错误注册不污染 Registry。
- `ProjectComponent` 增加或修改非虚成员方法时，生成字段表、`sizeof/alignof/offsetof`、默认字节和 schema fingerprint 不变化；任何数据成员变化会由生成 `.gen.cpp` 静态断言或 fingerprint 检查暴露。
- 内建/外部混合查询只解析一次类型和选择一次驱动列；循环内不执行字符串、RTTI 或 Registry 查找。外部列和 Entity 映射在大量增删后无泄漏和悬空行。
- 连续创建/销毁超过槽位复用周期后旧 Entity 全部失效；generation 上界退役行为有明确诊断。
- WithComponent 返回后不存在长期组件指针；复制包含 ScriptComponent 时旧 ScriptInstanceHandle 不进入新 World。

**风险**

EnTT 的实体版本位数不应直接充当外部 32 位 generation。World 必须保留自己的实体记录代际映射。外部组件不能为了动态注册退化为每实体 `unordered_map<string, any>`；Description/fingerprint 校验不足会让相同 key 的错误布局读取旧字节；默认字节若引用 DLL 静态内存，模块卸载后会悬空。

**回滚与旧路径**

新 World、Registry 和 ExternalComponentStore 只由内部验证入口驱动，默认 Runtime 仍走 SceneImpl。若外部存储未达到查询/生命周期验收，只停用外部路径不影响内建组件迁移；已注册描述与组件只存在于验证进程，不写用户场景，完成评审后可移除风险实现。

### M4：CommandBuffer、SystemScheduler、SceneManager 与 RuntimeContext

**改动范围**

- 实现命令 POD、批次校验、DeferredEntity、FIFO 应用、逐阶段提交、结果表和诊断。
- 实现 UpdatePhase、FrameInfo、固定累加器、确定性系统调度和生命周期系统排序。
- 实现 SceneHandle 槽位/generation、World 角色、场景复制和销毁队列。
- 建立 RuntimeContext，先接入平台/输入/日志/场景/调度服务；旧的 `DSMEngine` 循环仍为默认路径。

**目标文件/模块**

`DSMScene` 的 SceneManager/命令适配、`DSMRuntime` 的 Scheduler/RuntimeContext、`DSMContracts` 的命令与帧事实、Host 的诊断入口。

**验收标准**

- 用内部验证场景确认阶段顺序、FixedUpdate 0/N 次、每次边界提交、DeferredEntity 解析和过期引用无操作。
- 同输入和同注册顺序得到相同系统顺序、命令结果和 FrameInfo。
- 调度循环、未知锚点和非法访问声明在启动时报告，不留下半注册系统。
- 关闭 RuntimeContext 时服务按反向依赖安全销毁，无全局 Scene 依赖。

**风险**

命令可见性若按系统而不是阶段提交，会重新引入指针失效和顺序不确定性。保持阶段边界，不用“立即执行”便利函数绕过。

**回滚与旧路径**

RuntimeContext 通过显式启用的验证运行器使用，不改变 Host 默认循环。旧 `UpdateActiveScene` 仍供旧路径使用。

### M5：ScriptRuntime、模块所有权与卸载协议

**改动范围**

- 实现 ScriptTypeId、ScriptInstanceHandle、注册 token、行为实例工厂和生命周期状态机。
- 实现启动/卸载时的模块退役：停止新绑定、对现有实例 OnDisable/OnDestroy、等待命令清空后注销类型。
- 把外部组件 provider、系统、脚本类型和生成注册函数统一绑定到模块加载 token。正常卸载若有存活外部组件、未注销系统或脚本实例，拒绝卸载并给出持有者；显式 `DetachProvider` 只注销代码回调并保留 Runtime 深拷贝的组件数据和描述。
- 实现重载握手：相同 stable key/schema/fingerprint 重新挂接原类型并恢复项目 SDK 绑定；不匹配时保持原数据只读/可序列化并等待 Project migration。
- 在 SDK 提供所有权位于项目模块的 C 适配器和可选 C++ `NativeScript` 头文件包装。
- 把 PBR DLSS 验证脚本迁到新适配器；旧 NativeScriptComponentImpl 继续服务旧路径。

**目标文件/模块**

`DSMRuntime/Private/Script`、Runtime 模块会话与 Hooks、`DSMScene` 的 ScriptComponent/ComponentTypeRegistry provider 状态、`Contracts` 脚本/callback 表、`Projects/PBR/Source/PbrDlssValidationScripts.cpp`、SDK 样例。

**验收标准**

- OnCreate/OnEnable/OnStart 顺序、禁用重启用、父级禁用、组件删除、实体销毁和世界销毁均只调用一次对应回调。
- OnDisable 在 OnDestroy 前，OnDestroy 在 generation 失效前；回调中排入的结构命令只在下一批应用。
- 卸载带活动脚本实例的项目 DLL 会被拒绝并给出类型、实例数和阶段；正常 shutdown 后实例清零且 DLL 可释放。
- 有存活 `ProjectComponent` 的模块默认拒绝卸载并报告 stable key、实例数和 World；显式 detach 后数据、描述、Editor 属性和 JSON 保存仍可用，但 `Add/WithComponent<T>` 与成员方法绑定报告 provider unavailable。
- 同一 schema reload 后原数据可用 `HealthComponent&` 访问并调用本地方法；只改方法不改 schema 可以重连；改字段版本、尺寸、对齐或 fingerprint 被拒绝，旧字节不被新解释。
- 脚本回调跨 DLL 的数据只有 void*、POD、句柄、函数表和服务表。

**风险**

让 World 直接调用脚本回调会把业务代码放进事务性 Apply。必须先预检待销毁对象，再由 ScriptRuntime 在固定安全点调用，最后擦除存储。组件 provider 卸载若调用项目析构或方法才能清理，会破坏 POD 解耦；V1 普通外部数据不做该调用，只按描述复制/销毁字节，模块绑定钩子类型必须走更严格的引用检查。detach 是显式危险状态，不能由异常路径静默进入。

**回滚与旧路径**

新脚本系统和 provider 生命周期只在验证运行器启用。旧脚本记录保留；切换前不删除旧工厂或 NativeScriptComponent，也不把验证 detach 变成产品默认卸载策略。

### M6：切换 Runtime 到显式 World 并移除全局活动场景

**改动范围**

- 让 Runtime Host 默认运行 RuntimeContext 和新 SceneManager；内置更新、PIE 以外的游戏流程和项目系统迁到 Scheduler。
- 把旧 `Scene`/`GameObject` 门面暂时改成新 World 的适配器，供尚未迁移的 Render、Project、Editor 继续编译，但不再让它们获得内部指针。
- 删除 `UpdateActiveScene`、`DispatchActiveSceneGui` 和 g_ActiveScene 在 Runtime 循环中的使用，改用显式 World handle。
- 迁移 PBR 项目和插件系统到 RuntimeApi 注册；停止为新增调用者导出旧 C++ Runtime 函数。

**目标文件/模块**

`EngineRuntime/Private/DSMEngine.cpp`、`DSMRuntime` 帧驱动、`Scene/Private/SceneFacade.cpp`、PBRModule 和 Runtime 插件加载流程。

**验收标准**

- 默认 Runtime 不发 `SetActiveScene`，帧循环只遍历 RuntimeContext 指定的世界。
- PBR 的 Forward/Deferred、项目模块加载、插件系统和脚本行为与 M0 基线一致。
- 场景卸载时先完成脚本销毁和命令排空，再释放 World；不存在从 renderer 或 Project 持有的裸 World 引用。
- 仍使用适配器的调用点被列为迁移清单，不能新增调用者。

**风险**

用旧全局函数包装新 SceneManager 会再次把“当前场景”变成隐式依赖。适配器只允许服务固定几个待迁移模块，并在 M7 到 M9 逐个删除。

**回滚与旧路径**

切换前保留一段仅由启动参数选择的验证期；生产路径验收通过后立即把新路径设为默认。尚未迁移的 Render/Project/Editor 仍调用无参数的 `GetActiveScene` 时，SceneManager 可以向一个只读过渡句柄提供值，但只有 SceneManager 能更新它，其他模块不能调用 `SetActiveScene`。这个兼容镜像随最后一个调用者在 M7 到 M9 迁移而删除，M10 不留下全局活动场景。旧 SceneImpl 同样在 M10 一次删除，不恢复长期双栈。

### M7：RenderExtractionSystem 与纯 RenderWorld 渲染

**改动范围**

- 在 `DSMRenderCore` 定义 RenderWorld、RenderMeshInstance、RenderLight、RenderCamera、视图参数和批次序号。
- 在 `DSMRuntime` 实现 Transform 传播、可见性、RenderExtractionSystem 和帧槽冻结；抽取器是唯一包含 Scene 与 Render 两侧知识的运行时组件。
- 让 DSMRender 接收 RenderWorldView，移除 RenderResource 对 Scene、GameObject 键和活动场景的访问。
- 资源缓存改为 AssetId/revision 和 GPU 退役句柄；Pass 接口尽量不变，只替换数据来源。

**目标文件/模块**

`RenderCore/Public/RenderWorld.h`、`Runtime/EngineRuntime/Private/RenderExtraction`、`Render/Private/Renderer/CommonPass/RenderResource.*`、Forward/Deferred 管线及实际读取快照的 Pass。

**验收标准**

- `rg` 和 CMake 依赖均确认 `DSMRender` 不包含 `Scene.h`、EnTT 或 GameObject；渲染器不调用 SceneApi。
- RenderWorld 使用连续数组，提取阶段对同一组件 store 只遍历一次；Mesh/Light 不通过逐对象 GameObject Wrapper 取值。
- GPU 仍使用旧帧时，新帧重导入资产不会覆盖旧 revision。
- Forward、Deferred、TAA、DLSS、Ray Tracing 和 Gaussian Splatting 的代表场景与基线截图/人工检查无回归。

**风险**

TAA、运动向量和阴影历史依赖稳定对象身份；键必须同时包含 Scene generation 和 Entity generation，不能只使用 EnTT 整数。RenderWorld 不能保留组件地址。

**回滚与旧路径**

旧 snapshot 适配器只保留一个验证期，通过显式开关比较新旧提取结果和截图。验收后删除旧路径；回滚优先关闭新提取器而不是让渲染器同时保留两套长期分支。

### M8：Project 通用序列化、World 复制和场景格式 v2

**改动范围**

- Project 从 ComponentDesc 的属性元数据生成默认编码，保留组件稳定字符串键和旧键迁移表。
- Project 同时通过 Runtime 深拷贝的 `ComponentTypeDescV1`/`PropertyDescV1` 和 Visitor 编码外部 POD 组件，不链接项目生成的 Visit 函数，也不读取组件方法。JSON 写入 stable key、schemaVersion 和非 transient 字段。
- 实现 `transient` 规则：场景读取、World clone 和 PIE 克隆后恢复默认字节，普通字段按值复制；Undo 若涉及 transient 字段使用独立运行时规则并明确不参与保存。
- 维护未注册外部组件的原始 JSON，按 key/schema 匹配后导入；对版本或布局不匹配的组件走显式 migration，失败不丢原始字段。引入 schema registry/codec 接口，让项目只注册必要的旧版本迁移规则。
- 用 World 通用 clone 替换 `CopyScene`/`CopyRegisteredComponents`；保留稳定父子顺序并重置脚本实例。
- 增加 v2 场景读取/写入：组件和 MeshRenderer 引用 AssetId；v1 内嵌资源通过 AssetService 导入。
- 默认先读取新格式，v2 写入仅在副本或显式开关验证；确认后切默认写入。

**目标文件/模块**

`DSMProject/Private/Serializer`、`ComponentSerializationRegistry.*`、`SceneRenderData.*` 的旧用途、各组件旧 serializer、PBR `.dsmscene` 读取路径。Project 单例不再拥有“当前 Scene”；场景由 SceneManager 持有，ProjectRuntime 只保存项目描述、路径和当前 Edit/Startup SceneHandle。

**验收标准**

- 对全部 PBR 场景执行 v1 读取、World clone、v2 输出、v2 回读，比较实体、祖先/兄弟顺序、组件值和 AssetId 引用。
- 验证 schema 自动生成的外部 `ProjectComponent` 不手写 Serializer：默认值、标量、向量、enum、数组、嵌套、范围元数据、transient 和只读字段均可往返；JSON 不包含方法名、函数地址、module token、进程内 TypeId、revision 或 fingerprint。
- 同一 JSON 在 schema 一致时得到字节一致的普通字段；transient 始终为默认值。未知 key 保留原文，schemaVersion/尺寸/布局不匹配时拒绝直接加载并调用明确 migration，不把新描述套在旧字节上。
- 不序列化 ScriptInstanceHandle、世界矩阵、revision、指针、GPU 句柄或组件实例 ID。
- 新增内建组件不修改 Project 固定数组；缺少专用旧格式迁移器的组件自动使用通用属性编码。
- 迁移失败不覆盖原场景；v1 原始文件和生成副本可区分。

**风险**

从内嵌网格转为 AssetId 会改变存档所有权和迁移成本。旧 MeshRenderer JSON 的 meshKey、材质去重和局部 bounds 兼容逻辑必须保留为导入器，不可在新写入路径继续复制运行时对象。通用属性 JSON 无法自动理解字段语义变化，例如秒改毫秒或父级引用改 AssetId，必须用显式版本 migration；不能用 fingerprint 匹配代替迁移。嵌套数组的写入顺序和数值精度也要固定，避免无意义二进制或文本 churn。

**回滚与旧路径**

v1 读取器在功能兼容期内长期保留，这是数据兼容而非旧运行时。旧固定 serializer 和 `CopyScene` 在 v2 默认写入审核通过后删除；代码回滚不得自动把 v2 文件覆写成 v1。

### M9：Editor 事务、Undo、PIE 与 ImGui ABI 收口

**改动范围**

- Editor 只依赖 Contracts 和 DSMImGui，不再链接 `DSMEngineRuntime.lib` 或包含 Runtime/Scene 的兄弟模块 Public 头。
- 实现 Editor 事务对象、命令批、属性 Undo 和结构操作 Undo；绘制器通过 SceneApi/属性元数据工作。
- Editor 从 Runtime `PropertyDescV1`/Visitor 自动生成外部组件 Inspector，不包含生成的组件头、不调用成员函数、不依赖 Project Module 代码。按 stableKey 注册的 Editor 插件可提供特殊控件，但只通过属性值和 C ABI 读写。
- Undo/Redo 记录 ComponentTypeId/稳定字段路径、前值和后值或结构化命令，不保存组件地址。外部组件被删除、Entity generation 变化或 schema unavailable 时拒绝应用过期 Undo 并诊断。
- 把 `EditorBeginPlay/EditorEndPlay` 的全局场景交换改为 Edit/Play 两个独立 SceneHandle；视口按世界和相机实体请求渲染。
- 把 `IRuntimeOverlay` C++ 虚接口改成版本化 C 回调表。DSMImGui 只实现 D3D12 overlay；EditorHost 取得该表后通过 RuntimeApi 注册，DSMImGui 不链接 Runtime，也不知道 Scene。

**目标文件/模块**

`Editor/Private/**`、`EngineRuntime/Private/EditorRuntimeApi.*`、`Render/Public/RuntimeOverlay.h`、`Editor/ImGui/Public/DSMImGui.h`、`Contracts` 的 overlay 服务、EditorHost 启动接线。

**验收标准**

- `dumpbin /dependents DSMEditor.dll` 不含 `DSMEngineRuntime.dll`；Editor 源文件不包含 Scene/World/EnTT 私有头。
- Play 后修改或销毁 Play World 不影响 Edit World；Stop 后编辑层级、选择、Undo 和保存内容不变。
- 验证 ProjectComponent 不手写 Inspector/Drawer：基本类型、enum、范围、只读、嵌套、数组、transient/editorVisible 自动显示并按描述提交事务；特殊 Editor 插件只按 stableKey 扩展控件，Editor DLL 不导入组件类型或成员函数。
- Undo/Redo 对普通外部字段生效；删除后重加、模块 detach、schema 变化和旧 Entity 上的过期 Undo 安全失败，不把旧字节写到新类型。clone/PIE 后 transient 字段为默认值。
- 各类连续编辑合并为一条 Undo，结构增删和父子修改可撤销，撤销不依赖已失效组件地址。
- 无脚本的 Runtime Host 不加载 ImGui；有 Editor 时 overlay 跨 DLL 只传 POD 和同步回调。

**风险**

Undo 若保存完整 World 快照会造成大场景内存和引用爆炸。默认保存结构化逆命令及必要属性值，只有用户显式“整场景替换”操作才保存完整序列化副本。自动 Inspector 只能处理描述器能表达的类型；复杂资产选择、曲线、脚本行为等必须由按 stableKey 注册的 Editor 扩展和专用值结构表达，不能在 Editor 中 `reinterpret_cast<ProjectType*>`。

**回滚与旧路径**

在 EditorHost 中使用显式启动开关迁移 UI 后，旧 EditorRuntimeApi 只保留一个验证周期。确认 PIE/Undo/视口后删除全局 PIE 交换、材质裸指针桥和所有直接 Scene 修改。

### M10：删除旧模型、完成 SDK/导出收口与性能复盘

**改动范围**

- 删除 `SceneImpl`、`GameObjectImpl`、`IComponent`、组件 `*Impl`、公共组件 Wrapper 的转发 `.cpp`、`ComponentOperations` 固定内建数组、`kSerializers` 固定数组和重复 BuiltIn ID 清单。
- 删除 `g_ActiveScene`、旧 `Scene::Update`/`UpdateActiveScene`、旧 scene registry 引用计数、Render snapshot 和 EditorRuntimeApi。
- 项目模块和 SDK 样例只消费 `DSMRuntimeApiV1`/`DSMSceneApiV1`；CMake 移除项目模块对 Runtime 导入库的链接。若需破坏性升级项目模块 ABI，在同一次迁移中提升主版本并更新 manifest、Host 和 Schema。
- 完成生成链路产品化：`dsm_component_gen`、`dsm_add_component_schema`、生成绑定和 SDK 模板进入项目模板/样例；验证项目提供一个真实生成的 `ProjectComponent`，证明系统、脚本、Project、Editor 和卸载体都复用同一描述，而无组件专用 Wrapper/Impl/Serializer/Drawer。不得仅为测试给当前 PBR 产品玩法强加无业务用途的组件。
- 最终导出只包含 Contracts 的版本化 C 表，不包含生成器运行库、项目类型、生成 Visit 函数、成员方法、模板实例或项目函数指针。
- 更新导出的符号白名单和依赖检查；C++ 符号只保留 Host 同构建内部确有必要的入口，不再作为项目 SDK。
- 运行性能 A/B、完整构建和运行验证，更新架构与操作文档。

**目标文件/模块**

`Runtime/Scene`、`Runtime/Project`、`Runtime/Render`、`Runtime/EngineRuntime`、`Editor`、`Contracts`、`BuildSystem`、`Engine/Tools/DSMTools/`（`stage-sdk`、manifest 和模块图校验）、`Engine/Tools/dsm/`（CLI、verify gate 与 Python unittest）、架构文档和 `TechDebtTracker.md`。

**验收标准**

- 全仓搜索无旧 Wrapper/Impl、固定内建数组、活动场景全局和 Render 对 Scene 的依赖。
- 新项目组件案例只增加一份 `.dsmcomponent`、包含生成字段宏并手写本地方法的 C++ 类型、生成注册调用、系统/脚本中的业务代码，以及确有必要时的 schema migration/Editor 插件；不增加 Wrapper、Impl、手写操作表、默认复制、Serializer 分支或基础 Inspector。
- `DSMEngineRuntime.dll`、`DSMEditor.dll`、`DSMImGui.dll`、项目模块和插件导出满足各自白名单；内部模块仍只进入 Runtime DLL。
- 典型场景的组件访问、命令提交、场景复制、提取和 300 帧帧时间与 M0 基线比较无未解释退化；内存计数不随场景切换增长。
- Debug/Release、Capture、SDK 样例、项目 check/build/validate 和人工渲染检查全部完成并记录。

**风险**

一次删除所有旧类型会暴露遗漏调用者。使用编译失败和导出检查作为穷尽清单，按 Consumer 迁移完成顺序删除，不做兼容宏保留旧类。数据格式 v1 导入器和受版本控制的 schema migration 不属于运行时旧路径，继续保留。生成器旧的临时输出目录和未登记的模板旁路必须删除，不能一套手写 descriptor、一套生成 descriptor 长期并存。

**回滚与旧路径**

回滚点是 M9 完成后的稳定提交。若 M10 删除遇到遗漏，恢复被删文件会重新引入旧模型，因此此前必须用 M6 到 M9 的清单确认所有消费者已迁完；M10 不再增加行为变更。

## 构建、导出与 ABI 规则

### CMake 与物理闭包

- `DSMContracts` 只传播头文件和语言约束，不作为共享产品依赖；`DSMScene` 等仍是 Runtime 内部静态模块。
- `dsm_add_engine_module` 继续生成 `build/cmake/<preset>/generated/dsm_modules.json`；C++ `DSMTool validate-module-graph` 增加依赖角色和 `INTERFACE` 契约检查：Scene 禁止依赖 Assets/Render/Project，Render 禁止依赖 Scene，ImGui 禁止依赖 Scene，非静态产品禁止依赖任何 Runtime 静态模块。`python Engine\Tools\dsm.py verify-module-graph` 只负责取得 manifest、调用 Host 工具和传播退出码，不在 Python 重写模块规则。
- `DSMEngineRuntime.dll` 继续通过对象集合私有吸收全部 Runtime 模块；不建立第二个 Runtime 拆分 DLL。
- `DSMEditor.dll` 不再链接 Runtime 导入库，由 EditorHost 注入 RuntimeApi；`DSMImGui.dll` 只依赖 Contracts 和必要图形稳定契约。
- 项目模块的目标依赖改为 Contracts/header-only SDK 包装，不再传播 `DSMEngineRuntime` 导入库。`DSMEngineProjectSdk` 从“链接 Runtime 的接口目标”改名为纯头文件目标或退役，不能保留误导性链接。
- `DSMTool stage-sdk` 只复制 Contracts 和明确维护的 C++ inline 包装，不复制 Scene 私有/内部 Public 实现头；SDK 清单、SHA-256 和 `ImportLibs/` 规则由 `DSMTool self-test` 覆盖。`DSMTool validate-module-graph` 与生成的 `dsm_modules.json` 同步识别 INTERFACE 契约。扩展 SDK、模块图或 manifest 后运行 `python -m unittest discover -s Engine/Tools/dsm/tests -v` 与 `python Engine\Tools\dsm.py verify-sdk-sample --configuration Debug`，不增加 PowerShell 脚本。
- 顶层 CMake 增加 `DSM_BUILD_ARCHITECTURE_VALIDATION`，默认 `OFF`。关闭时不进入 `Engine/Validation/`，不生成验证 executable、fixture module 或验证 preset 目标；开启时验证目标也不得成为任何产品 target 的构建或链接依赖。验证构建不启用 CTest，不复制到 staging。核心验证仅通过专用 validation helper 在其选项开启时链接指定内部静态模块，不注册为产品模块，也不放宽普通产品目标的静态模块隔离规则。
- `dsm_component_gen` 是独立 C++ Host tool target，输出到 `build/cmake/<preset>/tools/<Config>/`，由正常项目构建按需生成，不链接 Runtime、Editor、D3D12 或 EnTT，也不进入项目部署 Manifest 或 SDK 运行库。原生构建可使用 `$<TARGET_FILE:dsm_component_gen>`；沿用当前 `DSM_BUILD_HOST_TOOLS`/Host tool 策略，增补显式原生生成器路径（建议 `DSM_COMPONENT_GEN=<native executable>`），交叉编译时缺少它或尝试构建目标架构生成器应在配置期失败。CMake helper 使用生成器可执行文件路径、schema 输入、生成协议版本和显式输出建立 custom command，不能把生成器目标作为 target 架构代码链接依赖。
- 生成 `.gen.cpp` 必须加入实际 Project Module 的 `target_sources`，生成 include 根必须传播到该模块且仅该模块；输出目录位于 `build/.../generated`，不写源树。多配置生成器对 Debug/Release 使用相同协议和文本输出，编译器相关尺寸/offset 仍在 target 编译单元计算。
- CMake 后置动作继续直接调用 `$<TARGET_FILE:DSMTool>` 或显式原生 `DSMTool`：Host 使用 `stage-runtime`，项目模块使用 `generate-runtime-manifest`，插件使用 `stage-plugin`。这些命令保持 C++ 强类型逻辑，不改成 Python staging，也不恢复 `.ps1` 实现。组件 schema 生成与 DSMTool staging 是两条独立的 CMake custom command/target 依赖，不能为了复用脚本把 Runtime 数据规则放进 Python。

### 导出符号

- Windows 使用固定 C 导出宏和显式白名单，继续关闭 `WINDOWS_EXPORT_ALL_SYMBOLS`；非 Windows 使用 default visibility 加版本化入口，不导出匿名命名空间或模板。
- C 入口参数只含版本、输出调用方缓冲区和不透明句柄；函数表内回调也必须使用约定的平台调用约定。
- C ABI 结构中的布尔是 `uint8_t`，枚举固定为 `int32_t`/`uint32_t`，保留字段必须清零并被实现忽略。
- 不跨 DLL 传 `std::string`、`std::vector`、`shared_ptr`、异常对象、`std::function`、`unique_ptr` 或 C++ 虚类。C++ 头文件包装只转换到这些 POD。
- ABI 次要版本只允许追加带 `structSize` 的字段和增加能力位；改变已有字段、命令语义或所有权必须增加主版本或新表。
- `PropertyDescV1`/`ComponentTypeDescV1` 中所有指针只在同步 Register 调用期间属于项目 DLL；Runtime 返回的注册表句柄指向 Runtime 自己拥有的深拷贝。生成 Visitor、成员方法、类型化模板和字段宏实现都属于 Project Module 内部代码。
- C++ Project Module 与 Engine 继续要求同工具链、同标准库和同运行库配置，因为 SDK 模板会在项目代码中实例化并按生成布局转换 `T&`。纯 C ABI 插件只使用 POD Property Schema、opaque component API 和属性 Visitor，不能取得 `HealthComponent*`，不能调用 C++ 成员方法或提交项目函数表。

### 错误与重入

- API 返回稳定整数结果码，并允许调用方取得 Host 已格式化的诊断文本。内部错误日志不包含跨 DLL 字符串所有权。
- 所有外部回调默认不得抛异常、不得永久保存临时指针、不得在查询期间直接结构修改。
- API 回调若在同一线程调用另一个 API，只允许只读查询、字段写入或向提供的 CommandBuffer 入队；显式 flush、场景销毁和 Runtime 关闭不可在回调内重入。
- 关闭阶段先拒绝新注册/新引用，再注销系统、销毁脚本、排空命令、释放 GPU Pin，最后销毁世界和服务。

## 验证 (Validation)

默认工作目录均为仓库根目录。构建和运行输出使用 `python Engine\Tools\dsm.py verify` 或重定向到 `.tmp/verification/scene-runtime/`，只记录退出码、摘要、日志路径和首个可操作错误。完整 stdout/stderr 与 `status.raw.json` 遵循当前 Python `verify` 协议：`status.raw.json` 记录实际命令、时间、实际进程退出码、产物和诊断摘要；退出码为 0 通过、1 验证失败、2 前置条件阻塞。Python 只编排和记录，不实现模块图、staging、schema 或 Runtime 数据逻辑。

### 架构验证体系（已确定）

当前仓库已经删除 `Engine/Tests`、CTest 和 `DSM_BUILD_VALIDATION`，因此本计划不恢复通用测试体系。新增 `Engine/Validation/` 作为独立、默认关闭的架构验证树，通过 `DSM_BUILD_ARCHITECTURE_VALIDATION=OFF` 控制，并只在显式 preset、架构迁移和指定 CI gate 中启用。它不链接为产品 target 的默认依赖，不进入 Runtime 闭包或 SDK staging，也不调用 `enable_testing()`。

验证分为三层：

| 层 | 目标与目录 | 运行方式 | 覆盖范围 |
| --- | --- | --- | --- |
| 核心验证 | `SceneRuntimeCoreValidation`，位于 `Engine/Validation/Core/` | 独立控制台直接链接被测 Runtime 内部静态模块，不加载 Runtime DLL，不使用 GPU | Entity generation、生成 `ProjectComponent`、ComponentTypeRegistry、外部连续列、混合查询、World 复制、CommandBuffer、Scheduler、脚本状态机、AssetHandle/Pin、Project 纯数据 Codec |
| 真实 Host 验证 | `Engine/Validation/HostFixture/` 中的测试项目和模块 | 由真实 `DSMEngineRuntime.dll`、`DSMEditor.dll` 在单独进程加载并执行命名验证模式 | 生成组件端到端方法调用、场景 v1/v2、RenderExtraction、provider 严格卸载/detach/reload、Editor PIE、Undo、真实 C ABI 调用 |
| ABI 验证 | `Engine/Validation/Abi/` 的纯 C 探针和独立 C++ 工程 | 编译 Contracts/内联包装，检查导出和依赖，再由 Host 加载最小项目模块 | 固定宽度布局、结构大小/版本、异常不越界、无 STL/EnTT/C++ 虚表导出、项目模块不链接 Runtime 导入库 |

验证目标不引入 GoogleTest、Catch2 或其他第三方测试框架。`Engine/Validation/Common/ValidationAssert.h` 只提供极短的失败定位、非零退出和汇总计数；每个 executable 针对明确不变量编写，失败时打印首个可操作断言和后续失败摘要。Python CLI 在 `Engine/Tools/dsm/verify.py` 增加白名单 `architecture-validation` gate，并可由独立 `dsm/architecture.py` 只编排以下进程：配置启用 `DSM_BUILD_ARCHITECTURE_VALIDATION` 的构建目录、构建验证目标、运行核心验证和真实 HostFixture、编译 ABI 探针、调用 `dumpbin /exports` 与 `/dependents`。它复用现有验证目录、退出码和 `status.raw.json` 协议，不生成模块图、不解析组件 schema、不做 staging，也不引入 PowerShell 包装。

核心验证必须覆盖：

- 销毁及槽位复用后旧 Entity 永久失效，generation 上界退役，不把 EnTT 版本位当外部身份。
- 一份 ComponentDesc 注册能完成增删、复制、重置和属性访问；新增验证组件不修改固定内建数组。
- 生成器对同一 `.dsmcomponent` 输出确定，修改 schema 或生成器会触发重新生成；生成文件被真实 Project Module 编译。验证类型手写非虚方法后字段表、size、alignment、offset 和 fingerprint 不变，修改任一数据字段则系统能检测不匹配。
- ExternalComponentStore 覆盖默认值、transient reset、对齐、数组/嵌套、大量增删、跨 World 复制和销毁清理；内建/外部、外部/外部混合查询结果与逐个 `Has/WithComponent` 一致。
- ComponentTypeRegistry 拒绝空/重复 stable key、越界或属性重叠错误、schemaVersion/size/alignment/fingerprint 不一致、未注册类型和不支持的非 POD 字段；错误失败后旧类型、默认字节和属性表不变。
- 命令 FIFO、DeferredEntity、过期引用、阶段内不可见、每个 FixedUpdate 后提交，以及回调不得直接结构修改。
- 脚本 OnCreate/OnEnable/OnStart/OnDisable/OnDestroy 顺序，OnDestroy 时 owner 仍存活，回调可排入下一批命令但不能重入当前提交。
- 回调返回后不保留组件地址，查询 revision 变化使旧快照失效。
- 项目 `WithComponent<ProjectComponent>` 回调内可读取默认值、写字段并调用 `ApplyDamage/Heal/IsAlive`；回调返回后 view、绑定缓存和脚本不能保留地址，结构提交后旧查询和指针失效。
- AssetId/revision 并存、Pin 泄漏检测、失败占位、GPU 在途 revision 不被覆盖和关闭时引用归零。

真实 Host 与 ABI 验证必须覆盖：

- 带活动脚本的项目 DLL 在被要求卸载时明确拒绝并报告类型和实例数；正常 shutdown 后实例清零并可释放 DLL。
- 带存活 ProjectComponent 的 Provider Module 默认卸载被拒绝；显式 detach 后组件字节、属性表、Editor 属性和 JSON 保存仍可读取，但类型化绑定和成员方法访问返回 provider unavailable。重新加载同一 schema 后原实例恢复强类型方法和字段访问；size/alignment/version/fingerprint 任一变化均拒绝误挂接。
- 场景 v1 导入、World clone、v2 保存/回读不丢层级、组件值、AssetId 和脚本类型，不写运行时 handle 或 revision。
- 生成 ProjectComponent 的 JSON 往返覆盖默认值、transient、范围、enum、数组和嵌套，不包含方法、函数指针、module token、进程内 TypeId 或 fingerprint；未知 key 原文保留，schema migration 显式执行。
- Editor 从 Edit World 克隆 Play World，Stop 后 Edit World、Undo 和保存内容不变化。
- Editor 自动 Inspector 和 Undo 只依赖 Runtime 描述器，不包含生成组件头或方法指针；普通字段可编辑/撤销，provider unavailable、schema 不匹配和旧 Entity 的过期 Undo 安全失败。
- 纯 C 调用者只包含 Contracts 即可编译，C++ 项目模块只通过显式查询得到的版本表调用；修改版本、缺少能力和错误回调均返回稳定错误码。
- `dumpbin /exports` 与 `/dependents` 证明没有 EnTT、STL、异常或 C++ 虚表越过 DLL，产品 Host 不加载验证模块。

验证程序是产品行为的可观测规格，不通过暴露 Test Friend、跳过业务层或直接改内存制造“通过”。确实需要观察内部状态的纯算法用例可以在核心层包含对应模块 Public/Private，但不得把这种访问传播到产品接口。验证失败修复实现或修正规格，不能删除断言后保留相同里程碑。

### 实施阶段的验证入口

文档阶段只执行 `git diff --check`、路径存在性和文档本章节完整性检查，不运行构建冒充实现验证。

实施阶段每个里程碑至少运行受影响目标的定向构建，随后按阶段扩大矩阵：

```powershell
cmake --preset engine
cmake --build build/cmake/engine --config Debug --target DSMEngineRuntime DSMEngineHost DSMEditorHost

cmake --preset pbr
cmake --build build/cmake/pbr --config Debug --target DSMEngineHost DSMEditorHost PBRModule PBRTools DSMEditor

python Engine\Tools\dsm.py check Projects\PBR\PBR.dsmproj
python Engine\Tools\dsm.py build Projects\PBR\PBR.dsmproj
python Engine\Tools\dsm.py validate Projects\PBR\PBR.dsmproj
```

每个影响核心数据、脚本、ABI、场景格式或 Editor PIE 的里程碑还要显式运行：

```powershell
python Engine\Tools\dsm.py verify --gate architecture-validation --configuration Debug --task scene-runtime
```
Host 验证继续覆盖项目模块、Runtime/Editor 生命周期：

```powershell
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json --validate-runtime
.\Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json
python Engine\Tools\dsm.py stage-sdk --configuration Debug
python Engine\Tools\dsm.py verify-sdk-sample --configuration Debug
```

最终收口运行：

- Engine Debug/Release。
- PBR Debug/Release。
- PBR Capture Debug/Release。
- `python Engine\Tools\dsm.py check/build/validate`。
- `python Engine\Tools\dsm.py verify-module-graph --project-file Projects\PBR\PBR.dsmproj`，其底层调用 `DSMTool validate-module-graph`。
- `python Engine\Tools\dsm.py stage-sdk`、`verify-sdk-sample`、`verify --gate architecture-validation`、Host Runtime/Editor 验证。
- `dumpbin /exports` 和 `dumpbin /dependents`：Runtime 不依赖 Editor/ImGui；Editor 不依赖 Runtime 导入库；项目模块只导出固定入口；ImGui 只导出白名单。
- 全仓依赖和残留符号搜索：EnTT 不出 Public/SDK，Render 不含 Scene，Scene 不含 Assets，`g_ActiveScene`/`UpdateActiveScene` 最终无命中。
- 若修改 C++ Host 工具，运行 `DSMTool self-test`；若修改 Python CLI 或验证编排，运行 `python -m unittest discover -s Engine/Tools/dsm/tests -v`。这两项属于工具自身回归，不替代 Runtime/Editor/ABI 验证。

### 行为与数据检查矩阵

| 范围 | 必查行为 | 执行层 |
| --- | --- | --- |
| Entity/Scene | 槽位复用不复活、generation 上界、跨场景引用失败、场景卸载后所有 handle 失效 | 核心验证 + 真实 Host 验证 |
| ComponentDesc | 一份登记生成增删复制属性；新内建组件不改其他固定数组；复制重置运行时字段 | 核心验证 + 编译残留搜索 |
| 项目组件生成 | `.dsmcomponent` 生成字段/描述/属性/默认值/注册；声明文件不含成员方法，手写方法不改变 layout/元数据 | 生成器确定性检查 + Project Module 编译 + 核心验证 |
| 外部组件存储 | 默认值、transient、对齐、复制、销毁、内建/外部混合查询、无热循环字符串/Registry 查找 | 核心验证 + Release 性能采样 |
| 组件元数据 | 深拷贝后源 buffer 可覆盖；重复 key、版本、尺寸、对齐、fingerprint、未注册类型和不支持 flags 被拒绝 | 核心 Registry/ABI 负路径 |
| 模块所有权 | 有存活组件默认拒绝卸载；detach 保留数据和描述；同 schema reload 恢复方法，异 schema 拒绝 | HostFixture Project Module + ABI 层 |
| 命令与调度 | FIFO、DeferredEntity、过期引用、阶段可见性、FixedUpdate 0/N 次、重入规则 | 核心验证 + Host 帧序列 |
| 脚本 | 生命周期顺序、销毁时 owner 仍存在、回调排命令、模块卸载拒绝和正常退役 | 核心状态机 + HostFixture DLL |
| 资产 | 同 ID 跨重载、revision 并存、失败占位、Pin 归零、旧内嵌资产导入 | 核心 AssetService + 真实 Host |
| Render | 提取内容与旧 snapshot 等价、无 Scene 指针、TAA/DLSS 历史稳定、四类管线功能 | Host RenderWorld 验证 + 截图 A/B、人工观察 |
| Project | v1 读取、clone 往返、v2 保存/读取、无运行时字段、失败不覆盖原文件 | 核心 Codec + HostFixture 场景 |
| Editor PIE | Edit/Play 隔离、Stop 不污染、Undo/Redo、连续编辑合并、无 Runtime 链接 | EditorHost 验证模式 + ABI 检查 + 人工 UI |
| ProjectComponent 端到端 | 零手写 Wrapper/Impl/Serializer/Drawer；生成绑定、方法、系统、脚本、JSON、Inspector、Undo 和卸载重载共用一份描述 | `SceneRuntimeCoreValidation` + HostFixture + EditorHost |
| ABI | 仅标准 C 编译、结构大小/版本、无 C++ 符号、旧/新版本拒绝路径、异常不越界 | ABI 层 + SDK 样例和 dumpbin |

### 性能基线

在同一机器、同一 Release 配置和同一场景记录：

- 空场景到 1,000/10,000 实体的创建、销毁和查询耗时。
- 每帧 Transform 传播、脚本字段访问、命令提交和 RenderExtraction CPU 时间中位数/p95。
- 外部组件单类型、外部/外部、内建/外部混合查询在 1,000/10,000 实体上的中位数/p95；确认类型查找在循环外、连续列无逐实体分配。纯内建路径相对 M0 不应因外部注册路径产生可见固定开销。
- PBR 代表场景的 CPU 帧时间和 GPU 帧时间。GPU 不应因本次重构产生系统性差异；若变化，先排查资源 revision/描述符缓存而不是归因于 ECS。
- 场景复制、v1 导入、v2 读取和保存耗时。
- 内建/外部组件存储字节、列容量、Entity 映射、Registry 元数据、脚本实例、AssetHandle Pin 和 GPU 资源 retired frame 计数。

新的数据路径应减少每对象重复作用域解析和父链遍历。允许固定成本的小幅波动；任何超过预先记录的噪声范围或内存持续增长的退化都要定位原因后才能进入下一里程碑。

## 待确认问题与推荐默认

V1 已确定支持代码生成驱动的纯 POD 项目外部组件，并允许在其 C++ 类型内定义只操作自身数据的非虚成员方法。成员方法不进入 schema 或被 Runtime 调用；复杂析构、托管对象和对象式生命周期继续属于 `ScriptRuntime`。该能力不再作为待确认项。

| 编号 | 待确认问题 | 影响 | 推荐默认 |
| --- | --- | --- | --- |
| D1 | AssetId 的身份来源是什么？ | 影响存档稳定性、去重和迁移 | 资产注册表分配的 64 位持久 GUID；内容哈希只做完整性/去重，路径不参与身份 |
| D2 | 系统命令是否允许在一个阶段内对后续系统立即可见？ | 决定组件地址寿命和调度确定性 | 不立即可见，只在阶段边界和每次 FixedUpdate 后提交 |
| D3 | 是否在 V1 并行执行独立系统？ | 显著增加调度、World 锁和回调线程约束 | 不并行；先形成访问声明和顺序验证，另立计划做 Job Graph |
| D4 | SDK 能否进行一次源码与二进制不兼容升级？ | 是彻底去除 C++ 跨 DLL 符号和不链接 Runtime 的前提 | 接受一次主版本迁移；项目模块重新编译，旧模块被 manifest/ABI 检查明确拒绝 |
| D5 | OnDestroy 是否允许访问仍存活的 owner？ | 影响销毁预检与命令事务 | 允许只读/字段访问和排新命令；结构擦除在 OnDisable/OnDestroy 之后 |
| D6 | 旧 v1 场景是否要求永久可读？ | 决定内嵌资产导入器是否长期保留 | 保留 v1 读取导入器；新保存默认 v2，不自动覆盖原文件 |

架构验证体系和项目纯 POD 外部组件能力均已从待确认项移入设计、验证与 M0/M1/M3 等里程碑；上述 D1 到 D6 是剩余选择。

## 进展 (Progress)

- 2026-12-26：完成仓库规则、Active 计划、架构文档、Scene/Runtime/Render/Project/Editor 调用链和构建边界核对。
- 2026-12-26：完成目标类型、模块依赖、命令与指针寿命、脚本销毁、资源句柄、RenderWorld、Editor PIE 和 ABI 方案。
- 2026-12-26：完成独立计划审查；未修改实现代码，未创建 ExecPlan 之外的文档，未提交或推送。
- 2026-12-26：用户批准独立架构验证方案；已把默认关闭的 `Engine/Validation/`、三层验证、M0 验收和统一 Python `verify` 入口写入计划，并从待确认项移除。
- 2026-12-26：按新增需求把外部组件改为 V1 正式能力，加入受限 schema、`dsm_component_gen`、ComponentTypeRegistry、类型擦除连续列、本地非虚方法、统一属性 Visitor、Editor/Project 复用及模块 detach/reload 语义。
- 2026-12-26：按当前工具链重构更新计划：CMake 构建图和 post-build 直接调用 C++ `DSMTool`，Python `Engine\Tools\dsm.py` 负责 CLI/验证编排与日志；移除旧 PowerShell 脚本引用，并把架构验证入口改为 Python `verify` gate。
- 下一步：等待 D1 到 D6 的其余用户决定并批准计划。批准前保持 `draft`。

## 意外与发现 (Surprises & Discoveries)

- 公共 `GameObject` 已经不是每组件一套显式方法，真正剩余样板集中在“公共句柄类 -> 私有虚基类 Impl -> 手写操作/复制/属性转发”。因此重构不应退回到按组件生成公共 Wrapper，而应让数据本身成为存储和访问中心。
- 当前 `NativeScript` 对象直接由组件拥有，项目 DLL 注册的是跨 DLL `std::function<unique_ptr<...>>`。仅把字段移到 ScriptRuntime 而不改变创建和销毁回调 ABI，仍无法安全解决 DLL 卸载。
- `Scene` 的析构引用计数解决了退出顺序，但也使句柄不平凡且仍依赖中心注册表。目标中由 SceneManager 明确拥有 World、句柄只做代际验证更符合多 Editor/PIE 世界模型。
- 旧 Render snapshot 虽然已经批量提取网格/灯光，但 RenderResource 仍直接调用 `GetActiveScene()`，并用 GameObject 和 shared_ptr 作为资源键。必须有独立的 RenderWorld 帧所有权，不能只把 `SceneRenderSnapshot` 改名。
- 场景 v1 JSON 可以把完整 Mesh/Material 嵌在 MeshRenderer 中。AssetId 改造不仅是组件字段替换，还需要可回滚的内嵌资产导入和 v2 格式迁移。
- 仓库当前没有 `Engine/Tests`，且前一份已完成计划明确移除了测试和 `DSM_BUILD_VALIDATION`。任何验证设计都必须显式遵守这一决定，不能假设测试基础设施存在。
- Active 的 RenderGraph、RenderAndContentPipeline 和 RasterStreamline 计划会影响渲染文件。M7 只能替换数据入口并保持 Pass/RenderGraph 契约，实施顺序要与这些计划收敛后再改共享文件。

## 决策记录 (Decision Log)

- 决策：保留 EnTT 作为 Runtime 私有存储，不公开 registry、view、entity 或组件类型。
- 决策：GameObject 是无所有权 POD；World 由 SceneManager 拥有，旧句柄通过 generation 失败。
- 决策：新增内建组件只登记一次 ComponentDesc；属性元数据可声明，但不再建立 Wrapper/Impl 双类型或手写操作函数。
- 决策：结构修改统一进入 CommandBuffer，阶段边界可见；字段修改在同步 WithComponent 作用域立即生效。
- 决策：脚本行为对象归 ScriptRuntime 所有，项目模块通过模块拥有的 C 回调创建和销毁；World 不直接调用脚本业务代码。
- 决策：RenderWorld 放在 RenderCore，RenderExtractionSystem 放在 Runtime；DSMRender 不依赖 DSMScene。
- 决策：AssetId 是稳定身份，AssetHandle 是会话/revision 租约；组件只保存 AssetId。
- 决策：Editor 只经版本化 Runtime/Scene API 修改世界，UndoStack 由 Editor 拥有，PIE 使用独立 World。
- 决策：增加默认关闭、不进入产品与 staging 的 `Engine/Validation/`，用核心验证、真实 Host 验证、ABI 验证三层覆盖重构；不恢复 `Engine/Tests`、CTest、`DSM_BUILD_VALIDATION` 或第三方测试框架。
- 决策：V1 支持代码生成驱动的纯 POD 外部组件。组件 C++ 类型可包含不访问 World、不改变数据布局的非虚成员方法；方法留在 Project Module，不进入 schema、Registry、Editor 或 Serializer。
- 决策：外部组件元数据由 Runtime 深拷贝，数据由 Runtime 的类型擦除连续列拥有；默认严格卸载，显式 detach 后可无代码保留数据，同 schema reload 才恢复类型化方法访问。
- 决策：工具与验证遵循当前 CMake、C++ `DSMTool`、Python 标准库 CLI 三层分工。组件生成和验证强类型规则留在 C++/CMake，Python 只编排进程、退出码和日志；不重新引入 PowerShell 实现或包装脚本。
- 建议但待用户批准：DSMContracts 是纯头文件接口模块，项目模块不再链接 Runtime 导入库；第一版不并行执行系统。

## 计划审查记录

本记录以独立严格审查身份检查计划本身，不以“已写很多内容”为通过依据。

### 逐项结论

1. **成员方法与数据边界：通过。** `HealthComponent::ApplyDamage` 等非虚方法只操作自身数据，编译在 Project Module，不写入 descriptor、fingerprint、默认字节或 schema。Runtime 只在项目回调存活期间把连续列地址转成 `T&`，回调外由类型系统禁止方法调用。若实现把方法地址放入 Registry、让方法显式接收 World、或在生成 `.gen.cpp` 中要求解析方法体，这一结论就不成立。计划中的 `is_standard_layout`、平凡复制/析构和生成布局静态断言是必做门槛。
2. **代码生成边界：通过，但必须坚持受限 DSL。** 生成器读取 `.dsmcomponent`，不是 C++ AST；字段、默认值、属性表和注册代码由 host 工具生成，实际 `sizeof/alignof/offsetof` 和默认字节在 target 编译的 `.gen.cpp` 中计算。输出加入真实 Project Module，具有显式依赖和 GENERATED 标记，生成器为 host tool。若把 `VisitProperties` 指针长期交给 Runtime，或让 host 工具猜 target padding，模块卸载和交叉编译都会失效。计划已明确生成函数只在模块内使用，Runtime/Editor/Serializer 只读深拷贝描述。
3. **属性元数据所有权：通过。** Register 只在同步调用期间借用项目字符串、属性、枚举和默认值，返回前全部深拷贝；重复 key/schema/尺寸/对齐/fingerprint 冲突拒绝，旧描述不变。普通数据组件的逐实例生命周期钩子默认不安装，可选注册期验证在返回后丢弃；安装 module-bound 钩子的类型必须显式失去“卸载后独立使用”保证。该差异需要实现和验证类型系统都保留，不能把任意函数指针偷偷放进通用 descriptor。
4. **外部存储与性能：基本通过。** 内建继续走 EnTT 强类型视图，外部走 Runtime 连续字节列和 Entity 映射；类型 ID 和查询计划在循环外解析，内建/外部混合查询只做常数时间成员检查。若把外部数据存成每实体 `unordered_map<string, any>`，或在每个回调内查 Registry/typeid，就会失去数据优先和性能目标。验收必须记录外部单类型、外部/外部、内建/外部三类查询以及与纯内建路径的固定开销。
5. **Editor、Serializer、Undo 复用：通过。** `PropertyDescV1`/Visitor 是唯一跨模块属性协议，Project 和 Editor 不包含生成的组件头或成员方法，自动完成 JSON、基础 Inspector、字段 Undo、transient 和 PIE 复制。Editor 扩展按 stableKey 注册，不 `reinterpret_cast` 项目类型。通用系统只能自动处理受限类型；复杂资产选择、曲线和行为控件仍需显式 Editor 插件和版本化值结构，这不是遗漏。
6. **模块卸载与重载：语义完整但实现风险最高。** 默认在有存活 ProjectComponent、系统或脚本时拒绝卸载；显式 detach 后 Runtime 深拷贝的元数据和数据仍供 Editor/Serializer 使用，但成员方法和模板绑定不可用。同 schema reload 恢复调用，布局或版本不同必须迁移。实现时不能为“方便热重载”让存量的 `HealthComponent*` 或函数指针跨 `FreeLibrary` 生存，也不能在异常路径自动 detach。
7. **ABI 和跨平台：边界明确。** C++ Project Module 仍与 Engine 同工具链、同标准库和运行库，SDK 模板在项目翻译单元中转换生成的 POD 布局；这不是任意编译器稳定的 C++ ABI。纯 C 插件只能通过 Property Schema、Visitor 和 opaque API 操作组件，不能取得 `T*` 或调用成员方法。Runtime DLL 不导出生成器、生成 Visitor、模板实例、项目方法或项目对象。
8. **迁移、构建和验证：范围闭合。** 默认关闭的 `Engine/Validation/` 已覆盖生成确定性、零手写 Wrapper/Serializer/Drawer、默认值/transient、重复 key/schema 冲突、未注册类型、混合查询、JSON、detach/reload 和活动组件卸载拒绝。M0/M1/M3/M5/M8/M9/M10 分别落实规范、生成器、存储、生命周期、序列化、Editor 和删除旧路径。必须防止生成器变成通用 C++ 反射，或同时保留手写 descriptor 和生成 descriptor 两套长期路径。
9. **现有计划冲突：仍需实施排序。** M7 会改 RenderResource、RenderCore 数据契约和部分管线入口，与 Active RenderGraph/RenderAndContentPipeline/RasterStreamline 计划共享文件。实施前应先确认这些计划是否已收敛，先落 RenderWorld 纯数据边界，不重写 Pass 内部实现。
10. **工具链归属：已对齐当前实现。** CMake 负责生成命令、目标依赖和 post-build 调用；`DSMTool` 继续独占模块图、closure、SDK/plugin staging 和 runtime manifest；Python `dsm.py` 负责开发者命令和验证日志。计划中的 `architecture-validation` gate、`DSM_COMPONENT_GEN` 解析和 SDK 规则更新都在对应层实现，不把强类型逻辑下放到 Python 或 PowerShell。若 Python 开始解释模块依赖、SHA 清单或组件 schema，或 CMake 改成调用脚本再转调工具，就是边界倒退。

### 审查后的建议

- 批准前优先决定 D1 和 D4。它们决定资产持久身份以及能否彻底删除 C++ 跨 DLL 接口；外部组件和验证体系已经决定，不再等待授权。
- M0 必须建立真实同机性能与画面基线，不能只记录主观“流畅”。
- M1 先用一个 `ProjectComponent` schema 验证生成输出、target 端 `sizeof/offsetof`、生成注册代码和纯 C 描述 ABI，再让任何产品模块使用生成器。
- M3 实施时先让最小生成组件完成 Add/WithComponent/ForEach、本地方法、默认值、transient 和混合查询，确认零手写 Wrapper/Impl/Serializer/Drawer 后再批量迁移内建组件。
- M5 先做“有活动组件/脚本时拒绝卸载”的负路径，再实现显式 detach 和同 schema reload。
- M8 和 M9 必须直接复用同一个 Runtime `PropertyDescV1`，不能各自维护字段解释或调用生成 Visitor。
- 修改 `DSMTool` 的 SDK、模块图或 manifest 逻辑后先运行 `DSMTool self-test`；修改 Python CLI/verify gate 后运行 `Engine/Tools/dsm/tests` 的标准库 `unittest`，再由显式 `architecture-validation` gate 跑真实 CMake/C++ 验证。
- M7 先证明 RenderWorld 中不存在组件指针且 GPU 在途 revision 可保活，再接具体渲染功能。
- M10 是删除里程碑，不夹带新行为；这样如果出现回归，能区分迁移缺陷与清理遗漏。

审查结论：成员方法、属性元数据所有权、host 代码生成、外部连续存储、模块卸载、Editor/Serializer 复用、性能边界和同工具链 ABI 已形成一致方案。计划在补齐剩余资产身份、命令可见性、并行调度、SDK ABI 和兼容策略选择后可以进入实施，不需要改变总体架构方向。

## 结果与复盘 (Outcomes & Retrospective)

当前结果是形成一份可执行但尚未批准的中文 ExecPlan，并完成新一轮自审及工具链事实同步。独立验证体系和 `ProjectComponent` 能力已从待确认项转为既定决策和 M0/M1/M3 等交付物。计划中的命令、staging、模块图、SDK 和日志入口已对齐当前 CMake、C++ `DSMTool`、Python `dsm.py` 三层工具链，不再引用已删除的 PowerShell 脚本。没有实施数据层、生成器、ABI、渲染、Editor 或构建改动，也没有提交和推送。已识别的剩余风险集中在生成器与手写字段不同步、外部列和混合查询性能、显式 detach 后的误用、交叉编译时 Host 生成器路径配置、D4 的 SDK 主版本迁移、旧 v1 场景资产迁移，以及 M7 与现有渲染计划共享文件的协调。计划批准后按 M0 到 M10 推进，每个里程碑以可构建、可验证、可回滚为结束条件。

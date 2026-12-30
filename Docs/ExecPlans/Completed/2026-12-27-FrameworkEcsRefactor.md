# Framework 与 ECS 全量重构

状态：completed | 最后更新：2026-12-29
当前里程碑：第二阶段完成
下一步：无；仅保留未自动化的人工 UI/像素外观复核
阻塞与待确认：无
最近一次有效验证：Engine/RenderLab Debug 与 Release 构建通过；`dsm.py validate`、双 Host、Forward/Deferred smoke、`DSMTool self-test` 和 DSMFrameworkTests 均退出 0
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、本计划「2-A」「2-B」「验证」「结果与复盘」

## 摘要 (Summary)

本计划用单个运行时模块 `DSMFramework` 完全取代 `Engine/Source/Runtime/Scene` 和 CMake target `DSMScene`。模块内部按职责划分公共头：

```text
Framework/Public/Common    稳定句柄和纯数据组件，不依赖 EnTT
Framework/Public/Ecs       引擎内部 ECS 接口，允许依赖 EnTT
Framework/Public/Gameplay  项目与编辑器接口，不暴露 EnTT
```

重构分两步：

1. 删除旧 Scene，并从零实现 `DSMFramework` 和独立测试。此步骤不修改其他模块。
2. 迁移 Render、Project、EngineRuntime、Editor 和项目代码，恢复完整构建与运行验证。

本计划只描述目标行为，不表示已开始实施。

## 背景与共同前提 (Context)

当前 `Runtime/Scene` 把实体身份、组件代理、父子关系、脚本生命周期、序列化转换和渲染快照放在同一模块中。外部每次读取组件属性都会重新解析场景、对象、组件实例和类型擦除操作，无法直接形成 EnTT view；内部还存在与 registry 平行维护的 `GameObjectImpl`、`shared_ptr` 层级和对象表。

本次重构不修补这些结构。以下前提贯穿两个阶段：

- 每个 `World` 只有一个 `entt::registry` 作为组件和实体存储；EngineRuntime 可以同时拥有多个独立 World。
- 引擎高频逻辑直接使用 EnTT view，不实现第二套查询系统。
- `World` 是完整世界的唯一所有权和生命周期根。
- `GameObject` 是实体创作句柄，不是数据所有者。
- 项目可以使用面向对象的 Behaviour，但行为数据与组件数据只有一份权威来源。
- 旧 `Scene.h`、`GameObjectImpl`、`IComponent`、`ComponentOperations`、`ComponentHandle`、`NativeScript` 以及所有兼容入口全部删除。

“Scene”仍可作为内容概念出现在编辑器文案、项目文件和 `.dsmscene` 扩展名中；但完成本计划后不得存在 `DSM::Scene` C++ 类型、`SceneHandle`、`SceneImpl`、`DSMScene` target 或 `Runtime/Scene` 模块。

## 规约组织

每个步骤由两部分组成，二者都具有规范效力：

- **A 部分**：定义要实现的结构、接口、生命周期和行为，同时保持可读性。
- **B 部分**：定义执行范围、禁止项和验收方式，并通过 A 部分的约束编号引用具体要求。

B 只能收紧 A，不能放宽、替代或忽略 A。A、B 无法同时满足时，执行者必须停止并报告，不得自行选择解释。

---

## 第一阶段：删除 Scene，重新实现 Framework

### 1-A. 第一阶段架构与行为规格

本阶段只交付 `DSMFramework` 和独立测试。主工程暂时无法完整构建是预期状态，不得因此保留旧接口。

#### A1. 目标架构

```text
EngineRuntime
└─ World
   └─ WorldState
      ├─ ECS EcsState
      │  ├─ entt::registry
      │  ├─ Entity / Systems
      │  └─ Hierarchy / Transform 维护
      └─ GameplayState
         ├─ BehaviourRegistry
         ├─ BehaviourSystem
         └─ Behaviour 生命周期与 owner 计数
```

引擎系统通过 WorldHandle 主动构造 ECS 视图：

```text
EcsView ecs{world.GetHandle()}
→ ecs.Registry()
→ const entt::registry&
→ entt::view / each
```

Editor、默认项目和 Behaviour 使用项目侧接口：

```text
World / GameObject / Behaviour
```

`EcsView` 只是 ECS 访问视图，不拥有完整世界。EngineRuntime 只持有 World 所有权句柄（可有一个或多个独立 World），不再分别持有 ECS 视图和 Behaviour 服务。

约束编号：

| 编号 | 约束 |
|---|---|
| `ARCH-01` | 只建立一个真实 Engine module `DSMFramework`；不创建 `DSMFrameworkEcs`、`DSMFrameworkModel` 或额外 interface target。 |
| `ARCH-02` | Render、Project、EngineRuntime 等静态运行时模块依赖 `DSMFramework`；Editor 和项目模块只通过 `DSMEngineRuntime`/project SDK 使用公共头，不依赖静态模块 target。 |
| `ARCH-03` | `World` 是完整世界的唯一所有权根；`WorldState` 只包含一个 ECS 子状态和一个 Gameplay 子状态。 |
| `ARCH-04` | 原生访问只通过引擎模块显式构造的 `EcsView(WorldHandle)`；其公共 `Registry()` 返回 const registry，组件数据读写经 View/Each/Get，私有可变入口不得公开；`World.h` 不提及 `EcsView`。 |
| `ARCH-05` | 只有仅引擎可见的 `CreateWorld()` 能创建新世界；项目模块只能使用 EngineRuntime 提供的句柄。 |
| `ARCH-06` | Behaviour 类型表、工厂、实例计数和阶段状态按 World 隔离，不设进程级全局 Behaviour 注册表。 |
| `ARCH-07` | 每个 World 只有一个 registry；EngineRuntime 可同时持有多个独立 World。跨 World 引用使用 `WorldHandle + EntityId`，禁止混用不同 registry 的实体。 |
| `ARCH-08` | `EcsView` 提供直接转调 EnTT 的 View/Each/Has/TryGet/Get 便利函数，并保留只读 Registry 查询口；不得形成自建 Query 层。 |
| `ARCH-09` | 项目侧 World/GameObject 使用即时语义：创建对象和组件增删立即执行；BehaviourSystem 使用稳定调用列表，Destroy 立即失效并由私有队列在安全边界清理；`EcsView` 不提供公共可变 registry。 |

#### A2. 目录与构建边界

```text
Engine/Source/Runtime/Framework/
├─ CMakeLists.txt
├─ Public/
│  ├─ Common/
│  │  ├─ FrameworkTypes.h
│  │  ├─ ComponentAccess.h
│  │  └─ Component/
│  │     ├─ ComponentTraits.h
│  │     ├─ EntityInfo.h
│  │     ├─ Hierarchy.h
│  │     ├─ Transform.h
│  │     ├─ Camera.h
│  │     ├─ Light.h
│  │     └─ MeshRenderer.h
│  ├─ Ecs/
│  │  ├─ Ecs.h
│  │  ├─ WorldFactory.h
│  │  ├─ Diagnostics.h
│  │  ├─ ComponentRegistration.h
│  │  ├─ EcsView.h
│  │  ├─ Entity.h
│  │  └─ System.h
│  └─ Gameplay/
│     ├─ Framework.h
│     ├─ World.h
│     ├─ GameObject.h
│     └─ Behaviour.h
├─ Private/
│  ├─ World/
│  │  ├─ World.cpp
│  │  ├─ WorldState.h/.cpp
│  │  ├─ PendingDestroyQueue.h
│  │  └─ WorldTable.h/.cpp
│  ├─ Ecs/
│  │  ├─ EcsState.h/.cpp
│  │  ├─ ComponentRegistry.h/.cpp
│  │  ├─ ComponentRegistration.cpp
│  │  ├─ EntityLifecycle.h
│  │  ├─ EntityAccess.cpp
│  │  ├─ SystemScheduler.h/.cpp
│  │  ├─ HierarchySystem.h/.cpp
│  │  └─ TransformSystem.h/.cpp
│  └─ Gameplay/
│     ├─ GameObject.cpp
│     ├─ GameObjectComponentAccess.cpp
│     ├─ BehaviourInvocation.h/.cpp
│     ├─ GameplayState.h
│     ├─ BehaviourRegistry.h/.cpp
│     └─ BehaviourSystem.h/.cpp
└─ Tests/
   ├─ CMakeLists.txt
   └─ FrameworkTests.cpp
```

模块定义：

```cmake
dsm_add_engine_module(
    ID DSMFramework
    ROLE runtime
    SOURCES ...
    PUBLIC_INCLUDES
        "${CMAKE_CURRENT_SOURCE_DIR}/Public/Common"
        "${CMAKE_CURRENT_SOURCE_DIR}/Public/Ecs"
        "${CMAKE_CURRENT_SOURCE_DIR}/Public/Gameplay")
```

构建边界：

```text
静态运行时模块 Render/Project/EngineRuntime
→ 模块图依赖 DSMFramework
→ 获得 Common/Ecs/Gameplay

Editor
→ 链接 DSMEngineRuntime
→ 只加入 Framework/Public/Common、Framework/Public/Gameplay

默认项目模块
→ 通过 DSMEngineProjectSdk/DSMEngineRuntime 接入
→ 只加入 Framework/Public/Common、Framework/Public/Gameplay
→ 不依赖 DSMFramework target，不获得 Framework/Public 根目录或 Ecs
```

`DSMEngineProjectSdk` 自动汇总所有静态运行时模块的 `DSM_MODULE_PUBLIC_INCLUDES` 并传播 EnTT include；项目只链接 `DSMEngineRuntime`，不依赖内部静态模块 target。

#### A3. 文件职责

| 文件 | 职责 |
|---|---|
| `Public/Common/FrameworkTypes.h` | `WorldHandle`、`EntityId`、`AssetId`、稳定组件类型 ID 和阶段。 |
| `Public/Common/Component/ComponentTraits.h` | 组件稳定名与 GameObject 访问策略的默认模板，不依赖 EnTT。 |
| `Public/Common/ComponentAccess.h` | 基于 ComponentTraits 的 Framework/GameObject 组件概念，不保存具体组件列表。 |
| `Public/Common/Component/*.h` | 可存入 EnTT 的普通数据组件，同时供 Render 提取和 Gameplay 使用。 |
| `Public/Ecs/WorldFactory.h` | 世界创建函数和 Behaviour 故障接收器注入。 |
| `Public/Ecs/Diagnostics.h` | 仅引擎可见的 Behaviour 异常记录与故障回调类型。 |
| `Public/Ecs/ComponentRegistration.h` | 组件作者 SDK：模板注册、类型擦除操作和稳定 ID 生成。 |
| `Public/Ecs/EcsView.h` | 由引擎模块通过 WorldHandle 主动构造的 ECS 访问视图和 `Registry()`。 |
| `Public/Ecs/Entity.h` | 实体值句柄与内置组件直接访问。 |
| `Public/Ecs/System.h` | 阶段、系统上下文和系统描述。 |
| `Public/Ecs/Ecs.h` | 引擎 ECS 调用方聚合头，不进入项目 SDK。 |
| `Public/Gameplay/World.h` | 完整世界句柄、实体/Behaviour 操作、阶段驱动和销毁。 |
| `Public/Gameplay/GameObject.h` | 实体创作投影。 |
| `Public/Gameplay/Behaviour.h` | Behaviour 生命周期与注册结果。 |
| `Public/Gameplay/Framework.h` | 项目侧聚合头，不包含 Ecs/EnTT。 |
| `Private/World/*` | 组合 ECS/Gameplay，管理唯一世界表、阶段和统一销毁。 |
| `Private/Ecs/*` | 唯一 registry、组件注册表、实体生命周期标记、实体访问、系统调度、层级和 Transform。 |
| `Private/Gameplay/*` | GameObject 实现、Behaviour 注册、稳定调用列表、排序、生命周期和卸载计数。 |
| `Tests/*` | 单模块独立测试，验证 ECS、Gameplay 和 include 边界。 |

#### A4. 接口与行为契约

##### 公共基础类型

文件：`Public/Common/FrameworkTypes.h`

```cpp
namespace DSM
{
    struct WorldHandle
    {
        uint64_t value{};
        constexpr bool IsValid() const noexcept;
        constexpr bool operator==(const WorldHandle&) const noexcept = default;
    };

    struct EntityId
    {
        uint64_t value{}; // 内部编码 EnTT entity 的索引和代际
        constexpr bool IsValid() const noexcept;
        constexpr bool operator==(const EntityId&) const noexcept = default;
    };

    struct AssetId
    {
        uint64_t value{};
        constexpr bool IsValid() const noexcept;
        constexpr bool operator==(const AssetId&) const noexcept = default;
    };

    enum class UpdatePhase : uint8_t
    {
        FixedUpdate,
        Update,
        LateUpdate
    };

    struct ComponentTypeId
    {
        uint64_t value{};
        constexpr bool IsValid() const noexcept;
        constexpr bool operator==(const ComponentTypeId&) const noexcept = default;
    };
}
```

所有函数均在头文件内联。该头不包含 EnTT，不创建单独 `.cpp`。

##### World

文件：`Public/Gameplay/World.h`

该头不包含 EnTT，也不声明、前置声明或提及 `EcsView`。项目 SDK 中只出现完整、可用的项目侧 World 接口。

```cpp
namespace DSM
{
    enum class ModuleUnloadResult : uint8_t
    {
        Pending, // 当前存在活跃 RunPhase/清理回调，只能登记并等待安全边界
        Ready    // Behaviour 与类型注册均已清理，可以卸载项目 DLL
    };

    class World final
    {
    public:
        World() noexcept;
        explicit World(WorldHandle handle) noexcept;
        ~World() noexcept;
        World(const World&) noexcept;
        World(World&&) noexcept;
        World& operator=(const World&) noexcept;
        World& operator=(World&&) noexcept;

        bool IsValid() const noexcept;
        WorldHandle GetHandle() const noexcept;

        // 立即创建真实 EnTT entity 并返回真实 GameObject。
        EntityId CreateEntity(std::string_view name = {});
        // 立即标记失效；空闲时返回前、活跃回调中在最近边界关闭生命周期并销毁实体。
        void DestroyEntity(EntityId entity);
        bool IsEntityValid(EntityId entity) const noexcept;
        GameObject CreateGameObject(std::string_view name = {});
        GameObject FindGameObject(EntityId entity) noexcept;
        // 逻辑存活数排除 pendingDestroy；待销毁数仅用于诊断。
        size_t GetEntityCount() const noexcept;
        size_t GetPendingDestroyCount() const noexcept;

        template <typename T>
        BehaviourRegistrationResult RegisterBehaviour(
            std::string_view stableTypeName,
            BehaviourRegistrationOptions options = {});

        BehaviourRegistrationResult UnregisterBehaviour(
            std::string_view stableTypeName,
            std::string_view ownerModuleId);

        template <typename T>
        void AddBehaviour(EntityId entity);

        template <typename T>
        T* TryGetBehaviour(EntityId entity) noexcept;

        template <typename T>
        void RemoveBehaviour(EntityId entity);

        // 幂等入口：存在活跃阶段或清理回调时只登记并返回 Pending；
        // 无活跃调用的安全边界立即完成，返回 Ready 后调用者才可卸载 DLL。
        ModuleUnloadResult UnloadModule(std::string_view ownerModuleId);

        void RunPhase(UpdatePhase phase, float deltaTime);
        // 返回前完成全部待卸载项目清理并销毁 World。
        void Shutdown();

    private:
        WorldHandle m_Handle{};
    };
}
```

`World(handle)` 只包装已有句柄，不创建世界。

`World::CreateEntity` 与 `World::CreateGameObject` 创建同一种完整实体：都立即写入私有 `EntityLifecycleState` 以及公共基础组件 `EntityInfo`、`Hierarchy`、`LocalTransformData`、`WorldTransformData`；`CreateGameObject` 只是额外返回 GameObject 句柄，不创建第二份对象状态。`BehaviourSet` 在首次 AddBehaviour 时加入。`World::DestroyEntity` 与 `GameObject::Destroy` 必须进入同一子树失效和安全清理路径。

文件：`Public/Ecs/WorldFactory.h`

```cpp
namespace DSM
{
    // 只有 EngineRuntime 或引擎测试调用；项目 SDK、Editor 不包含该目录。
    World CreateWorld(BehaviourFailureSink failureSink = {});
}
```

`WorldFactory.h` 包含 `Diagnostics.h`；`Diagnostics.h` 不包含 Gameplay 或 World.h。

文件：`Public/Ecs/Diagnostics.h`

```cpp
namespace DSM
{
    enum class BehaviourCallback : uint8_t
    {
        Attach,
        Enable,
        Start,
        FixedUpdate,
        Update,
        LateUpdate,
        Disable,
        Detach
    };

    struct BehaviourFailure
    {
        WorldHandle world{};
        EntityId entity{};
        uint64_t generation{};
        std::string ownerModuleId{};
        std::string stableTypeName{};
        BehaviourCallback callback{};
        std::string message{};
    };

    using BehaviourFailureSink =
        std::function<void(const BehaviourFailure&)>;
}
```

每个 World 保存自己的故障接收器副本，不设全局错误表。EngineRuntime 创建 World 时注入日志入口；空接收器表示丢弃故障记录。接收器必须同步完成、不得重新进入 World 操作；Framework 仍会用独立 try/catch 隔离接收器自身异常，日志失败不得影响 World 清理。

##### ECS Access View 与 Entity

文件：`Public/Ecs/EcsView.h`

```cpp
namespace DSM
{
    // World 的 ECS 访问视图，不拥有生命周期。
    class EcsView
    {
    public:
        EcsView() noexcept;
        explicit EcsView(WorldHandle handle) noexcept;

        bool IsValid() const noexcept;
        WorldHandle GetWorldHandle() const noexcept;

        // 只读原生 EnTT 查询；不提供公共可变 registry。
        const entt::registry& Registry() const noexcept;

        // 以下方法在头文件内联并直接转调 EnTT，不建立 Query、Pool 或缓存。
        template <typename... Components>
        auto View() noexcept
        {
            return MutableRegistry().view<Components...>();
        }

        template <typename... Components>
        auto View() const noexcept
        {
            return Registry().view<Components...>();
        }

        template <typename... Components, typename Func>
        void Each(Func&& function)
        {
            MutableRegistry().view<Components...>().each(
                std::forward<Func>(function));
        }

        template <typename... Components, typename Func>
        void Each(Func&& function) const
        {
            Registry().view<Components...>().each(
                std::forward<Func>(function));
        }

        template <typename T>
        bool Has(EntityId entity) const noexcept
        {
            const auto raw = ToEntt(entity);
            return raw != entt::null && Registry().all_of<T>(raw);
        }

        template <typename T>
        T* TryGet(EntityId entity) noexcept
        {
            const auto raw = ToEntt(entity);
            return raw != entt::null ? MutableRegistry().try_get<T>(raw) : nullptr;
        }

        template <typename T>
        const T* TryGet(EntityId entity) const noexcept
        {
            const auto raw = ToEntt(entity);
            return raw != entt::null ? Registry().try_get<T>(raw) : nullptr;
        }

        template <typename T>
        T& Get(EntityId entity)
        {
            return MutableRegistry().get<T>(ToEntt(entity));
        }

        template <typename T>
        const T& Get(EntityId entity) const
        {
            return Registry().get<T>(ToEntt(entity));
        }

        bool Contains(EntityId entity) const noexcept;
        Entity FindEntity(EntityId entity) const noexcept;
        // 逻辑存活数排除 pendingDestroy。
        size_t GetEntityCount() const noexcept;
        size_t GetPendingDestroyCount() const noexcept;

    private:
        // 仅供 View/Each/Get 模板使用；公共 API 不返回可变 registry。
        entt::registry& MutableRegistry() noexcept;
        static entt::entity ToEntt(EntityId entity) noexcept;
        WorldHandle m_Handle{};
    };
}
```

引擎调用：

```cpp
EcsView ecs{world.GetHandle()};

ecs.Each<LocalTransformData, Velocity>(
    [](entt::entity entity,
       LocalTransformData& transform,
       const Velocity& velocity)
    {
        transform.position += velocity.value * deltaTime;
    });

auto view = ecs.View<WorldTransformData, MeshRendererData>();
const entt::registry& registry = ecs.Registry();
registry.view<const WorldTransformData>().each(...);
```

`View<R>()` 返回 EnTT 原生 view，`Each` 只是 `view.each` 的零成本转调。自定义组件无需登记即可使用。公共 `Registry()` 只返回 const registry；需要可变高级能力时，由 `EcsView` 提供显式封装，禁止回退为公开 `entt::registry&`。

只读能力可直接使用 `Registry()` 的 `valid/view/storage/ctx`。其中 `registry.valid` 是 EnTT 原生有效性，pendingDestroy 实体在安全清理前仍可能返回 true；`View/Each/Has/TryGet/Get` 都是原生转调，不隐式过滤 pendingDestroy。`EcsView::Contains`、`EcsView::GetEntityCount` 以及 `World::IsEntityValid`、`GameObject::IsValid`、`Entity::IsValid` 一律使用排除 pendingDestroy 的逻辑有效性。`World::IsValid` 和 `EcsView::IsValid` 只表示世界句柄是否有效，与单个实体状态无关。`Group`、`Sort`、`ObserveConstruct` 等需要可变 registry 的高级能力，如第一阶段有真实需求，只能作为 `EcsView` 的显式方法实现；没有需求时不提前提供。

`EcsView` 是非拥有视图；World 失效后 `IsValid()` 返回 false。view、组件引用和 registry 引用都不得跨 World 销毁或会使 EnTT 存储失效的变更长期缓存。

文件：`Public/Ecs/Entity.h`

```cpp
namespace DSM
{
    class Entity
    {
    public:
        bool IsValid() const noexcept;
        explicit operator bool() const noexcept;
        EntityId GetId() const noexcept;
        WorldHandle GetWorldHandle() const noexcept;

        template <FrameworkComponent T>
        bool Has() const noexcept;

        template <FrameworkComponent T>
        T* TryGet() const noexcept;

        template <FrameworkComponent T>
        T& Get() const;

        bool IsEnabled() const noexcept;
        bool IsActiveInHierarchy() const noexcept;
        // 只改自身开关；最终状态由自身与祖先共同决定。
        void SetEnabled(bool enabled) const;

    private:
        WorldHandle m_World{};
        EntityId m_Id{};
    };
}
```

`Entity` 是逻辑实体句柄：`Has` 对无效或 pendingDestroy 实体返回 false，`TryGet` 返回 nullptr；`Get` 和修改方法要求 `IsValid` 为真。`Get<T>()` 一次访问后返回真实组件引用，不返回按字段再次解析的代理。原生自定义组件由包含 `Public/Ecs` 的系统通过 `EcsView`/registry 使用。

文件：`Public/Common/ComponentAccess.h`

```cpp
namespace DSM
{
    struct GameObjectComponentPolicy
    {
        bool readable{true};
        bool writable{true};
        bool allowAddRemove{true};
    };

    template <typename T>
    struct ComponentTraits
    {
        static constexpr std::string_view stableName{};
        static constexpr GameObjectComponentPolicy gameObject{};
    };

    template <typename T>
    concept FrameworkComponent =
        std::is_object_v<std::remove_cvref_t<T>> &&
        std::is_move_constructible_v<std::remove_cvref_t<T>> &&
        std::destructible<std::remove_cvref_t<T>>;

    template <typename T>
    concept GameObjectReadableComponent =
        FrameworkComponent<T> &&
        ComponentTraits<std::remove_cvref_t<T>>::gameObject.readable;

    template <typename T>
    concept GameObjectMutableComponent =
        GameObjectReadableComponent<T> &&
        ComponentTraits<std::remove_cvref_t<T>>::gameObject.writable;

    template <typename T>
    concept GameObjectAddRemoveComponent =
        GameObjectReadableComponent<T> &&
        ComponentTraits<std::remove_cvref_t<T>>::gameObject.allowAddRemove;
}
```

每个组件在自己的头文件声明稳定名和策略：

```cpp
template <>
struct ComponentTraits<WorldTransformData>
{
    static constexpr std::string_view stableName{"DSM.Transform.World"};
    static constexpr GameObjectComponentPolicy gameObject{true, false, false};
};
```

新增 `Public/Ecs/ComponentRegistration.h`：

```cpp
template <FrameworkComponent T>
ComponentRegistrationResult RegisterComponent(
    WorldHandle world,
    ComponentRegistrationOptions options = {});

ComponentRegistrationResult UnregisterComponent(
    WorldHandle world,
    ComponentTypeId type,
    std::string_view ownerModuleId);
```

注册模板在知道 T 的组件作者模块中实例化 `emplace/tryGet/remove/removeAll` 函数指针；Framework 的 ComponentRegistry 只保存 `ComponentTypeId`、稳定名、owner、策略、回调和类型擦除操作。每个 World 独立保存注册表。

##### GameObject

文件：`Public/Gameplay/GameObject.h`

```cpp
namespace DSM
{
    class GameObject
    {
    public:
        static GameObject Create(
            WorldHandle world,
            std::string_view name = {});

        static GameObject Find(
            WorldHandle world,
            EntityId entity) noexcept;

        bool IsValid() const noexcept;
        EntityId GetEntityId() const noexcept;
        WorldHandle GetWorldHandle() const noexcept;

        std::string_view GetName() const noexcept;
        void SetName(std::string_view name) const;
        std::string_view GetTag() const noexcept;
        void SetTag(std::string_view tag) const;

        bool IsEnabled() const noexcept;
        bool IsActiveInHierarchy() const noexcept;
        // 只改自身开关；最终状态由自身与祖先共同决定。
        void SetEnabled(bool enabled) const;

        GameObject GetParent() const noexcept;
        void SetParent(GameObject parent) const;
        size_t GetChildCount() const noexcept;
        GameObject GetChild(size_t index) const noexcept;
        std::vector<GameObject> GetChildren() const;

        template <GameObjectReadableComponent T>
        bool Has() const noexcept;

        template <GameObjectMutableComponent T>
        T* TryGet() const noexcept;

        template <GameObjectMutableComponent T>
        T& Get() const;

        template <GameObjectReadableComponent T>
            requires (!GameObjectMutableComponent<T>)
        const T* TryGet() const noexcept;

        template <GameObjectReadableComponent T>
            requires (!GameObjectMutableComponent<T>)
        const T& Get() const;

        // 立即在真实 registry 中添加并返回引用。
        template <GameObjectAddRemoveComponent T, typename... Args>
        T& AddComponent(Args&&... args) const;

        // 立即 emplace_or_replace 并返回引用。
        template <GameObjectAddRemoveComponent T, typename... Args>
        T& SetComponent(Args&&... args) const;

        template <GameObjectAddRemoveComponent T>
        void RemoveComponent() const;

        // 立即令自身及全部后代 IsValid=false；空闲时返回前清理，回调中延迟到最近边界。
        void Destroy() const;

    private:
        WorldHandle m_World{};
        EntityId m_Entity{};
    };
}
```

`Hierarchy` 组件内部仍保存 `EntityId` 列表；`GameObject::GetChildren()` 是项目侧低频快照，返回包装后的 `vector<GameObject>`，避免暴露可被结构操作失效的 span。需要批量或高频遍历子节点时，引擎系统直接使用 `Hierarchy` 和 EcsView。

父 GameObject Destroy 是递归子树操作：调用返回前，父节点和全部后代都标记为 `pendingDestroy`，所有 `IsValid()` 立即为 false。World 空闲时此刻就是安全边界，必须在 Destroy 返回前完成同一子树清理；只有处于 RunPhase 或清理回调中才保留原始 Hierarchy，延迟到最近边界按子先父后清理。待销毁子树中的节点禁止作为子节点重新挂接，也禁止把任何有效节点挂到 pendingDestroy 父节点下；重复 Destroy 不增加清理项，也不重复执行 Behaviour 生命周期或 owner 计数。清理完成后，父节点 children 镜像、根集合记录、BehaviourSet 和 registry entity 一并移除。

Behaviour 的注册、增加、查询和移除属于 World。GameObject 的 Add/Set/RemoveComponent 立即修改真实 registry 并返回真实引用；调用后已有组件引用可能失效。Destroy 立即把整棵实体子树标记为无效并进入私有待清理队列。

每个组件在自己的 `ComponentTraits<T>` 中声明稳定名与 `readable/writable/allowAddRemove`；模块通过 `RegisterComponent<T>` 向每 World 的 ComponentRegistry 注册。普通玩法组件默认三项开放；`LocalTransformData` 可写不可增删；`EntityInfo`、`Hierarchy`、`WorldTransformData` 只读。`Get/TryGet` 根据编译期策略返回 T&/T* 或 const 引用/指针；实际增删查改通过 ComponentTypeId 对应的类型擦除操作进入 EnTT，FrameworkTypes 与 ComponentAccess 不再维护组件白名单。

GameObject 与 Entity 一样是逻辑句柄：无效或 pendingDestroy 时 `Has` 返回 false、`TryGet` 返回 nullptr，`Get` 和其他修改操作要求 `IsValid` 为真。

##### 系统和阶段

文件：`Public/Ecs/System.h`

```cpp
namespace DSM
{
    class SystemContext
    {
    public:
        EcsView GetEcsView() const noexcept;
        float GetDeltaTime() const noexcept;

    private:
        WorldHandle m_World{};
        float m_DeltaTime{};
    };

    using SystemFunction = std::function<void(SystemContext&)>;

    struct SystemDescriptor
    {
        std::string name{};
        UpdatePhase phase{};
        int order{}; // 默认 0，数值越小越先，注册时固定
        uint64_t registrationSequence{}; // 由调度器分配
        SystemFunction execute{};
    };

    // 结构系统上下文只提供 WorldHandle 与 delta，不提供 EcsView。
    class StructuralSystemContext
    {
    public:
        WorldHandle GetWorldHandle() const noexcept;
        float GetDeltaTime() const noexcept;

    private:
        WorldHandle m_World{};
        float m_DeltaTime{};
    };

    using StructuralSystemFunction =
        std::function<void(StructuralSystemContext&)>;

    struct StructuralSystemDescriptor
    {
        std::string name{};
        UpdatePhase phase{};
        int order{}; // 默认 0，数值越小越先，注册时固定
        uint64_t registrationSequence{};
        StructuralSystemFunction execute{};
    };

    // 仅引擎模块可用；只能在 World 未运行且未处于清理回调时登记。
    bool RegisterDataSystem(WorldHandle world, SystemDescriptor descriptor);
    bool RegisterStructuralSystem(
        WorldHandle world,
        StructuralSystemDescriptor descriptor);
}
```

`SystemContext` 只允许组件数据读写，不提供自建 Query、组件池、World 或结构入口。结构系统通过 `World{context.GetWorldHandle()}` 独占调用 World/GameObject 即时 API。系统通过 `RegisterDataSystem`/`RegisterStructuralSystem` 登记，调度器分配 `registrationSequence`；无效 World、空名称、空执行函数或 World 正忙时返回 false。

##### 实体逻辑状态

约束编号：

| 编号 | 行为 |
|---|---|
| `ENTITY-01` | 每个实体创建时在同一 registry 中附带私有 `EntityLifecycleState`；`pendingDestroy` 是该组件中的 bool，读取状态为一次组件访问的 O(1) 操作。禁止用 PendingDestroyQueue 线性查找，禁止建立第二张 EntityId 状态表。 |
| `ENTITY-02` | Destroy 先沿 Hierarchy 为子树每个未标记节点写入 `pendingDestroy=true`，仅首次标记成功的节点追加到 PendingDestroyQueue。该组件标记是去重和状态判断的唯一真源；写入只修改已有组件，不改变 registry 结构。 |
| `ENTITY-03` | `World::IsEntityValid`、`GameObject::IsValid`、`Entity::IsValid`、`Entity::operator bool`、`EcsView::Contains` 返回实体逻辑有效性，即 EnTT entity 有效且未 pendingDestroy；`FindEntity`/`FindGameObject` 对无效或 pendingDestroy 实体返回空句柄。原生 `EcsView::Registry().valid` 和原生查询在安全清理前仍可观察该实体；`World::IsValid` 与 `EcsView::IsValid` 只表示世界句柄有效。 |
| `ENTITY-04` | `World::GetEntityCount` 与 `EcsView::GetEntityCount` 返回排除 pendingDestroy 的逻辑存活数；`GetPendingDestroyCount` 返回待销毁数用于诊断。两者与创建、首次标记和真实销毁同步维护。 |

##### 阶段、生命周期与结构变更语义

约束编号：

| 编号 | 行为 |
|---|---|
| `PHASE-01` | `World::RunPhase` 固定按：清理上一阶段待处理项 → PreparePhase 固定列表并执行待处理的 Bind/OnAttach/OnEnable → 清理 Attach/Enable 回调产生的待处理项 → 数据系统 → 独占结构系统 → Behaviour 的 OnStart 与阶段回调 → Behaviour 增删/Disable/Detach/销毁清理 → 内置维护。 |
| `PHASE-02` | 数据系统和结构系统分别在各自集合内按 `order` 升序、同值按 `registrationSequence` 升序执行；`order` 默认 0 且数值越小越先。先完成全部数据系统再启动结构系统，禁止两类重叠执行。 |
| `PHASE-03` | Behaviour 按 `updateOrder` 升序、同值按 `attachSequence` 升序执行；`updateOrder` 默认 0 并在类型注册时确定，实例不得覆盖；`attachSequence` 由 World 单调递增。 |
| `PHASE-04` | 阶段开始前准备的 Behaviour 调用列表供本阶段遍历；阶段中新增进入下一阶段，移除/销毁先标记失效，尚未执行的条目在调用前重新检查；已进入执行的回调必须存活到返回，但对象已失效时不得再发布有效引用或进入后续阶段。 |
| `PHASE-05` | 普通数据系统只读写成组件和输出数据/事件，禁止改变 registry 结构；结构系统在无活跃 EcsView 的独占阶段通过 World/GameObject 即时 API 创建、销毁和增删组件。项目 Behaviour 的即时结构规则保持不变。 |
| `PHASE-06` | Behaviour 移除时先 Enable/Start 状态结算，再 Disable/Detach；多个 Behaviour 按 `attachSequence` 逆序卸载。 |
| `PHASE-07` | 实体子树按子先父后销毁；每个实体先关闭 Behaviour，再销毁 BehaviourSet，最后销毁 EnTT entity。 |
| `PHASE-08` | 完成待处理销毁和 Behaviour 卸载后刷新层级结构与最新 `WorldTransformData`；Render 提取只能在 LateUpdate 返回后读取该矩阵，第一阶段不插值。 |
| `PHASE-09` | 父实体 Destroy 时立即在 EntityLifecycleState 中把自身及全部后代标记 pendingDestroy，并在调用返回前令这些实体的 IsValid 为 false；清理前保留原始 Hierarchy 结构用于收集顺序。 |
| `PHASE-10` | 待销毁子树禁止 SetParent/AddChild 重新挂接；重复 Destroy 必须去重，Behaviour Disable/Detach 与 owner 计数最多执行一次。Destroy 在无活跃阶段或清理回调时必须在返回前完成物理清理，有活跃调用时只入队到最近安全边界。 |
| `PHASE-11` | 子实体单独 Destroy 只影响自身子树；清理完成后父 children 必须移除该子，根实体同时从 Root 集合移除。 |
| `PHASE-12` | RunPhase 与 Shutdown 只能由 EngineRuntime 在无活跃调用的边界调用；m_Running 或 m_InCleanup 为真时，嵌套 RunPhase 不得执行，Shutdown 必须拒绝并保持 World 不变，同时触发调试断言。 |

阶段伪代码：

```cpp
void WorldState::RunPhase(UpdatePhase phase, float deltaTime)
{
    FlagScope runningScope{m_Running};
    ProcessPendingCleanup(); // 完成上一阶段标记的销毁、模块卸载、启停结算与 Detach
    m_Gameplay.PreparePhase(GetEcsView()); // Bind/OnAttach/OnEnable，固定本阶段调用列表
    ProcessPendingCleanup(); // Attach/Enable 回调产生的销毁、卸载和启停先结算
    m_Ecs.RunDataSystems(
        phase,
        GetEcsView().GetWorldHandle(),
        deltaTime);
    m_Ecs.RunStructuralSystems(
        phase,
        GetEcsView().GetWorldHandle(),
        deltaTime); // 独占 World/registry，无活跃 EcsView
    m_Gameplay.RunPhase(GetEcsView(), phase, deltaTime);
    m_Gameplay.FinalizePendingTransitions(GetEcsView());
    ProcessPendingCleanup(); // 处理 Behaviour 回调中标记的 Destroy、模块卸载与启停
    m_Ecs.RunMaintenance(); // 层级和世界变换
}

ModuleUnloadResult WorldState::UnloadModule(
    std::string_view ownerModuleId)
{
    m_Gameplay.RequestModuleUnload(ownerModuleId);

    if (m_Running || m_InCleanup)
    {
        return ModuleUnloadResult::Pending;
    }

    // 无活跃阶段或清理回调时，可立即进入同一安全清理路径。
    ProcessPendingCleanup();
    return ModuleUnloadResult::Ready;
}
```

EngineRuntime 只按 `FixedUpdate → Update → LateUpdate` 调用 World::RunPhase，随后交由 Render 提取。

PreparePhase 位于数据系统之前，因此 OnAttach/OnEnable 中保留的实体及其组件数据修改可被本阶段数据系统读取；回调中请求销毁或卸载的对象先经第二次清理结算，不会以 pendingDestroy 状态进入数据视图。结构系统结果只对本阶段随后的 OnStart/阶段回调和内置维护可见，数据系统到下一阶段才能看到。PreparePhase 已执行的 OnAttach/OnEnable 不会再次看到结构系统结果。

`FlagScope` 通过构造置 true、析构恢复 false，禁止手工恢复运行标志。`ProcessPendingCleanup()` 进入用户回调前用 FlagScope 设置 `m_InCleanup`。它在同一安全边界调用 `GameplayState::SettlePendingEnableStates` 并按依赖处理待销毁实体与模块卸载：启停只按 ENABLE/FAIL 规则产生 OnEnable/OnDisable，销毁/卸载才可继续 OnDetach；随后注销无实例 owner。实现必须循环处理回调中新增的销毁、启停和卸载项，直到队列与待卸载 owner 都为空。各路径共用 pendingDestroy、generation、pendingRemove 与启用状态，同一实例不得重复执行相同生命周期。清理回调中再次调用 `UnloadModule`、SetEnabled 或 SetParent 时只登记状态，禁止递归进入 ProcessPendingCleanup。

系统权限约束：

| 编号 | 行为 |
|---|---|
| `STRUCT-01` | 普通 SystemContext 只暴露 EcsView 与 delta；不得暴露 World、可变 registry、Create/RequestDestroy 或组件结构写入口。 |
| `STRUCT-02` | 普通系统只能读取/修改普通组件数据、写入已有事件缓冲区或输出系统拥有的数据结构；不得创建/销毁实体、增删组件，也不得绕过 World 修改 EntityInfo.enabled、Hierarchy 结构、BehaviourSet 或 WorldTransformData。 |
| `STRUCT-03` | 结构系统使用独立 StructuralSystemDescriptor/Context，只暴露 WorldHandle 与 delta；在同一阶段全部数据系统完成后独占运行。 |
| `STRUCT-04` | 结构系统阶段必须确保没有任何 EcsView::View/Each 迭代或其他任务访问 registry；此时通过 World/GameObject 即时 API 消费请求并修改结构。结构结果对随后的 OnStart/阶段回调和内置维护立即可见，对已执行的 OnAttach/OnEnable 和本阶段数据系统不可见；数据系统到下一阶段才可见。 |
| `STRUCT-05` | 数据系统产生的实体生成、销毁、增删组件需求通过明确事件/请求数据传递；结构系统负责解释并调用 World API，不使用公开命令批次或 SpawnToken。 |
| `STRUCT-06` | 第一阶段全部 World 操作、数据系统、结构系统、BehaviourSystem 和清理均由 EngineRuntime 串行执行；不实现并行 Job、工作线程或跨线程调用规则。后续如需并行，再独立设计调度与线程模型。 |

##### 内置数据组件

组件都是可直接存入 EnTT 的普通可移动数据，不含虚函数、GameObject 反向指针、实例 ID 或共享所有权。

```cpp
// Public/Common/Component/EntityInfo.h
struct EntityInfo
{
    std::string name{"GameObject"};
    std::string tag{"Untagged"};
    bool enabled{true};
};

// Public/Common/Component/Hierarchy.h
struct Hierarchy
{
    EntityId parent{};
    std::vector<EntityId> children{};
};

// Public/Common/Component/Transform.h
struct LocalTransformData
{
    Math::Vector3 position{};
    Math::Quaternion rotation{};
    Math::Vector3 scale{1.0f, 1.0f, 1.0f};
};

struct WorldTransformData
{
    Math::Matrix4 matrix{};
    uint64_t sourceRevision{}; // 本次写入对应的 EcsState structureVersion
};

// Public/Common/Component/Camera.h
struct CameraData
{
    float fovY{};
    float aspectRatio{};
    float nearZ{};
    float farZ{};
    bool reversedZ{};
};

// Public/Common/Component/Light.h
enum class LightKind : uint8_t { Directional, Point, Spot };

struct LightData
{
    LightKind kind{LightKind::Directional};
    Math::Vector4 color{};
    Math::Vector3 direction{};
    Math::Vector3 position{};
    float range{};
    float innerAngle{};
    float outerAngle{};
};

// Public/Common/Component/MeshRenderer.h
struct MeshRendererData
{
    AssetId mesh{};
    AssetId model{};
    std::vector<AssetId> materials{};
    std::vector<uint32_t> materialIndices{};
    uint32_t renderLayer{};
    bool castShadow{true};
    bool receiveShadow{true};
    bool enabled{true};
};
```

##### Behaviour 公开接口

文件：`Public/Gameplay/Behaviour.h`

```cpp
namespace DSM
{
    enum class BehaviourRegistrationResult : uint8_t
    {
        Ok,
        InvalidName,
        DuplicateStableName,
        DuplicateRuntimeType,
        FactoryFailed,
        InvalidOwner,
        WorldRunning,
        HasLiveInstances,
        ModuleUnloading
    };

    struct BehaviourRegistrationOptions
    {
        std::string_view ownerModuleId{}; // 引擎内置使用 "DSMEngineRuntime"
        int updateOrder{}; // 默认 0，数值越小越先，注册时固定
        bool allowMultiplePerEntity{};
    };

    struct BehaviourTypeId
    {
        uint64_t hash{};
        std::string name{};
        bool IsValid() const noexcept;
        bool operator==(const BehaviourTypeId&) const noexcept = default;
    };

    class Behaviour
    {
    public:
        virtual ~Behaviour() noexcept = default;

        bool IsEnabled() const noexcept;
        bool IsActiveAndEnabled() const noexcept;
        // 只改 Behaviour 自己的开关；生命周期由 GameplayState 在安全边界结算。
        void SetEnabled(bool enabled);

        virtual void OnAttach();
        virtual void OnEnable();
        virtual void OnStart();
        virtual void OnFixedUpdate(float deltaTime);
        virtual void OnUpdate(float deltaTime);
        virtual void OnLateUpdate(float deltaTime);
        virtual void OnDisable();
        virtual void OnDetach();

    protected:
        EntityId SelfId() const noexcept;
        GameObject SelfObject() const noexcept;
        World GetWorld() const noexcept;

        template <FrameworkComponent T>
        T* TryGet() const noexcept;
        template <FrameworkComponent T>
        T& Get() const;

    private:
        friend class GameplayState;

        bool Bind(WorldHandle world, EntityId entity, uint64_t generation) noexcept;
        void Unbind() noexcept;

        WorldHandle m_World{};
        EntityId m_Entity{};
        uint64_t m_generation{};
        bool m_Enabled{true};
    };
}
```

Behaviour 中创建并立即配置对象：

```cpp
GameObject bullet = GetWorld().CreateGameObject("Bullet");
auto& transform = bullet.AddComponent<LocalTransform>();
transform.position = Get<LocalTransform>().position;
transform.scale = Math::Vector3{0.25f, 0.25f, 0.25f};
auto& renderer = bullet.AddComponent<MeshRendererData>();
renderer.mesh = projectileMesh;
renderer.materials = { projectileMaterial };
GetWorld().AddBehaviour<ProjectileBehaviour>(bullet);
```

WorldHandle、EntityId 和 generation 是 Behaviour 的稳定私有身份，由 GameplayState 创建实例后绑定、卸载时清除。派生类只能通过受保护方法访问当前对象，不应自行保存组件、registry 或 WorldState 指针。新对象拥有真实 EntityId 和组件引用；新 Behaviour 登记到下一阶段稳定调用列表。组件结构操作可能使旧组件引用失效，调用者不得在结构操作后继续使用先前持有的同池引用。

##### 启用状态与层级继承

约束编号：

| 编号 | 行为 |
|---|---|
| `ENABLE-01` | `EntityInfo.enabled`、每个 Behaviour 自己的 enabled 和 `MeshRendererData.enabled` 是三个独立开关。对象或父级启停只能改变继承后的最终生效状态，禁止改写 Behaviour 自己的开关或渲染组件自己的开关；GameObject 只能通过 SetEnabled 修改 EntityInfo.enabled。 |
| `ENABLE-02` | 实体最终启用 = 自身 `EntityInfo.enabled` 且父实体最终启用；根实体只取决于自身。Behaviour 最终生效 = 实体最终启用且该 Behaviour 自己的 enabled；渲染组件最终生效 = 实体最终启用且该渲染组件自己的 enabled。pendingDestroy 实体始终视为未启用。 |
| `ENABLE-03` | 关闭或启用父对象必须重新计算整棵后代的最终状态；将子树改挂到启用状态不同的父对象下也必须重新计算。只有最终生效状态真正发生变化时才执行对应生命周期，原本已关闭的节点不得重复触发。状态结算顺序固定为 OnEnable 父先子后、OnDisable 子先父后；同一实体多个 Behaviour 按 PHASE-03 顺序执行 OnEnable，OnDisable 按该顺序反向执行。 |
| `ENABLE-04` | Entity/GameObject/Behaviour 的 `IsEnabled()` 只读取自己的开关；Entity/GameObject 的 `IsActiveInHierarchy()` 与 Behaviour 的 `IsActiveAndEnabled()` 读取调度器当前已结算的最终生效状态，待边界生效的打开请求在结算前仍为 false。SetEnabled 只修改自己的开关并通知对应状态层，不得直接调用虚生命周期。实体未启用时修改 Behaviour 自己的开关只保存值，不执行 OnEnable/OnDisable；之后实体首次或再次生效时再按最终状态结算。 |
| `ENABLE-05` | 最终生效从真变假时执行一次 OnDisable，但从真变真或从假变假时不执行；从假变真时执行一次 OnEnable。单纯停用不执行 OnDetach、不移除 Behaviour。OnStart 仅在 Behaviour 第一次最终生效后、首次阶段回调前执行一次；已经 Start 的实例再次启用不得重复 Start，未 Start 就被停用的实例等到首次真正生效再执行。 |
| `ENABLE-06` | 空闲边界调用 SetEnabled/SetParent 时，在上述值修改后、公开调用返回前完成本次生命周期结算；处于 RunPhase 或清理回调中时只立即使关闭状态对当前调用列表失效，并把 OnDisable/OnEnable/SetParent 引起的状态结算延迟到最近安全边界。因当前 RunPhase 内 SetEnabled/SetParent 打开的 Behaviour 不得在该 RunPhase 后续阶段回调中执行，必须等到下一次 RunPhase；RunPhase 外 AddBehaviour 正常准备的新实例不受此额外延迟限制。 |
| `ENABLE-07` | Render 提取必须同时检查实体最终启用和渲染组件自己的 enabled；任一为 false 就不生成该实例的渲染数据。关闭对象不得删除渲染组件或把组件自己的 enabled 改成 false，重新启用后必须沿用原配置。 |
| `ENABLE-08` | pendingDestroy 实体禁止因父级重新启用或自身 SetEnabled(true) 收到 OnEnable；销毁清理仍按其有效生命周期执行一次 OnDisable/OnDetach。已失败、已移除或已 Detach 的 Behaviour 不再接受启用状态回调，SetEnabled/IsActiveAndEnabled 不得重新激活它。 |

##### Behaviour 调用模型

约束编号：

| 编号 | 行为 |
|---|---|
| `CALL-01` | 固定调用链为 EngineRuntime → World::RunPhase → WorldState::RunPhase；每阶段先由 GameplayState::PreparePhase 执行 Bind/OnAttach/OnEnable，再由 GameplayState::RunPhase → BehaviourSystem::RunPhase → BehaviourInvocationList 执行 OnStart 与阶段回调。 |
| `CALL-02` | 生命周期虚函数只能由 GameplayState/BehaviourSystem 调用；项目代码只能通过 World/GameObject 的 Add、Remove、Destroy 和阶段驱动间接影响调度，禁止手工调用虚回调。 |
| `CALL-03` | EngineRuntime 按固定步长累加器，每个渲染帧执行 0..N 次 FixedUpdate（固定 delta）、1 次 Update（帧 delta）、1 次 LateUpdate（帧 delta）；达到最大追赶次数后丢弃超额累积，避免死亡螺旋。 |
| `CALL-04` | RunPhase(FixedUpdate) 调用 OnFixedUpdate；RunPhase(Update) 调用 OnUpdate；RunPhase(LateUpdate) 调用 OnLateUpdate。PHASE-03 定义的 `(updateOrder, attachSequence)` 是当前调用列表的稳定顺序。 |
| `CALL-05` | RunPhase 外 AddBehaviour 在下一次 PreparePhase 完成 Bind、OnAttach；实体最终启用且 Behaviour 自己启用时再执行 OnEnable，并在首次阶段回调前执行一次 OnStart。实体未启用时只完成 Bind/OnAttach，等待首次最终生效。RunPhase 中新增项不进入当前列表，只完成当前有效状态允许的 Attach/Enable，后续阶段再按 ENABLE 规则执行 Start。 |
| `CALL-06` | Remove 必须先对最终生效实例执行一次 OnDisable，再执行一次 OnDetach 并解除身份；单纯停用只执行 OnDisable，不执行 OnDetach、不移除实例。未启用实例只执行必要的 Attach/Detach；已执行 OnDetach 的实例禁止再次收到任何生命周期或阶段回调。 |
| `CALL-07` | BehaviourSystem 调用虚函数前必须依次检查 O(1) 实体逻辑状态（registry 有效、pendingDestroy 未置位且父级继承后的实体状态启用）、实例存在、generation 匹配、failed 为假、Behaviour 自己的开关为真、pendingRemove 为假；任一失败即跳过。禁止为每个调用项搜索 PendingDestroyQueue。 |
| `CALL-08` | 已进入执行的回调保持实例存活直到返回；若回调期间实体或子树被 Destroy，当前回调可安全收尾，但对象不得再作为有效引用发布，其后续阶段和其他已失效调用项全部跳过。 |

##### Behaviour 回调异常隔离

本策略只覆盖 Behaviour 虚回调中的可恢复 C++ 异常。每个回调必须在 GameplayState 的统一调用入口中单独捕获，异常不得逃出 `RunPhase` 或 `ProcessPendingCleanup`。约束编号：

| 编号 | 行为 |
|---|---|
| `FAIL-01` | GameplayState 必须通过模板 `InvokeNoexcept(BehaviourInvocationKey, BehaviourCallback, Fn&&) noexcept` 调用全部 Behaviour 虚生命周期。Key 只值拷贝 EntityId、Behaviour* 和 generation，禁止跨项目回调持有 Entry 引用；分别捕获 `std::exception` 与 `catch(...)`，不得在外层用一个 try 包住整批 Behaviour。 |
| `FAIL-02` | 捕获后先写状态再报告：置 `failed=true`、`pendingRemove=true`，立即令当前调用列表项和后续阶段不可执行，但不得修改 Behaviour 自己的 enabled 开关，也不得在回调栈内删除实例。 |
| `FAIL-03` | 调用前维护清理事实：OnAttach 前置 `attachStarted=true`；OnEnable 前置 `disableRequired=true`；正常 OnDisable 开始前先清除 `disableRequired`；OnDetach 开始前置 `detachStarted=true`。这些标记使失败后仍能准确判断哪些清理动作尚未尝试。 |
| `FAIL-04` | 回调失败后的首次清理：OnAttach 失败只尝试 OnDetach，不执行 OnEnable/OnStart；OnEnable 失败尝试 OnDisable→OnDetach；OnStart/Phase 更新失败尝试 OnDisable→OnDetach；普通停用时 OnDisable 失败也把该实例标记为故障并继续 OnDetach→移除。每个 OnDisable/OnDetach 最多尝试一次。 |
| `FAIL-05` | OnDisable 或 OnDetach 自身抛异常时必须继续后续清理：记录本次错误，继续尚未尝试的 Detach，随后从调用列表和 BehaviourSet 删除实例并只扣减一次 owner 计数；不得重试同一回调或因清理异常留下半删除项。 |
| `FAIL-06` | 故障报告必须在状态写入之后构造和发送；接收器抛异常只丢弃报告，不得影响清理。报告保存 WorldHandle、EntityId、generation、owner、稳定类型名、失败回调和异常文本的值拷贝，禁止保存 Behaviour/组件/项目 DLL 指针。 |
| `FAIL-07` | 一个 Behaviour 失败后其他 Behaviour 继续执行；模块卸载遇到回调异常仍须完成全部条目删除并把 owner 数量归零，只有满足 BEH-06 才返回 Ready。失败实例的 IsActiveAndEnabled 返回 false，SetEnabled 不得重新激活，IsEnabled 仍只返回它自己的原开关。 |
| `FAIL-08` | m_Running、m_InCleanup 和调用列表当前项必须用 RAII 作用域设置/恢复；任何清理路径不得靠正常 return 恢复状态。Behaviour 析构函数必须是 noexcept；堆损坏、非法访问、断言、进程终止以及 noexcept 函数内部抛异常导致的 terminate 不在恢复范围内。 |

统一调用入口使用模板参数避免在异常路径额外构造 `std::function`：

```cpp
struct BehaviourInvocationKey
{
    EntityId entity{};
    Behaviour* instance{};
    uint64_t generation{};
};

template <typename Invoke>
void GameplayState::InvokeNoexcept(
    BehaviourInvocationKey key,
    BehaviourCallback callback,
    Invoke&& invoke) noexcept
{
    try
    {
        std::forward<Invoke>(invoke)();
    }
    catch (const std::exception& exception)
    {
        MarkBehaviourFailed(key, callback, exception.what());
    }
    catch (...)
    {
        MarkBehaviourFailed(key, callback, "未知异常");
    }
}
```

`MarkBehaviourFailed` 在 catch 返回后用 Key 重新定位仍存活的 Entry，只改条目状态并使调用项失效，之后在独立 try/catch 中构造并发送 `BehaviourFailure`。若 Entry 已因回调重入而失效或 generation 不匹配则只记录诊断，不修改新实例或新条目。安全边界清理固定执行：若 `disableRequired` 则先清除标记并尝试一次 OnDisable；若 `attachStarted && !detachStarted` 则设置 `detachStarted` 并尝试一次 OnDetach；最后删除 Entry、扣减 owner。OnDisable/OnDetach 抛异常仍继续后面的步骤，入口不使用 `std::function`，日志配置不完整时也必须完成清理。

##### 生命周期回调重入安全

生命周期回调是受信任的客户端扩展点，客户端可能创建对象、增删组件或销毁其他对象，因此 Runtime 不能依赖“客户端不会这样做”来保证安全。约束编号：

| 编号 | 行为 |
|---|---|
| `REENT-01` | 进入任何生命周期回调前，Runtime 只复制 EntityId、Behaviour*、generation 和必要排序值；禁止在用户回调期间持有 registry view、组件池元素、Hierarchy children、BehaviourSet Entry 或待清理 vector 元素的引用/迭代器。 |
| `REENT-02` | PreparePhase 必须先把待处理 Attach/Enable 列表移动到本地工作数组再调用回调；回调新增的 Behaviour 只能写入新的 m_Next，不能修改当前工作数组。 |
| `REENT-03` | 销毁清理必须先复制待销毁 EntityId 顺序和每实体 Behaviour 指针集合，再执行 Disable/Detach；每次回调返回后重新检查实体、实例、generation 与 pendingDestroy，失效项跳过。 |
| `REENT-04` | OnAttach/OnEnable/OnStart/OnUpdate/OnLateUpdate 允许即时创建有效对象、增删有效对象组件、请求销毁其他对象；新建 Behaviour 一律进入下一阶段列表。 |
| `REENT-05` | OnDisable/OnDetach 允许创建独立有效对象、修改其他有效对象并请求销毁其他对象；禁止把新对象挂到正在销毁的 self 下，禁止对待销毁 self 执行 Add/Set/RemoveComponent 或 AddBehaviour。 |
| `REENT-06` | 当前已进入执行的 Behaviour 即使 self 已标记 pendingDestroy，其受保护 Get/TryGet 在本回调返回前仍可读取真实组件；外部 World/Find/IsValid 从 Destroy 调用起立即失效，回调返回后不得继续访问 self。 |
| `REENT-07` | 活跃用户回调中的 Destroy 只做子树逻辑失效和待清理入队，真实 Disable/Detach、BehaviourSet 移除与 registry.destroy 必须等当前批次所有用户回调返回后执行；无活跃回调的 Destroy 按 PHASE-10 在返回前清理。 |
| `REENT-08` | 所有即时结构操作必须发生于当前没有原始 EcsView view 迭代的上下文；Behaviour 生命周期和稳定调用列表满足该条件，原始 EcsView::Each 不满足，仍禁止在其内部改变结构。 |
| `REENT-09` | 回调返回后只在重新解析并验证状态成立时继续执行内部操作；禁止因回调中的创建、销毁或组件增删而使用缓存指针、迭代器或旧 generation 推进清理。 |
| `REENT-10` | 生命周期回调可以调用 SetEnabled 或 SetParent，但不得同步递归触发 OnEnable/OnDisable；关闭状态立即让尚未执行的当前调用项失效，打开状态在最近安全边界结算并只能从下一阶段进入阶段回调，同一回调批次内可合并中间状态。 |

##### Behaviour 注册、注销与项目模块卸载

约束编号：

| 编号 | 行为 |
|---|---|
| `BEH-01` | Behaviour 类型表属于当前 WorldState 的 GameplayState，不跨 World 共享工厂、顺序或实例计数。 |
| `BEH-02` | 注册必须校验非空稳定名、唯一稳定名、唯一运行时类型、非空 owner、工厂非空和异常；World 正在 RunPhase、清理回调或其他活跃调用中时返回 `WorldRunning`。失败不覆盖已有类型。 |
| `BEH-03` | 注册成功分配单调递增的 `registrationSequence`；注销后重新注册不恢复旧序号。 |
| `BEH-04` | AddBehaviour 立即校验类型、owner、多实例规则并登记实例，但不加入当前阶段调用列表；Remove 立即标记失效，空闲时在返回前完成 Disable/Detach，活跃阶段或清理回调中延迟到最近安全边界；实例记录 `attachSequence` 和 owner。 |
| `BEH-05` | 注销要求 World 未运行、未处于清理回调、无存活实例、无待处理 Attach/Detach；否则返回 `WorldRunning` 或 `HasLiveInstances`。 |
| `BEH-06` | 项目卸载只有幂等入口 `World::UnloadModule(owner)`。无活跃阶段或清理回调的安全边界立即完成“停止新注册 → 标记 owner unloading → 移除全部 owner 实例 → OnDisable/OnDetach → 注销类型”并返回 Ready；RunPhase 或任何 Behaviour 清理回调中只登记并返回 Pending，由当前阶段或外层清理循环完成。完成后清除 owner 的 unloading 状态，未知或已完成的 owner 再次调用返回 Ready。重复调用不得递归清理、重复生命周期或计数；Shutdown 必须完成全部待卸载清理；返回 Ready 前禁止卸载项目 DLL。多 World 场景由 EngineRuntime 对每个 World 调用并等待全部 Ready。 |
| `BEH-07` | 项目 DLL 的 C++ Behaviour 属于同构建、同 SDK 的源码级 ABI；不满足该条件的第三方插件必须使用脚本层或纯 C ABI 适配器。 |
| `BEH-08` | 反序列化前预扫描全部 Behaviour 稳定类型；存在未知类型时整次加载失败，不得部分 Start。 |
| `BEH-09` | Behaviour 实例只绑定一个 WorldHandle、EntityId 和 generation；Bind/Unbind 只由 GameplayState 调用，派生类不得保存 registry、WorldState、外部上下文对象或组件引用。 |
| `BEH-10` | 当前回调所属实体/子树被 Destroy 时，实例保持存活直到回调返回；尚未调用的 Behaviour 通过 pendingDestroy、generation 和有效性检查跳过，清理边界按 attachSequence 逆序执行一次 Disable/Detach。 |

卸载期间，若请求发生在 RunPhase 或清理回调中，先停止新增并标记已有实例失效；实际 Disable/Detach 和销毁在最近的安全边界执行，禁止递归清理。

##### 私有组合根与状态

文件：`Private/World/PendingDestroyQueue.h`、`WorldState.h`、`WorldTable.h`

```cpp
namespace DSM
{
    // Private/Ecs/EntityLifecycle.h
    // 随每个实体创建的私有 EnTT 组件；只切 bool，不因 Destroy 改变 registry 结构。
    struct EntityLifecycleState final
    {
        bool pendingDestroy{};
        bool activeInHierarchy{true}; // 调度器当前已结算的最终启用状态
    };

    class PendingDestroyQueue
    {
    public:
        // 只追加首次由 EntityLifecycleState 标记 pendingDestroy 的实体。
        // 队列不承担每项有效性查询，也不作为去重真源。
        void Append(EntityId entity);
        std::span<const EntityId> Pending() const noexcept;
        void Clear() noexcept;

    private:
        std::vector<EntityId> m_Pending{}; // 安全边界按序清理
    };

    class FlagScope final
    {
    public:
        explicit FlagScope(bool& flag) noexcept : m_Flag(flag) { m_Flag = true; }
        ~FlagScope() noexcept { m_Flag = false; }
        FlagScope(const FlagScope&) = delete;
        FlagScope& operator=(const FlagScope&) = delete;

    private:
        bool& m_Flag;
    };

    // WorldState.h 先包含 PendingDestroyQueue.h、EcsState.h、GameplayState.h；
    // 下列成员均为完整类型，不依赖前置声明持有值成员。
    class WorldState final
    {
    public:
        explicit WorldState(BehaviourFailureSink failureSink = {});
        ~WorldState();

        EcsView GetEcsView() noexcept;
        // 立即创建真实 entity。
        EntityId CreateEntity(std::string_view name);
        // 同步标记自身及全部后代逻辑失效；空闲时返回前完成清理，活跃调用中延迟到边界。
        void QueueDestroy(EntityId entity);
        // 逻辑有效性 = ECS 有效且 EntityLifecycleState.pendingDestroy 为假。
        bool IsEntityValid(EntityId entity) const noexcept;
        size_t GetEntityCount() const noexcept;
        size_t GetPendingDestroyCount() const noexcept;

        template <typename T>
        bool RegisterBehaviour(std::string_view stableTypeName);

        template <typename T>
        void AddBehaviour(EntityId entity);
        template <typename T>
        T* TryGetBehaviour(EntityId entity) noexcept;
        template <typename T>
        void RemoveBehaviour(EntityId entity);

        ModuleUnloadResult UnloadModule(std::string_view ownerModuleId);
        bool RegisterDataSystem(SystemDescriptor descriptor);
        bool RegisterStructuralSystem(StructuralSystemDescriptor descriptor);
        void RunPhase(UpdatePhase phase, float deltaTime);
        void ProcessPendingCleanup();
        void Shutdown();

    private:
        EcsState m_Ecs{};
        GameplayState m_Gameplay{};
        PendingDestroyQueue m_PendingDestroy{};
        bool m_Running{};
        bool m_InCleanup{};
    };

    // Private/World/WorldTable.h
    class WorldTable
    {
    public:
        WorldHandle Create(std::unique_ptr<WorldState> state);
        void Acquire(WorldHandle handle) noexcept;
        void Release(WorldHandle handle) noexcept;
        WorldState* Resolve(WorldHandle handle) noexcept;

    private:
        struct Entry
        {
            std::unique_ptr<WorldState> state{};
            uint32_t references{};
        };

        std::unordered_map<uint64_t, Entry> m_Worlds{};
    };
}
```

`WorldTable` 只作为 `WorldTable.cpp` 内的函数局部静态实例存在。它仅用于公开句柄的创建、复制、释放，以及每次公开 World/GameObject API 调用边界的一次解析；第一阶段假定单线程，不添加锁。禁止在一次 API 调用的逐实体、逐组件或逐字段循环中重复解析；BehaviourSystem 的批量有效性检查直接使用已解析状态，不得逐项转调 World API。公共头不定义可变全局变量，不设置 `g_ActiveWorld`/`g_ActiveScene`。

文件：`Private/Ecs/EcsState.h`

```cpp
namespace DSM
{
    class EcsState final
    {
    public:
        Entity CreateEntity(std::string_view name);
        void DestroyEntityNow(EntityId entity);
        bool IsPendingDestroy(EntityId entity) const noexcept;
        // 返回 true 表示本次首次标记；重复调用不改变计数。
        bool MarkPendingDestroy(EntityId entity) noexcept;
        // 逻辑有效性排除 pendingDestroy。
        bool IsEntityValid(EntityId entity) const noexcept;
        bool RegisterDataSystem(SystemDescriptor descriptor);
        bool RegisterStructuralSystem(StructuralSystemDescriptor descriptor);

        void RunDataSystems(
            UpdatePhase phase,
            WorldHandle world,
            float deltaTime);
        void RunStructuralSystems(
            UpdatePhase phase,
            WorldHandle world,
            float deltaTime);
        void RunMaintenance();

        entt::registry& Registry() noexcept;
        const entt::registry& Registry() const noexcept;
        // 逻辑存活数排除 pendingDestroy。
        size_t GetEntityCount() const noexcept;
        size_t GetPendingDestroyCount() const noexcept;

    private:
        entt::registry m_Registry{};
        size_t m_LogicalEntityCount{};
        size_t m_PendingDestroyCount{};
        std::vector<EntityId> m_Roots{}; // 根实体镜像，随 SetParent 和清理维护
        SystemScheduler m_Scheduler{};
        HierarchySystem m_HierarchySystem{};
        TransformSystem m_TransformSystem{};
        uint64_t m_StructureVersion{};
    };
}
```

文件：`Private/Gameplay/GameplayState.h`

```cpp
namespace DSM
{
    // GameplayState.h 先包含 BehaviourInvocation.h、BehaviourRegistry.h、BehaviourSystem.h。
    class GameplayState final
    {
    public:
        explicit GameplayState(BehaviourFailureSink failureSink = {});

        template <typename T>
        bool RegisterBehaviour(std::string_view stableTypeName);
        template <typename T>
        void AddBehaviour(EcsView& world, EntityId entity);
        template <typename T>
        T* TryGetBehaviour(EcsView& world, EntityId entity) noexcept;
        template <typename T>
        void RemoveBehaviour(EcsView& world, EntityId entity);
        void SetBehaviourEnabled(
            EcsView& world,
            Behaviour* instance,
            bool enabled);
        void SettlePendingEnableStates(EcsView& world);

        // 只登记卸载状态和待移除实例，不在用户回调中执行清理。
        void RequestModuleUnload(std::string_view ownerModuleId);
        // 在无用户回调的安全边界结算待卸载实例并注销对应类型。
        void CompletePendingModuleUnloads(EcsView& world);
        void RunPhase(
            EcsView& world,
            UpdatePhase phase,
            float deltaTime);
        void PreparePhase(EcsView& world);
        void FinalizePendingTransitions(EcsView& world);
        void OnEntityDestroying(EcsView& world, EntityId entity);
        void Shutdown(EcsView& world);

    private:
        template <typename Invoke>
        void InvokeNoexcept(
            BehaviourInvocationKey key,
            BehaviourCallback callback,
            Invoke&& invoke) noexcept;
        void MarkBehaviourFailed(
            BehaviourInvocationKey key,
            BehaviourCallback callback,
            std::string_view message) noexcept;
        void ReportFailure(
            BehaviourInvocationKey key,
            BehaviourCallback callback,
            std::string_view message) noexcept;

        BehaviourRegistry m_Types{};
        BehaviourSystem m_System{m_Types};
        std::unordered_map<std::string, uint32_t> m_LiveByOwner{};
        std::unordered_set<std::string> m_UnloadingOwners{};
        BehaviourInvocationList m_Invocations{};
        BehaviourFailureSink m_FailureSink{};
        uint64_t m_NextAttachSequence{1};
        bool m_Running{};
    };
}
```

文件：`Private/Gameplay/BehaviourInvocation.h`、`BehaviourRegistry.h`、`BehaviourSystem.h`

```cpp
namespace DSM
{
    struct BehaviourTypeDescriptor
    {
        BehaviourTypeId id{};
        std::string ownerModuleId{};
        int updateOrder{};
        bool allowMultiplePerEntity{};
        uint64_t registrationSequence{};
        bool acceptingInstances{true};
        std::function<std::unique_ptr<Behaviour>()> factory{};
        std::type_index runtimeType{typeid(void)}; // 仅运行期，不参与序列化
    };

    class BehaviourRegistry
    {
    public:
        bool Register(BehaviourTypeDescriptor descriptor);
        bool Unregister(BehaviourTypeId type);
        std::unique_ptr<Behaviour> Create(BehaviourTypeId type) const;
        const BehaviourTypeDescriptor* Find(BehaviourTypeId type) const noexcept;

    private:
        std::unordered_map<uint64_t, BehaviourTypeDescriptor> m_Types{};
    };

    // 作为组件存放在唯一 entt::registry 中。
    struct BehaviourSet
    {
        struct Entry
        {
            BehaviourTypeId type{};
            std::unique_ptr<Behaviour> instance{};
            uint64_t attachSequence{};
            bool started{false};
            bool pendingAttach{true};
            bool pendingRemove{false};
            bool attachStarted{false};
            bool disableRequired{false};
            bool detachStarted{false};
            bool failed{false};
            uint64_t generation{};
        };

        std::vector<Entry> entries{};
    };

    class BehaviourSystem
    {
    public:
        explicit BehaviourSystem(const BehaviourRegistry& types) noexcept;
        void RunPhase(
            EcsView&,
            UpdatePhase,
            float,
            const BehaviourInvocationList&);
        void FinalizePendingTransitions(EcsView&);

    private:
        const BehaviourRegistry& m_Types;
    };

    struct BehaviourInvocationKey
    {
        EntityId entity{};
        Behaviour* instance{};
        uint64_t generation{};
    };

    struct BehaviourInvocation
    {
        EntityId entity{};
        BehaviourTypeId type{};
        Behaviour* instance{};
        uint64_t generation{};
        int updateOrder{}; // 小于优先
        uint64_t attachSequence{};
    };

    class BehaviourInvocationList
    {
    public:
        // 连续稳定数组；新增追加到下一阶段列表，删除用 generation 标记失效。
        std::span<const BehaviourInvocation> Current() const noexcept;
        void AppendNext(BehaviourInvocation invocation);
        void CommitNextPhase() noexcept;

    private:
        std::vector<BehaviourInvocation> m_Current{};
        std::vector<BehaviourInvocation> m_Next{};
    };
}
```

BehaviourSystem 不直接以 `registry.view<BehaviourSet>()` 作为回调遍历器。它遍历按 `updateOrder` 升序、同值按 `attachSequence` 升序排序的稳定调用列表；`updateOrder` 在建表时来自类型注册选项且不能按实例覆盖。本阶段新增进入 `m_Next`，移除/销毁通过 generation 和实体逻辑有效性在调用前跳过，安全边界再压缩列表。

文件：`Private/Ecs/SystemScheduler.h`、`HierarchySystem.h`、`TransformSystem.h`

```cpp
namespace DSM
{
    class SystemScheduler
    {
    public:
        void RegisterData(SystemDescriptor descriptor);
        void RegisterStructural(StructuralSystemDescriptor descriptor);
        void RunDataPhase(UpdatePhase phase, SystemContext& context);
        void RunStructuralPhase(
            UpdatePhase phase,
            StructuralSystemContext& context);
        void Clear() noexcept;

    private:
        std::array<std::vector<SystemDescriptor>, 3> m_DataSystems{};
        std::array<std::vector<StructuralSystemDescriptor>, 3> m_StructuralSystems{};
        bool m_Running{}; // 运行期间禁止改变列表
    };

    class HierarchySystem
    {
    public:
        bool SetParent(entt::registry&, entt::entity child, entt::entity parent);
        void Detach(entt::registry&, entt::entity child);
        std::vector<entt::entity> CollectDestroyOrder(
            const entt::registry&, entt::entity root) const;
        bool WouldCreateCycle(
            const entt::registry&, entt::entity child, entt::entity parent) const noexcept;
    };

    class TransformSystem
    {
    public:
        // 从根到叶批量写 WorldTransformData 与 sourceRevision，不在 getter 中递归父链。
        void UpdateWorldTransforms(entt::registry&, uint64_t structureVersion);

    private:
        std::vector<entt::entity> m_TopologicalOrder{};
        uint64_t m_LastStructureVersion{};
    };
}
```

#### 第一阶段交付结果

- `Runtime/Scene` 和 `DSMScene` 完全消失。
- 只存在一个真实 Engine module `DSMFramework`。
- `World` 是完整世界唯一所有权根，ECS 与 Gameplay 子状态共用该 World 的唯一 registry。
- `Public/Common`、`Public/Gameplay` 不包含 EnTT；`Public/Ecs` 提供唯一原生访问路径。
- 项目侧创建对象和组件增删为即时语义；不存在公开 CommandBuffer/CommandBatch/SpawnToken/SpawnArchetype。
- Behaviour 通过稳定调用列表执行；Destroy 通过 EntityLifecycleState 以 O(1) 标记整棵子树失效，PendingDestroyQueue 只保存安全边界的清理顺序。
- 对象启停沿父子层级影响最终状态，但保留子对象、Behaviour 和渲染组件自己的开关；Render 按最终状态过滤且不改写组件配置。
- Behaviour 虚回调通过统一异常隔离入口调用；单个实例失败不中断其他实例、清理和 owner 卸载，故障通过每个 World 注入的接收器报告。
- 存在 `EcsAccess.h`、`DSMFrameworkEcs`、`DSMFrameworkModel` 或额外 World 表的实现均不合格。
- 单组 `DSMFrameworkTests` 通过 ECS、Gameplay、阶段顺序和模块卸载测试。
- 主工程因其他模块仍引用旧 Scene 而无法完整构建，且执行者不得修复这些引用。

### 1-B. AI 严格执行规范

以下条款不可放宽。执行者不得根据编译错误扩大范围。

#### B1. 前置检查

1. 运行 `git status --short` 并保留用户已有改动。
2. 读取 `AGENTS.md`、`PLANS.md` 和本计划。
3. 使用 `git rev-parse --show-toplevel` 确认根目录，不假设固定盘符。
4. 删除前确认 `Engine/Source/Runtime/Scene` 解析路径位于工作树内。

#### B2. 删除门槛与允许范围

1. 创建任何 `DSMFramework` 新文件前，完整删除 `Engine/Source/Runtime/Scene`。
2. 将 `Engine/CMakeLists.txt` 的 Scene subdirectory 直接替换为 `Source/Runtime/Framework`。
3. 禁止保留旧文件、空 target、ALIAS target、兼容头、宏映射、转发 include 或占位库。
4. 禁止创建 `DSMFrameworkEcs`、`DSMFrameworkModel`、`EcsAccess.h`、`Private/Internal` 或等价桥接。
5. 禁止修改 Render、Project、EngineRuntime、Assets、Editor、项目代码和其他 Runtime 模块。
6. 仅允许修改：
   - `Engine/Source/Runtime/Scene/**`：完整删除。
   - `Engine/Source/Runtime/Framework/**`：按 A2 创建。
   - `Engine/CMakeLists.txt`：只替换 subdirectory。
   - `Engine/BuildSystem/DSMEngineTargets.cmake`：只将项目 SDK 的 Scene include 替换为 `Framework/Public/Common` 与 `Framework/Public/Gameplay`。
   - 本 ExecPlan 的进展与验证记录。
7. 若根工程因其他模块旧引用失败，记录为预期状态并停止修复。

#### B3. 实现硬约束

1. 必须满足 `ARCH-01` 至 `ARCH-09`，不得增加额外 Engine module、interface target、World 表或公开 Behaviour 服务。
2. 每个 World 只允许一个 `entt::registry`；进程可以同时存在多个独立 World；禁止自定义组件池、archetype、查询缓存、组件实例容器或第二套组件注册存储。
3. 禁止组件继承公共基类、带虚函数、保存 GameObject、共享 World 所有权或互相拥有裸指针。
4. 禁止每个 Entity 对应独立堆对象、`GameObjectImpl` 或以 EntityId 为键的 GameObject 表。
5. GameObject 和 Entity 必须是无所有权值句柄；Get 只返回真实引用，不返回逐字段代理。
6. 禁止提供额外的 World 创建入口；只有 `Public/Ecs/WorldFactory.h` 的 `CreateWorld()` 能创建状态。
7. 原生系统必须通过 `EcsView` 的原生 view/each 或显式 Group/Sort/Observer 包装使用 EnTT；禁止实现 `EcsView::Query<T...>` 或等价查询层。
8. `EcsView::View/Each/Has/TryGet/Get` 必须直接转调 EnTT，只可做 EntityId 转换和空值检查，不得缓存查询结果、修改遍历语义或增加自定义组件池。
9. `SystemScheduler` 只登记和调度阶段系统，不拥有组件存储或依赖图求解器；引擎模块只能通过 `Public/Ecs/System.h` 的 `RegisterDataSystem`/`RegisterStructuralSystem` 登记，不向 Gameplay/World.h 暴露 `SystemDescriptor`。
10. 必须满足 `PHASE-01` 至 `PHASE-12`；禁止在原始 `EcsView::View/Each` 迭代中改变 registry 结构；BehaviourSystem 必须遍历稳定调用列表，不能用 registry view 作为回调快照。
11. CreateEntity/CreateGameObject 必须创建同一组基础组件且不建立第二份对象状态；组件访问统一由组件自己的 `ComponentTraits<T>` 策略和当前 World 的 ComponentRegistry 驱动，禁止恢复 ComponentKind 封闭枚举或按具体组件的中心 switch。普通玩法组件默认三项开放；LocalTransformData 可写不可增删；EntityInfo、Hierarchy、WorldTransformData 只读。Get/TryGet 必须按 writable 自动返回可变或 const 引用；新增组件类型只能通过公开注册入口进入 GameObject/Behaviour 访问路径；禁止公开可变 `Registry()`。DestroyEntity 与 GameObject::Destroy 共用同一失效和清理路径。
12. `EcsView::MutableRegistry()` 必须是私有实现细节，只能由内联 View/Each/Get 模板使用；禁止其他公共方法返回它。
13. 必须满足 `ENTITY-01` 至 `ENTITY-04`；pendingDestroy 存放在同一 registry 的私有 EntityLifecycleState 组件中，`IsValid`、Behaviour 调用检查和去重直接读取该 bool，禁止查询待清理 vector。Destroy 必须立即令整棵子树的逻辑 IsValid 为 false；空闲调用在返回前、活跃回调中在最近边界执行 Behaviour 的 Disable/Detach、子先父后清理和 registry.destroy。活跃调用清理前必须保留原始 Hierarchy。
14. 必须满足 `BEH-01` 至 `BEH-10`；项目卸载不得在存活实例或待处理 Attach/Detach 存在时完成。
15. `Public/Gameplay` 与 `Public/Common` 不得包含 EnTT、Ecs 头或私有状态；`Public/Gameplay/World.h` 不得声明、前置声明或提及 `EcsView`。
16. 引擎实现之外不得取得 `WorldState*`、`EcsState*` 或 registry 所有权；原生访问只能显式构造 `EcsView(WorldHandle)`。
17. `WorldTable` 的哈希解析不得出现在 EnTT view、单个 API 内部的逐实体/逐组件/逐字段循环中；每次公开 World/GameObject API 调用至多解析一次。BehaviourSystem 批量检查必须复用已解析的 WorldState，不得逐项调用公开 World API。
18. 不得添加进程级活动 World、Behaviour 注册表或其他可变全局状态。
19. 组件资源引用使用 `AssetId`，不得在热组件中拥有 Mesh、Material 或 Model 的 `shared_ptr`。
20. 新增 Behaviour 必须进入下一阶段调用集合；当前阶段未执行的条目在调用前检查实体有效性和 generation，失效项跳过并在安全边界压缩。
21. pendingDestroy 子树禁止 SetParent/AddChild 重新挂接，也禁止把有效节点挂到 pendingDestroy 父节点下；跨 World 父子引用必须拒绝。重复 Destroy 以 EntityLifecycleState 为去重真源，Behaviour 生命周期和 owner 计数最多执行一次。
22. 子实体单独 Destroy 只能影响自身子树；清理完成后必须从父 children、Root 集合与 PendingDestroyQueue 中移除对应记录，实体销毁同时带走其 EntityLifecycleState。
23. 必须满足 `CALL-01` 至 `CALL-08`；项目代码不得直接调用生命周期虚函数，EngineRuntime 必须遵循固定步 0..N、Update 1、LateUpdate 1 的调度模型，BehaviourSystem 必须在调用前执行完整有效性检查。
24. 必须满足 `REENT-01` 至 `REENT-10`；生命周期调用前只能复制稳定身份，禁止跨用户回调保存容器引用或迭代器，回调返回后必须重新校验实体、generation、启用状态和 pendingDestroy。
25. 必须满足 `STRUCT-01` 至 `STRUCT-06`；普通 SystemContext 不得获得世界或结构入口，数据系统与结构系统分集合排序，全部数据系统结束后结构系统才能独占执行；第一阶段全部阶段与结构操作串行，不实现并行调度或跨线程支持。
26. 必须满足 `ENABLE-01` 至 `ENABLE-08`；对象、Behaviour、渲染组件自己的开关不得互相覆盖；父子继承只影响最终生效状态，生命周期和 Render 行为必须按最终状态结算。
27. 必须满足 `FAIL-01` 至 `FAIL-08`；全部 Behaviour 虚回调必须经单一异常隔离入口调用，异常不得终止其他 Behaviour、清理流程或 owner 卸载计数；故障接收器只通过 CreateWorld 注入且不得成为全局依赖。
28. 必须满足组件注册模型：ComponentRegistry 按 World 隔离；RegisterComponent<T> 生成类型擦除操作并保存稳定 ID/owner/策略/回调；重复名称、重复运行时类型、运行中修改以及卸载 owner 时注册均拒绝；模块卸载必须移除该 owner 全部组件实例、确认计数归零后才能卸载 DLL。

#### B4. 命名与清理

1. `DSMFramework` 源码禁止出现：`SceneImpl`、`SceneFacade`、`SceneHandle`、`GameObjectImpl`、`ObjectHandle`、`ComponentHandle`、`IComponent`、`ResolveComponentFacade`、`EcsAccess`、`NativeScript`、`NativeScriptComponent`、`CommandBuffer`、`CommandBatch`、`SpawnToken`、`SpawnArchetype`、`ImmediateGameObject`。
2. 禁止出现 `Legacy`、`Compatibility`、`OldScene`、`SceneBridge` 等兼容命名。
3. 禁止保留旧 Scene 文件再逐步删除；必须一次完成。

#### B5. 第一阶段验证门槛

1. 实现并运行 `Framework/Tests/CMakeLists.txt` 的独立配置，不配置根工程完整构建。
2. `DSMFrameworkTests` 必须覆盖：
   - `ARCH-03`/`ARCH-04`：World 唯一所有权、每个 World 单一 registry、无第二张表；`World.h` 不提及 EcsView；公共 `Registry()` 返回 const，数据写入通过 View/Each/Get。
   - `ARCH-07`：同时创建两个 World 时 registry、实体 ID 失效范围和销毁互不影响。
   - `EcsView::View/Each/Has/TryGet/Get` 直接转调 EnTT；引擎自定义组件无需集中映射即可查询。项目组件通过 `RegisterComponent<T>` 注册后可由 GameObject/Behaviour 访问。
   - `ARCH-09`：公共 API 无法取得可变 registry；World/GameObject 创建和组件增删立即生效并返回真实引用，Destroy 立即失效；空闲调用返回前完成清理，活跃调用在最近边界清理。
   - CreateEntity 与 CreateGameObject 生成相同基础组件且共用 Destroy/DestroyEntity 路径；BehaviourSet 只在首次 AddBehaviour 时加入。
   - 编译期验证 ComponentTraits 策略与 GameObject 模板解耦；运行期验证 RegisterComponent<T> 注册、GameObject/Behaviour 访问、计数、模块卸载移除与重载，且 Framework 源码不存在 ComponentKind 中心枚举或具体组件 switch。
   - `ENTITY-01` 至 `ENTITY-04`：pendingDestroy 保存在 EntityLifecycleState bool 中且检查不搜索队列；Destroy 后 World::IsEntityValid、GameObject/Entity IsValid 与 EcsView::Contains 立即为 false，而原生 `Registry().valid` 在清理前仍可为 true；World/EcsView 逻辑存活数排除 pendingDestroy，诊断计数和清理后计数一致；World/EcsView 自身的 IsValid 仍只表示世界句柄有效。
   - Behaviour 内 CreateGameObject 后立即 AddComponent/SetComponent 并修改返回引用，同一回调立即 Get 可观察数据；AddBehaviour 实例在下一阶段执行。
   - 无 RunPhase 时 Destroy 在返回前完成子先父后清理，随后 Registry 和原生视图不再包含该实体；回调中 Destroy 后当前对象存活到返回，安全边界完成清理。
   - 父 Destroy 后全部后代立即 IsValid=false；清理前 Hierarchy 仍可收集子树，边界完成后父 children 与 Root 镜像正确更新。
   - pendingDestroy 子树拒绝重新挂接；父子/后代重复 Destroy 去重；子实体独立 Destroy 不影响父对象。
   - Behaviour 使用稳定调用列表：本阶段新增项不执行，移除/销毁项按 generation 跳过，当前回调对象保持存活到返回。
   - `ENABLE-01` 至 `ENABLE-08`：父对象关闭后整棵子树最终停用，但 Behaviour 与渲染组件自己的开关值保持不变；重新启用只恢复自己仍开启的 Behaviour；改挂到启用状态不同的父对象、在回调中 SetEnabled/SetParent、pendingDestroy 启用请求均按最终状态结算。
   - 启用生命周期：OnEnable 父先子后、OnDisable 子先父后，同实体按 Behaviour 顺序及其反向；单纯停用不触发 OnDetach，OnStart 只执行一次，回调内启用不得在当前阶段执行回调，关闭立即阻止当前列表后续调用。
   - `ARCH-05`：Gameplay-only target 不能调用 `CreateWorld()`。
   - `PHASE-01` 至 `PHASE-12`：阶段顺序、调用列表有效性、整棵子树立即失效、去重、禁止重新挂接、逆序卸载、子先父后、最新 Transform 维护和禁止嵌套 RunPhase/Shutdown；Behaviour 验证 updateOrder 默认 0、数值小者先行、同值按 attachSequence 升序且实例不能覆盖类型顺序。
   - 系统登记：无效 World、空名称、空函数或 World 正忙返回 false；数据/结构系统分别验证 order 默认 0、数值小者先行、同值按 registrationSequence 升序。
   - `BEH-01` 至 `BEH-10`：重复注册、空工厂、工厂异常、存活实例阻止注销、完整卸载顺序、未知类型加载失败、身份 Bind/Unbind 和 generation 检查、当前回调存活及后续回调跳过。
   - `BEH-06` 模块卸载：无活跃调用时立即返回 Ready 且生命周期只执行一次；RunPhase 或同步清理回调中再次调用返回 Pending 但不递归清理；外层清理完成后重新调用返回 Ready；停止运行后不依赖 RunPhase；完成后可重新注册 owner；重复调用不重复 Disable/Detach 或计数；Shutdown 清空全部待卸载状态，多 World 必须全部 Ready 才允许卸载 DLL。
   - `CALL-01` 至 `CALL-08`：调用链唯一入口、0..N 固定步、阶段回调映射、Attach/Enable/Start/Disable/Detach 次数与时机、调用前检查顺序、销毁后不再回调。
   - `FAIL-01` 至 `FAIL-08`：分别让 OnAttach、OnEnable、OnStart、三个 Update、OnDisable、OnDetach 抛出 std::exception 与非 std 异常；验证异常不逃出调用点、其他 Behaviour 继续、失败实例后续跳过、安全边界只尝试规定清理、Entry 删除且 owner 只扣一次。
   - 清理双故障与诊断：OnDisable 和 OnDetach 同时抛异常仍完成删除并返回模块卸载 Ready；故障接收器抛异常不阻断清理；记录包含稳定字段且不保存指针；故障后 m_Running/m_InCleanup 均恢复；SetEnabled 无法重新激活 failed 实例。
   - `REENT-01` 至 `REENT-10`：OnDisable 创建独立对象、OnAttach/Enable 新增 Behaviour 进入下一列表、对 pendingDestroy self 的结构操作拒绝、当前回调 Get 可用、回调返回后旧引用不被使用、SetEnabled/SetParent 不递归触发生命周期。
   - `STRUCT-01` 至 `STRUCT-06`：普通系统上下文无法取得 World/结构入口、数据系统只写数据/事件、结构系统在全部数据系统后独占执行并可即时创建/销毁对象；全部测试阶段与结构操作串行。
   - GameObject/Entity 创建、销毁、代际失效、层级、启停和组件直接访问。
   - GameObject::GetChildren 返回独立 GameObject 快照；后续增删子节点不使已返回容器失效，失效子实体的 GameObject::IsValid 为 false。
   - `Public/Gameplay` + `Public/Common` target 可编译但无法包含 `Public/Ecs`。
3. 搜索确认 `Runtime/Scene`、`EcsAccess.h`、`Private/Internal` 和 B4 禁止项不存在。
4. 搜索确认 `Public/Gameplay/World.h` 不包含或提及 `EcsView`、`entt::registry`、`<entt/entt.hpp>`。
5. 确认只有 `DSMFramework` 一个新增 Engine module，且 `CreateWorld()` 不在项目/Editor include 路径。
6. 根工程完整构建不作为第一阶段通过条件，必须记录其预期失败状态。

---

## 第二阶段：迁移所有调用方

### 2-A. 第二阶段迁移行为规格

#### A1. 模块迁移

| 模块 | 目标行为 |
|---|---|
| `Engine/BuildSystem` | 固定按 `ARCH-02` 配置：只有静态运行时模块依赖 `DSMFramework`；Editor 链接 `DSMEngineRuntime`；项目通过 `DSMEngineProjectSdk`/`DSMEngineRuntime` 接入，SDK 自动汇总所有静态运行时模块的 Public include 与 EnTT include，但不暴露静态模块 target。 |
| `Runtime/Assets` | 提供 `AssetId` 到 Mesh、Material、Model 的解析和稳定句柄；不把资源所有权放回 Framework 组件。 |
| `Runtime/Render` | 依赖 `DSMFramework` 并包含 `Public/Ecs`；从 World 的 ECS 视图直接查询并生成 Render 独占数据。 |
| `Runtime/Project` | 使用 ECS/Gameplay/Common；删除代理和类型擦除操作表；保存/恢复普通组件、层级、Behaviour 稳定类型与配置。 |
| `Runtime/EngineRuntime` | 只持有 World 所有权集合（一个或多个独立 World）；创建并接管世界，按固定步累加器执行 0..N 次 FixedUpdate、1 次 Update、1 次 LateUpdate；每个阶段固定为数据系统 → 独占结构系统 → Behaviour，然后触发 Render 提取。 |
| `Editor` | 链接 `DSMEngineRuntime`，只使用 Common/Gameplay；选择保存世界句柄和 EntityId；Behaviour 操作走 World。 |
| `Projects/RenderLab` | 旧脚本迁移为新 Behaviour 项目接口；项目使用普通 SDK 可见的完整引擎 Public 路径，定义并注册 `RenderLab.DlssValidation.Motion`，同时使用 Framework 内置组件，不再需要项目级 include 开关。 |
| 测试工具 | 增加场景序列化往返、双 Host headless、Forward/Deferred smoke、SDK 布局和 CMake 边界检查。 |

#### A2. Render 边界

Render 拥有 `RenderWorldData`，包括 `RenderMeshInstance`、`RenderLightInstance`、`RenderCameraData` 等连续数据。

```text
游戏阶段和待清理结构完成
→ EcsView ecs{world.GetHandle()}
→ ecs.View<const WorldTransformData, const MeshRendererData>() 等
→ 解析 AssetId
→ 填充 RenderWorldData
→ 剔除、阴影和绘制只读取 RenderWorldData
```

Render 数据可以保存 EntityId 用于拾取，但不得保存 World、GameObject、组件代理、EnTT view 或内部指针。

第一阶段不实现固定步与渲染帧之间的 Transform 插值：`TransformSystem` 只维护当前最新的 `WorldTransformData`，Render 在 LateUpdate 返回后直接读取该矩阵。EngineRuntime 的固定步累加器和 `fixedDelta` 只用于决定执行多少次 FixedUpdate，不生成渲染插值系数；第一阶段不新增 `PreviousWorldTransform`、`RenderAlpha` 或双份变换缓存。未来需要物理插值时再单独设计。

#### A3. 运行顺序

```text
输入
→ World::RunPhase(FixedUpdate)
→ World::RunPhase(Update)
→ World::RunPhase(LateUpdate)
→ World 完成待销毁清理、Behaviour 状态收尾和世界变换维护
→ Render 提取 RenderWorldData
→ Render 渲染
```

Render 不修改 Framework 数据。可见性、拾取或命中结果写 Render/物理自己的数据；游戏逻辑在后续帧或显式同步系统读取。

#### A4. 项目组件双路径

项目模块必须同时验证以下两种组件路径：

```cpp
// 引擎定义、项目使用：类型位于 Framework/Public/Common/Component。
CameraData& camera = gameObject.AddComponent<CameraData>();
camera.fovY = 1.234f;

// 项目定义、项目使用：类型和 ComponentTraits 位于项目源码。
struct DlssValidationMotionData
{
    float motionSpeed{1.0f};
    uint32_t fixtureId{};
};

RegisterComponent<DlssValidationMotionData>(
    world.GetHandle(),
    options);
```

项目通过 `DSMEngineProjectSdk` 自动获得所有静态运行时模块的 Public include 与 EnTT include，因此可直接包含 `ComponentRegistration.h`，仍不得依赖 `DSMFramework` target 或调用 `CreateWorld()` 自行创建 World。组件通过 `ComponentRegistrationOptions::save/load` 提供稳定编码；Project 把这些值写入对象级 `projectComponents` 字段，并在清空 World 前完成类型存在性和 payload 验证。RenderLab 的 `DlssValidationMotionData` 必须实际挂到 `DlssValidation_Moving` 与 `DlssValidation_Transparent` 两个场景对象上，并由 Behaviour 读取其 `motionSpeed`，不能只用临时探针对象验证后销毁。

项目 DLL 卸载前，Framework 必须清空该 owner 的全部组件实例，并销毁对应的 EnTT 类型擦除 storage；仅在实例数为零时注销类型还不够，因为 storage 的析构回调代码仍位于项目 DLL。

### 2-B. AI 严格执行规范

#### B1. 前置门槛

1. `Runtime/Scene`、`DSMScene`、`EcsAccess.h`、`Private/Internal` 均不存在。
2. 单组 `DSMFrameworkTests` 通过，覆盖 ECS、Gameplay、阶段和卸载协议。
3. 不得恢复旧 Scene、兼容头、Legacy 命名空间或旧类型别名。
4. 能力缺失必须补在 Framework 对应目录并补测试，不得在调用模块复制 ECS 能力。

#### B2. 迁移顺序

1. 修改模块依赖和 SDK include。
2. 完成 AssetId 解析。
3. 完成 Render 私有提取数据。
4. 完成 Project 序列化。
5. 完成 EngineRuntime 的 World 所有权和阶段驱动。
6. 完成 Editor。
7. 完成 RenderLab 项目。
8. 执行完整验证与清理。

每个阶段只构建受影响的最小 target；同一批 CMake 修改只配置一次。

#### B3. 模块约束

`Engine/BuildSystem`：

1. 只有 Render、Project、EngineRuntime 等静态运行时模块可依赖 `DSMFramework`。
2. 禁止将 `DSMFramework` 写入 `DSMEditor`、`DSMImGui`、Host 或项目模块依赖。
3. Editor 只链接 `DSMEngineRuntime`；项目和项目 SDK 通过 `DSMEngineRuntime` 接入。
4. Editor 保持既有显式 include 边界；项目模块通过 `DSMEngineProjectSdk` 获得所有静态运行时模块 Public include 与 EnTT include，但仍禁止链接内部静态模块 target 或获取 World 所有权。

`Runtime/Render`：

1. 必须由引擎模块显式构造 `EcsView ecs{world.GetHandle()}` 并使用 `ecs.View/Each` 或只读 `ecs.Registry()` 的原生 view。
2. 禁止包含 Gameplay 或调用 GameObject 逐实体提取。
3. 禁止保留 SceneRenderSnapshot 类型或其改名版本。
4. 渲染数据禁止保存 GameObject、组件引用、EnTT view 或内部指针。
5. 禁止逐实例复制资源 `shared_ptr`；使用 AssetId 对应稳定资源句柄/索引。
6. 第一阶段直接使用最新 `WorldTransformData`，禁止新增 PreviousWorldTransform、RenderAlpha 或固定步到渲染帧的插值路径。
7. 必须按 ENABLE-02/07 跳过最终未启用实体的渲染数据；禁止为了停用渲染而修改或删除 MeshRendererData 自己的 enabled/组件。

`Runtime/Project`：

1. 禁止恢复 `IComponent`、`ComponentOperations` 或组件实例 ID。
2. 长期文件保存稳定文档 ID，不保存 EnTT entity 原始值。
3. 满足 `BEH-08`：未知 Behaviour 类型导致整次加载失败。
4. Behaviour 配置验证完成后在 World 未运行边界挂接；加载中不得执行 Start。
5. 不保存 Behaviour 指针，只保存稳定类型名和项目编解码数据。
6. 保存并恢复 EntityInfo.enabled、每个 Behaviour 自己的 enabled 与渲染组件自己的 enabled；加载不得把继承后的最终停用状态写回这些自己的开关。
7. 对注册了 `save/load` 的项目组件写入对象级稳定名称与编码；未知类型、无效 payload 必须在清空现有 World 前使整次加载失败。
8. owner 注销或显式注销组件类型前，必须移除该 owner 的实例并销毁对应 EnTT storage，确保项目 DLL 卸载后 registry 不再保留其函数指针。

`Runtime/EngineRuntime`：

1. 通过 World/WorldHandle 持有零个或多个独立 World，每个 World 都是其 registry、GameplayState 和生命周期唯一根；不得把 ECS 或 Behaviour 拆成独立服务集合。
2. 不得绕开 World 另行保存 EcsView、BehaviourRegistry、BehaviourSystem 或 GameplayRuntime。
3. 游戏阶段只调用 World::RunPhase；必须实现 CALL-03 的固定步累加和最大追赶限制；Render 提取在阶段返回后执行，不放入 RunPhase。
4. 项目 API 只返回 WorldHandle、GameObject、EntityId 或稳定句柄。
5. 项目卸载必须完成 `BEH-06`：对所有持有该 owner 注册的 World 调用 `World::UnloadModule`；运行中在帧收尾推进，暂停或停止时在无活跃回调的同步入口推进。任一 World 返回 Pending 时保持 DLL 加载，全部返回 Ready 后才通知 Editor 卸载。
6. 必须按 STRUCT-03..06 分离数据系统与结构系统：全部数据系统结束后，结构系统独占运行，再由 Behaviour 执行。
7. 创建每个 World 时注入 BehaviourFailureSink，把故障同步交给 EngineRuntime 日志入口；接收器不得回写 World，日志失败不得影响帧循环、清理或项目卸载。

`Editor`：

1. 禁止包含 Private、Public 根目录或 Ecs；只使用 Common/Gameplay。
2. Behaviour 增删查只通过 World，不直接修改 BehaviourSet。
3. Inspector 绘制一个组件时先取得引用，整块面板复用；不得逐属性全局解析。
4. 删除 NativeScriptDrawer，不保留旧名转发。
5. 对象启用复选框只读写 EntityInfo.enabled，Behaviour 复选框只读写该 Behaviour 自己的开关；继承后的最终状态仅供显示，禁止编辑时回写子对象自己的开关。

`Runtime/Assets`：

1. D3D12 类型不得进入 Framework 公共组件。
2. AssetId 解析必须缓存，提取时禁止逐实例查磁盘或重复加载。

#### B4. 删除与验证边界

1. 删除旧 Component 序列化、ComponentDrawer、NativeScript 和 RenderSceneSnapshot。
2. 禁止 `TODO`、`deprecated`、`#if 0` 保留旧实现。
3. 禁止为旧 manifest 注入隐式依赖掩盖边界。
4. 除内容概念和 `.dsmscene` 外，不得残留旧 Scene API 类型、target、目录、函数或别名。

---

## 验证 (Validation)

### 第一阶段

执行目录：仓库根目录。

```powershell
cmake -S Engine\Source\Runtime\Framework\Tests -B build\cmake\FrameworkTests -G "Visual Studio 18 2026" -A x64
cmake --build build\cmake\FrameworkTests --config Debug --target DSMFrameworkTests
ctest --test-dir build\cmake\FrameworkTests -C Debug --output-on-failure
```

验收：

- 测试退出码为 0，ECS 与 Gameplay 用例均执行。
- `Test-Path Engine\Source\Runtime\Scene` 为 `False`。
- 搜索不到 `DSMScene`、`EcsAccess.h`、`Private/Internal`、旧类型和兼容入口。
- `Public/Gameplay/World.h` 不声明、前置声明或提及 `EcsView`、EnTT 或 registry；引擎系统显式构造 `EcsView(WorldHandle)`。
- `EcsView` 公共 `Registry()` 返回 const registry；World/GameObject 创建与组件增删即时生效，稳定 Behaviour 列表和私有待销毁测试通过。
- 只有 `DSMFramework` 一个新增 Engine module；不存在 FrameworkEcs/FrameworkModel。
- `CreateWorld()` 仅位于 Ecs，未进入项目 SDK/Editor include。
- `DSMEngineProjectSdk` 包含 Common/Gameplay，不包含 Public 根目录或 Ecs。
- diff 只落在第一阶段允许路径。
- 根工程完整构建失败属于预期，不据此恢复旧代码。

### 第二阶段

执行目录：仓库根目录。

```powershell
cmake --preset engine
cmake --build --preset engine-debug
cmake --build --preset engine-release
cmake --preset renderlab
cmake --build --preset renderlab-debug
cmake --build --preset renderlab-release
python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json --validate-runtime
.\Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-project Projects\RenderLab\RenderLab.dsmproj --runtime-manifest Projects\RenderLab\Binaries\Debug\RenderLab.runtime.json
```

人工检查：

- Editor 打开、保存、关闭并重新打开 RenderLab 场景，层级和组件值一致。
- Render 结果与场景中的网格、相机和灯光一致。
- 保存/加载恢复层级、Transform、Camera、Light、MeshRenderer 和 Behaviour 类型。
- Behaviour 生命周期只在完整加载后开始。
- 运行时销毁父对象后，整棵子树立即失效；安全边界后层级镜像、Registry 与 Behaviour owner 计数全部归零。
- 关闭父对象会递归停用子树并按顺序执行 OnDisable、停止渲染；重新启用时仅恢复自身仍开启的 Behaviour，Behaviour 与渲染组件自己的开关值保持不变。
- 运行中卸载项目先返回 Pending，阶段边界完成清理后再次调用返回 Ready；暂停或停止后无需 RunPhase 即可完成卸载，Pending 期间不会卸载 DLL。
- 数据系统阶段无法取得 World/结构入口；结构系统总在全部数据系统之后独占执行并成功消费生成/销毁请求。
- Render 使用 LateUpdate 收尾后的最新 WorldTransformData，不包含 PreviousWorldTransform、RenderAlpha 或插值路径。
- Editor、Host 和项目模块依赖中没有 `DSMFramework`；只存在允许的 include 路径。
- Render 数据不引用 GameObject、World 或内部状态。
- 代码和 CMake 中不存在旧 Scene、EcsAccess、自建查询框架或兼容层。

所有耗时命令将完整日志写入 `.tmp/verification/`；结论只记录退出码、摘要和首个可操作错误。

第一阶段实际执行结果：

- 独立配置退出码 0，日志：`.tmp/verification/framework-configure.log`。
- Debug 构建退出码 0，日志：`.tmp/verification/framework-build.log`。
- `ctest --test-dir build\cmake\FrameworkTests -C Debug --output-on-failure` 退出码 0；16 个用例全部通过，摘要日志：`.tmp/verification/framework-test-summary.log`。
- `Test-Path Engine\Source\Runtime\Scene` 为 `False`。
- 搜索确认 Framework 源码和构建改动中不存在 B4 禁止名称、兼容入口、`EcsAccess.h` 或 `Private/Internal`。
- `Public/Common` 与 `Public/Gameplay` 不包含 EnTT、`EcsView` 或 Ecs 头；`Public/Gameplay/World.h` 不提及 `EcsView`、registry 或 EnTT。
- 模块定义只有 `DSMFramework`；SDK include 已替换为 `Framework/Public/Common` 与 `Framework/Public/Gameplay`。
- `git status --short` 只包含计划允许的 Scene 删除、Framework 新增、`Engine/CMakeLists.txt`、`DSMEngineTargets.cmake` 和本计划。
- 根工程完整构建未作为第一阶段门槛执行；Render、Project、EngineRuntime、Editor 和项目仍引用已删除 Scene，属于本阶段预期状态。

第二阶段实际执行结果：

- `cmake --build --preset engine-debug` 与 `cmake --build --preset engine-release` 退出码 0；最终日志为 `.tmp/verification/dlss-motion-engine-debug.log`、`.tmp/verification/dlss-motion-engine-release.log`。
- `cmake --build --preset renderlab-debug` 与 `cmake --build --preset renderlab-release` 退出码 0；日志为 `.tmp/verification/dlss-motion-renderlab-debug.log`、`.tmp/verification/dlss-motion-renderlab-release.log`。
- `DSMFrameworkTests` 重新构建并运行通过；日志为 `.tmp/verification/dlss-motion-framework-test.log`。测试已覆盖运行时注册组件的 save/validate/load、按稳定名挂接 Behaviour、owner 卸载与重注册，以及同一 Behaviour 连续两个 RunPhase 均被调用。
- `python Engine\Tools\dsm.py validate Projects\RenderLab\RenderLab.dsmproj` 退出码 0；日志为 `.tmp/verification/dlss-motion-validate-final-out.log`。模块图检查、Runtime Host、Editor Host、shader include 和项目组件验证全部通过。
- `DSMEngine.exe --validate-runtime`、`DSMEditorHost.exe --headless --validate-project` 直接调用均退出码 0；日志位于 `.tmp/verification/stage2-final-*.log`。
- Runtime 的临时场景往返验证实际执行保存、清空、再加载，并恢复 14 个对象、RenderLab Behaviour 与项目自定义组件。
- 项目组件双路径已落到真实场景对象：引擎定义的 `LocalTransformData`、`MeshRendererData`、`LightData` 由 DLSS 场景、Behaviour 和 Render 直接使用；项目定义的 `RenderLabValidation::DlssValidationMotionData` 挂在 `DlssValidation_Moving` 与 `DlssValidation_Transparent` 上并控制运动速度，场景往返后恢复为 `1.4/1` 与 `0.9/2`。
- 移动行为验证覆盖加载后与序列化往返后两条路径：每个路径连续执行两个 Update，`DlssValidation_Moving` 的本地位置均发生非零变化；这同时验证了 `BehaviourInvocationList` 当前项跨阶段保留。
- 跨 DLL 卸载验证通过：RenderLab 模块卸载前销毁其 EnTT storage；不再出现卸载 DLL 后由 `registry.clear()` 调用悬空析构函数指针的访问冲突。
- Forward 与 Deferred 的 2 帧 smoke 均退出码 0；日志为 `.tmp/verification/stage2-final-smoke-forward-out.log`、`.tmp/verification/stage2-final-smoke-deferred-out.log`，每次提取网格 11、灯光 3、相机 0，未崩溃。
- `DSMTool.exe self-test` 5 组通过；日志为 `.tmp/verification/stage2-dsmtool-selftest-02.log`。Python CLI unittest 11 项通过。
- `Test-Path Engine\Source\Runtime\Scene` 为 `False`；搜索不到 `DSMScene`、`SceneHandle`、`SceneRenderSnapshot`、`GameObjectImpl`、`ObjectHandle`、`NativeScriptComponent` 等旧 API。
- 未执行自动像素截图比对；Render 数值提取、双管线和 Host 帧循环已自动验证，人工 UI 与像素外观复核保留为低风险残余项。

## 进展 (Progress)

- [x] 读取 `AGENTS.md`、`PLANS.md` 和现有模块结构。
- [x] 完成两阶段 ExecPlan。
- [x] 用户批准实施。
- [x] 第一阶段：完整删除 Scene，实现 Framework 并完成独立测试。
- [x] 第二阶段：迁移 Render、Project、EngineRuntime、Editor、RenderLab 与工具，并完成 Debug/Release、双 Host、双管线 smoke 和项目组件验证。

## 意外与发现 (Surprises & Discoveries)

- `DSMScene` 同时被 Render、Project、Editor 和项目 SDK 直接引用，因此第一阶段必须允许主工程暂时无法完整构建。
- 当前 NativeScript 与组件代理、实例 ID 和序列化类型擦除耦合，不作为新 Behaviour 实现基础。
- 当前 EnTT 的 storage 实例化要求 `BehaviourSet` 明确具备不可复制、可移动语义；已显式删除复制并默认移动，避免 unique_ptr 组件在 storage 模板实例化时误选复制路径。
- 项目组件扩展通过 `Public/Ecs/ComponentRegistration.h` 的模板实例化 EnTT 操作，普通 Gameplay 头仍不暴露 registry；第二阶段需要给“组件作者模块”提供该受控头文件路径，而不是只提供普通项目 SDK。
- Framework 最终由静态模块闭包吸收到 DSMEngineRuntime.dll；公共类、CreateWorld、系统登记及模板调用的 Detail 非内联函数已统一标注 DSM_RUNTIME_API，第二阶段必须增加真实 DLL 导入库链接测试，不能用直接编译源码的独立测试代替。
- 跨 DLL 项目组件的实例清零不会移除 EnTT 的类型擦除 storage；即使组件为空，storage 的对象析构函数指针仍指向项目 DLL。卸载 DLL 前必须在 DLL 仍加载时调用 `registry.reset(typeHash)` 销毁对应 pool，否则后续 `World::Shutdown` 的 `registry.clear()` 会跳转到已卸载代码。
- `DSMEngineRuntime` 通过 `$<TARGET_OBJECTS>` 吸收静态模块对象，不会自动继承静态模块 target 的 include usage requirements；`DSMEngineProjectSdk` 必须显式汇总所有 `DSM_MODULE_PUBLIC_INCLUDES` 并传播 `EngineEnTT`，否则项目只能看到原手工列出的少数 Public 目录。
- `Project::SaveProject` 的 JSON 生成不得依赖容易产生歧义的深层 initializer list；`runtime`、`modules`、`editor`、`build` 改为显式 `json::object()`/`json::array()` 构造，保证 Editor 保存后 `.dsmproj` 结构稳定。
- `BehaviourInvocationList::CommitNextPhase()` 不得用空的 `m_Next` 覆盖 `m_Current`。迁移后的第一版实现因此只在首帧执行 Behaviour，表现为 DLSS 测试对象不移动；最终实现跨阶段保留当前项、追加新增项并排序，再由安全边界压缩失效项。

## 决策记录 (Decision Log)

1. **原生 EnTT 作为唯一 ECS。** 原因：避免第二套组件池和查询系统；不采用自建 ECS。
2. **单模块三公共目录。** 原因：保持单一 ownership 和构建目标，同时按消费者限制 include；不拆 FrameworkEcs/FrameworkModel。
3. **World 作为完整世界根。** 原因：统一 ECS、Behaviour、结构操作和销毁生命周期；不保留第二套完整世界类型或公开 Behaviour 服务。
4. **EcsView 仅作轻量 ECS 访问视图。** 原因：View/Each/Get 直接转调 EnTT，公共 Registry 只读并保留原生查询能力；不公开可变 registry，不采用 EcsAccess 桥或独立 ECS World 类型。
5. **World 只由 EngineRuntime 创建。** 原因：防止项目拥有不受管理的运行时；不由项目构造。
6. **Behaviour 面向对象但数据留在 ECS。** 原因：保留项目开发体验且不复制权威数据；不强制所有项目逻辑纯 ECS。
7. **Behaviour 类型表按 World 隔离。** 原因：多 World 与测试天然隔离；不采用进程级注册表。
8. **显式阶段、稳定调用列表和私有待清理队列。** 原因：保证确定性并防止遍历失效；Behaviour 固定按 `updateOrder` 升序、同值按 `attachSequence` 升序执行，不依赖容器偶然顺序。
9. **Render 数据归 Render。** 原因：框架不依赖 D3D12，渲染提取拥有独立连续数据；不让渲染反向持有场景句柄。
10. **AssetId 与组件分离。** 原因：避免热组件共享所有权；不把资源 shared_ptr 放入 ECS。
11. **场景语义组件与资源解析分离。** 原因：让 Assets/Render 决定资源生命周期；不在 Framework 加载资源。
12. **第一阶段允许主工程损坏。** 原因：防止为临时编译通过恢复 Scene 或加入兼容层。
13. **项目模块按 owner 管理 Behaviour，卸载使用幂等入口。** 原因：避免卸载后仍执行模块代码；`World::UnloadModule` 统一封装标记与清理，在活跃阶段或清理回调中返回 Pending，在无活跃调用的边界立即完成，Shutdown 兜底。多 World 全部 Ready 后 EngineRuntime 才卸载 DLL，避免调用者遗漏步骤、递归清理或在无更新时永久等待。
14. **公共头使用不等于静态模块依赖。** 原因：符合产品目标不得依赖内部静态模块的构建规则；Editor/项目只经 Runtime/SDK 接入。
15. **项目侧即时语义，复杂机制私有化。** 原因：World/GameObject 创建与组件增删直接使用真实 EnTT entity 和引用；EntityLifecycleState 提供 O(1) pendingDestroy 判断，PendingDestroyQueue 只安排安全边界清理，无需向外部暴露命令、token 或生成配方。
16. **父销毁的子树逻辑失效必须同步，物理清理按调用上下文决定。** 原因：调用 Destroy 后后代不能继续被当作有效对象或重新挂接；空闲时返回前清理，活跃回调中保留原层级到最近边界，以稳定生成子先父后顺序并避免删除正在执行的回调对象。
17. **生命周期回调必须支持安全重入。** 原因：客户端可能在 OnDisable/OnDetach 创建独立对象或销毁其他对象；Runtime 只跨回调复制稳定身份，不持有 registry/hierarchy 容器引用，回调返回后重新解析状态，从而无需禁止合法结构操作或重新引入公开命令系统。
18. **普通 ECS 系统严格数据化，结构操作独占化。** 原因：普通 SystemContext 不提供 World 或结构入口，数据系统只写组件与事件；专用结构系统在全部数据系统结束后独占调用 World/GameObject 即时 API，避免命令系统回流并保持清晰的执行职责边界。
19. **第一阶段不实现并行调度，也不实现 Render 插值。** 原因：当前运行时为单线程串行执行，世界与即时结构 API 只要求该执行线程访问；Render 直接使用每阶段维护后的最新 WorldTransformData，避免提前引入无消费者的插值状态。后续需要并行或物理插值时再独立设计。
20. **GameObject 组件使用单一访问策略。** 原因：普通玩法组件默认拥有 readable/writable/allowAddRemove 三项能力，新增组件只增加种类映射；基础组件按职责声明 readable、writable、allowAddRemove，Get/TryGet 根据策略自动返回可变或 const 引用，避免多套列表和只读专用接口漂移。
21. **对象启停按层级继承，但保留自身开关。** 原因：父级关闭必须让整棵子树最终停用并触发 Behaviour 生命周期，但不能覆盖子对象、Behaviour 或渲染组件自己的开关，否则重新启用时无法恢复原配置；Render 只按最终状态过滤，不改写组件数据。
22. **Behaviour 异常在单实例回调边界隔离。** 原因：项目代码异常不能让其他 Behaviour、owner 计数或清理流程半途停止；状态先标记、错误后报告、清理逐回调捕获，失败实例按安全边界移除，诊断通过每个 World 注入的接收器交给 EngineRuntime。
23. **组件改为每 World 运行时注册，删除封闭枚举。** 原因：项目组件不能要求修改 FrameworkTypes/ComponentAccess 后重编运行时；组件作者通过 RegisterComponent<T> 生成类型擦除操作，GameObject/Behaviour 只按 typeid/ComponentTypeId 查当前 World 的 ComponentRegistry，卸载模块时按 owner 移除全部实例后再注销。
24. **Render 提取与资源解析分离。** 原因：Render 只在 LateUpdate 后通过 EcsView 读取组件并写 RenderWorldData；资源通过 AssetRegistry 的稳定键与 AssetId 解析，热组件与提取中间数据都不持有逐实例 shared_ptr。
25. **Project 不拥有 World。** 原因：EngineRuntime 保留唯一 World 所有权；Project 的收发接口接收目标 World，先解析并验证完整文档，再清空和写入，未知 Behaviour、未知项目组件或无效 payload 使整次加载在修改现有 World 前失败。
26. **项目 SDK 自动开放所有引擎 Public。** 原因：项目需要正常定义和注册自定义组件，不应维护 `sourceEcs` 等特殊开关；SDK 汇总静态运行时模块的 Public include 和 EnTT，项目仍只链接 DSMEngineRuntime，不直接依赖内部静态模块 target。
27. **项目 DLL 卸载必须销毁 EnTT storage。** 原因：实例数为零仍无法保证 registry 不持有项目 DLL 中的析构函数指针；owner 清理调用 registry.reset(typeHash) 后再注销类型，显式 UnregisterComponent 执行同一规则。
28. **场景往复验证使用 Runtime 持有的同一 World。** 原因：项目 Behaviour 类型已在当前 World 的 GameplayState 注册，临时另建 World 无法无成本复制类型表；测试模式在同一 World 完整保存、清空、加载并核对 Entity、内建组件、Behaviour 与项目组件。
29. **稳定调用列表跨阶段保留现有项。** 原因：新增项进入下一阶段不意味着当前项只执行一帧；CommitNextPhase 必须合并新增项并保留当前项，失效项由 Compact 在安全边界清理。
30. **项目描述 JSON 显式构造。** 原因：深层 initializer list 曾把 `runtime` 错误写成数组，导致 Host 无法加载项目；Project 序列化器必须按字段显式构造 JSON 对象和数组。

## 结果与复盘 (Outcomes & Retrospective)

两个阶段均已完成：旧 Scene 模块与调用路径已删除；`DSMFramework` 成为唯一 World/ECS 生命周期根；Render 使用独立 RenderWorldData 与 AssetRegistry；Project 使用新文档模型保存/恢复内建组件、Behaviour、资源和项目定义组件；EngineRuntime 管理固定步与 Render 提取；Editor 和 RenderLab 只通过公共边界访问 World。

剩余风险与后续：

- 未进行自动像素截图或人工 GUI 操作复核；Debug/Release 构建、双 Host、Forward/Deferred 实际帧循环及 Render 提取计数均已自动通过，视觉外观仍需人工抽查。
- 历史 `.dsmscene` 中的 `dsm.scene.*` / `class DSM::*` 键仍可被新 Project 解析并写回新稳定键，这是内容数据迁移能力，不代表存在旧 C++ Scene API。
- 项目自定义组件当前面向支持 /MD、同一 MSVC STL 与稳定 ABI 的项目 DLL；若未来需要跨编译器 ABI，仍需另行设计稳定的项目组件二进制协议。

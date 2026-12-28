# Framework 与 ECS 全量重构

状态：draft | 最后更新：2026-12-28
当前里程碑：计划评审
下一步：等待用户批准第一阶段实施
阻塞与待确认：本计划尚未批准执行；第一阶段完成后主工程允许暂时无法完整构建
最近一次有效验证：尚未执行
本轮需要先读的文件：`AGENTS.md`、`PLANS.md`、本计划「1-A」「2-A」「验证」；编码时再读目标模块源码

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
│  │     ├─ EntityInfo.h
│  │     ├─ Hierarchy.h
│  │     ├─ Transform.h
│  │     ├─ Camera.h
│  │     ├─ Light.h
│  │     └─ MeshRenderer.h
│  ├─ Ecs/
│  │  ├─ Ecs.h
│  │  ├─ WorldFactory.h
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
│  │  ├─ EntityLifecycle.h
│  │  ├─ EntityAccess.cpp
│  │  ├─ SystemScheduler.h/.cpp
│  │  ├─ HierarchySystem.h/.cpp
│  │  └─ TransformSystem.h/.cpp
│  └─ Gameplay/
│     ├─ GameObject.cpp
│     ├─ GameObjectComponentAccess.h/.cpp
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

同库存、显式选择源码 ECS 的项目系统可作为独立开发目标加入 `Public/Ecs`；默认项目 SDK 不提供该路径。

#### A3. 文件职责

| 文件 | 职责 |
|---|---|
| `Public/Common/FrameworkTypes.h` | `WorldHandle`、`EntityId`、`AssetId`、阶段和组件种类。 |
| `Public/Common/ComponentAccess.h` | 内置组件到 `ComponentKind` 的映射及 Framework/GameObject 组件概念，不依赖 EnTT。 |
| `Public/Common/Component/*.h` | 可存入 EnTT 的普通数据组件，同时供 Render 提取和 Gameplay 使用。 |
| `Public/Ecs/WorldFactory.h` | 世界创建函数。 |
| `Public/Ecs/EcsView.h` | 由引擎模块通过 WorldHandle 主动构造的 ECS 访问视图和 `Registry()`。 |
| `Public/Ecs/Entity.h` | 实体值句柄与内置组件直接访问。 |
| `Public/Ecs/System.h` | 阶段、系统上下文和系统描述。 |
| `Public/Ecs/Ecs.h` | 引擎 ECS 调用方聚合头，不进入项目 SDK。 |
| `Public/Gameplay/World.h` | 完整世界句柄、实体/Behaviour 操作、阶段驱动和销毁。 |
| `Public/Gameplay/GameObject.h` | 实体创作投影。 |
| `Public/Gameplay/Behaviour.h` | Behaviour 生命周期与注册结果。 |
| `Public/Gameplay/Framework.h` | 项目侧聚合头，不包含 Ecs/EnTT。 |
| `Private/World/*` | 组合 ECS/Gameplay，管理唯一世界表、阶段和统一销毁。 |
| `Private/Ecs/*` | 唯一 registry、实体生命周期标记、实体访问、系统调度、层级和 Transform。 |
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

    enum class ComponentKind : uint32_t
    {
        EntityInfo = 1,
        Hierarchy,
        LocalTransform,
        WorldTransform,
        Camera,
        Light,
        MeshRenderer,
        BehaviourSet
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
        // 立即标记失效；生命周期关闭和 registry.destroy 在安全边界完成。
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

`World::CreateEntity` 与 `World::CreateGameObject` 创建同一种完整实体：都立即写入私有 `EntityLifecycleState` 以及公共基础组件 `EntityInfo`、`Hierarchy`、`LocalTransformData`、`WorldTransformData`；`CreateGameObject` 只是额外返回 GameObject 句柄，不创建第二份对象状态。`BehaviourSet` 在首次 AddBehaviour 时加入。`World::DestroyEntity` 与 `GameObject::Destroy` 必须进入同一子树失效和延迟清理路径。

文件：`Public/Ecs/WorldFactory.h`

```cpp
namespace DSM
{
    // 只有 EngineRuntime 或引擎测试调用；项目 SDK、Editor 不包含该目录。
    World CreateWorld();
}
```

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
    struct CameraData;
    struct LightData;
    struct MeshRendererData;

    template <typename T>
    concept FrameworkComponent = requires
    {
        ComponentKindOf<std::remove_cvref_t<T>>();
    };

    // GameObject 只允许增删可选玩法组件，基础/内部组件由 World 管理。
    template <typename T>
    concept GameObjectComponent =
        std::same_as<std::remove_cvref_t<T>, CameraData> ||
        std::same_as<std::remove_cvref_t<T>, LightData> ||
        std::same_as<std::remove_cvref_t<T>, MeshRendererData>;
}
```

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
        void SetEnabled(bool enabled) const;

        GameObject GetParent() const noexcept;
        void SetParent(GameObject parent) const;
        size_t GetChildCount() const noexcept;
        GameObject GetChild(size_t index) const noexcept;
        std::vector<GameObject> GetChildren() const;

        template <FrameworkComponent T>
        bool Has() const noexcept;
        template <FrameworkComponent T>
        T* TryGet() const noexcept;
        template <FrameworkComponent T>
        T& Get() const;

        // 立即在真实 registry 中添加并返回引用。
        template <GameObjectComponent T, typename... Args>
        T& AddComponent(Args&&... args) const;

        // 立即 emplace_or_replace 并返回引用。
        template <GameObjectComponent T, typename... Args>
        T& SetComponent(Args&&... args) const;

        template <GameObjectComponent T>
        void RemoveComponent() const;

        // 立即令自身及全部后代 IsValid=false 并进入私有待销毁队列；实际销毁在安全边界。
        void Destroy() const;

    private:
        WorldHandle m_World{};
        EntityId m_Entity{};
    };
}
```

`Hierarchy` 组件内部仍保存 `EntityId` 列表；`GameObject::GetChildren()` 是项目侧低频快照，返回包装后的 `vector<GameObject>`，避免暴露可被结构操作失效的 span。需要批量或高频遍历子节点时，引擎系统直接使用 `Hierarchy` 和 EcsView。

父 GameObject Destroy 是递归子树操作：调用返回前，父节点和全部后代都标记为 `pendingDestroy`，所有 `IsValid()` 立即为 false；原始父子关系保留到安全边界，用于按子先父后清理。待销毁子树中的节点禁止作为子节点重新挂接，也禁止把任何有效节点挂到 pendingDestroy 父节点下；重复 Destroy 不增加清理项，也不重复执行 Behaviour 生命周期或 owner 计数。清理完成后，父节点 children 镜像、根集合记录、BehaviourSet 和 registry entity 一并移除。

Behaviour 的注册、增加、查询和移除属于 World。GameObject 的 Add/Set/RemoveComponent 立即修改真实 registry 并返回真实引用；调用后已有组件引用可能失效。Destroy 立即把整棵实体子树标记为无效并进入私有待清理队列。

GameObject 的组件增删只允许 `CameraData`、`LightData`、`MeshRendererData`。`EntityInfo` 只能通过名称、Tag、启停接口修改；`Hierarchy` 只能通过父子接口和清理逻辑维护；`LocalTransformData` 通过真实引用修改；`WorldTransformData` 只由 TransformSystem 写入；`BehaviourSet` 只由 Behaviour 系统维护。这些基础或内部组件不得通过 GameObject 添加、替换或删除。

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
| `PHASE-01` | `World::RunPhase` 固定按：清理上一阶段待处理项 → PreparePhase 固定列表并执行待处理的 Bind/OnAttach/OnEnable → 数据系统 → 独占结构系统 → Behaviour 的 OnStart 与阶段回调 → Behaviour 增删/Disable/Detach/销毁清理 → 内置维护。 |
| `PHASE-02` | 数据系统和结构系统分别在各自集合内按 `order` 升序、同值按 `registrationSequence` 升序执行；`order` 默认 0 且数值越小越先。先完成全部数据系统再启动结构系统，禁止两类重叠执行。 |
| `PHASE-03` | Behaviour 按 `updateOrder` 升序、同值按 `attachSequence` 升序执行；`updateOrder` 默认 0 并在类型注册时确定，实例不得覆盖；`attachSequence` 由 World 单调递增。 |
| `PHASE-04` | 阶段开始前准备的 Behaviour 调用列表供本阶段遍历；阶段中新增进入下一阶段，移除/销毁先标记失效，尚未执行的条目在调用前重新检查；已进入执行的回调必须存活到返回，但对象已失效时不得再发布有效引用或进入后续阶段。 |
| `PHASE-05` | 普通数据系统只读写成组件和输出数据/事件，禁止改变 registry 结构；结构系统在无活跃 EcsView 的独占阶段通过 World/GameObject 即时 API 创建、销毁和增删组件。项目 Behaviour 的即时结构规则保持不变。 |
| `PHASE-06` | Behaviour 移除时先 Enable/Start 状态结算，再 Disable/Detach；多个 Behaviour 按 `attachSequence` 逆序卸载。 |
| `PHASE-07` | 实体子树按子先父后销毁；每个实体先关闭 Behaviour，再销毁 BehaviourSet，最后销毁 EnTT entity。 |
| `PHASE-08` | 完成待处理销毁和 Behaviour 卸载后刷新层级结构与最新 `WorldTransformData`；Render 提取只能在 LateUpdate 返回后读取该矩阵，第一阶段不插值。 |
| `PHASE-09` | 父实体 Destroy 时立即在 EntityLifecycleState 中把自身及全部后代标记 pendingDestroy，并在调用返回前令这些实体的 IsValid 为 false；清理前保留原始 Hierarchy 结构用于收集顺序。 |
| `PHASE-10` | 待销毁子树禁止 SetParent/AddChild 重新挂接；重复 Destroy 必须去重，Behaviour Disable/Detach 与 owner 计数最多执行一次。 |
| `PHASE-11` | 子实体单独 Destroy 只影响自身子树；清理完成后父 children 必须移除该子，根实体同时从 Root 集合移除。 |
| `PHASE-12` | RunPhase 与 Shutdown 只能由 EngineRuntime 在无活跃调用的边界调用；m_Running 或 m_InCleanup 为真时，嵌套 RunPhase 不得执行，Shutdown 必须拒绝并保持 World 不变，同时触发调试断言。 |

阶段伪代码：

```cpp
void WorldState::RunPhase(UpdatePhase phase, float deltaTime)
{
    ProcessPendingCleanup(); // 完成上一阶段标记的销毁、模块卸载与 Detach
    m_Gameplay.PreparePhase(GetEcsView()); // Bind/OnAttach/OnEnable，固定本阶段调用列表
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
    ProcessPendingCleanup(); // 处理 Behaviour 回调中标记的 Destroy 与模块卸载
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

PreparePhase 位于数据系统之前，因此 OnAttach/OnEnable 中对组件数据的修改可被本阶段数据系统读取；结构系统结果只对本阶段随后的 OnStart/阶段回调和内置维护可见，数据系统到下一阶段才能看到。PreparePhase 已执行的 OnAttach/OnEnable 不会再次看到结构系统结果。

`ProcessPendingCleanup()` 执行用户回调期间必须设置 `m_InCleanup=true` 并在结束时恢复。它先处理待销毁实体的 Behaviour 关闭，再调用 `GameplayState::CompletePendingModuleUnloads` 清理其余待卸载实例并注销类型；循环处理本次清理回调中新增的待卸载 owner，直到没有待卸载 owner。两处共用 pendingDestroy、generation 和 pendingRemove 状态，同一实例最多执行一次 OnDisable/OnDetach。清理回调中再次调用 `UnloadModule` 时因 `m_InCleanup` 为真只返回 Pending，禁止递归进入 `ProcessPendingCleanup`。

系统权限约束：

| 编号 | 行为 |
|---|---|
| `STRUCT-01` | 普通 SystemContext 只暴露 EcsView 与 delta；不得暴露 World、可变 registry、Create/RequestDestroy 或组件结构写入口。 |
| `STRUCT-02` | 普通系统只能读取/修改组件数据、写入已有事件缓冲区或输出系统拥有的数据结构；不得创建/销毁实体或增删组件。 |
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
    int siblingOrder{};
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
    uint64_t sourceRevision{};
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
        virtual ~Behaviour() = default;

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

##### Behaviour 调用模型

约束编号：

| 编号 | 行为 |
|---|---|
| `CALL-01` | 固定调用链为 EngineRuntime → World::RunPhase → WorldState::RunPhase；每阶段先由 GameplayState::PreparePhase 执行 Bind/OnAttach/OnEnable，再由 GameplayState::RunPhase → BehaviourSystem::RunPhase → BehaviourInvocationList 执行 OnStart 与阶段回调。 |
| `CALL-02` | 生命周期虚函数只能由 GameplayState/BehaviourSystem 调用；项目代码只能通过 World/GameObject 的 Add、Remove、Destroy 和阶段驱动间接影响调度，禁止手工调用虚回调。 |
| `CALL-03` | EngineRuntime 按固定步长累加器，每个渲染帧执行 0..N 次 FixedUpdate（固定 delta）、1 次 Update（帧 delta）、1 次 LateUpdate（帧 delta）；达到最大追赶次数后丢弃超额累积，避免死亡螺旋。 |
| `CALL-04` | RunPhase(FixedUpdate) 调用 OnFixedUpdate；RunPhase(Update) 调用 OnUpdate；RunPhase(LateUpdate) 调用 OnLateUpdate。PHASE-03 定义的 `(updateOrder, attachSequence)` 是当前调用列表的稳定顺序。 |
| `CALL-05` | RunPhase 外 AddBehaviour 在下一次 PreparePhase 完成 Bind、OnAttach、OnEnable，并在首次阶段回调前执行一次 OnStart；RunPhase 中新增项不进入当前列表，只完成必要 Attach/Enable 后进入下一阶段，下一次 PreparePhase 执行 Start。 |
| `CALL-06` | Remove/Disable 必须先执行一次 OnDisable，再执行一次 OnDetach 并解除身份；未启用实例只执行必要的 Attach/Detach；已执行 OnDetach 的实例禁止再次收到任何生命周期或阶段回调。 |
| `CALL-07` | BehaviourSystem 调用虚函数前必须依次检查 O(1) 实体逻辑状态（registry 有效且 pendingDestroy 未置位）、实例存在、generation 匹配、enabled 为真、pendingRemove 为假；任一失败即跳过。禁止为每个调用项搜索 PendingDestroyQueue。 |
| `CALL-08` | 已进入执行的回调保持实例存活直到返回；若回调期间实体或子树被 Destroy，当前回调可安全收尾，但对象不得再作为有效引用发布，其后续阶段和其他已失效调用项全部跳过。 |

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
| `REENT-07` | Destroy 只做子树逻辑失效和待清理入队，真实 Disable/Detach、BehaviourSet 移除与 registry.destroy 必须等当前批次所有用户回调返回后执行。 |
| `REENT-08` | 所有即时结构操作必须发生于当前没有原始 EcsView view 迭代的上下文；Behaviour 生命周期和稳定调用列表满足该条件，原始 EcsView::Each 不满足，仍禁止在其内部改变结构。 |
| `REENT-09` | 回调返回后只在重新解析并验证状态成立时继续执行内部操作；禁止因回调中的创建、销毁或组件增删而使用缓存指针、迭代器或旧 generation 推进清理。 |

##### Behaviour 注册、注销与项目模块卸载

约束编号：

| 编号 | 行为 |
|---|---|
| `BEH-01` | Behaviour 类型表属于当前 WorldState 的 GameplayState，不跨 World 共享工厂、顺序或实例计数。 |
| `BEH-02` | 注册必须校验非空稳定名、唯一稳定名、唯一运行时类型、非空 owner、工厂非空和异常；World 正在 RunPhase、清理回调或其他活跃调用中时返回 `WorldRunning`。失败不覆盖已有类型。 |
| `BEH-03` | 注册成功分配单调递增的 `registrationSequence`；注销后重新注册不恢复旧序号。 |
| `BEH-04` | AddBehaviour 立即校验类型、owner、多实例规则并登记实例，但不加入当前阶段调用列表；Remove 立即标记失效，阶段边界执行 Disable/Detach；实例记录 `attachSequence` 和 owner。 |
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

    // WorldState.h 先包含 PendingDestroyQueue.h、EcsState.h、GameplayState.h；
    // 下列成员均为完整类型，不依赖前置声明持有值成员。
    class WorldState final
    {
    public:
        WorldState();
        ~WorldState();

        EcsView GetEcsView() noexcept;
        // 立即创建真实 entity。
        EntityId CreateEntity(std::string_view name);
        // 同步标记自身及全部后代逻辑失效，实际清理延迟到安全边界。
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

`WorldTable` 只作为 `WorldTable.cpp` 内的函数局部静态实例存在。它仅用于公开句柄的创建、复制、释放，以及每次公开 World/GameObject API 调用边界的一次解析；第一阶段假定单线程，不添加锁。禁止在原始 EcsView 遍历、逐实体或逐组件访问、Behaviour 批量遍历中逐项解析。公共头不定义可变全局变量，不设置 `g_ActiveWorld`/`g_ActiveScene`。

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
        template <typename T>
        bool RegisterBehaviour(std::string_view stableTypeName);
        template <typename T>
        void AddBehaviour(EcsView& world, EntityId entity);
        template <typename T>
        T* TryGetBehaviour(EcsView& world, EntityId entity) noexcept;
        template <typename T>
        void RemoveBehaviour(EcsView& world, EntityId entity);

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
        BehaviourRegistry m_Types{};
        BehaviourSystem m_System{m_Types};
        std::unordered_map<std::string, uint32_t> m_LiveByOwner{};
        std::unordered_set<std::string> m_UnloadingOwners{};
        BehaviourInvocationList m_Invocations{};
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
            bool enabled{true};
            bool started{false};
            bool pendingAttach{true};
            bool pendingRemove{false};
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
        // 从根到叶批量写 WorldTransformData，不在 getter 中递归父链。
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
11. CreateEntity/CreateGameObject 必须创建同一组基础组件且不建立第二份对象状态；GameObject 的 Add/Set/RemoveComponent 只能接受 CameraData、LightData、MeshRendererData，禁止增删或替换 EntityInfo、Hierarchy、Local/WorldTransform、BehaviourSet 和私有生命周期组件；可选组件操作必须立即修改真实 registry 并返回真实引用；禁止公开可变 `Registry()`。DestroyEntity 与 GameObject::Destroy 共用同一失效和清理路径。
12. `EcsView::MutableRegistry()` 必须是私有实现细节，只能由内联 View/Each/Get 模板使用；禁止其他公共方法返回它。
13. 必须满足 `ENTITY-01` 至 `ENTITY-04`；pendingDestroy 存放在同一 registry 的私有 EntityLifecycleState 组件中，`IsValid`、Behaviour 调用检查和去重直接读取该 bool，禁止查询待清理 vector。Destroy 必须立即令整棵子树的逻辑 IsValid 为 false；清理前保留原始 Hierarchy，Behaviour 的 Disable/Detach、子先父后清理和 registry.destroy 只能在安全边界执行。
14. 必须满足 `BEH-01` 至 `BEH-10`；项目卸载不得在存活实例或待处理 Attach/Detach 存在时完成。
15. `Public/Gameplay` 与 `Public/Common` 不得包含 EnTT、Ecs 头或私有状态；`Public/Gameplay/World.h` 不得声明、前置声明或提及 `EcsView`。
16. 引擎实现之外不得取得 `WorldState*`、`EcsState*` 或 registry 所有权；原生访问只能显式构造 `EcsView(WorldHandle)`。
17. `WorldTable` 的哈希解析不得出现在 EnTT view、逐实体或逐组件访问及 Behaviour 批量遍历的内层；RunPhase 内每次公开 World/GameObject API 调用至多解析一次，禁止跨调用反复解析。
18. 不得添加进程级活动 World、Behaviour 注册表或其他可变全局状态。
19. 组件资源引用使用 `AssetId`，不得在热组件中拥有 Mesh、Material 或 Model 的 `shared_ptr`。
20. 新增 Behaviour 必须进入下一阶段调用集合；当前阶段未执行的条目在调用前检查实体有效性和 generation，失效项跳过并在安全边界压缩。
21. pendingDestroy 子树禁止 SetParent/AddChild 重新挂接，也禁止把有效节点挂到 pendingDestroy 父节点下；跨 World 父子引用必须拒绝。重复 Destroy 以 EntityLifecycleState 为去重真源，Behaviour 生命周期和 owner 计数最多执行一次。
22. 子实体单独 Destroy 只能影响自身子树；清理完成后必须从父 children、Root 集合与 PendingDestroyQueue 中移除对应记录，实体销毁同时带走其 EntityLifecycleState。
23. 必须满足 `CALL-01` 至 `CALL-08`；项目代码不得直接调用生命周期虚函数，EngineRuntime 必须遵循固定步 0..N、Update 1、LateUpdate 1 的调度模型，BehaviourSystem 必须在调用前执行完整有效性检查。
24. 必须满足 `REENT-01` 至 `REENT-09`；生命周期调用前只能复制稳定身份，禁止跨用户回调保存容器引用或迭代器，回调返回后必须重新校验实体、generation 和 pendingDestroy。
25. 必须满足 `STRUCT-01` 至 `STRUCT-06`；普通 SystemContext 不得获得世界或结构入口，数据系统与结构系统分集合排序，全部数据系统结束后结构系统才能独占执行；第一阶段全部阶段与结构操作串行，不实现并行调度或跨线程支持。

#### B4. 命名与清理

1. `DSMFramework` 源码禁止出现：`SceneImpl`、`SceneFacade`、`SceneHandle`、`GameObjectImpl`、`ObjectHandle`、`ComponentHandle`、`ComponentTypeId`、`IComponent`、`ComponentOperations`、`ResolveComponentFacade`、`EcsAccess`、`NativeScript`、`NativeScriptComponent`、`CommandBuffer`、`CommandBatch`、`SpawnToken`、`SpawnArchetype`、`ImmediateGameObject`。
2. 禁止出现 `Legacy`、`Compatibility`、`OldScene`、`SceneBridge` 等兼容命名。
3. 禁止保留旧 Scene 文件再逐步删除；必须一次完成。

#### B5. 第一阶段验证门槛

1. 实现并运行 `Framework/Tests/CMakeLists.txt` 的独立配置，不配置根工程完整构建。
2. `DSMFrameworkTests` 必须覆盖：
   - `ARCH-03`/`ARCH-04`：World 唯一所有权、每个 World 单一 registry、无第二张表；`World.h` 不提及 EcsView；公共 `Registry()` 返回 const，数据写入通过 View/Each/Get。
   - `ARCH-07`：同时创建两个 World 时 registry、实体 ID 失效范围和销毁互不影响。
   - `EcsView::View/Each/Has/TryGet/Get` 直接转调 EnTT；自定义组件无需 ComponentKind 即可查询和更新。
   - `ARCH-09`：公共 API 无法取得可变 registry；World/GameObject 创建和组件增删立即生效并返回真实引用，Destroy 立即失效但清理延迟到安全边界。
   - CreateEntity 与 CreateGameObject 生成相同基础组件且共用 Destroy/DestroyEntity 路径；BehaviourSet 只在首次 AddBehaviour 时加入。
   - 编译期验证 GameObject 只能 Add/Set/Remove CameraData、LightData、MeshRendererData；基础/内部组件无法通过 GameObject 模板接口增删替换。
   - `ENTITY-01` 至 `ENTITY-04`：pendingDestroy 保存在 EntityLifecycleState bool 中且检查不搜索队列；Destroy 后 World::IsEntityValid、GameObject/Entity IsValid 与 EcsView::Contains 立即为 false，而原生 `Registry().valid` 在清理前仍可为 true；World/EcsView 逻辑存活数排除 pendingDestroy，诊断计数和清理后计数一致；World/EcsView 自身的 IsValid 仍只表示世界句柄有效。
   - Behaviour 内 CreateGameObject 后立即 AddComponent/SetComponent 并修改返回引用，同一回调立即 Get 可观察数据；AddBehaviour 实例在下一阶段执行。
   - Destroy 调用后 GameObject/Entity 的 IsValid 立即为 false，当前回调对象存活到返回，安全边界完成子先父后与 Behaviour 卸载。
   - 父 Destroy 后全部后代立即 IsValid=false；清理前 Hierarchy 仍可收集子树，边界完成后父 children 与 Root 镜像正确更新。
   - pendingDestroy 子树拒绝重新挂接；父子/后代重复 Destroy 去重；子实体独立 Destroy 不影响父对象。
   - Behaviour 使用稳定调用列表：本阶段新增项不执行，移除/销毁项按 generation 跳过，当前回调对象保持存活到返回。
   - `ARCH-05`：Gameplay-only target 不能调用 `CreateWorld()`。
   - `PHASE-01` 至 `PHASE-12`：阶段顺序、调用列表有效性、整棵子树立即失效、去重、禁止重新挂接、逆序卸载、子先父后、最新 Transform 维护和禁止嵌套 RunPhase/Shutdown；Behaviour 验证 updateOrder 默认 0、数值小者先行、同值按 attachSequence 升序且实例不能覆盖类型顺序。
   - 系统登记：无效 World、空名称、空函数或 World 正忙返回 false；数据/结构系统分别验证 order 默认 0、数值小者先行、同值按 registrationSequence 升序。
   - `BEH-01` 至 `BEH-10`：重复注册、空工厂、工厂异常、存活实例阻止注销、完整卸载顺序、未知类型加载失败、身份 Bind/Unbind 和 generation 检查、当前回调存活及后续回调跳过。
   - `BEH-06` 模块卸载：无活跃调用时立即返回 Ready 且生命周期只执行一次；RunPhase 或同步清理回调中再次调用返回 Pending 但不递归清理；外层清理完成后重新调用返回 Ready；停止运行后不依赖 RunPhase；完成后可重新注册 owner；重复调用不重复 Disable/Detach 或计数；Shutdown 清空全部待卸载状态，多 World 必须全部 Ready 才允许卸载 DLL。
   - `CALL-01` 至 `CALL-08`：调用链唯一入口、0..N 固定步、阶段回调映射、Attach/Enable/Start/Disable/Detach 次数与时机、调用前检查顺序、销毁后不再回调。
   - `REENT-01` 至 `REENT-09`：OnDisable 创建独立对象、OnAttach/Enable 新增 Behaviour 进入下一列表、对 pendingDestroy self 的结构操作拒绝、当前回调 Get 可用、回调返回后旧引用不被使用。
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
| `Engine/BuildSystem` | 固定按 `ARCH-02` 配置：只有静态运行时模块依赖 `DSMFramework`；Editor 链接 `DSMEngineRuntime`，项目通过 `DSMEngineProjectSdk`/`DSMEngineRuntime` 接入，只加入 Common/Gameplay include。 |
| `Runtime/Assets` | 提供 `AssetId` 到 Mesh、Material、Model 的解析和稳定句柄；不把资源所有权放回 Framework 组件。 |
| `Runtime/Render` | 依赖 `DSMFramework` 并包含 `Public/Ecs`；从 World 的 ECS 视图直接查询并生成 Render 独占数据。 |
| `Runtime/Project` | 使用 ECS/Gameplay/Common；删除代理和类型擦除操作表；保存/恢复普通组件、层级、Behaviour 稳定类型与配置。 |
| `Runtime/EngineRuntime` | 只持有 World 所有权集合（一个或多个独立 World）；创建并接管世界，按固定步累加器执行 0..N 次 FixedUpdate、1 次 Update、1 次 LateUpdate；每个阶段固定为数据系统 → 独占结构系统 → Behaviour，然后触发 Render 提取。 |
| `Editor` | 链接 `DSMEngineRuntime`，只使用 Common/Gameplay；选择保存世界句柄和 EntityId；Behaviour 操作走 World。 |
| `Projects/PBR` | 只使用 Gameplay/Common；旧脚本迁移为新 Behaviour 项目接口。 |
| 测试工具 | 增加序列化往返、headless、渲染截图和 CMake 边界检查。 |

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
7. 完成 PBR 项目。
8. 执行完整验证与清理。

每个阶段只构建受影响的最小 target；同一批 CMake 修改只配置一次。

#### B3. 模块约束

`Engine/BuildSystem`：

1. 只有 Render、Project、EngineRuntime 等静态运行时模块可依赖 `DSMFramework`。
2. 禁止将 `DSMFramework` 写入 `DSMEditor`、`DSMImGui`、Host 或项目模块依赖。
3. Editor 只链接 `DSMEngineRuntime`；项目和项目 SDK 通过 `DSMEngineRuntime` 接入。
4. Editor 与项目只允许 Common/Gameplay include；禁止 Public 根目录和 Ecs。

`Runtime/Render`：

1. 必须由引擎模块显式构造 `EcsView ecs{world.GetHandle()}` 并使用 `ecs.View/Each` 或只读 `ecs.Registry()` 的原生 view。
2. 禁止包含 Gameplay 或调用 GameObject 逐实体提取。
3. 禁止保留 SceneRenderSnapshot 类型或其改名版本。
4. 渲染数据禁止保存 GameObject、组件引用、EnTT view 或内部指针。
5. 禁止逐实例复制资源 `shared_ptr`；使用 AssetId 对应稳定资源句柄/索引。
6. 第一阶段直接使用最新 `WorldTransformData`，禁止新增 PreviousWorldTransform、RenderAlpha 或固定步到渲染帧的插值路径。

`Runtime/Project`：

1. 禁止恢复 `IComponent`、`ComponentOperations` 或组件实例 ID。
2. 长期文件保存稳定文档 ID，不保存 EnTT entity 原始值。
3. 满足 `BEH-08`：未知 Behaviour 类型导致整次加载失败。
4. Behaviour 配置验证完成后在 World 未运行边界挂接；加载中不得执行 Start。
5. 不保存 Behaviour 指针，只保存稳定类型名和项目编解码数据。

`Runtime/EngineRuntime`：

1. 通过 World/WorldHandle 持有零个或多个独立 World，每个 World 都是其 registry、GameplayState 和生命周期唯一根；不得把 ECS 或 Behaviour 拆成独立服务集合。
2. 不得绕开 World 另行保存 EcsView、BehaviourRegistry、BehaviourSystem 或 GameplayRuntime。
3. 游戏阶段只调用 World::RunPhase；必须实现 CALL-03 的固定步累加和最大追赶限制；Render 提取在阶段返回后执行，不放入 RunPhase。
4. 项目 API 只返回 WorldHandle、GameObject、EntityId 或稳定句柄。
5. 项目卸载必须完成 `BEH-06`：对所有持有该 owner 注册的 World 调用 `World::UnloadModule`；运行中在帧收尾推进，暂停或停止时在无活跃回调的同步入口推进。任一 World 返回 Pending 时保持 DLL 加载，全部返回 Ready 后才通知 Editor 卸载。
6. 必须按 STRUCT-03..06 分离数据系统与结构系统：全部数据系统结束后，结构系统独占运行，再由 Behaviour 执行。

`Editor`：

1. 禁止包含 Private、Public 根目录或 Ecs；只使用 Common/Gameplay。
2. Behaviour 增删查只通过 World，不直接修改 BehaviourSet。
3. Inspector 绘制一个组件时先取得引用，整块面板复用；不得逐属性全局解析。
4. 删除 NativeScriptDrawer，不保留旧名转发。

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
cmake --preset pbr
cmake --build --preset pbr-debug
cmake --build --preset pbr-release
python Engine\Tools\dsm.py validate Projects\PBR\PBR.dsmproj
.\Engine\Binaries\Debug\DSMEngine.exe --project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json --validate-runtime
.\Engine\Binaries\Debug\DSMEditorHost.exe --headless --validate-project Projects\PBR\PBR.dsmproj --runtime-manifest Projects\PBR\Binaries\Debug\PBR.runtime.json
```

人工检查：

- Editor 打开、保存、关闭并重新打开 PBR 场景，层级和组件值一致。
- Render 结果与场景中的网格、相机和灯光一致。
- 保存/加载恢复层级、Transform、Camera、Light、MeshRenderer 和 Behaviour 类型。
- Behaviour 生命周期只在完整加载后开始。
- 运行时销毁父对象后，整棵子树立即失效；安全边界后层级镜像、Registry 与 Behaviour owner 计数全部归零。
- 运行中卸载项目先返回 Pending，阶段边界完成清理后再次调用返回 Ready；暂停或停止后无需 RunPhase 即可完成卸载，Pending 期间不会卸载 DLL。
- 数据系统阶段无法取得 World/结构入口；结构系统总在全部数据系统之后独占执行并成功消费生成/销毁请求。
- Render 使用 LateUpdate 收尾后的最新 WorldTransformData，不包含 PreviousWorldTransform、RenderAlpha 或插值路径。
- Editor、Host 和项目模块依赖中没有 `DSMFramework`；只存在允许的 include 路径。
- Render 数据不引用 GameObject、World 或内部状态。
- 代码和 CMake 中不存在旧 Scene、EcsAccess、自建查询框架或兼容层。

所有耗时命令将完整日志写入 `.tmp/verification/`；结论只记录退出码、摘要和首个可操作错误。

当前计划尚未批准实施，以上验证尚未执行。

## 进展 (Progress)

- [x] 读取 `AGENTS.md`、`PLANS.md` 和现有模块结构。
- [x] 完成两阶段 ExecPlan。
- [ ] 用户批准实施。
- [ ] 第一阶段：删除 Scene，实现 Framework。
- [ ] 第二阶段：迁移所有调用方并完成全量验证。

## 意外与发现 (Surprises & Discoveries)

- `DSMScene` 同时被 Render、Project、Editor 和项目 SDK 直接引用，因此第一阶段必须允许主工程暂时无法完整构建。
- 当前 NativeScript 与组件代理、实例 ID 和序列化类型擦除耦合，不作为新 Behaviour 实现基础。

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
16. **父销毁的子树逻辑失效必须同步，物理清理可以延迟。** 原因：调用 Destroy 后后代不能继续被当作有效对象或重新挂接；保留原层级到安全边界可稳定生成子先父后顺序并避免删除正在执行的回调对象。
17. **生命周期回调必须支持安全重入。** 原因：客户端可能在 OnDisable/OnDetach 创建独立对象或销毁其他对象；Runtime 只跨回调复制稳定身份，不持有 registry/hierarchy 容器引用，回调返回后重新解析状态，从而无需禁止合法结构操作或重新引入公开命令系统。
18. **普通 ECS 系统严格数据化，结构操作独占化。** 原因：普通 SystemContext 不提供 World 或结构入口，数据系统只写组件与事件；专用结构系统在全部数据系统结束后独占调用 World/GameObject 即时 API，避免命令系统回流并保持清晰的执行职责边界。
19. **第一阶段不实现并行调度，也不实现 Render 插值。** 原因：当前运行时为单线程串行执行，世界与即时结构 API 只要求该执行线程访问；Render 直接使用每阶段维护后的最新 WorldTransformData，避免提前引入无消费者的插值状态。后续需要并行或物理插值时再独立设计。

## 结果与复盘 (Outcomes & Retrospective)

尚未实施，暂无结果。执行后记录最终文件、删除验证、测试与构建矩阵、渲染/Editor 运行结果、偏差、剩余风险和性能测量建议。

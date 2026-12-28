#include "Ecs.h"
#include "Framework.h"
#include "Ecs/EntityLifecycle.h"
#include "World/WorldState.h"
#include "World/WorldTable.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

using namespace DSM;

namespace DSM
{
    struct HealthData
    {
        int value{100};
    };

    template <>
    struct ComponentTraits<HealthData>
    {
        static constexpr std::string_view stableName{"Game.Health"};
        static constexpr GameObjectComponentPolicy gameObject{true, true, true};
    };
}

namespace
{
    struct TestFailure : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

#define CHECK(condition) \
    do { if(!(condition)) { throw TestFailure("CHECK failed: " #condition); } } while(false)

    static_assert(GameObjectMutableComponent<LocalTransformData>);
    static_assert(GameObjectMutableComponent<CameraData>);
    static_assert(!GameObjectAddRemoveComponent<LocalTransformData>);
    static_assert(GameObjectReadableComponent<EntityInfo>);
    static_assert(!GameObjectMutableComponent<EntityInfo>);
    static_assert(std::is_same_v<
        decltype(std::declval<GameObject>().Get<EntityInfo>()),
        const EntityInfo&>);
    static_assert(std::is_same_v<
        decltype(std::declval<GameObject>().Get<LocalTransformData>()),
        LocalTransformData&>);

    struct Velocity
    {
        float value{};
    };

    std::vector<std::string> g_Events;

    class EnabledBehaviour : public Behaviour
    {
    public:
        void OnAttach() override { Mark("attach"); }
        void OnEnable() override { Mark("enable"); }
        void OnStart() override { Mark("start"); }
        void OnUpdate(float) override { Mark("update"); }
        void OnDisable() override { Mark("disable"); }
        void OnDetach() override { Mark("detach"); }

    private:
        void Mark(std::string_view stage)
        {
            g_Events.emplace_back(
                std::string{SelfObject().GetName()} + ":" + std::string{stage});
        }
    };

    class OrderedLowBehaviour final : public Behaviour
    {
    public:
        void OnUpdate(float) override { g_Events.push_back("low"); }
    };

    class OrderedHighBehaviour final : public Behaviour
    {
    public:
        void OnUpdate(float) override { g_Events.push_back("high"); }
    };

    class ThrowingBehaviour final : public Behaviour
    {
    public:
        uint32_t throwMask{};
        bool unknown{};

        void OnAttach() override { Maybe(BehaviourCallback::Attach); }
        void OnEnable() override { Maybe(BehaviourCallback::Enable); }
        void OnStart() override { Maybe(BehaviourCallback::Start); }
        void OnUpdate(float) override { Maybe(BehaviourCallback::Update); }
        void OnDisable() override { Maybe(BehaviourCallback::Disable); }
        void OnDetach() override { Maybe(BehaviourCallback::Detach); }

    private:
        void Maybe(BehaviourCallback callback)
        {
            g_Events.push_back(
                "throw:" + std::to_string(static_cast<int>(callback)));
            if((throwMask & (1u << static_cast<uint32_t>(callback))) != 0)
            {
                if(unknown)
                {
                    throw 17;
                }
                throw std::runtime_error("behaviour failure");
            }
        }
    };

    class DestroySelfBehaviour final : public Behaviour
    {
    public:
        void OnUpdate(float) override
        {
            g_Events.push_back("destroy-self");
            SelfObject().Destroy();
            CHECK(!SelfObject().IsValid());
            EcsView ecs{GetWorld().GetHandle()};
            CHECK(!ecs.Contains(SelfId()));
            CHECK(ecs.Registry().valid(ToEntt(SelfId())));
            CHECK(ecs.Has<EntityInfo>(SelfId()));
            CHECK(ecs.GetPendingDestroyCount() == 1);
            CHECK(GetWorld().GetEntityCount() == 0);
            CHECK(GetWorld().GetPendingDestroyCount() == 1);
        }
        void OnDisable() override { g_Events.push_back("self-disable"); }
        void OnDetach() override { g_Events.push_back("self-detach"); }
    };

    class SecondBehaviour final : public Behaviour
    {
    public:
        void OnUpdate(float) override { g_Events.push_back("second-update"); }
    };

    class UnloadBehaviour final : public Behaviour
    {
    public:
        static inline ModuleUnloadResult result{ModuleUnloadResult::Pending};
        void OnUpdate(float) override
        {
            g_Events.push_back("unload-request");
            result = GetWorld().UnloadModule("project");
        }
        void OnDisable() override { g_Events.push_back("unload-disable"); }
        void OnDetach() override { g_Events.push_back("unload-detach"); }
    };

    class ShutdownReentryBehaviour final : public Behaviour
    {
    public:
        static inline bool createSucceeded{};
        void OnDisable() override
        {
            createSucceeded = GetWorld().CreateGameObject("Reentrant").IsValid();
            g_Events.push_back("shutdown-disable");
        }
        void OnDetach() override
        {
            g_Events.push_back("shutdown-detach");
        }
    };

    class HealthBehaviour final : public Behaviour
    {
    public:
        void OnUpdate(float) override
        {
            if(auto* health = TryGet<HealthData>())
            {
                --health->value;
            }
        }
    };

    void TestWorldIsolation()
    {
        World a = CreateWorld();
        World b = CreateWorld();
        CHECK(a.IsValid() && b.IsValid());
        const EntityId ea = a.CreateEntity("A");
        const EntityId eb = b.CreateEntity("B");
        CHECK(a.IsEntityValid(ea));
        CHECK(b.IsEntityValid(eb));
        CHECK(a.GetEntityCount() == 1);
        CHECK(b.GetEntityCount() == 1);
        a.DestroyEntity(ea);
        CHECK(!a.IsEntityValid(ea));
        CHECK(b.IsEntityValid(eb));
        CHECK(b.GetEntityCount() == 1);
    }

    void TestEntityLifecycleAndHierarchy()
    {
        World world = CreateWorld();
        GameObject parent = world.CreateGameObject("Parent");
        GameObject child = world.CreateGameObject("Child");
        GameObject grandchild = world.CreateGameObject("Grandchild");
        child.SetParent(parent);
        grandchild.SetParent(child);
        auto childrenSnapshot = parent.GetChildren();
        CHECK(childrenSnapshot.size() == 1);
        child.SetParent({});
        CHECK(!child.GetParent().IsValid());
        CHECK(childrenSnapshot.size() == 1);
        CHECK(childrenSnapshot[0].GetEntityId() == child.GetEntityId());
        child.SetParent(parent);
        CHECK(world.GetEntityCount() == 3);
        CHECK(parent.GetChildCount() == 1);
        CHECK(child.GetParent().GetEntityId() == parent.GetEntityId());

        parent.Destroy();
        CHECK(!parent.IsValid());
        CHECK(!child.IsValid());
        CHECK(!grandchild.IsValid());
        CHECK(world.GetEntityCount() == 0);
        CHECK(world.GetPendingDestroyCount() == 0);
        EcsView ecs{world.GetHandle()};
        CHECK(!ecs.Contains(parent.GetEntityId()));
        CHECK(!ecs.Registry().valid(ToEntt(parent.GetEntityId())));
        CHECK(ecs.Registry().view<EntityInfo>().size() == 0);
    }

    void TestGameObjectComponents()
    {
        World world = CreateWorld();
        GameObject object = world.CreateGameObject("Object");
        CHECK(object.Has<EntityInfo>());
        CHECK(object.Has<Hierarchy>());
        CHECK(object.Has<LocalTransformData>());
        CHECK(object.Has<WorldTransformData>());
        CHECK(object.Get<EntityInfo>().name == "Object");

        auto& transform = object.Get<LocalTransformData>();
        transform.position = Math::Vector3{1.0f, 2.0f, 3.0f};
        world.RunPhase(UpdatePhase::Update, 0.016f);
        CHECK(object.Get<WorldTransformData>().sourceRevision != 0);
        auto& camera = object.AddComponent<CameraData>();
        camera.fovY = 1.1f;
        CHECK(object.Has<CameraData>());
        object.RemoveComponent<CameraData>();
        CHECK(!object.Has<CameraData>());
    }

    void TestNativeEcsViewAndCustomComponent()
    {
        World world = CreateWorld();
        GameObject object = world.CreateGameObject("Object");
        WorldState* state = GetWorldTable().Resolve(world.GetHandle());
        CHECK(state != nullptr);
        auto& registry = state->GetEcsState().Registry();
        registry.emplace<Velocity>(ToEntt(object.GetEntityId()), Velocity{3.0f});

        EcsView ecs{world.GetHandle()};
        CHECK(ecs.Contains(object.GetEntityId()));
        CHECK(ecs.Has<Velocity>(object.GetEntityId()));
        CHECK(ecs.TryGet<Velocity>(object.GetEntityId()) != nullptr);
        ecs.Each<Velocity>([](entt::entity, Velocity& velocity)
        {
            velocity.value += 2.0f;
        });
        CHECK(ecs.Get<Velocity>(object.GetEntityId()).value == 5.0f);
        CHECK(ecs.GetEntityCount() == 1);
    }

    void TestRuntimeRegisteredProjectComponent()
    {
        World world = CreateWorld();
        CHECK(RegisterComponent<HealthData>(
            world.GetHandle(),
            {"project"}) == ComponentRegistrationResult::Ok);
        CHECK(world.RegisterBehaviour<HealthBehaviour>(
            "Health", {"project"}) == BehaviourRegistrationResult::Ok);
        GameObject object = world.CreateGameObject("Player");
        auto& health = object.AddComponent<HealthData>();
        health.value = 75;
        CHECK(object.Has<HealthData>());
        CHECK(object.Get<HealthData>().value == 75);
        world.AddBehaviour<HealthBehaviour>(object.GetEntityId());
        world.RunPhase(UpdatePhase::Update, 0.016f);
        CHECK(object.Get<HealthData>().value == 74);
        object.RemoveComponent<HealthData>();
        CHECK(!object.Has<HealthData>());
        object.AddComponent<HealthData>().value = 50;
        CHECK(world.UnloadModule("project") == ModuleUnloadResult::Ready);
        CHECK(!object.Has<HealthData>());
        CHECK(world.TryGetBehaviour<HealthBehaviour>(object.GetEntityId()) == nullptr);
        CHECK(RegisterComponent<HealthData>(
            world.GetHandle(),
            {"project"}) == ComponentRegistrationResult::Ok);
        CHECK(object.AddComponent<HealthData>().value == 100);
    }

    void TestEnableInheritance()
    {
        g_Events.clear();
        World world = CreateWorld();
        CHECK(world.RegisterBehaviour<EnabledBehaviour>(
            "Enabled", {"test"}) == BehaviourRegistrationResult::Ok);
        GameObject parent = world.CreateGameObject("Parent");
        GameObject child = world.CreateGameObject("Child");
        auto& renderer = child.AddComponent<MeshRendererData>();
        renderer.enabled = false;
        child.SetParent(parent);
        world.AddBehaviour<EnabledBehaviour>(parent.GetEntityId());
        world.AddBehaviour<EnabledBehaviour>(child.GetEntityId());
        world.RunPhase(UpdatePhase::Update, 0.016f);
        CHECK((g_Events == std::vector<std::string>{
            "Parent:attach", "Child:attach",
            "Parent:enable", "Child:enable",
            "Parent:start", "Parent:update",
            "Child:start", "Child:update"}));

        g_Events.clear();
        parent.SetEnabled(false);
        CHECK(!parent.IsActiveInHierarchy());
        CHECK(!child.IsActiveInHierarchy());
        CHECK(!parent.IsEnabled());
        CHECK(child.IsEnabled());
        CHECK(!child.Get<MeshRendererData>().enabled);
        CHECK((g_Events == std::vector<std::string>{
            "Child:disable", "Parent:disable"}));

        EnabledBehaviour* childBehaviour =
            world.TryGetBehaviour<EnabledBehaviour>(child.GetEntityId());
        CHECK(childBehaviour != nullptr);
        CHECK(childBehaviour->IsEnabled());
        childBehaviour->SetEnabled(false);
        CHECK(!childBehaviour->IsEnabled());

        g_Events.clear();
        parent.SetEnabled(true);
        CHECK(parent.IsActiveInHierarchy());
        CHECK(child.IsActiveInHierarchy());
        CHECK((g_Events == std::vector<std::string>{"Parent:enable"}));
        CHECK(!childBehaviour->IsActiveAndEnabled());

        g_Events.clear();
        childBehaviour->SetEnabled(true);
        CHECK(childBehaviour->IsActiveAndEnabled());
        CHECK((g_Events == std::vector<std::string>{"Child:enable"}));

        g_Events.clear();
        world.RunPhase(UpdatePhase::Update, 0.016f);
        CHECK(std::count(
            g_Events.begin(),
            g_Events.end(),
            "Parent:start") == 0);
    }

    void TestBehaviourOrdering()
    {
        g_Events.clear();
        World world = CreateWorld();
        CHECK(world.RegisterBehaviour<OrderedHighBehaviour>(
            "OrderedHigh", {"test", 10}) == BehaviourRegistrationResult::Ok);
        CHECK(world.RegisterBehaviour<OrderedLowBehaviour>(
            "OrderedLow", {"test", -5}) == BehaviourRegistrationResult::Ok);
        GameObject object = world.CreateGameObject("Object");
        world.AddBehaviour<OrderedHighBehaviour>(object.GetEntityId());
        world.AddBehaviour<OrderedLowBehaviour>(object.GetEntityId());
        world.RunPhase(UpdatePhase::Update, 0.016f);
        CHECK((g_Events == std::vector<std::string>{"low", "high"}));
    }

    void TestDestroyInsideCallback()
    {
        g_Events.clear();
        World world = CreateWorld();
        CHECK(world.RegisterBehaviour<DestroySelfBehaviour>(
            "DestroySelf", {"test"}) == BehaviourRegistrationResult::Ok);
        CHECK(world.RegisterBehaviour<SecondBehaviour>(
            "Second", {"test", 1}) == BehaviourRegistrationResult::Ok);
        GameObject object = world.CreateGameObject("Object");
        world.AddBehaviour<DestroySelfBehaviour>(object.GetEntityId());
        world.AddBehaviour<SecondBehaviour>(object.GetEntityId());
        world.RunPhase(UpdatePhase::Update, 0.016f);
        CHECK(!object.IsValid());
        CHECK(world.GetEntityCount() == 0);
        CHECK(std::find(g_Events.begin(), g_Events.end(), "self-disable") != g_Events.end());
        CHECK(std::find(g_Events.begin(), g_Events.end(), "self-detach") != g_Events.end());
    }

    void TestExceptionIsolation()
    {
        g_Events.clear();
        std::vector<BehaviourFailure> failures;
        World world = CreateWorld([&](const BehaviourFailure& failure)
        {
            failures.push_back(failure);
        });
        CHECK(world.RegisterBehaviour<ThrowingBehaviour>(
            "Throwing", {"project"}) == BehaviourRegistrationResult::Ok);
        CHECK(world.RegisterBehaviour<SecondBehaviour>(
            "Second", {"engine", 10}) == BehaviourRegistrationResult::Ok);
        GameObject object = world.CreateGameObject("Object");
        world.AddBehaviour<ThrowingBehaviour>(object.GetEntityId());
        world.AddBehaviour<SecondBehaviour>(object.GetEntityId());
        ThrowingBehaviour* throwing =
            world.TryGetBehaviour<ThrowingBehaviour>(object.GetEntityId());
        CHECK(throwing != nullptr);
        throwing->throwMask =
            1u << static_cast<uint32_t>(BehaviourCallback::Update);
        world.RunPhase(UpdatePhase::Update, 0.016f);
        CHECK(failures.size() == 1);
        CHECK(failures[0].callback == BehaviourCallback::Update);
        CHECK(failures[0].message == "behaviour failure");
        CHECK(failures[0].world == world.GetHandle());
        CHECK(failures[0].entity == object.GetEntityId());
        CHECK(failures[0].generation != 0);
        CHECK(failures[0].ownerModuleId == "project");
        CHECK(failures[0].stableTypeName == "Throwing");
        CHECK(std::find(g_Events.begin(), g_Events.end(), "second-update") != g_Events.end());
        CHECK(world.TryGetBehaviour<ThrowingBehaviour>(object.GetEntityId()) == nullptr);
        CHECK(world.UnloadModule("project") == ModuleUnloadResult::Ready);
    }

    void TestExceptionDuringCleanupAndSinkFailure()
    {
        g_Events.clear();
        World world = CreateWorld([](const BehaviourFailure&)
        {
            throw std::runtime_error("sink failure");
        });
        CHECK(world.RegisterBehaviour<ThrowingBehaviour>(
            "CleanupThrow", {"project"}) == BehaviourRegistrationResult::Ok);
        GameObject object = world.CreateGameObject("Object");
        world.AddBehaviour<ThrowingBehaviour>(object.GetEntityId());
        world.RunPhase(UpdatePhase::Update, 0.016f);
        ThrowingBehaviour* behaviour =
            world.TryGetBehaviour<ThrowingBehaviour>(object.GetEntityId());
        CHECK(behaviour != nullptr);
        behaviour->throwMask =
            1u << static_cast<uint32_t>(BehaviourCallback::Disable);
        object.SetEnabled(false);
        CHECK(object.IsValid());
        CHECK(world.GetEntityCount() == 1);
        CHECK(world.TryGetBehaviour<ThrowingBehaviour>(object.GetEntityId()) == nullptr);
        object.Destroy();
        CHECK(world.GetEntityCount() == 0);
    }

    void TestModuleUnloadReentrancy()
    {
        g_Events.clear();
        World world = CreateWorld();
        CHECK(world.RegisterBehaviour<UnloadBehaviour>(
            "Unload", {"project"}) == BehaviourRegistrationResult::Ok);
        GameObject object = world.CreateGameObject("Object");
        world.AddBehaviour<UnloadBehaviour>(object.GetEntityId());
        world.RunPhase(UpdatePhase::Update, 0.016f);
        CHECK(UnloadBehaviour::result == ModuleUnloadResult::Pending);
        CHECK(world.GetEntityCount() == 1);
        CHECK(std::count(g_Events.begin(), g_Events.end(), "unload-disable") == 1);
        CHECK(std::count(g_Events.begin(), g_Events.end(), "unload-detach") == 1);
        CHECK(world.UnloadModule("project") == ModuleUnloadResult::Ready);
        CHECK(world.RegisterBehaviour<UnloadBehaviour>(
            "Unload", {"project"}) == BehaviourRegistrationResult::Ok);
    }

    void TestSystemOrderingAndStructuralPhase()
    {
        g_Events.clear();
        World world = CreateWorld();
        EntityId entity = world.CreateEntity("Entity");
        CHECK(RegisterDataSystem(
            world.GetHandle(),
            SystemDescriptor{
                "data-b",
                UpdatePhase::Update,
                0,
                0,
                [&](SystemContext&)
                {
                    g_Events.push_back("data-b");
                }}));
        CHECK(RegisterDataSystem(
            world.GetHandle(),
            SystemDescriptor{
                "data-a",
                UpdatePhase::Update,
                1,
                0,
                [&](SystemContext& context)
                {
                    g_Events.push_back("data-a");
                    auto& transform =
                        context.GetEcsView().Get<LocalTransformData>(entity);
                    transform.position = Math::Vector3{7.0f, 0.0f, 0.0f};
                }}));
        CHECK(RegisterStructuralSystem(
            world.GetHandle(),
            StructuralSystemDescriptor{
                "structure",
                UpdatePhase::Update,
                0,
                0,
                [&](StructuralSystemContext& context)
                {
                    g_Events.push_back("structure");
                    World scoped{context.GetWorldHandle()};
                    scoped.CreateGameObject("CreatedByStructure");
                }}));
        world.RunPhase(UpdatePhase::Update, 0.016f);
        CHECK((g_Events == std::vector<std::string>{"data-b", "data-a", "structure"}));
        CHECK(world.GetEntityCount() == 2);
    }

    void TestAllBehaviourFailureStages()
    {
        const std::vector<BehaviourCallback> callbacks{
            BehaviourCallback::Attach,
            BehaviourCallback::Enable,
            BehaviourCallback::Start,
            BehaviourCallback::Update,
            BehaviourCallback::Disable,
            BehaviourCallback::Detach};

        for(const BehaviourCallback callback : callbacks)
        {
            World world = CreateWorld();
            CHECK(world.RegisterBehaviour<ThrowingBehaviour>(
                "Throwing", {"project"}) == BehaviourRegistrationResult::Ok);
            GameObject object = world.CreateGameObject("Object");
            world.AddBehaviour<ThrowingBehaviour>(object.GetEntityId());
            ThrowingBehaviour* instance =
                world.TryGetBehaviour<ThrowingBehaviour>(object.GetEntityId());
            CHECK(instance != nullptr);
            instance->throwMask = 1u << static_cast<uint32_t>(callback);

            world.RunPhase(UpdatePhase::Update, 0.016f);
            if(callback == BehaviourCallback::Disable)
            {
                object.SetEnabled(false);
            }
            else if(callback == BehaviourCallback::Detach)
            {
                object.Destroy();
            }

            CHECK(world.TryGetBehaviour<ThrowingBehaviour>(
                      object.GetEntityId()) == nullptr);
            CHECK(world.UnloadModule("project") == ModuleUnloadResult::Ready);
        }

        std::vector<BehaviourFailure> unknownFailures;
        World world = CreateWorld([&](const BehaviourFailure& failure)
        {
            unknownFailures.push_back(failure);
        });
        CHECK(world.RegisterBehaviour<ThrowingBehaviour>(
            "UnknownThrow", {"project"}) == BehaviourRegistrationResult::Ok);
        GameObject object = world.CreateGameObject("Object");
        world.AddBehaviour<ThrowingBehaviour>(object.GetEntityId());
        ThrowingBehaviour* instance =
            world.TryGetBehaviour<ThrowingBehaviour>(object.GetEntityId());
        CHECK(instance != nullptr);
        instance->unknown = true;
        instance->throwMask =
            1u << static_cast<uint32_t>(BehaviourCallback::Update);
        world.RunPhase(UpdatePhase::Update, 0.016f);
        CHECK(world.TryGetBehaviour<ThrowingBehaviour>(object.GetEntityId()) == nullptr);
        CHECK(unknownFailures.size() == 1);
        CHECK(unknownFailures[0].message == "未知异常");
    }

    void TestShutdownInvalidates()
    {
        g_Events.clear();
        ShutdownReentryBehaviour::createSucceeded = true;
        World world = CreateWorld();
        CHECK(world.RegisterBehaviour<ShutdownReentryBehaviour>(
            "ShutdownReentry", {"project"}) == BehaviourRegistrationResult::Ok);
        GameObject object = world.CreateGameObject("Object");
        world.AddBehaviour<ShutdownReentryBehaviour>(object.GetEntityId());
        world.RunPhase(UpdatePhase::Update, 0.016f);
        world.Shutdown();
        CHECK(!world.IsValid());
        CHECK(!world.CreateEntity().IsValid());
        CHECK(!ShutdownReentryBehaviour::createSucceeded);
        CHECK(std::count(g_Events.begin(), g_Events.end(), "shutdown-disable") == 1);
        CHECK(std::count(g_Events.begin(), g_Events.end(), "shutdown-detach") == 1);
    }

    void TestRegistrationRules()
    {
        World world = CreateWorld();
        CHECK(world.RegisterBehaviour<ThrowingBehaviour>(
            "Throwing", {"owner"}) == BehaviourRegistrationResult::Ok);
        CHECK(world.RegisterBehaviour<ThrowingBehaviour>(
            "", {"owner"}) == BehaviourRegistrationResult::InvalidName);
        CHECK(world.RegisterBehaviour<ThrowingBehaviour>(
            "Other", {"owner"}) == BehaviourRegistrationResult::DuplicateRuntimeType);
        CHECK(world.RegisterBehaviour<SecondBehaviour>(
            "Throwing", {"owner"}) == BehaviourRegistrationResult::DuplicateStableName);
        CHECK(world.RegisterBehaviour<SecondBehaviour>(
            "Second", {}) == BehaviourRegistrationResult::InvalidOwner);

        WorldState* state = GetWorldTable().Resolve(world.GetHandle());
        CHECK(state != nullptr);
        CHECK(state->RegisterBehaviour(
            std::type_index(typeid(OrderedLowBehaviour)),
            [] { return std::unique_ptr<Behaviour>{}; },
            "NullFactory",
            {"owner"}) == BehaviourRegistrationResult::FactoryFailed);
        CHECK(state->RegisterBehaviour(
            std::type_index(typeid(OrderedHighBehaviour)),
            []() -> std::unique_ptr<Behaviour>
            {
                throw std::runtime_error("factory failure");
            },
            "ThrowingFactory",
            {"owner"}) == BehaviourRegistrationResult::FactoryFailed);

        GameObject object = world.CreateGameObject("Object");
        world.AddBehaviour<ThrowingBehaviour>(object.GetEntityId());
        CHECK(world.RegisterBehaviour<SecondBehaviour>(
            "SecondIdle", {"owner"}) == BehaviourRegistrationResult::Ok);
        CHECK(world.UnregisterBehaviour("SecondIdle", "owner") ==
            BehaviourRegistrationResult::Ok);
        CHECK(world.UnregisterBehaviour("Throwing", "owner") ==
            BehaviourRegistrationResult::HasLiveInstances);
        CHECK(world.UnregisterBehaviour("Throwing", "wrong-owner") ==
            BehaviourRegistrationResult::InvalidOwner);
        object.Destroy();
        CHECK(world.UnregisterBehaviour("Throwing", "owner") ==
            BehaviourRegistrationResult::Ok);
    }

    void TestDoubleCleanupFailure()
    {
        std::vector<BehaviourFailure> failures;
        World world = CreateWorld([&](const BehaviourFailure& failure)
        {
            failures.push_back(failure);
        });
        CHECK(world.RegisterBehaviour<ThrowingBehaviour>(
            "DoubleFailure", {"project"}) == BehaviourRegistrationResult::Ok);
        GameObject object = world.CreateGameObject("Object");
        world.AddBehaviour<ThrowingBehaviour>(object.GetEntityId());
        world.RunPhase(UpdatePhase::Update, 0.016f);
        ThrowingBehaviour* instance =
            world.TryGetBehaviour<ThrowingBehaviour>(object.GetEntityId());
        CHECK(instance != nullptr);
        instance->throwMask =
            (1u << static_cast<uint32_t>(BehaviourCallback::Disable)) |
            (1u << static_cast<uint32_t>(BehaviourCallback::Detach));
        object.Destroy();
        CHECK(world.GetEntityCount() == 0);
        CHECK(failures.size() == 2);
        CHECK(failures[0].callback == BehaviourCallback::Disable);
        CHECK(failures[1].callback == BehaviourCallback::Detach);
        CHECK(world.UnloadModule("project") == ModuleUnloadResult::Ready);
    }
}

int main()
{
    using Test = void(*)();
    const std::vector<std::pair<const char*, Test>> tests{
        {"WorldIsolation", TestWorldIsolation},
        {"EntityLifecycleAndHierarchy", TestEntityLifecycleAndHierarchy},
        {"GameObjectComponents", TestGameObjectComponents},
        {"NativeEcsViewAndCustomComponent", TestNativeEcsViewAndCustomComponent},
        {"RuntimeRegisteredProjectComponent", TestRuntimeRegisteredProjectComponent},
        {"EnableInheritance", TestEnableInheritance},
        {"BehaviourOrdering", TestBehaviourOrdering},
        {"DestroyInsideCallback", TestDestroyInsideCallback},
        {"ExceptionIsolation", TestExceptionIsolation},
        {"ExceptionDuringCleanupAndSinkFailure", TestExceptionDuringCleanupAndSinkFailure},
        {"ModuleUnloadReentrancy", TestModuleUnloadReentrancy},
        {"SystemOrderingAndStructuralPhase", TestSystemOrderingAndStructuralPhase},
        {"AllBehaviourFailureStages", TestAllBehaviourFailureStages},
        {"RegistrationRules", TestRegistrationRules},
        {"DoubleCleanupFailure", TestDoubleCleanupFailure},
        {"ShutdownInvalidates", TestShutdownInvalidates},
    };

    int failed = 0;
    for(const auto& [name, test] : tests)
    {
        try
        {
            g_Events.clear();
            test();
            std::cout << "[PASS] " << name << '\n';
        }
        catch(const std::exception& exception)
        {
            ++failed;
            std::cerr << "[FAIL] " << name << ": " << exception.what() << '\n';
        }
        catch(...)
        {
            ++failed;
            std::cerr << "[FAIL] " << name << ": unknown exception\n";
        }
    }
    return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

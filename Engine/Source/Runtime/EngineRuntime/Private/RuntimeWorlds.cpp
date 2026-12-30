#include "RuntimeWorlds.h"

#include "Diagnostics.h"
#include "Macro.h"
#include "WorldFactory.h"
#include "ComponentSchemaInstaller.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>

namespace DSM::Runtime::Detail
{
    namespace
    {
        constexpr float kFixedDeltaTime = 1.0f / 60.0f;
        constexpr float kMaximumFrameDelta = 0.25f;
        constexpr int kMaximumFixedSteps = 8;

        const char* CallbackName(BehaviourCallback callback) noexcept
        {
            switch(callback)
            {
            case BehaviourCallback::Attach: return "OnAttach";
            case BehaviourCallback::Enable: return "OnEnable";
            case BehaviourCallback::Start: return "OnStart";
            case BehaviourCallback::FixedUpdate: return "OnFixedUpdate";
            case BehaviourCallback::Update: return "OnUpdate";
            case BehaviourCallback::LateUpdate: return "OnLateUpdate";
            case BehaviourCallback::Disable: return "OnDisable";
            case BehaviourCallback::Detach: return "OnDetach";
            }
            return "Unknown";
        }

        struct RuntimeWorldCollection
        {
            std::vector<World> worlds{};
            size_t activeIndex{};
            float accumulator{};
        };

        RuntimeWorldCollection& Worlds()
        {
            static RuntimeWorldCollection worlds{};
            return worlds;
        }

        World CreateManagedWorld()
        {
            World world = CreateWorld(
                [](const BehaviourFailure& failure)
                {
                    DSM_CORE_ERROR(
                        "Behaviour 回调失败: module={}, type={}, callback={}, entity={}, message={}",
                        failure.ownerModuleId,
                        failure.stableTypeName,
                        CallbackName(failure.callback),
                        failure.entity.value,
                        failure.message);
                });
            if(!ComponentSchemaInstaller::Get().InstallIntoWorld(world))
            {
                world.Shutdown();
                return {};
            }
            return world;
        }

        World EnsureActiveWorld()
        {
            auto& collection = Worlds();
            if(collection.worlds.empty() ||
                collection.activeIndex >= collection.worlds.size() ||
                !collection.worlds[collection.activeIndex].IsValid())
            {
                collection.worlds.push_back(CreateManagedWorld());
                collection.activeIndex = collection.worlds.size() - 1;
            }
            return collection.worlds[collection.activeIndex];
        }
    }

    void ResetRuntimeWorlds()
    {
        ShutdownRuntimeWorlds();
        ComponentSchemaInstaller::Get().ResetActiveOwners();
        (void)ComponentSchemaInstaller::Get().ActivateOwner("DSMEngineRuntime");
        auto& collection = Worlds();
        collection.worlds.push_back(CreateManagedWorld());
        collection.activeIndex = 0;
        collection.accumulator = 0.0f;
    }

    void ShutdownRuntimeWorlds()
    {
        auto& collection = Worlds();
        for(World& world : collection.worlds)
        {
            world.Shutdown();
        }
        collection.worlds.clear();
        collection.activeIndex = 0;
        collection.accumulator = 0.0f;
    }

    void TickRuntimeWorlds(float deltaTime)
    {
        const float frameDelta = std::clamp(
            std::isfinite(deltaTime) ? deltaTime : 0.0f,
            0.0f,
            kMaximumFrameDelta);
        auto& collection = Worlds();
        World world = EnsureActiveWorld();
        collection.accumulator += frameDelta;

        int fixedSteps = 0;
        while(collection.accumulator >= kFixedDeltaTime && fixedSteps < kMaximumFixedSteps) {
            world.RunPhase(UpdatePhase::FixedUpdate, kFixedDeltaTime);
            collection.accumulator -= kFixedDeltaTime;
            ++fixedSteps;
        }
        if(fixedSteps == kMaximumFixedSteps && collection.accumulator > kFixedDeltaTime) {
            collection.accumulator = std::fmod(collection.accumulator, kFixedDeltaTime);
        }

        world.RunPhase(UpdatePhase::Update, frameDelta);
        world.RunPhase(UpdatePhase::LateUpdate, frameDelta);
    }

    World GetActiveRuntimeWorld()
    {
        return EnsureActiveWorld();
    }

    std::vector<World> GetRuntimeWorlds()
    {
        return Worlds().worlds;
    }

    bool UnloadRuntimeModule(std::string_view ownerModuleId)
    {
        if(ownerModuleId.empty())
        {
            return false;
        }
        auto& collection = Worlds();
        bool ready = true;
        for(World& world : collection.worlds)
        {
            ready &= world.UnloadModule(ownerModuleId) ==
                ModuleUnloadResult::Ready;
        }
        return ready;
    }
}

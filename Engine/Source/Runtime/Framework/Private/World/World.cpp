#include "World.h"
#include "GameObject.h"
#include "WorldState.h"
#include "WorldTable.h"
#include <memory>

namespace DSM
{
    World::World() noexcept = default;

    World::World(WorldHandle handle) noexcept : m_Handle(handle)
    {
        // 只有持有 World 对象的拷贝会增减句柄表引用；GameObject/EcsView 不拥有世界。
        GetWorldTable().Acquire(m_Handle);
    }

    World::~World() noexcept
    {
        GetWorldTable().Release(m_Handle);
    }

    World::World(const World& other) noexcept : m_Handle(other.m_Handle)
    {
        GetWorldTable().Acquire(m_Handle);
    }

    World::World(World&& other) noexcept : m_Handle(other.m_Handle)
    {
        other.m_Handle = {};
    }

    World& World::operator=(const World& other) noexcept
    {
        if(this != &other)
        {
            GetWorldTable().Release(m_Handle);
            m_Handle = other.m_Handle;
            GetWorldTable().Acquire(m_Handle);
        }
        return *this;
    }

    World& World::operator=(World&& other) noexcept
    {
        if(this != &other)
        {
            GetWorldTable().Release(m_Handle);
            m_Handle = other.m_Handle;
            other.m_Handle = {};
        }
        return *this;
    }

    bool World::IsValid() const noexcept
    {
        return GetWorldTable().Resolve(m_Handle) != nullptr;
    }

    EntityId World::CreateEntity(std::string_view name)
    {
        WorldState* state = GetWorldTable().Resolve(m_Handle);
        return state != nullptr ? state->CreateEntity(name) : EntityId{};
    }

    void World::DestroyEntity(EntityId entity)
    {
        if(WorldState* state = GetWorldTable().Resolve(m_Handle))
        {
            state->QueueDestroy(entity);
        }
    }

    bool World::IsEntityValid(EntityId entity) const noexcept
    {
        const WorldState* state = GetWorldTable().Resolve(m_Handle);
        return state != nullptr && state->IsEntityValid(entity);
    }

    size_t World::GetEntityCount() const noexcept
    {
        const WorldState* state = GetWorldTable().Resolve(m_Handle);
        return state != nullptr ? state->GetEntityCount() : 0;
    }

    size_t World::GetPendingDestroyCount() const noexcept
    {
        const WorldState* state = GetWorldTable().Resolve(m_Handle);
        return state != nullptr ? state->GetPendingDestroyCount() : 0;
    }

    GameObject World::CreateGameObject(std::string_view name)
    {
        WorldState* state = GetWorldTable().Resolve(m_Handle);
        return state != nullptr
            ? GameObject(m_Handle, state->CreateEntity(name))
            : GameObject{};
    }

    GameObject World::FindGameObject(EntityId entity) noexcept
    {
        WorldState* state = GetWorldTable().Resolve(m_Handle);
        return state != nullptr && state->IsEntityValid(entity)
            ? GameObject(m_Handle, entity)
            : GameObject{};
    }

    std::vector<GameObject> World::GetRootGameObjects() const
    {
        const WorldState* state = GetWorldTable().Resolve(m_Handle);
        if(state == nullptr)
        {
            return {};
        }
        std::vector<GameObject> result{};
        const auto roots = state->GetRootEntities();
        result.reserve(roots.size());
        for(const EntityId entity : roots)
        {
            result.emplace_back(m_Handle, entity);
        }
        return result;
    }

    BehaviourRegistrationResult World::UnregisterBehaviour(
        std::string_view stableTypeName,
        std::string_view ownerModuleId)
    {
        WorldState* state = GetWorldTable().Resolve(m_Handle);
        return state != nullptr
            ? state->UnregisterBehaviour(stableTypeName, ownerModuleId)
            : BehaviourRegistrationResult::InvalidOwner;
    }

    ModuleUnloadResult World::UnloadModule(std::string_view ownerModuleId)
    {
        WorldState* state = GetWorldTable().Resolve(m_Handle);
        return state != nullptr
            ? state->UnloadModule(ownerModuleId)
            : ModuleUnloadResult::Ready;
    }

    void World::RunPhase(UpdatePhase phase, float deltaTime)
    {
        if(WorldState* state = GetWorldTable().Resolve(m_Handle))
        {
            state->RunPhase(phase, deltaTime);
        }
    }

    void World::Shutdown()
    {
        WorldState* state = GetWorldTable().Resolve(m_Handle);
        if(state == nullptr)
        {
            m_Handle = {};
            return;
        }
        // 回调中调用时 WorldState 会拒绝并保持句柄；只有真正完成清理才从表移除。
        state->Shutdown();
        if(state->IsShutdown())
        {
            GetWorldTable().Destroy(m_Handle);
            m_Handle = {};
        }
    }

    World CreateWorld(BehaviourFailureSink failureSink)
    {
        auto state = std::make_unique<WorldState>(std::move(failureSink));
        const WorldHandle handle = GetWorldTable().Create(std::move(state));
        return World(handle);
    }
}

#include "Behaviour.h"
#include "GameObject.h"
#include "World.h"
#include "World/WorldState.h"
#include "World/WorldTable.h"

namespace DSM {
GameObject Behaviour::SelfObject() const noexcept { return GameObject(m_World, m_Entity); }

World Behaviour::GetWorld() const noexcept { return World(m_World); }

bool Behaviour::IsActiveAndEnabled() const noexcept
{
    return Detail::QueryBehaviourActiveAndEnabled(this);
}

void Behaviour::SetEnabled(bool enabled) { Detail::SetBehaviourEnabled(m_World, this, enabled); }

bool Behaviour::Bind(WorldHandle world, EntityId entity, uint64_t generation) noexcept
{
    m_World = world;
    m_Entity = entity;
    m_generation = generation;
    return true;
}

void Behaviour::Unbind() noexcept
{
    m_World = {};
    m_Entity = {};
    m_generation = 0;
}

namespace Detail {
void* TryGetBehaviourComponent(Behaviour* behaviour, std::type_index type) noexcept
{
    if (behaviour == nullptr) {
        return nullptr;
    }
    WorldState* state = GetWorldTable().Resolve(behaviour->m_World);
    if (state == nullptr) {
        return nullptr;
    }
    return state->TryGetBehaviourComponent(behaviour, type);
}

bool SetBehaviourEnabled(WorldHandle world, Behaviour* behaviour, bool enabled)
{
    WorldState* state = GetWorldTable().Resolve(world);
    return state != nullptr && state->SetBehaviourEnabled(behaviour, enabled);
}

bool QueryBehaviourActiveAndEnabled(const Behaviour* behaviour) noexcept
{
    if (behaviour == nullptr || !behaviour->m_World.IsValid()) {
        return false;
    }
    WorldState* state = GetWorldTable().Resolve(behaviour->m_World);
    return state != nullptr && state->QueryBehaviourActiveAndEnabled(behaviour);
}

BehaviourRegistrationResult RegisterBehaviour(
    WorldHandle world,
    std::type_index runtimeType,
    std::function<std::unique_ptr<Behaviour>()> factory,
    std::string_view stableTypeName,
    BehaviourRegistrationOptions options)
{
    WorldState* state = GetWorldTable().Resolve(world);
    if (state == nullptr) {
        return BehaviourRegistrationResult::InvalidOwner;
    }
    return state->RegisterBehaviour(runtimeType, std::move(factory), stableTypeName, options);
}

void AddBehaviour(WorldHandle world, EntityId entity, std::type_index runtimeType)
{
    if (WorldState* state = GetWorldTable().Resolve(world)) {
        state->AddBehaviour(entity, runtimeType);
    }
}

Behaviour* TryGetBehaviour(WorldHandle world, EntityId entity, std::type_index runtimeType) noexcept
{
    WorldState* state = GetWorldTable().Resolve(world);
    return state != nullptr ? state->TryGetBehaviour(entity, runtimeType) : nullptr;
}

void RemoveBehaviour(WorldHandle world, EntityId entity, std::type_index runtimeType)
{
    if (WorldState* state = GetWorldTable().Resolve(world)) {
        state->RemoveBehaviour(entity, runtimeType);
    }
}

bool AddBehaviourByName(
    WorldHandle world,
    EntityId entity,
    std::string_view stableTypeName)
{
    WorldState* state = GetWorldTable().Resolve(world);
    return state != nullptr && state->AddBehaviourByName(entity, stableTypeName);
}

bool IsBehaviourRegistered(WorldHandle world, std::string_view stableTypeName) noexcept
{
    WorldState* state = GetWorldTable().Resolve(world);
    return state != nullptr && state->IsBehaviourRegistered(stableTypeName);
}

std::vector<BehaviourInfo> GetBehaviours(WorldHandle world, EntityId entity)
{
    WorldState* state = GetWorldTable().Resolve(world);
    return state != nullptr ? state->GetBehaviours(entity) : std::vector<BehaviourInfo>{};
}

bool SetBehaviourEnabled(
    WorldHandle world,
    EntityId entity,
    std::string_view stableTypeName,
    bool enabled)
{
    WorldState* state = GetWorldTable().Resolve(world);
    return state != nullptr && state->SetBehaviourEnabled(entity, stableTypeName, enabled);
}
} // namespace Detail
} // namespace DSM

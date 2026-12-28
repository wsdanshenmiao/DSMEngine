#include "GameObject.h"
#include "Component/EntityInfo.h"
#include "Component/Hierarchy.h"
#include "Ecs/EntityLifecycle.h"
#include "World/WorldState.h"
#include "World/WorldTable.h"

namespace DSM
{
    namespace
    {
        WorldState* Resolve(WorldHandle world) noexcept
        {
            return GetWorldTable().Resolve(world);
        }
    }

    GameObject GameObject::Create(WorldHandle world, std::string_view name)
    {
        WorldState* state = Resolve(world);
        return state != nullptr
            ? GameObject(world, state->CreateEntity(name))
            : GameObject{};
    }

    GameObject GameObject::Find(WorldHandle world, EntityId entity) noexcept
    {
        WorldState* state = Resolve(world);
        return state != nullptr && state->IsEntityValid(entity)
            ? GameObject(world, entity)
            : GameObject{};
    }

    bool GameObject::IsValid() const noexcept
    {
        WorldState* state = Resolve(m_World);
        return state != nullptr && state->IsEntityValid(m_Entity);
    }

    std::string_view GameObject::GetName() const noexcept
    {
        const EntityInfo* info = TryGet<EntityInfo>();
        return info != nullptr ? std::string_view{info->name} : std::string_view{};
    }

    void GameObject::SetName(std::string_view name) const
    {
        if(auto* info = static_cast<EntityInfo*>(
               Detail::TryGetGameObjectComponent(
                   m_World,
                   m_Entity,
                   std::type_index(typeid(EntityInfo)),
                   true)))
        {
            info->name.assign(name);
        }
    }

    std::string_view GameObject::GetTag() const noexcept
    {
        const EntityInfo* info = TryGet<EntityInfo>();
        return info != nullptr ? std::string_view{info->tag} : std::string_view{};
    }

    void GameObject::SetTag(std::string_view tag) const
    {
        if(auto* info = static_cast<EntityInfo*>(
               Detail::TryGetGameObjectComponent(
                   m_World,
                   m_Entity,
                   std::type_index(typeid(EntityInfo)),
                   true)))
        {
            info->tag.assign(tag);
        }
    }

    bool GameObject::IsEnabled() const noexcept
    {
        WorldState* state = Resolve(m_World);
        return state != nullptr && state->IsEntityEnabled(m_Entity);
    }

    bool GameObject::IsActiveInHierarchy() const noexcept
    {
        WorldState* state = Resolve(m_World);
        return state != nullptr && state->IsEntityActiveInHierarchy(m_Entity);
    }

    void GameObject::SetEnabled(bool enabled) const
    {
        if(WorldState* state = Resolve(m_World))
        {
            state->SetEntityEnabled(m_Entity, enabled);
        }
    }

    GameObject GameObject::GetParent() const noexcept
    {
        const Hierarchy* hierarchy = TryGet<Hierarchy>();
        return hierarchy != nullptr && hierarchy->parent.IsValid()
            ? Find(m_World, hierarchy->parent)
            : GameObject{};
    }

    void GameObject::SetParent(GameObject parent) const
    {
        WorldState* state = Resolve(m_World);
        if(state == nullptr)
        {
            return;
        }
        if(!parent.m_Entity.IsValid())
        {
            state->SetParent(m_Entity, {});
            return;
        }
        if(parent.m_World != m_World)
        {
            return;
        }
        state->SetParent(m_Entity, parent.m_Entity);
    }

    size_t GameObject::GetChildCount() const noexcept
    {
        const Hierarchy* hierarchy = TryGet<Hierarchy>();
        return hierarchy != nullptr ? hierarchy->children.size() : 0;
    }

    GameObject GameObject::GetChild(size_t index) const noexcept
    {
        const Hierarchy* hierarchy = TryGet<Hierarchy>();
        return hierarchy != nullptr && index < hierarchy->children.size()
            ? GameObject(m_World, hierarchy->children[index])
            : GameObject{};
    }

    std::vector<GameObject> GameObject::GetChildren() const
    {
        std::vector<GameObject> result;
        const Hierarchy* hierarchy = TryGet<Hierarchy>();
        if(hierarchy == nullptr)
        {
            return result;
        }
        result.reserve(hierarchy->children.size());
        for(const EntityId child : hierarchy->children)
        {
            result.emplace_back(m_World, child);
        }
        return result;
    }

    void GameObject::Destroy() const
    {
        if(WorldState* state = Resolve(m_World))
        {
            state->QueueDestroy(m_Entity);
        }
    }
}

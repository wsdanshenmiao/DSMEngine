#include "GameObjectComponentAccess.h"
#include "Component/Camera.h"
#include "Component/Light.h"
#include "Component/MeshRenderer.h"
#include "Component/EntityInfo.h"
#include "Component/Hierarchy.h"
#include "Component/Transform.h"
#include "Ecs/EntityLifecycle.h"
#include "World/WorldState.h"
#include "World/WorldTable.h"

namespace DSM::Detail
{
    namespace
    {
        entt::registry* RegistryFor(WorldHandle world, EntityId entity) noexcept
        {
            WorldState* state = GetWorldTable().Resolve(world);
            return state != nullptr && state->IsEntityValid(entity)
                ? &state->GetEcsState().Registry()
                : nullptr;
        }
    }

    bool HasGameObjectComponent(
        WorldHandle world,
        EntityId entity,
        ComponentKind kind) noexcept
    {
        auto* registry = RegistryFor(world, entity);
        if(registry == nullptr)
        {
            return false;
        }
        const auto raw = ToEntt(entity);
        switch(kind)
        {
        case ComponentKind::EntityInfo: return registry->all_of<EntityInfo>(raw);
        case ComponentKind::Hierarchy: return registry->all_of<Hierarchy>(raw);
        case ComponentKind::LocalTransform: return registry->all_of<LocalTransformData>(raw);
        case ComponentKind::WorldTransform: return registry->all_of<WorldTransformData>(raw);
        case ComponentKind::Camera: return registry->all_of<CameraData>(raw);
        case ComponentKind::Light: return registry->all_of<LightData>(raw);
        case ComponentKind::MeshRenderer: return registry->all_of<MeshRendererData>(raw);
        }
        return false;
    }

    void* TryGetGameObjectComponent(
        WorldHandle world,
        EntityId entity,
        ComponentKind kind,
        bool) noexcept
    {
        auto* registry = RegistryFor(world, entity);
        if(registry == nullptr)
        {
            return nullptr;
        }
        // Public 模板只传 ComponentKind，EnTT 可变访问集中在该私有分派内。
        const auto raw = ToEntt(entity);
        switch(kind)
        {
        case ComponentKind::EntityInfo: return registry->try_get<EntityInfo>(raw);
        case ComponentKind::Hierarchy: return registry->try_get<Hierarchy>(raw);
        case ComponentKind::LocalTransform: return registry->try_get<LocalTransformData>(raw);
        case ComponentKind::WorldTransform: return registry->try_get<WorldTransformData>(raw);
        case ComponentKind::Camera: return registry->try_get<CameraData>(raw);
        case ComponentKind::Light: return registry->try_get<LightData>(raw);
        case ComponentKind::MeshRenderer: return registry->try_get<MeshRendererData>(raw);
        }
        return nullptr;
    }

    void* SetGameObjectComponent(
        WorldHandle world,
        EntityId entity,
        ComponentKind kind,
        void* value,
        bool)
    {
        auto* registry = RegistryFor(world, entity);
        if(registry == nullptr || value == nullptr)
        {
            return nullptr;
        }
        const auto raw = ToEntt(entity);
        switch(kind)
        {
        case ComponentKind::Camera:
            return &registry->emplace_or_replace<CameraData>(
                raw, std::move(*static_cast<CameraData*>(value)));
        case ComponentKind::Light:
            return &registry->emplace_or_replace<LightData>(
                raw, std::move(*static_cast<LightData*>(value)));
        case ComponentKind::MeshRenderer:
            return &registry->emplace_or_replace<MeshRendererData>(
                raw, std::move(*static_cast<MeshRendererData*>(value)));
        default:
            return nullptr;
        }
    }

    void RemoveGameObjectComponent(
        WorldHandle world,
        EntityId entity,
        ComponentKind kind)
    {
        auto* registry = RegistryFor(world, entity);
        if(registry == nullptr)
        {
            return;
        }
        const auto raw = ToEntt(entity);
        switch(kind)
        {
        case ComponentKind::Camera: registry->remove<CameraData>(raw); break;
        case ComponentKind::Light: registry->remove<LightData>(raw); break;
        case ComponentKind::MeshRenderer: registry->remove<MeshRendererData>(raw); break;
        default: break;
        }
    }
}

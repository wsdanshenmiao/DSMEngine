#include "ComponentRegistry.h"
#include "EntityLifecycle.h"

#include <algorithm>

namespace DSM
{
    bool ComponentRegistry::InstallSchema(
        ComponentRegistration::ComponentSchemaDescriptor descriptor)
    {
        const auto& runtimeOps = descriptor.m_RuntimeOps;
        const auto& persistenceOps = descriptor.m_PersistenceOps;
        if(!descriptor.id.IsValid() ||
            descriptor.ownerModuleId.empty() ||
            descriptor.localName.empty() ||
            runtimeOps.emplace == nullptr ||
            runtimeOps.tryGet == nullptr ||
            runtimeOps.remove == nullptr ||
            runtimeOps.destroyStorage == nullptr ||
            persistenceOps.encode == nullptr ||
            persistenceOps.validate == nullptr ||
            persistenceOps.decodeAndEmplace == nullptr)
        {
            return false;
        }
        if(Find(descriptor.id) != nullptr)
        {
            return false;
        }
        m_Schemas.push_back(std::move(descriptor));
        std::sort(
            m_Schemas.begin(),
            m_Schemas.end(),
            [](const auto& lhs, const auto& rhs)
            {
                if(lhs.ownerModuleId != rhs.ownerModuleId)
                {
                    return lhs.ownerModuleId < rhs.ownerModuleId;
                }
                return lhs.localName < rhs.localName;
            });
        return true;
    }

    const ComponentRegistration::ComponentSchemaDescriptor*
    ComponentRegistry::Find(ComponentTypeId type) const noexcept
    {
        const auto found = std::ranges::find(
            m_Schemas,
            type,
            &ComponentRegistration::ComponentSchemaDescriptor::id);
        return found != m_Schemas.end() ? &*found : nullptr;
    }

    const ComponentRegistration::ComponentSchemaDescriptor*
    ComponentRegistry::Find(std::type_index runtimeType) const noexcept
    {
        const auto found = std::ranges::find(
            m_Schemas,
            runtimeType,
            &ComponentRegistration::ComponentSchemaDescriptor::runtimeType);
        return found != m_Schemas.end() ? &*found : nullptr;
    }

    std::span<const ComponentRegistration::ComponentSchemaDescriptor>
    ComponentRegistry::GetSchemas() const noexcept
    {
        return m_Schemas;
    }

    bool ComponentRegistry::Has(
        entt::registry& registry,
        EntityId entity,
        std::type_index runtimeType) const noexcept
    {
        const auto* descriptor = Find(runtimeType);
        return descriptor != nullptr &&
            descriptor->m_RuntimeOps.tryGet(
                &registry,
                static_cast<std::uint32_t>(ToEntt(entity))) != nullptr;
    }

    void* ComponentRegistry::TryGet(
        entt::registry& registry,
        EntityId entity,
        std::type_index runtimeType) noexcept
    {
        const auto* descriptor = Find(runtimeType);
        return descriptor != nullptr
            ? descriptor->m_RuntimeOps.tryGet(
                  &registry,
                  static_cast<std::uint32_t>(ToEntt(entity)))
            : nullptr;
    }

    void* ComponentRegistry::Emplace(
        entt::registry& registry,
        EntityId entity,
        std::type_index runtimeType,
        void* value,
        bool replace)
    {
        auto* descriptor = FindMutable(runtimeType);
        return descriptor != nullptr
            ? descriptor->m_RuntimeOps.emplace(
                  &registry,
                  static_cast<std::uint32_t>(ToEntt(entity)),
                  value,
                  replace)
            : nullptr;
    }

    bool ComponentRegistry::Remove(
        entt::registry& registry,
        EntityId entity,
        std::type_index runtimeType)
    {
        auto* descriptor = FindMutable(runtimeType);
        return descriptor != nullptr &&
            descriptor->m_RuntimeOps.remove(
                &registry,
                static_cast<std::uint32_t>(ToEntt(entity)));
    }

    bool ComponentRegistry::Save(
        entt::registry& registry,
        EntityId entity,
        ComponentTypeId type,
        SerializationValue& output) noexcept
    {
        try
        {
            const auto* descriptor = Find(type);
            if(descriptor == nullptr)
            {
                return false;
            }
            void* component = descriptor->m_RuntimeOps.tryGet(
                &registry,
                static_cast<std::uint32_t>(ToEntt(entity)));
            return component != nullptr &&
                descriptor->m_PersistenceOps.encode(component, output);
        }
        catch(...)
        {
            return false;
        }
    }

    bool ComponentRegistry::Validate(
        ComponentTypeId type,
        const SerializationValue& input) const noexcept
    {
        try
        {
            const auto* descriptor = Find(type);
            return descriptor != nullptr &&
                descriptor->m_PersistenceOps.validate(input);
        }
        catch(...)
        {
            return false;
        }
    }

    bool ComponentRegistry::Load(
        entt::registry& registry,
        EntityId entity,
        ComponentTypeId type,
        const SerializationValue& input,
        bool replace)
    {
        try
        {
            auto* descriptor = FindMutable(type);
            return descriptor != nullptr &&
                descriptor->m_PersistenceOps.decodeAndEmplace(
                    &registry,
                    static_cast<std::uint32_t>(ToEntt(entity)),
                    input,
                    replace);
        }
        catch(...)
        {
            return false;
        }
    }

    std::uint32_t ComponentRegistry::DestroyOwnerStorage(
        entt::registry& registry,
        std::string_view ownerModuleId)
    {
        std::uint32_t destroyed = 0;
        auto removeBegin = std::remove_if(
            m_Schemas.begin(),
            m_Schemas.end(),
            [&](const auto& descriptor)
            {
                if(descriptor.ownerModuleId != ownerModuleId)
                {
                    return false;
                }
                destroyed += descriptor.m_RuntimeOps.destroyStorage(&registry);
                return true;
            });
        m_Schemas.erase(removeBegin, m_Schemas.end());
        return destroyed;
    }

    void ComponentRegistry::Clear() noexcept
    {
        m_Schemas.clear();
    }

    ComponentRegistration::ComponentSchemaDescriptor*
    ComponentRegistry::FindMutable(std::type_index runtimeType) noexcept
    {
        return const_cast<ComponentRegistration::ComponentSchemaDescriptor*>(
            static_cast<const ComponentRegistry*>(this)->Find(runtimeType));
    }

    ComponentRegistration::ComponentSchemaDescriptor*
    ComponentRegistry::FindMutable(ComponentTypeId type) noexcept
    {
        return const_cast<ComponentRegistration::ComponentSchemaDescriptor*>(
            static_cast<const ComponentRegistry*>(this)->Find(type));
    }
}

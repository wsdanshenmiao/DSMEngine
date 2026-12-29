#include "ComponentRegistry.h"
#include "EntityLifecycle.h"
#include <algorithm>
#include <cassert>

namespace DSM
{
    ComponentRegistrationResult ComponentRegistry::Register(
        ComponentRegistrationDescriptor descriptor)
    {
        if(descriptor.stableName.empty())
        {
            return ComponentRegistrationResult::InvalidName;
        }
        if(descriptor.ownerModuleId.empty())
        {
            return ComponentRegistrationResult::InvalidOwner;
        }
        if(m_UnloadingOwners.contains(descriptor.ownerModuleId))
        {
            return ComponentRegistrationResult::ModuleUnloading;
        }
        if(descriptor.operations.size == 0 ||
            descriptor.operations.emplace == nullptr ||
            descriptor.operations.tryGet == nullptr ||
            descriptor.operations.remove == nullptr ||
            descriptor.operations.removeAll == nullptr)
        {
            return ComponentRegistrationResult::InvalidName;
        }
        if(Find(descriptor.id) != nullptr)
        {
            return ComponentRegistrationResult::DuplicateStableName;
        }
        if(Find(descriptor.runtimeType) != nullptr)
        {
            return ComponentRegistrationResult::DuplicateRuntimeType;
        }

        const uint64_t hash = descriptor.id.value;
        m_Types.emplace(hash, ComponentDescriptor{
            descriptor.id,
            std::move(descriptor.stableName),
            std::move(descriptor.ownerModuleId),
            descriptor.runtimeType,
            descriptor.policy,
            descriptor.operations,
            std::move(descriptor.save),
            std::move(descriptor.load),
            std::move(descriptor.editor),
            0});
        return ComponentRegistrationResult::Ok;
    }

    ComponentRegistrationResult ComponentRegistry::Unregister(
        entt::registry& registry,
        ComponentTypeId type,
        std::string_view ownerModuleId)
    {
        const auto it = m_Types.find(type.value);
        if(it == m_Types.end())
        {
            return ComponentRegistrationResult::InvalidName;
        }
        if(it->second.ownerModuleId != ownerModuleId)
        {
            return ComponentRegistrationResult::InvalidOwner;
        }
        if(it->second.liveCount != 0)
        {
            return ComponentRegistrationResult::HasLiveInstances;
        }
        if(m_UnloadingOwners.contains(it->second.ownerModuleId))
        {
            return ComponentRegistrationResult::ModuleUnloading;
        }
        if(it->second.operations.resetStorage != nullptr)
        {
            (void)it->second.operations.resetStorage(&registry);
        }
        m_Types.erase(it);
        return ComponentRegistrationResult::Ok;
    }

    const ComponentDescriptor* ComponentRegistry::Find(
        ComponentTypeId type) const noexcept
    {
        const auto it = m_Types.find(type.value);
        return it != m_Types.end() ? &it->second : nullptr;
    }

    const ComponentDescriptor* ComponentRegistry::Find(
        std::type_index runtimeType) const noexcept
    {
        for(const auto& [hash, descriptor] : m_Types)
        {
            (void)hash;
            if(descriptor.runtimeType == runtimeType)
            {
                return &descriptor;
            }
        }
        return nullptr;
    }

    ComponentDescriptor* ComponentRegistry::FindMutable(
        std::type_index runtimeType) noexcept
    {
        for(auto& [hash, descriptor] : m_Types)
        {
            (void)hash;
            if(descriptor.runtimeType == runtimeType)
            {
                return &descriptor;
            }
        }
        return nullptr;
    }

    ComponentDescriptor* ComponentRegistry::FindMutableByType(
        ComponentTypeId type) noexcept
    {
        const auto found = m_Types.find(type.value);
        return found != m_Types.end() ? &found->second : nullptr;
    }

    bool ComponentRegistry::Has(
        entt::registry& registry,
        EntityId entity,
        std::type_index runtimeType) const noexcept
    {
        const ComponentDescriptor* descriptor = Find(runtimeType);
        return descriptor != nullptr &&
            descriptor->operations.tryGet(
                &registry,
                static_cast<uint32_t>(ToEntt(entity))) != nullptr;
    }

    void* ComponentRegistry::TryGet(
        entt::registry& registry,
        EntityId entity,
        std::type_index runtimeType) noexcept
    {
        const ComponentDescriptor* descriptor = Find(runtimeType);
        return descriptor != nullptr
            ? descriptor->operations.tryGet(
                  &registry,
                  static_cast<uint32_t>(ToEntt(entity)))
            : nullptr;
    }

    void* ComponentRegistry::Emplace(
        entt::registry& registry,
        EntityId entity,
        std::type_index runtimeType,
        void* value,
        bool replace)
    {
        ComponentDescriptor* descriptor = FindMutable(runtimeType);
        if(descriptor == nullptr ||
            value == nullptr ||
            descriptor->ownerModuleId.empty() ||
            m_UnloadingOwners.contains(descriptor->ownerModuleId))
        {
            return nullptr;
        }
        const uint32_t rawEntity = static_cast<uint32_t>(ToEntt(entity));
        const bool existed = descriptor->operations.tryGet(&registry, rawEntity) != nullptr;
        void* result = descriptor->operations.emplace(
            &registry,
            rawEntity,
            value,
            replace);
        if(result != nullptr && !existed)
        {
            ++descriptor->liveCount;
        }
        return result;
    }

    bool ComponentRegistry::Remove(
        entt::registry& registry,
        EntityId entity,
        std::type_index runtimeType)
    {
        ComponentDescriptor* descriptor = FindMutable(runtimeType);
        if(descriptor == nullptr)
        {
            return false;
        }
        const bool removed = descriptor->operations.remove(
            &registry,
            static_cast<uint32_t>(ToEntt(entity)));
        if(removed)
        {
            DecrementLive(*descriptor);
        }
        return removed;
    }

    std::vector<SerializableComponentType>
    ComponentRegistry::GetSerializableTypes() const
    {
        std::vector<SerializableComponentType> result{};
        for(const auto& [hash, descriptor] : m_Types)
        {
            (void)hash;
            if(descriptor.save && descriptor.load)
            {
                result.push_back({descriptor.id, descriptor.stableName});
            }
        }
        std::sort(
            result.begin(),
            result.end(),
            [](const SerializableComponentType& lhs,
                const SerializableComponentType& rhs)
            {
                return lhs.stableName < rhs.stableName;
            });
        return result;
    }

    bool ComponentRegistry::Save(
        const entt::registry& registry,
        EntityId entity,
        ComponentTypeId type,
        std::string& output) const
    {
        const auto found = m_Types.find(type.value);
        if(found == m_Types.end() ||
            !found->second.save ||
            found->second.operations.tryGet == nullptr)
        {
            return false;
        }
        try
        {
            void* component = found->second.operations.tryGet(
                &const_cast<entt::registry&>(registry),
                static_cast<uint32_t>(ToEntt(entity)));
            if(component == nullptr)
            {
                return false;
            }
            output.clear();
            found->second.save(component, output);
            return true;
        }
        catch(...)
        {
            return false;
        }
    }

    bool ComponentRegistry::Validate(
        ComponentTypeId type,
        std::string_view input) const noexcept
    {
        const auto found = m_Types.find(type.value);
        if(found == m_Types.end() ||
            !found->second.load ||
            found->second.operations.createDefault == nullptr ||
            found->second.operations.destroyDefault == nullptr)
        {
            return false;
        }
        void* value = nullptr;
        try
        {
            value = found->second.operations.createDefault();
            if(value == nullptr)
            {
                return false;
            }
            found->second.load(value, input);
            found->second.operations.destroyDefault(value);
            return true;
        }
        catch(...)
        {
            if(value != nullptr)
            {
                found->second.operations.destroyDefault(value);
            }
            return false;
        }
    }

    bool ComponentRegistry::Load(
        entt::registry& registry,
        EntityId entity,
        ComponentTypeId type,
        std::string_view input)
    {
        ComponentDescriptor* descriptor = FindMutableByType(type);
        if(descriptor == nullptr ||
            !descriptor->load ||
            descriptor->operations.emplace == nullptr ||
            descriptor->operations.tryGet == nullptr ||
            descriptor->operations.destroyDefault == nullptr ||
            m_UnloadingOwners.contains(descriptor->ownerModuleId))
        {
            return false;
        }
        const uint32_t raw = static_cast<uint32_t>(ToEntt(entity));
        try
        {
            if(void* existing = descriptor->operations.tryGet(
                   &registry,
                   raw))
            {
                descriptor->load(existing, input);
                return true;
            }
            if(descriptor->operations.createDefault == nullptr)
            {
                return false;
            }
            void* value = descriptor->operations.createDefault();
            if(value == nullptr)
            {
                return false;
            }
            try
            {
                descriptor->load(value, input);
                void* stored = descriptor->operations.emplace(
                    &registry,
                    raw,
                    value,
                    false);
                descriptor->operations.destroyDefault(value);
                if(stored == nullptr)
                {
                    return false;
                }
                ++descriptor->liveCount;
                return true;
            }
            catch(...)
            {
                descriptor->operations.destroyDefault(value);
                throw;
            }
        }
        catch(...)
        {
            return false;
        }
    }

    void ComponentRegistry::OnEntityDestroying(entt::registry& registry, EntityId entity)
    {
        const uint32_t rawEntity = static_cast<uint32_t>(ToEntt(entity));
        for(auto& [hash, descriptor] : m_Types)
        {
            (void)hash;
            if(descriptor.operations.tryGet(&registry, rawEntity) != nullptr &&
                descriptor.operations.remove(&registry, rawEntity))
            {
                DecrementLive(descriptor);
            }
        }
    }

    void ComponentRegistry::RequestOwnerUnload(std::string_view ownerModuleId)
    {
        m_UnloadingOwners.emplace(ownerModuleId);
    }

    bool ComponentRegistry::CompletePendingOwnerUnloads(entt::registry& registry)
    {
        bool changed = false;
        for(auto it = m_UnloadingOwners.begin(); it != m_UnloadingOwners.end();)
        {
            const std::string owner = *it;
            for(auto typeIt = m_Types.begin(); typeIt != m_Types.end();)
            {
                ComponentDescriptor& descriptor = typeIt->second;
                if(descriptor.ownerModuleId != owner)
                {
                    ++typeIt;
                    continue;
                }
                const uint32_t removed = descriptor.operations.removeAll(&registry);
                assert(removed == descriptor.liveCount &&
                    "component live count drifted from registry");
                if(descriptor.operations.resetStorage != nullptr)
                {
                    (void)descriptor.operations.resetStorage(&registry);
                }
                descriptor.liveCount = 0;
                typeIt = m_Types.erase(typeIt);
                changed = true;
            }
            it = m_UnloadingOwners.erase(it);
            changed = true;
        }
        return changed;
    }

    bool ComponentRegistry::IsOwnerUnloading(
        std::string_view ownerModuleId) const noexcept
    {
        return m_UnloadingOwners.contains(std::string{ownerModuleId});
    }

    bool ComponentRegistry::HasLiveInstances(
        std::string_view ownerModuleId) const noexcept
    {
        return GetLiveCount(ownerModuleId) != 0;
    }

    uint32_t ComponentRegistry::GetLiveCount(
        std::string_view ownerModuleId) const noexcept
    {
        uint32_t count = 0;
        for(const auto& [hash, descriptor] : m_Types)
        {
            (void)hash;
            if(descriptor.ownerModuleId == ownerModuleId)
            {
                count += descriptor.liveCount;
            }
        }
        return count;
    }

    void ComponentRegistry::Clear() noexcept
    {
        m_Types.clear();
        m_UnloadingOwners.clear();
    }

    void ComponentRegistry::DecrementLive(ComponentDescriptor& descriptor) noexcept
    {
        if(descriptor.liveCount > 0)
        {
            --descriptor.liveCount;
        }
    }
}

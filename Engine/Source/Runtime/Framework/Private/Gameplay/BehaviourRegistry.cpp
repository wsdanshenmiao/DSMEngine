#include "BehaviourRegistry.h"
#include <algorithm>

namespace DSM
{
    uint64_t HashBehaviourTypeName(std::string_view name) noexcept
    {
        uint64_t hash = 14695981039346656037ull;
        for(const unsigned char c : name)
        {
            hash ^= c;
            hash *= 1099511628211ull;
        }
        return hash != 0 ? hash : 1;
    }

    bool BehaviourRegistry::Register(BehaviourTypeDescriptor descriptor)
    {
        if(descriptor.id.name.empty() ||
            descriptor.factory == nullptr ||
            descriptor.ownerModuleId.empty() ||
            HasRuntimeType(descriptor.runtimeType))
        {
            return false;
        }
        const auto [it, inserted] =
            m_Types.emplace(descriptor.id.hash, std::move(descriptor));
        return inserted;
    }

    bool BehaviourRegistry::Unregister(BehaviourTypeId type)
    {
        return m_Types.erase(type.hash) != 0;
    }

    std::unique_ptr<Behaviour> BehaviourRegistry::Create(BehaviourTypeId type) const
    {
        const auto it = m_Types.find(type.hash);
        if(it == m_Types.end() || !it->second.acceptingInstances ||
            !it->second.factory)
        {
            return nullptr;
        }
        return it->second.factory();
    }

    const BehaviourTypeDescriptor* BehaviourRegistry::Find(
        BehaviourTypeId type) const noexcept
    {
        const auto it = m_Types.find(type.hash);
        return it != m_Types.end() ? &it->second : nullptr;
    }

    const BehaviourTypeDescriptor* BehaviourRegistry::Find(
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

    const BehaviourTypeDescriptor* BehaviourRegistry::FindByName(
        std::string_view name) const noexcept
    {
        const uint64_t hash = HashBehaviourTypeName(name);
        const auto it = m_Types.find(hash);
        return it != m_Types.end() && it->second.id.name == name
            ? &it->second
            : nullptr;
    }

    bool BehaviourRegistry::HasRuntimeType(std::type_index type) const noexcept
    {
        return Find(type) != nullptr;
    }

    void BehaviourRegistry::UnregisterOwner(std::string_view ownerModuleId)
    {
        std::erase_if(m_Types, [&](const auto& pair)
        {
            return pair.second.ownerModuleId == ownerModuleId;
        });
    }

    void BehaviourRegistry::Clear() noexcept
    {
        m_Types.clear();
    }
}

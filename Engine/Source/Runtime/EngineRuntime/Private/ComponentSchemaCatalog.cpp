#include "ComponentSchemaCatalog.h"

#include <algorithm>

namespace DSM::Runtime::Detail
{
    ComponentSchemaCatalog& ComponentSchemaCatalog::Get()
    {
        static ComponentSchemaCatalog catalog{};
        return catalog;
    }

    void ComponentSchemaCatalog::RecordFailure(
        OwnerEntry& entry,
        ComponentRegistration::ComponentSchemaRegistrationResult result,
        std::string_view localName)
    {
        if(entry.firstError ==
            ComponentRegistration::ComponentSchemaRegistrationResult::Ok)
        {
            entry.firstError = result;
            entry.failedLocalName = std::string{localName};
        }
    }

    ComponentRegistration::ComponentSchemaRegistrationResult
    ComponentSchemaCatalog::Register(
        ComponentRegistration::ComponentSchemaDescriptor descriptor)
    {
        using Result = ComponentRegistration::ComponentSchemaRegistrationResult;
        if(descriptor.ownerModuleId.empty())
        {
            return Result::InvalidOwner;
        }
        if(descriptor.localName.empty() || !descriptor.id.IsValid())
        {
            return Result::InvalidLocalName;
        }

        OwnerEntry& entry = m_Owners[descriptor.ownerModuleId];
        if(entry.firstError != Result::Ok)
        {
            return entry.firstError;
        }

        const bool sameName = std::ranges::any_of(
            entry.schemas,
            [&](const auto& schema)
            {
                return schema.localName == descriptor.localName;
            });
        if(sameName)
        {
            RecordFailure(entry, Result::DuplicateLocalName, descriptor.localName);
            return Result::DuplicateLocalName;
        }

        const bool sameType = std::ranges::any_of(
            entry.schemas,
            [&](const auto& schema)
            {
                return schema.runtimeType == descriptor.runtimeType;
            });
        if(sameType)
        {
            RecordFailure(entry, Result::DuplicateType, descriptor.localName);
            return Result::DuplicateType;
        }
        for(const auto& [owner, other] : m_Owners)
        {
            if(owner == descriptor.ownerModuleId)
            {
                continue;
            }
            const bool registeredElsewhere = std::ranges::any_of(
                other.schemas,
                [&](const auto& schema)
                {
                    return schema.runtimeType == descriptor.runtimeType;
                });
            if(registeredElsewhere)
            {
                RecordFailure(entry, Result::DuplicateType, descriptor.localName);
                return Result::DuplicateType;
            }
        }

        entry.schemas.push_back(std::move(descriptor));
        return Result::Ok;
    }

    ComponentOwnerSnapshot ComponentSchemaCatalog::GetOwnerSnapshot(
        std::string_view ownerModuleId) const
    {
        const auto found = m_Owners.find(std::string{ownerModuleId});
        if(found == m_Owners.end())
        {
            return {};
        }
        ComponentOwnerSnapshot snapshot{};
        snapshot.schemas = found->second.schemas;
        snapshot.firstError = found->second.firstError;
        snapshot.failedLocalName = found->second.failedLocalName;
        std::sort(
            snapshot.schemas.begin(),
            snapshot.schemas.end(),
            [](const auto& lhs, const auto& rhs)
            {
                return lhs.localName < rhs.localName;
            });
        return snapshot;
    }

    bool ComponentSchemaCatalog::RemoveOwner(std::string_view ownerModuleId)
    {
        return m_Owners.erase(std::string{ownerModuleId}) != 0;
    }

    void ComponentSchemaCatalog::Clear() noexcept
    {
        m_Owners.clear();
    }
}

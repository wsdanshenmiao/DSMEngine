#pragma once

#include "ComponentRegistration.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace DSM::Runtime::Detail
{
    struct ComponentOwnerSnapshot
    {
        std::vector<ComponentRegistration::ComponentSchemaDescriptor> schemas{};
        ComponentRegistration::ComponentSchemaRegistrationResult firstError{
            ComponentRegistration::ComponentSchemaRegistrationResult::Ok};
        std::string failedLocalName{};

        bool HasError() const noexcept
        {
            return firstError != ComponentRegistration::ComponentSchemaRegistrationResult::Ok;
        }
    };

    class ComponentSchemaCatalog final
    {
    public:
        static ComponentSchemaCatalog& Get();

        ComponentRegistration::ComponentSchemaRegistrationResult Register(
            ComponentRegistration::ComponentSchemaDescriptor descriptor);
        ComponentOwnerSnapshot GetOwnerSnapshot(std::string_view ownerModuleId) const;
        bool RemoveOwner(std::string_view ownerModuleId);
        void Clear() noexcept;

    private:
        struct OwnerEntry
        {
            std::vector<ComponentRegistration::ComponentSchemaDescriptor> schemas{};
            ComponentRegistration::ComponentSchemaRegistrationResult firstError{
                ComponentRegistration::ComponentSchemaRegistrationResult::Ok};
            std::string failedLocalName{};
        };

        void RecordFailure(
            OwnerEntry& entry,
            ComponentRegistration::ComponentSchemaRegistrationResult result,
            std::string_view localName);

        std::unordered_map<std::string, OwnerEntry> m_Owners{};
    };
}

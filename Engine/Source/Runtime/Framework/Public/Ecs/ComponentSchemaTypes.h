#pragma once

#include <cstdint>

namespace DSM::ComponentRegistration
{
    enum class ComponentSchemaRegistrationResult : std::uint8_t
    {
        Ok,
        InvalidOwner,
        InvalidLocalName,
        DuplicateLocalName,
        DuplicateType
    };

    enum class ComponentOwnerActivationResult : std::uint8_t
    {
        Ok,
        RegistrationFailed,
        OwnerAlreadyActive,
        WorldBusy,
        WorldInstallFailed
    };

    struct ComponentOwnerActivationOutcome
    {
        ComponentOwnerActivationResult result{
            ComponentOwnerActivationResult::Ok};
        ComponentSchemaRegistrationResult registrationError{
            ComponentSchemaRegistrationResult::Ok};
    };
}

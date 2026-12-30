#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <typeindex>
#include <vector>

#include "ComponentSchemaAccess.h"

namespace DSM
{
    class ComponentRegistry final
    {
    public:
        bool InstallSchema(
            ComponentRegistration::ComponentSchemaDescriptor descriptor);
        const ComponentRegistration::ComponentSchemaDescriptor* Find(
            ComponentTypeId type) const noexcept;
        const ComponentRegistration::ComponentSchemaDescriptor* Find(
            std::type_index runtimeType) const noexcept;

        std::span<const ComponentRegistration::ComponentSchemaDescriptor>
        GetSchemas() const noexcept;

        bool Has(
            entt::registry& registry,
            EntityId entity,
            std::type_index runtimeType) const noexcept;
        void* TryGet(
            entt::registry& registry,
            EntityId entity,
            std::type_index runtimeType) noexcept;
        void* Emplace(
            entt::registry& registry,
            EntityId entity,
            std::type_index runtimeType,
            void* value,
            bool replace);
        bool Remove(
            entt::registry& registry,
            EntityId entity,
            std::type_index runtimeType);

        bool Save(
            entt::registry& registry,
            EntityId entity,
            ComponentTypeId type,
            SerializationValue& output) noexcept;
        bool Validate(
            ComponentTypeId type,
            const SerializationValue& input) const noexcept;
        bool Load(
            entt::registry& registry,
            EntityId entity,
            ComponentTypeId type,
            const SerializationValue& input,
            bool replace);

        std::uint32_t DestroyOwnerStorage(
            entt::registry& registry,
            std::string_view ownerModuleId);
        void Clear() noexcept;

    private:
        ComponentRegistration::ComponentSchemaDescriptor* FindMutable(
            std::type_index runtimeType) noexcept;
        ComponentRegistration::ComponentSchemaDescriptor* FindMutable(
            ComponentTypeId type) noexcept;

        std::vector<ComponentRegistration::ComponentSchemaDescriptor> m_Schemas{};
    };
}

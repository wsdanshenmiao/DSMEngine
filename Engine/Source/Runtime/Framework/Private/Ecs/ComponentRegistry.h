#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include "ComponentRegistration.h"

namespace DSM
{
    struct ComponentDescriptor
    {
        ComponentTypeId id{};
        std::string stableName{};
        std::string ownerModuleId{};
        std::type_index runtimeType{typeid(void)};
        GameObjectComponentPolicy policy{};
        ComponentOperations operations{};
        ComponentSaveFunction save{};
        ComponentLoadFunction load{};
        ComponentEditorFunction editor{};
        uint32_t liveCount{};
    };

    class ComponentRegistry final
    {
    public:
        ComponentRegistrationResult Register(ComponentRegistrationDescriptor descriptor);
        ComponentRegistrationResult Unregister(
            entt::registry& registry,
            ComponentTypeId type,
            std::string_view ownerModuleId);
        const ComponentDescriptor* Find(ComponentTypeId type) const noexcept;
        const ComponentDescriptor* Find(std::type_index runtimeType) const noexcept;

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
        std::vector<SerializableComponentType> GetSerializableTypes() const;
        bool Save(
            const entt::registry& registry,
            EntityId entity,
            ComponentTypeId type,
            std::string& output) const;
        bool Validate(
            ComponentTypeId type,
            std::string_view input) const noexcept;
        bool Load(
            entt::registry& registry,
            EntityId entity,
            ComponentTypeId type,
            std::string_view input);

        void OnEntityDestroying(entt::registry& registry, EntityId entity);
        void RequestOwnerUnload(std::string_view ownerModuleId);
        bool CompletePendingOwnerUnloads(entt::registry& registry);
        bool IsOwnerUnloading(std::string_view ownerModuleId) const noexcept;
        bool HasLiveInstances(std::string_view ownerModuleId) const noexcept;
        uint32_t GetLiveCount(std::string_view ownerModuleId) const noexcept;
        void Clear() noexcept;

    private:
        ComponentDescriptor* FindMutable(std::type_index runtimeType) noexcept;
        ComponentDescriptor* FindMutableByType(ComponentTypeId type) noexcept;
        void DecrementLive(ComponentDescriptor& descriptor) noexcept;

        std::unordered_map<uint64_t, ComponentDescriptor> m_Types{};
        std::unordered_set<std::string> m_UnloadingOwners{};
    };
}

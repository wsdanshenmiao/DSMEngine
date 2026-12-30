#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <typeindex>
#include <typeinfo>
#include <utility>

#include "DSM/Engine/ModuleExport.h"
#include "Component/ComponentTraits.h"
#include "ComponentSchemaTypes.h"
#include "ComponentReflection.h"
#include "SerializationValue.h"

namespace DSM
{
    class ComponentRegistry;
}

namespace DSM::ComponentRegistration
{
    class ComponentSchemaDescriptor;

    struct ComponentRuntimeOps
    {
        void* (*emplace)(
            void* registry,
            std::uint32_t entity,
            void* value,
            bool replace){};
        void* (*tryGet)(
            void* registry,
            std::uint32_t entity) noexcept{};
        bool (*remove)(
            void* registry,
            std::uint32_t entity){};
        std::uint32_t (*destroyStorage)(void* registry){};
    };

    struct ComponentPersistenceOps
    {
        bool (*encode)(
            const void* component,
            SerializationValue& output){};
        bool (*validate)(
            const SerializationValue& input){};
        bool (*decodeAndEmplace)(
            void* registry,
            std::uint32_t entity,
            const SerializationValue& input,
            bool replace){};
    };

    namespace Detail
    {
        template <typename T>
        void* EmplaceComponent(
            void* rawRegistry,
            std::uint32_t rawEntity,
            void* rawValue,
            bool replace)
        {
            if(rawRegistry == nullptr || rawValue == nullptr)
            {
                return nullptr;
            }
            auto& registry = *static_cast<entt::registry*>(rawRegistry);
            const auto entity = static_cast<entt::entity>(rawEntity);
            if(!registry.valid(entity) ||
                (!replace && registry.all_of<T>(entity)))
            {
                return nullptr;
            }
            auto& value = *static_cast<T*>(rawValue);
            if(replace)
            {
                return static_cast<void*>(
                    &registry.emplace_or_replace<T>(entity, std::move(value)));
            }
            return static_cast<void*>(
                &registry.emplace<T>(entity, std::move(value)));
        }

        template <typename T>
        void* TryGetComponent(
            void* rawRegistry,
            std::uint32_t rawEntity) noexcept
        {
            if(rawRegistry == nullptr)
            {
                return nullptr;
            }
            auto& registry = *static_cast<entt::registry*>(rawRegistry);
            const auto entity = static_cast<entt::entity>(rawEntity);
            return registry.valid(entity)
                ? static_cast<void*>(registry.try_get<T>(entity))
                : nullptr;
        }

        template <typename T>
        bool RemoveComponent(
            void* rawRegistry,
            std::uint32_t rawEntity)
        {
            if(rawRegistry == nullptr)
            {
                return false;
            }
            auto& registry = *static_cast<entt::registry*>(rawRegistry);
            const auto entity = static_cast<entt::entity>(rawEntity);
            if(!registry.valid(entity) || !registry.all_of<T>(entity))
            {
                return false;
            }
            registry.remove<T>(entity);
            return true;
        }

        template <typename T>
        std::uint32_t DestroyStorage(void* rawRegistry)
        {
            if(rawRegistry == nullptr)
            {
                return 0;
            }
            auto& registry = *static_cast<entt::registry*>(rawRegistry);
            const std::uint32_t count =
                static_cast<std::uint32_t>(registry.view<T>().size());
            (void)registry.reset(entt::type_hash<T>::value());
            return count;
        }

        DSM_RUNTIME_API ComponentSchemaRegistrationResult
        RegisterComponentSchema(ComponentSchemaDescriptor descriptor);
    }

    class ComponentSchemaDescriptor final
    {
    public:
        ComponentTypeId id{};
        std::type_index runtimeType{typeid(void)};
        std::string ownerModuleId{};
        std::string localName{};
        bool persistent{true};

        ComponentSchemaDescriptor(
            ComponentTypeId componentType,
            std::type_index type,
            std::string owner,
            std::string local,
            bool isPersistent,
            ComponentRuntimeOps runtime,
            ComponentPersistenceOps persistence)
            : id(componentType)
            , runtimeType(type)
            , ownerModuleId(std::move(owner))
            , localName(std::move(local))
            , persistent(isPersistent)
            , m_RuntimeOps(runtime)
            , m_PersistenceOps(persistence)
        {
        }

    private:
        friend class ::DSM::ComponentRegistry;

        ComponentRuntimeOps m_RuntimeOps{};
        ComponentPersistenceOps m_PersistenceOps{};
    };

    namespace Detail
    {
        template <typename T>
        ComponentSchemaDescriptor MakeComponentSchema(
            std::string_view ownerModuleId,
            std::string_view localName,
            bool persistent = true)
        {
            using Value = std::remove_cvref_t<T>;
            static_assert(
                ReflectedComponent<Value>,
                "DSM_REGISTER_COMPONENT 只支持公开字段、默认构造、无继承的聚合组件");

            ComponentRuntimeOps runtimeOps{
                &EmplaceComponent<Value>,
                &TryGetComponent<Value>,
                &RemoveComponent<Value>,
                &DestroyStorage<Value>};
            ComponentPersistenceOps persistenceOps{
                &EncodeComponent<Value>,
                &ValidateComponent<Value>,
                &DecodeAndEmplaceComponent<Value>};

            return ComponentSchemaDescriptor{
                MakeComponentTypeId(ownerModuleId, localName),
                std::type_index(typeid(Value)),
                std::string{ownerModuleId},
                std::string{localName},
                persistent,
                runtimeOps,
                persistenceOps};
        }

        template <typename T>
        void RegisterRuntimeOnlySchema(
            std::string_view ownerModuleId,
            std::string_view localName)
        {
            (void)RegisterComponentSchema(
                MakeComponentSchema<T>(ownerModuleId, localName, false));
        }

        template <typename T>
        class AutoComponentRegistrar final
        {
        public:
            AutoComponentRegistrar(
                std::string_view ownerModuleId,
                std::string_view localName)
            {
                (void)RegisterComponentSchema(
                    MakeComponentSchema<T>(
                        ownerModuleId,
                        localName));
            }
        };
    }
}

#define DSM_DETAIL_CONCAT_IMPL(left, right) left##right
#define DSM_DETAIL_CONCAT(left, right) DSM_DETAIL_CONCAT_IMPL(left, right)

#define DSM_REGISTER_COMPONENT(Type, LocalName)                                     \
    namespace                                                                       \
    {                                                                               \
        [[maybe_unused]] const ::DSM::ComponentRegistration::Detail::               \
            AutoComponentRegistrar<Type>                                            \
                DSM_DETAIL_CONCAT(g_DSMComponentRegistrar_, __LINE__){              \
                    DSM_MODULE_ID, LocalName};                                      \
    }

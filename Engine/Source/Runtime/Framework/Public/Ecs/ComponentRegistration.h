#pragma once

#include <cstddef>
#include <cstdint>
#include <concepts>
#include <functional>
#include <string>
#include <string_view>
#include <typeindex>
#include <typeinfo>
#include <utility>
#include <vector>
#include <entt/entt.hpp>
#include "DSM/Engine/ModuleExport.h"
#include "Component/ComponentTraits.h"
#include "ComponentAccess.h"

namespace DSM
{
    enum class ComponentRegistrationResult : uint8_t
    {
        Ok,
        InvalidName,
        DuplicateStableName,
        DuplicateRuntimeType,
        InvalidOwner,
        WorldRunning,
        ModuleUnloading,
        HasLiveInstances
    };

    using ComponentSaveFunction = std::function<void(const void*, std::string&)>;
    using ComponentLoadFunction = std::function<void(void*, std::string_view)>;
    using ComponentEditorFunction = std::function<void(void*)>;

    struct ComponentRegistrationOptions
    {
        std::string_view ownerModuleId{};
        ComponentSaveFunction save{};
        ComponentLoadFunction load{};
        ComponentEditorFunction editor{};
    };

    // 操作由知道具体 T 的组件作者模块实例化；Framework 只持有函数指针。
    struct ComponentOperations
    {
        size_t size{};
        size_t alignment{};
        void* (*emplace)(
            void* registry,
            uint32_t entity,
            void* value,
            bool replace){};
        void* (*tryGet)(
            void* registry,
            uint32_t entity) noexcept {};
        bool (*remove)(
            void* registry,
            uint32_t entity){};
        uint32_t (*removeAll)(void* registry){};
        void* (*createDefault)(){};
        void (*destroyDefault)(void* value){};
        bool (*resetStorage)(void* registry){};
    };

    struct SerializableComponentType
    {
        ComponentTypeId id{};
        std::string stableName{};
    };

    struct ComponentRegistrationDescriptor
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
    };

    DSM_RUNTIME_API ComponentRegistrationResult RegisterComponentRaw(
        WorldHandle world,
        ComponentRegistrationDescriptor descriptor);
    DSM_RUNTIME_API ComponentRegistrationResult UnregisterComponent(
        WorldHandle world,
        ComponentTypeId type,
        std::string_view ownerModuleId);
    DSM_RUNTIME_API std::vector<SerializableComponentType>
    GetSerializableComponentTypes(WorldHandle world);
    DSM_RUNTIME_API bool SaveComponentValue(
        WorldHandle world,
        EntityId entity,
        ComponentTypeId type,
        std::string& output);
    DSM_RUNTIME_API bool ValidateComponentValue(
        WorldHandle world,
        ComponentTypeId type,
        std::string_view input) noexcept;
    DSM_RUNTIME_API bool LoadComponentValue(
        WorldHandle world,
        EntityId entity,
        ComponentTypeId type,
        std::string_view input);

    template <FrameworkComponent T>
    ComponentRegistrationDescriptor MakeComponentRegistrationDescriptor(
        ComponentRegistrationOptions options)
    {
        using Value = std::remove_cvref_t<T>;
        ComponentOperations operations{
            sizeof(Value),
            alignof(Value),
            [](void* rawRegistry, uint32_t rawEntity, void* rawValue, bool)
                -> void*
            {
                auto& registry = *static_cast<entt::registry*>(rawRegistry);
                auto& value = *static_cast<Value*>(rawValue);
                return static_cast<void*>(
                    &registry.emplace_or_replace<Value>(
                        static_cast<entt::entity>(rawEntity),
                        std::move(value)));
            },
            [](void* rawRegistry, uint32_t rawEntity) noexcept -> void*
            {
                auto& registry = *static_cast<entt::registry*>(rawRegistry);
                return registry.try_get<Value>(
                    static_cast<entt::entity>(rawEntity));
            },
            [](void* rawRegistry, uint32_t rawEntity) -> bool
            {
                auto& registry = *static_cast<entt::registry*>(rawRegistry);
                const auto entity = static_cast<entt::entity>(rawEntity);
                if(!registry.all_of<Value>(entity))
                {
                    return false;
                }
                registry.remove<Value>(entity);
                return true;
            },
            [](void* rawRegistry) -> uint32_t
            {
                auto& registry = *static_cast<entt::registry*>(rawRegistry);
                std::vector<entt::entity> entities;
                for(const entt::entity entity : registry.view<Value>())
                {
                    entities.push_back(entity);
                }
                for(const entt::entity entity : entities)
                {
                    registry.remove<Value>(entity);
                }
                return static_cast<uint32_t>(entities.size());
            },
            []() -> void*
            {
                if constexpr(std::default_initializable<Value>)
                {
                    return new Value{};
                }
                else
                {
                    return nullptr;
                }
            },
            [](void* value)
            {
                delete static_cast<Value*>(value);
            },
            [](void* rawRegistry) -> bool
            {
                auto& registry = *static_cast<entt::registry*>(rawRegistry);
                return registry.reset(entt::type_hash<Value>::value());
            }};

        constexpr std::string_view stableName =
            ComponentTraits<Value>::stableName;
        return ComponentRegistrationDescriptor{
            MakeComponentTypeId(options.ownerModuleId, stableName),
            std::string{stableName},
            std::string{options.ownerModuleId},
            std::type_index(typeid(Value)),
            ComponentTraits<Value>::gameObject,
            operations,
            std::move(options.save),
            std::move(options.load),
            std::move(options.editor)};
    }

    template <FrameworkComponent T>
    ComponentRegistrationResult RegisterComponent(
        WorldHandle world,
        ComponentRegistrationOptions options = {})
    {
        if(options.ownerModuleId.empty())
        {
            return ComponentRegistrationResult::InvalidOwner;
        }
        if(ComponentTraits<std::remove_cvref_t<T>>::stableName.empty())
        {
            return ComponentRegistrationResult::InvalidName;
        }
        return RegisterComponentRaw(
            world,
            MakeComponentRegistrationDescriptor<T>(std::move(options)));
    }
}

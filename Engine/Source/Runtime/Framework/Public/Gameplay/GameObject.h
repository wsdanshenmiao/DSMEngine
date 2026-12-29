#pragma once

#include <cstddef>
#include <stdexcept>
#include <string_view>
#include <typeindex>
#include <typeinfo>
#include <utility>
#include <vector>
#include "DSM/Engine/ModuleExport.h"
#include "Component/EntityInfo.h"
#include "Component/Hierarchy.h"
#include "Component/Transform.h"
#include "Component/Camera.h"
#include "Component/Light.h"
#include "Component/MeshRenderer.h"
#include "ComponentAccess.h"

namespace DSM
{
    namespace Detail
    {
        // 这些函数只在 Framework 实现内部解包 registry，不向公共 API 暴露 EnTT。
        DSM_RUNTIME_API bool HasGameObjectComponent(
            WorldHandle world,
            EntityId entity,
            std::type_index type) noexcept;
        DSM_RUNTIME_API void* TryGetGameObjectComponent(
            WorldHandle world,
            EntityId entity,
            std::type_index type,
            bool writable) noexcept;
        DSM_RUNTIME_API void* SetGameObjectComponent(
            WorldHandle world,
            EntityId entity,
            std::type_index type,
            void* value,
            bool replace);
        DSM_RUNTIME_API void RemoveGameObjectComponent(
            WorldHandle world,
            EntityId entity,
            std::type_index type);
    }

    class DSM_RUNTIME_API GameObject
    {
    public:
        GameObject() noexcept = default;
        GameObject(WorldHandle world, EntityId entity) noexcept
            : m_World(world), m_Entity(entity) {}
        bool operator==(const GameObject&) const noexcept = default;

        static GameObject Create(WorldHandle world, std::string_view name = {});
        static GameObject Find(WorldHandle world, EntityId entity) noexcept;

        bool IsValid() const noexcept;
        EntityId GetEntityId() const noexcept { return m_Entity; }
        WorldHandle GetWorldHandle() const noexcept { return m_World; }

        std::string_view GetName() const noexcept;
        void SetName(std::string_view name) const;
        std::string_view GetTag() const noexcept;
        void SetTag(std::string_view tag) const;

        bool IsEnabled() const noexcept;
        bool IsActiveInHierarchy() const noexcept;
        void SetEnabled(bool enabled) const;

        GameObject GetParent() const noexcept;
        void SetParent(GameObject parent) const;
        size_t GetChildCount() const noexcept;
        GameObject GetChild(size_t index) const noexcept;
        std::vector<GameObject> GetChildren() const;

        template <GameObjectReadableComponent T>
        bool Has() const noexcept
        {
            return IsValid() &&
                Detail::HasGameObjectComponent(
                    m_World,
                    m_Entity,
                    std::type_index(typeid(T)));
        }

        template <GameObjectMutableComponent T>
        T* TryGet() const noexcept
        {
            if(!IsValid())
            {
                return nullptr;
            }
            return static_cast<T*>(
                Detail::TryGetGameObjectComponent(
                    m_World,
                    m_Entity,
                    std::type_index(typeid(T)),
                    true));
        }

        template <GameObjectMutableComponent T>
        T& Get() const
        {
            T* value = TryGet<T>();
            if(value == nullptr)
            {
                throw std::out_of_range("GameObject component not found");
            }
            return *value;
        }

        template <GameObjectReadableComponent T>
            requires (!GameObjectMutableComponent<T>)
        const T* TryGet() const noexcept
        {
            if(!IsValid())
            {
                return nullptr;
            }
            return static_cast<const T*>(
                Detail::TryGetGameObjectComponent(
                    m_World,
                    m_Entity,
                    std::type_index(typeid(T)),
                    false));
        }

        template <GameObjectReadableComponent T>
            requires (!GameObjectMutableComponent<T>)
        const T& Get() const
        {
            const T* value = TryGet<T>();
            if(value == nullptr)
            {
                throw std::out_of_range("GameObject component not found");
            }
            return *value;
        }

        template <GameObjectAddRemoveComponent T, typename... Args>
        T& AddComponent(Args&&... args) const
        {
            if(!IsValid())
            {
                throw std::out_of_range("GameObject is invalid");
            }
            T value(std::forward<Args>(args)...);
            void* result = Detail::SetGameObjectComponent(
                m_World,
                m_Entity,
                std::type_index(typeid(T)),
                &value,
                false);
            if(result == nullptr)
            {
                throw std::out_of_range("GameObject is invalid");
            }
            return *static_cast<T*>(result);
        }

        template <GameObjectAddRemoveComponent T, typename... Args>
        T& SetComponent(Args&&... args) const
        {
            if(!IsValid())
            {
                throw std::out_of_range("GameObject is invalid");
            }
            T value(std::forward<Args>(args)...);
            void* result = Detail::SetGameObjectComponent(
                m_World,
                m_Entity,
                std::type_index(typeid(T)),
                &value,
                true);
            if(result == nullptr)
            {
                throw std::out_of_range("GameObject is invalid");
            }
            return *static_cast<T*>(result);
        }

        template <GameObjectAddRemoveComponent T>
        void RemoveComponent() const
        {
            if(IsValid())
            {
                Detail::RemoveGameObjectComponent(
                    m_World,
                    m_Entity,
                    std::type_index(typeid(T)));
            }
        }

        void Destroy() const;

    private:
        WorldHandle m_World{};
        EntityId m_Entity{};
    };
}

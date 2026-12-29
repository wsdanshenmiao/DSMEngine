#pragma once

#include <cstdint>
#include <typeindex>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include "DSM/Engine/ModuleExport.h"
#include "ComponentAccess.h"

namespace DSM
{
    class GameObject;
    class World;
    class Behaviour;

    namespace Detail
    {
        DSM_RUNTIME_API void* TryGetBehaviourComponent(
            Behaviour* behaviour,
            std::type_index type) noexcept;
        DSM_RUNTIME_API bool QueryBehaviourActiveAndEnabled(
            const Behaviour* behaviour) noexcept;
    }

    enum class BehaviourRegistrationResult : uint8_t
    {
        Ok,
        InvalidName,
        DuplicateStableName,
        DuplicateRuntimeType,
        FactoryFailed,
        InvalidOwner,
        WorldRunning,
        HasLiveInstances,
        ModuleUnloading
    };

    struct BehaviourRegistrationOptions
    {
        std::string_view ownerModuleId{};
        int updateOrder{};
        bool allowMultiplePerEntity{};
    };

    struct BehaviourInfo
    {
        std::string stableTypeName{};
        bool enabled{true};
        bool activeAndEnabled{false};
    };

    struct BehaviourTypeId
    {
        uint64_t hash{};
        std::string name{};
        bool IsValid() const noexcept { return hash != 0; }
        bool operator==(const BehaviourTypeId&) const noexcept = default;
    };

    class DSM_RUNTIME_API Behaviour
    {
    public:
        virtual ~Behaviour() noexcept = default;

        // IsEnabled 只看自身开关；IsActiveAndEnabled 还叠加实体层级继承与失败状态。
        bool IsEnabled() const noexcept { return m_Enabled; }
        bool IsActiveAndEnabled() const noexcept;
        void SetEnabled(bool enabled);

        // 回调由 GameplayState 隔离调用；项目代码不要手工调用这些虚函数。
        virtual void OnAttach() {}
        virtual void OnEnable() {}
        virtual void OnStart() {}
        virtual void OnFixedUpdate(float) {}
        virtual void OnUpdate(float) {}
        virtual void OnLateUpdate(float) {}
        virtual void OnDisable() {}
        virtual void OnDetach() {}

    protected:
        EntityId SelfId() const noexcept { return m_Entity; }
        GameObject SelfObject() const noexcept;
        World GetWorld() const noexcept;

        template <GameObjectMutableComponent T>
        T* TryGet() const noexcept
        {
            return static_cast<T*>(
                Detail::TryGetBehaviourComponent(
                    const_cast<Behaviour*>(this),
                    std::type_index(typeid(T))));
        }

        template <GameObjectMutableComponent T>
        T& Get() const
        {
            T* value = TryGet<T>();
            if(value == nullptr)
            {
                throw std::out_of_range("Behaviour component not found");
            }
            return *value;
        }

        template <GameObjectReadableComponent T> requires (!GameObjectMutableComponent<T>)
        const T* TryGet() const noexcept
        {
            return static_cast<const T*>(
                Detail::TryGetBehaviourComponent(
                    const_cast<Behaviour*>(this),
                    std::type_index(typeid(T))));
        }

        template <GameObjectReadableComponent T> requires (!GameObjectMutableComponent<T>)
        const T& Get() const
        {
            const T* value = TryGet<T>();
            if(value == nullptr)
            {
                throw std::out_of_range("Behaviour component not found");
            }
            return *value;
        }

    private:
        friend class GameplayState;
        friend void* Detail::TryGetBehaviourComponent(
            Behaviour* behaviour,
            std::type_index type) noexcept;
        friend bool Detail::QueryBehaviourActiveAndEnabled(
            const Behaviour* behaviour) noexcept;

        bool Bind(WorldHandle world, EntityId entity, uint64_t generation) noexcept;
        void Unbind() noexcept;

        WorldHandle m_World{};
        EntityId m_Entity{};
        uint64_t m_generation{};
        bool m_Enabled{true};
    };

    namespace Detail
    {
        // Public/Gameplay 不暴露 EnTT，模板访问通过无类型内部入口落到私有 registry。
        DSM_RUNTIME_API void* TryGetBehaviourComponent(
            Behaviour* behaviour,
            std::type_index type) noexcept;
        DSM_RUNTIME_API bool SetBehaviourEnabled(
            WorldHandle world,
            Behaviour* behaviour,
            bool enabled);
        DSM_RUNTIME_API BehaviourRegistrationResult RegisterBehaviour(
            WorldHandle world,
            std::type_index runtimeType,
            std::function<std::unique_ptr<Behaviour>()> factory,
            std::string_view stableTypeName,
            BehaviourRegistrationOptions options);
        DSM_RUNTIME_API void AddBehaviour(
            WorldHandle world,
            EntityId entity,
            std::type_index runtimeType);
        DSM_RUNTIME_API bool AddBehaviourByName(
            WorldHandle world,
            EntityId entity,
            std::string_view stableTypeName);
        DSM_RUNTIME_API bool IsBehaviourRegistered(
            WorldHandle world,
            std::string_view stableTypeName) noexcept;
        DSM_RUNTIME_API Behaviour* TryGetBehaviour(
            WorldHandle world,
            EntityId entity,
            std::type_index runtimeType) noexcept;
        DSM_RUNTIME_API std::vector<BehaviourInfo> GetBehaviours(
            WorldHandle world,
            EntityId entity);
        DSM_RUNTIME_API bool SetBehaviourEnabled(
            WorldHandle world,
            EntityId entity,
            std::string_view stableTypeName,
            bool enabled);
        DSM_RUNTIME_API void RemoveBehaviour(
            WorldHandle world,
            EntityId entity,
            std::type_index runtimeType);
    }
}

#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string_view>
#include <typeindex>
#include <typeinfo>
#include "DSM/Engine/ModuleExport.h"
#include "Behaviour.h"
#include "ComponentAccess.h"

namespace DSM
{
    class GameObject;

    enum class ModuleUnloadResult : uint8_t
    {
        Pending, // 存在活跃阶段或回调，该 World 尚不能卸载项目 DLL
        Ready    // 当前 World 的实例和类型注册均已清理
    };

    class DSM_RUNTIME_API World final
    {
    public:
        World() noexcept;
        explicit World(WorldHandle handle) noexcept;
        ~World() noexcept;
        World(const World&) noexcept;
        World(World&&) noexcept;
        World& operator=(const World&) noexcept;
        World& operator=(World&&) noexcept;

        bool IsValid() const noexcept;
        WorldHandle GetHandle() const noexcept { return m_Handle; }

        EntityId CreateEntity(std::string_view name = {});
        void DestroyEntity(EntityId entity);
        bool IsEntityValid(EntityId entity) const noexcept;
        size_t GetEntityCount() const noexcept;
        size_t GetPendingDestroyCount() const noexcept;

        GameObject CreateGameObject(std::string_view name = {});
        GameObject FindGameObject(EntityId entity) noexcept;
        std::vector<GameObject> GetRootGameObjects() const;

        template <typename T>
        BehaviourRegistrationResult RegisterBehaviour(
            std::string_view stableTypeName,
            BehaviourRegistrationOptions options = {})
        {
            return Detail::RegisterBehaviour(
                m_Handle,
                std::type_index(typeid(T)),
                [] { return std::make_unique<T>(); },
                stableTypeName,
                options);
        }

        BehaviourRegistrationResult UnregisterBehaviour(
            std::string_view stableTypeName,
            std::string_view ownerModuleId);

        template <typename T>
        void AddBehaviour(EntityId entity)
        {
            Detail::AddBehaviour(m_Handle, entity, std::type_index(typeid(T)));
        }

        // 序列化与 Editor 不依赖项目编译期类型，只按稳定类型名操作。
        bool AddBehaviour(EntityId entity, std::string_view stableTypeName)
        {
            return Detail::AddBehaviourByName(m_Handle, entity, stableTypeName);
        }
        bool IsBehaviourRegistered(std::string_view stableTypeName) const noexcept
        {
            return Detail::IsBehaviourRegistered(m_Handle, stableTypeName);
        }
        std::vector<BehaviourInfo> GetBehaviours(EntityId entity) const
        {
            return Detail::GetBehaviours(m_Handle, entity);
        }
        bool SetBehaviourEnabled(
            EntityId entity,
            std::string_view stableTypeName,
            bool enabled)
        {
            return Detail::SetBehaviourEnabled(
                m_Handle,
                entity,
                stableTypeName,
                enabled);
        }

        template <typename T>
        T* TryGetBehaviour(EntityId entity) noexcept
        {
            return static_cast<T*>(
                Detail::TryGetBehaviour(m_Handle, entity, std::type_index(typeid(T))));
        }

        template <typename T>
        void RemoveBehaviour(EntityId entity)
        {
            Detail::RemoveBehaviour(m_Handle, entity, std::type_index(typeid(T)));
        }

        // 幂等；只有真正完成回调清理并注销类型时才返回 Ready。
        ModuleUnloadResult UnloadModule(std::string_view ownerModuleId);
        // EngineRuntime 按固定阶段驱动；禁止在 Behaviour 回调中重入。
        void RunPhase(UpdatePhase phase, float deltaTime);
        void Shutdown();

    private:
        WorldHandle m_Handle{};
    };
}

#pragma once
#ifndef __COMPONENT_H__
#define __COMPONENT_H__

#include <cstdint>
#include <memory>

namespace DSM {
    class GameObjectImpl;

    class IComponent
    {
    public:
        IComponent(std::shared_ptr<GameObjectImpl> gameObject) noexcept;
        IComponent(const IComponent&) = delete;
        IComponent& operator=(const IComponent&) = delete;
        IComponent(IComponent&& other) noexcept;
        IComponent& operator=(IComponent&& other) noexcept;
        virtual ~IComponent() = default;

        uint64_t GetInstanceId() const noexcept { return m_InstanceId; }
        bool IsDirty() const noexcept { return m_IsDirty; }
        void SetDirty(bool dirty) noexcept;
        std::shared_ptr<GameObjectImpl> GetGameObject() const noexcept { return m_GameObject.lock(); }

    protected:
        std::weak_ptr<GameObjectImpl> m_GameObject{};
        bool m_IsDirty{true};
        uint64_t m_InstanceId{0};
    };

} // namespace DSM


#endif

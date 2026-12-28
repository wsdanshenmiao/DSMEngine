#pragma once

#include "EcsView.h"
#include "ComponentAccess.h"

namespace DSM
{
    class DSM_RUNTIME_API Entity
    {
    public:
        Entity() noexcept = default;
        Entity(WorldHandle world, EntityId id) noexcept : m_World(world), m_Id(id) {}

        bool IsValid() const noexcept;
        explicit operator bool() const noexcept { return IsValid(); }
        EntityId GetId() const noexcept { return m_Id; }
        WorldHandle GetWorldHandle() const noexcept { return m_World; }

        template <FrameworkComponent T>
        bool Has() const noexcept
        {
            return IsValid() && EcsView(m_World).Has<T>(m_Id);
        }

        template <FrameworkComponent T>
        T* TryGet() const noexcept
        {
            return IsValid() ? EcsView(m_World).TryGet<T>(m_Id) : nullptr;
        }

        template <FrameworkComponent T>
        T& Get() const
        {
            return EcsView(m_World).Get<T>(m_Id);
        }

        bool IsEnabled() const noexcept;
        bool IsActiveInHierarchy() const noexcept;
        void SetEnabled(bool enabled) const;

    private:
        WorldHandle m_World{};
        EntityId m_Id{};
    };
}

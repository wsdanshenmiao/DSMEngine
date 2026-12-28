#pragma once

#include <span>
#include <vector>
#include "FrameworkTypes.h"

namespace DSM
{
    class PendingDestroyQueue
    {
    public:
        void Append(EntityId entity)
        {
            m_Pending.push_back(entity);
        }

        std::span<const EntityId> Pending() const noexcept
        {
            return m_Pending;
        }

        bool Empty() const noexcept
        {
            return m_Pending.empty();
        }

        void Clear() noexcept
        {
            m_Pending.clear();
        }

    private:
        std::vector<EntityId> m_Pending{};
    };
}

#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>
#include "Behaviour.h"

namespace DSM
{
    struct BehaviourSet
    {
        BehaviourSet() = default;
        BehaviourSet(const BehaviourSet&) = delete;
        BehaviourSet& operator=(const BehaviourSet&) = delete;
        BehaviourSet(BehaviourSet&&) noexcept = default;
        BehaviourSet& operator=(BehaviourSet&&) noexcept = default;

        struct Entry
        {
            Entry() = default;
            Entry(const Entry&) = delete;
            Entry& operator=(const Entry&) = delete;
            Entry(Entry&&) noexcept = default;
            Entry& operator=(Entry&&) noexcept = default;

            BehaviourTypeId type{};
            std::unique_ptr<Behaviour> instance{};
            uint64_t attachSequence{};
            bool started{false};
            bool pendingAttach{true};
            bool pendingRemove{false};
            bool attachStarted{false};
            bool disableRequired{false};
            bool detachStarted{false};
            bool failed{false};
            uint64_t generation{};
            uint64_t enabledAtPhase{}; // 非 0 时表示当前 RunPhase 刚启用，本阶段不得执行回调
            bool attachedInCurrentPhase{}; // RunPhase 外 Add 的实例允许在本阶段首次执行
        };

        std::vector<Entry> entries{};
    };

    struct BehaviourInvocationKey
    {
        EntityId entity{};
        Behaviour* instance{};
        uint64_t generation{};
    };

    struct BehaviourInvocation
    {
        EntityId entity{};
        BehaviourTypeId type{};
        Behaviour* instance{};
        uint64_t generation{};
        int updateOrder{};
        uint64_t attachSequence{};
    };

    class BehaviourInvocationList
    {
    public:
        std::span<const BehaviourInvocation> Current() const noexcept
        {
            return m_Current;
        }

        void AppendNext(BehaviourInvocation invocation)
        {
            m_Next.push_back(std::move(invocation));
        }

        void CommitNextPhase() noexcept
        {
            // 只对本阶段已登记的实例排序；PreparePhase 回调中新加的项留在 m_Next。
            std::sort(
                m_Next.begin(),
                m_Next.end(),
                [](const BehaviourInvocation& lhs, const BehaviourInvocation& rhs)
                {
                    if(lhs.updateOrder != rhs.updateOrder)
                    {
                        return lhs.updateOrder < rhs.updateOrder;
                    }
                    return lhs.attachSequence < rhs.attachSequence;
                });
            m_Current = std::move(m_Next);
            m_Next.clear();
        }

        void Clear() noexcept
        {
            m_Current.clear();
            m_Next.clear();
        }

    private:
        std::vector<BehaviourInvocation> m_Current{};
        std::vector<BehaviourInvocation> m_Next{};
    };
}

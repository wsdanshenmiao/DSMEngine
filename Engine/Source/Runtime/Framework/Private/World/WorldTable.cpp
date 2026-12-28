#include "WorldTable.h"
#include "WorldState.h"

namespace DSM
{
    WorldTable& GetWorldTable() noexcept
    {
        // 单线程阶段只保留一个句柄表，避免在公共头暴露可变全局状态。
        static WorldTable table;
        return table;
    }

    WorldHandle WorldTable::Create(std::unique_ptr<WorldState> state)
    {
        WorldHandle handle{m_NextId++};
        state->SetWorldHandle(handle);
        m_Worlds.emplace(handle.value, Entry{std::move(state), 0});
        return handle;
    }

    void WorldTable::Acquire(WorldHandle handle) noexcept
    {
        if(const auto it = m_Worlds.find(handle.value); it != m_Worlds.end())
        {
            ++it->second.references;
        }
    }

    void WorldTable::Release(WorldHandle handle) noexcept
    {
        const auto it = m_Worlds.find(handle.value);
        if(it == m_Worlds.end())
        {
            return;
        }
        if(it->second.references > 0)
        {
            --it->second.references;
        }
        if(it->second.references == 0)
        {
            m_Worlds.erase(it);
        }
    }

    bool WorldTable::Destroy(WorldHandle handle) noexcept
    {
        return m_Worlds.erase(handle.value) != 0;
    }

    WorldState* WorldTable::Resolve(WorldHandle handle) noexcept
    {
        const auto it = m_Worlds.find(handle.value);
        return it != m_Worlds.end() ? it->second.state.get() : nullptr;
    }

    const WorldState* WorldTable::Resolve(WorldHandle handle) const noexcept
    {
        const auto it = m_Worlds.find(handle.value);
        return it != m_Worlds.end() ? it->second.state.get() : nullptr;
    }
}

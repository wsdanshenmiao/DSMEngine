#pragma once

#include <memory>
#include <unordered_map>
#include "FrameworkTypes.h"

namespace DSM
{
    class WorldState;

    class WorldTable
    {
    public:
        // World 负责 Acquire/Release；EcsView、GameObject 等裸句柄不增加引用计数。
        WorldHandle Create(std::unique_ptr<WorldState> state);
        void Acquire(WorldHandle handle) noexcept;
        void Release(WorldHandle handle) noexcept;
        bool Destroy(WorldHandle handle) noexcept;
        WorldState* Resolve(WorldHandle handle) noexcept;
        const WorldState* Resolve(WorldHandle handle) const noexcept;

    private:
        struct Entry
        {
            std::unique_ptr<WorldState> state{};
            uint32_t references{};
        };

        std::unordered_map<uint64_t, Entry> m_Worlds{};
        uint64_t m_NextId{1};
    };

    WorldTable& GetWorldTable() noexcept;
}

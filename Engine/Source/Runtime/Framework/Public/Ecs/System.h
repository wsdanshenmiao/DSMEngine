#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include "EcsView.h"

namespace DSM
{
    class SystemContext
    {
    public:
        // 普通系统只获得只读 registry 出口和受控数据写入能力，不能修改结构。
        SystemContext() noexcept = default;
        SystemContext(WorldHandle world, float deltaTime) noexcept
            : m_World(world), m_DeltaTime(deltaTime) {}

        EcsView GetEcsView() const noexcept { return EcsView(m_World); }
        float GetDeltaTime() const noexcept { return m_DeltaTime; }

    private:
        WorldHandle m_World{};
        float m_DeltaTime{};
    };

    using SystemFunction = std::function<void(SystemContext&)>;

    struct SystemDescriptor
    {
        std::string name{};
        UpdatePhase phase{};
        int order{};
        uint64_t registrationSequence{};
        SystemFunction execute{};
    };

    class StructuralSystemContext
    {
    public:
        // 结构系统不持有 EcsView，只能通过 World 即时 API 在独占阶段改结构。
        StructuralSystemContext() noexcept = default;
        StructuralSystemContext(WorldHandle world, float deltaTime) noexcept
            : m_World(world), m_DeltaTime(deltaTime) {}

        WorldHandle GetWorldHandle() const noexcept { return m_World; }
        float GetDeltaTime() const noexcept { return m_DeltaTime; }

    private:
        WorldHandle m_World{};
        float m_DeltaTime{};
    };

    using StructuralSystemFunction = std::function<void(StructuralSystemContext&)>;

    struct StructuralSystemDescriptor
    {
        std::string name{};
        UpdatePhase phase{};
        int order{};
        uint64_t registrationSequence{};
        StructuralSystemFunction execute{};
    };

    DSM_RUNTIME_API bool RegisterDataSystem(
        WorldHandle world,
        SystemDescriptor descriptor);
    DSM_RUNTIME_API bool RegisterStructuralSystem(
        WorldHandle world,
        StructuralSystemDescriptor descriptor);
}

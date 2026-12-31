#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include "System.h"

namespace DSM {
class SystemScheduler
{
public:
    bool RegisterData(SystemDescriptor descriptor);
    bool RegisterStructural(StructuralSystemDescriptor descriptor);
    void RunDataPhase(UpdatePhase phase, SystemContext& context);
    void RunStructuralPhase(UpdatePhase phase, StructuralSystemContext& context);
    void Clear() noexcept;

private:
    std::array<std::vector<SystemDescriptor>, static_cast<size_t>(UpdatePhase::Count)> m_DataSystems{};
    std::array<std::vector<StructuralSystemDescriptor>, static_cast<size_t>(UpdatePhase::Count)> m_StructuralSystems{};
    uint64_t m_NextSequence{1};
    bool m_Running{};
};
} // namespace DSM

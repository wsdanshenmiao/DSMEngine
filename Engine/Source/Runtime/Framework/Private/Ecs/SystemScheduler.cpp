#include "SystemScheduler.h"
#include "World/WorldState.h"
#include <algorithm>

namespace DSM {
bool SystemScheduler::RegisterData(SystemDescriptor descriptor)
{
    size_t phaseIndex = static_cast<size_t>(descriptor.phase);
    // 在运行中不能注册新的 system
    if (m_Running || descriptor.name.empty() || !descriptor.execute || 
        phaseIndex >= static_cast<size_t>(UpdatePhase::Count)) {
        return false;
    }

    descriptor.registrationSequence = m_NextSequence++;
    auto& list = m_DataSystems[phaseIndex];
    list.push_back(std::move(descriptor));

    // order 优先，同值时保持跨注销/重注册单调递增的登记顺序。
    std::ranges::sort(list, [](const auto& lhs, const auto& rhs) {
        return lhs.order != rhs.order ? lhs.order < rhs.order : 
            lhs.registrationSequence < rhs.registrationSequence;
    });
    return true;
}

bool SystemScheduler::RegisterStructural(StructuralSystemDescriptor descriptor)
{
    size_t phaseIndex = static_cast<size_t>(descriptor.phase);
    if (m_Running || descriptor.name.empty() || !descriptor.execute || 
        phaseIndex >= static_cast<size_t>(UpdatePhase::Count)) {
        return false;
    }
    descriptor.registrationSequence = m_NextSequence++;
    
    auto& list = m_StructuralSystems[phaseIndex];
    list.push_back(std::move(descriptor));

    // order 优先，同值时保持跨注销/重注册单调递增的登记顺序。
    std::ranges::sort(list, [](const auto& lhs, const auto& rhs) {
        return lhs.order != rhs.order ? lhs.order < rhs.order : 
            lhs.registrationSequence < rhs.registrationSequence;
    });
    return true;
}

void SystemScheduler::RunDataPhase(UpdatePhase phase, SystemContext& context)
{
    FlagScope running{m_Running};
    for (auto& system : m_DataSystems[static_cast<size_t>(phase)]) {
        if (system.execute) {
            system.execute(context);
        }
    }
}

void SystemScheduler::RunStructuralPhase(UpdatePhase phase, StructuralSystemContext& context)
{
    FlagScope running{m_Running};
    for (auto& system : m_StructuralSystems[static_cast<size_t>(phase)]) {
        if (system.execute) {
            system.execute(context);
        }
    }
}

void SystemScheduler::Clear() noexcept
{
    for (auto& list : m_DataSystems) {
        list.clear();
    }
    for (auto& list : m_StructuralSystems) {
        list.clear();
    }
}
} // namespace DSM

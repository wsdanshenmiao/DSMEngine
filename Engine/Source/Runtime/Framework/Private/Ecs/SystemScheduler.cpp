#include "SystemScheduler.h"
#include "World/WorldState.h"
#include "World/WorldTable.h"
#include <algorithm>

namespace DSM
{
    bool SystemScheduler::RegisterData(SystemDescriptor descriptor)
    {
        if(m_Running || descriptor.name.empty() || !descriptor.execute)
        {
            return false;
        }
        descriptor.registrationSequence = m_NextSequence++;
        auto& list = m_DataSystems[static_cast<size_t>(descriptor.phase)];
        list.push_back(std::move(descriptor));
        // order 优先，同值时保持跨注销/重注册单调递增的登记顺序。
        std::sort(list.begin(), list.end(), [](const auto& lhs, const auto& rhs)
        {
            return lhs.order != rhs.order
                ? lhs.order < rhs.order
                : lhs.registrationSequence < rhs.registrationSequence;
        });
        return true;
    }

    bool SystemScheduler::RegisterStructural(StructuralSystemDescriptor descriptor)
    {
        if(m_Running || descriptor.name.empty() || !descriptor.execute)
        {
            return false;
        }
        descriptor.registrationSequence = m_NextSequence++;
        auto& list = m_StructuralSystems[static_cast<size_t>(descriptor.phase)];
        list.push_back(std::move(descriptor));
        std::sort(list.begin(), list.end(), [](const auto& lhs, const auto& rhs)
        {
            return lhs.order != rhs.order
                ? lhs.order < rhs.order
                : lhs.registrationSequence < rhs.registrationSequence;
        });
        return true;
    }

    void SystemScheduler::RunDataPhase(UpdatePhase phase, SystemContext& context)
    {
        FlagScope running{m_Running};
        for(auto& system : m_DataSystems[static_cast<size_t>(phase)])
        {
            if(system.execute)
            {
                system.execute(context);
            }
        }
    }

    void SystemScheduler::RunStructuralPhase(
        UpdatePhase phase,
        StructuralSystemContext& context)
    {
        FlagScope running{m_Running};
        for(auto& system : m_StructuralSystems[static_cast<size_t>(phase)])
        {
            if(system.execute)
            {
                system.execute(context);
            }
        }
    }

    void SystemScheduler::Clear() noexcept
    {
        for(auto& list : m_DataSystems)
        {
            list.clear();
        }
        for(auto& list : m_StructuralSystems)
        {
            list.clear();
        }
    }

    bool RegisterDataSystem(WorldHandle world, SystemDescriptor descriptor)
    {
        WorldState* state = GetWorldTable().Resolve(world);
        return state != nullptr && state->RegisterDataSystem(std::move(descriptor));
    }

    bool RegisterStructuralSystem(
        WorldHandle world,
        StructuralSystemDescriptor descriptor)
    {
        WorldState* state = GetWorldTable().Resolve(world);
        return state != nullptr &&
            state->RegisterStructuralSystem(std::move(descriptor));
    }
}

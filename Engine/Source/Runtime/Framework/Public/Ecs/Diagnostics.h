#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include "FrameworkTypes.h"

namespace DSM
{
    enum class BehaviourCallback : uint8_t
    {
        Attach,
        Enable,
        Start,
        FixedUpdate,
        Update,
        LateUpdate,
        Disable,
        Detach
    };

    struct BehaviourFailure
    {
        WorldHandle world{};
        EntityId entity{};
        uint64_t generation{};
        std::string ownerModuleId{};
        std::string stableTypeName{};
        BehaviourCallback callback{};
        std::string message{};
    };

    using BehaviourFailureSink = std::function<void(const BehaviourFailure&)>;
}

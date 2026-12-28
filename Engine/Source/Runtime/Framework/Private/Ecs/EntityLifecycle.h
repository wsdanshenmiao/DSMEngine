#pragma once

#include <entt/entt.hpp>
#include "FrameworkTypes.h"

namespace DSM
{
    struct EntityLifecycleState
    {
        // 与实体同池保存，IsValid/Behaviour 跳过判断不需要扫描待销毁队列。
        bool pendingDestroy{};
        // 缓存“自身启用且全部祖先启用”的结算结果，关闭时先更新它再执行回调。
        bool activeInHierarchy{true};
    };

    inline entt::entity ToEntt(EntityId entity) noexcept
    {
        return entity.value == 0
            ? entt::null
            : static_cast<entt::entity>(entity.value - 1);
    }

    inline EntityId FromEntt(entt::entity entity) noexcept
    {
        return entity == entt::null
            ? EntityId{}
            : EntityId{static_cast<uint64_t>(entity) + 1};
    }
}

#pragma once

#include "Component/ComponentHandle.h"
#include "Object/GameObjectImpl.h"
#include "SceneFacadeInternal.h"

#include <memory>
#include <utility>

namespace DSM
{
    template <typename Component>
    std::shared_ptr<Component> ResolveComponentFacade(const ComponentHandle& handle) noexcept
    {
        if (!handle.IsValid()) {
            return {};
        }
        auto gameObject = ResolveGameObjectHandle(handle.scene, handle.object);
        if (gameObject == nullptr) {
            return {};
        }
        Component* component = gameObject->template GetComponent<Component>();
        return component != nullptr && component->GetInstanceId() == handle.instance
            ? std::shared_ptr<Component>{std::move(gameObject), component}
            : std::shared_ptr<Component>{};
    }
}

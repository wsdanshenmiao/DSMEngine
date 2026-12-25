#include "Component/Component.h"

#include "Object/GameObjectImpl.h"

#include <utility>

namespace DSM
{
    IComponent::IComponent(std::shared_ptr<GameObjectImpl> gameObject) noexcept
        : m_GameObject(std::move(gameObject))
    {
        if (auto owner = m_GameObject.lock()) {
            m_InstanceId = owner->AllocateComponentInstanceId();
        }
    }

    IComponent::IComponent(IComponent&& other) noexcept
        : m_GameObject(std::move(other.m_GameObject)),
          m_IsDirty(other.m_IsDirty),
          m_InstanceId(std::exchange(other.m_InstanceId, 0))
    {
        other.m_IsDirty = false;
    }

    IComponent& IComponent::operator=(IComponent&& other) noexcept
    {
        if (this == &other) {
            return *this;
        }
        m_GameObject = std::move(other.m_GameObject);
        m_IsDirty = other.m_IsDirty;
        other.m_IsDirty = false;
        m_InstanceId = std::exchange(other.m_InstanceId, 0);
        return *this;
    }
    
    void IComponent::SetDirty(bool dirty) noexcept
    {
        m_IsDirty = dirty;
        if(auto object = GetGameObject(); m_IsDirty && object){
            object->MarkSceneDirty();
        }
    }
}

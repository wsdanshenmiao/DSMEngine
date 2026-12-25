#include "Component/ComponentFacade.h"
#include "Component/ComponentRegistry.h"
#include "Component/Light.h"
#include "Component/LightImpl.h"
#include "Object/GameObjectImpl.h"

namespace DSM
{
    bool Light::IsValid() const noexcept
    {
        return ResolveComponentFacade<LightImpl>(
            m_Handle) != nullptr;
    }

    LightType Light::GetType() const noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            return component->GetType();
        }
        return LightType::Directional;
    }

    Math::Vector4 Light::GetColor() const noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            return component->GetColor();
        }
        return {1.0f, 1.0f, 1.0f, 1.0f};
    }

    Math::Vector3 Light::GetDirection() const noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            return component->GetDirection();
        }
        return {0.0f, 0.0f, -1.0f};
    }

    Math::Vector3 Light::GetPosition() const noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            return component->GetPosition();
        }
        return {};
    }

    float Light::GetRange() const noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            return component->GetRange();
        }
        return 0.0f;
    }

    float Light::GetInnerAngle() const noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            return component->GetInnerAngle();
        }
        return 0.0f;
    }

    float Light::GetOuterAngle() const noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            return component->GetOuterAngle();
        }
        return 0.0f;
    }

    Math::AxisAlignedBox Light::GetBounds() const noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            return component->GetBounds();
        }
        return {};
    }

    void Light::SetType(LightType type) noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            component->SetType(type);
        }
    }

    void Light::SetColor(Math::Vector4 color) noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            component->SetColor(color);
        }
    }

    void Light::SetDirection(Math::Vector3 direction) noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            component->SetDirection(direction);
        }
    }

    void Light::SetPosition(Math::Vector3 position) noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            component->SetPosition(position);
        }
    }

    void Light::SetRange(float range) noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            component->SetRange(range);
        }
    }

    void Light::SetInnerAngle(float angle) noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            component->SetInnerAngle(angle);
        }
    }

    void Light::SetOuterAngle(float angle) noexcept
    {
        if (auto component = ResolveComponentFacade<LightImpl>(
                m_Handle)) {
            component->SetOuterAngle(angle);
        }
    }

    namespace
    {
        const IComponent* GetLight(const GameObjectImpl& object) noexcept
        {
            return object.GetComponent<LightImpl>();
        }

        bool AddLight(GameObjectImpl& object)
        {
            if (!object.HasComponent<LightImpl>()) {
                object.AddComponent<LightImpl>();
            }
            return object.HasComponent<LightImpl>();
        }

        bool RemoveLight(GameObjectImpl& object) noexcept
        {
            return object.RemoveComponent<LightImpl>();
        }

        void CopyLight(GameObjectImpl& destination, const GameObjectImpl& source)
        {
            auto* sourceComponent = source.GetComponent<LightImpl>();
            auto* destinationComponent = destination.GetComponent<LightImpl>();
            if (sourceComponent == nullptr || destinationComponent == nullptr) {
                return;
            }
            destinationComponent->SetType(sourceComponent->GetType())
                .SetColor(sourceComponent->GetColor())
                .SetDirection(sourceComponent->GetDirection())
                .SetPosition(sourceComponent->GetPosition())
                .SetRange(sourceComponent->GetRange())
                .SetInnerAngle(sourceComponent->GetInnerAngle())
                .SetOuterAngle(sourceComponent->GetOuterAngle());
        }
    }

    const ComponentOperations& GetLightComponentOperations() noexcept
    {
        static constexpr ComponentOperations operations{
            Light::TypeId,
            &GetLight,
            &AddLight,
            &RemoveLight,
            &CopyLight
        };
        return operations;
    }
}

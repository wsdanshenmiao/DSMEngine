#include "Component/ComponentFacade.h"
#include "Component/ComponentRegistry.h"
#include "Component/TransformComponent.h"
#include "Component/TransformComponentImpl.h"
#include "Component/CameraComponentImpl.h"
#include "Object/GameObjectImpl.h"

namespace DSM
{
    bool TransformComponent::IsValid() const noexcept
    {
        return ResolveComponentFacade<TransformComponentImpl>(
            m_Handle) != nullptr;
    }

    Math::Vector3 TransformComponent::GetPosition() const noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            return component->GetPosition();
        }
        return {};
    }

    Math::Vector3 TransformComponent::GetScale() const noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            return component->GetScale();
        }
        return {};
    }

    Math::Quaternion TransformComponent::GetRotation() const noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            return component->GetRotation();
        }
        return {};
    }

    Math::Vector3 TransformComponent::GetRightAxis() const noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            return component->GetRightAxis();
        }
        return {};
    }

    Math::Vector3 TransformComponent::GetUpAxis() const noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            return component->GetUpAxis();
        }
        return {};
    }

    Math::Vector3 TransformComponent::GetForwardAxis() const noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            return component->GetForwardAxis();
        }
        return {};
    }

    Math::Matrix4 TransformComponent::GetLocalMatrix() const noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            return component->GetLocalMatrix();
        }
        return {};
    }

    Math::Matrix4 TransformComponent::GetWorldMatrix() const noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            return component->GetWorldMatrix();
        }
        return {};
    }

    void TransformComponent::SetPosition(Math::Vector3 position) noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            component->SetPosition(position);
        }
    }

    void TransformComponent::SetPosition(float x, float y, float z) noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            component->SetPosition(x, y, z);
        }
    }

    void TransformComponent::SetScale(Math::Vector3 scale) noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            component->SetScale(scale);
        }
    }

    void TransformComponent::SetScale(float x, float y, float z) noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            component->SetScale(x, y, z);
        }
    }

    void TransformComponent::SetRotation(Math::Quaternion rotation) noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            component->SetRotation(rotation);
        }
    }

    void TransformComponent::SetRotation(float pitch, float yaw, float roll) noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            component->SetRotation(pitch, yaw, roll);
        }
    }

    void TransformComponent::SetFromMatrix(Math::Matrix4 matrix) noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            component->SetPosition(Math::GetPositionFromMatrix(matrix));
            component->SetScale(Math::GetScaleFromMatrix(matrix));
            component->SetRotation(Math::GetRotationFromMatrix(matrix));
        }
    }

    void TransformComponent::Translate(Math::Vector3 translation) noexcept
    {
        if (auto component = ResolveComponentFacade<TransformComponentImpl>(
                m_Handle)) {
            component->Translate(translation);
        }
    }

    namespace
    {
        const IComponent* GetTransform(const GameObjectImpl& object) noexcept
        {
            return object.GetComponent<TransformComponentImpl>();
        }

        bool AddTransform(GameObjectImpl& object)
        {
            if (!object.HasComponent<TransformComponentImpl>()) {
                object.AddComponent<TransformComponentImpl>();
            }
            return object.HasComponent<TransformComponentImpl>();
        }

        bool RemoveTransform(GameObjectImpl& object) noexcept
        {
            if (object.HasComponent<CameraComponentImpl>()) {
                return false;
            }
            return object.RemoveComponent<TransformComponentImpl>();
        }

        void CopyTransform(GameObjectImpl& destination, const GameObjectImpl& source)
        {
            auto* sourceComponent = source.GetComponent<TransformComponentImpl>();
            auto* destinationComponent = destination.GetComponent<TransformComponentImpl>();
            if (sourceComponent == nullptr || destinationComponent == nullptr) {
                return;
            }
            destinationComponent->SetPosition(sourceComponent->GetPosition());
            destinationComponent->SetScale(sourceComponent->GetScale());
            destinationComponent->SetRotation(sourceComponent->GetRotation());
        }
    }

    const ComponentOperations& GetTransformComponentOperations() noexcept
    {
        static constexpr ComponentOperations operations{
            TransformComponent::TypeId,
            &GetTransform,
            &AddTransform,
            &RemoveTransform,
            &CopyTransform
        };
        return operations;
    }
}

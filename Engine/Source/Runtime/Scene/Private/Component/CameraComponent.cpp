#include "Component/ComponentFacade.h"
#include "Component/ComponentRegistry.h"
#include "Component/CameraComponent.h"
#include "Component/CameraComponentImpl.h"
#include "Object/GameObjectImpl.h"

namespace DSM
{
    bool CameraComponent::IsValid() const noexcept
    {
        return ResolveComponentFacade<CameraComponentImpl>(
            m_Handle) != nullptr;
    }

    float CameraComponent::GetFovY() const noexcept
    {
        if (auto component = ResolveComponentFacade<CameraComponentImpl>(
                m_Handle)) {
            return component->GetFovY();
        }
        return 0.0f;
    }

    float CameraComponent::GetAspectRatio() const noexcept
    {
        if (auto component = ResolveComponentFacade<CameraComponentImpl>(
                m_Handle)) {
            return component->GetAspectRatio();
        }
        return 0.0f;
    }

    float CameraComponent::GetNearZ() const noexcept
    {
        if (auto component = ResolveComponentFacade<CameraComponentImpl>(
                m_Handle)) {
            return component->GetNearZ();
        }
        return 0.0f;
    }

    float CameraComponent::GetFarZ() const noexcept
    {
        if (auto component = ResolveComponentFacade<CameraComponentImpl>(
                m_Handle)) {
            return component->GetFarZ();
        }
        return 0.0f;
    }

    bool CameraComponent::IsReversedZ() const noexcept
    {
        if (auto component = ResolveComponentFacade<CameraComponentImpl>(
                m_Handle)) {
            return component->IsReversedZ();
        }
        return false;
    }

    void CameraComponent::SetFovY(float fovY) noexcept
    {
        if (auto component = ResolveComponentFacade<CameraComponentImpl>(
                m_Handle)) {
            component->SetFovY(fovY);
        }
    }

    void CameraComponent::SetNearZ(float nearZ) noexcept
    {
        if (auto component = ResolveComponentFacade<CameraComponentImpl>(
                m_Handle)) {
            component->SetNearZ(nearZ);
        }
    }

    void CameraComponent::SetFarZ(float farZ) noexcept
    {
        if (auto component = ResolveComponentFacade<CameraComponentImpl>(
                m_Handle)) {
            component->SetFarZ(farZ);
        }
    }

    void CameraComponent::SetFrustum(
        float fovY,
        float aspect,
        float nearZ,
        float farZ) noexcept
    {
        if (auto component = ResolveComponentFacade<CameraComponentImpl>(
                m_Handle)) {
            component->SetFrustum(fovY, aspect, nearZ, farZ);
        }
    }

    void CameraComponent::SetReversedZ(bool enabled) noexcept
    {
        if (auto component = ResolveComponentFacade<CameraComponentImpl>(
                m_Handle)) {
            component->ReverseZ(enabled);
        }
    }

    namespace
    {
        const IComponent* GetCamera(const GameObjectImpl& object) noexcept
        {
            return object.GetComponent<CameraComponentImpl>();
        }

        bool AddCamera(GameObjectImpl& object)
        {
            if (!object.HasComponent<TransformComponentImpl>()) {
                object.AddComponent<TransformComponentImpl>();
            }
            if (!object.HasComponent<CameraComponentImpl>()) {
                object.AddComponent<CameraComponentImpl>();
            }
            return object.HasComponent<CameraComponentImpl>();
        }

        bool RemoveCamera(GameObjectImpl& object) noexcept
        {
            return object.RemoveComponent<CameraComponentImpl>();
        }

        void CopyCamera(GameObjectImpl& destination, const GameObjectImpl& source)
        {
            auto* sourceComponent = source.GetComponent<CameraComponentImpl>();
            auto* destinationComponent = destination.GetComponent<CameraComponentImpl>();
            if (sourceComponent == nullptr || destinationComponent == nullptr) {
                return;
            }
            destinationComponent->SetViewPort(sourceComponent->GetViewPort());
            destinationComponent->SetFrustum(
                sourceComponent->GetFovY(),
                sourceComponent->GetAspectRatio(),
                sourceComponent->GetNearZ(),
                sourceComponent->GetFarZ());
            destinationComponent->ReverseZ(sourceComponent->IsReversedZ());
        }
    }

    const ComponentOperations& GetCameraComponentOperations() noexcept
    {
        static constexpr ComponentOperations operations{
            CameraComponent::TypeId,
            &GetCamera,
            &AddCamera,
            &RemoveCamera,
            &CopyCamera
        };
        return operations;
    }
}

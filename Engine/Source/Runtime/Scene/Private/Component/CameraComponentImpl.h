#pragma once
#ifndef __CAMERACOMPONENT__H__
#define __CAMERACOMPONENT__H__

#include "Component/TransformComponentImpl.h"
#include "Collision/Frustum.h"
#include "GraphicsCommon.h"
#include "Object/GameObjectImpl.h"

namespace DSM {
    class CameraComponentImpl : public IComponent
    {
    public:
        CameraComponentImpl(std::shared_ptr<GameObjectImpl> gameObject)
            : IComponent(std::move(gameObject)) {}
        CameraComponentImpl(const CameraComponentImpl&) = delete;
        CameraComponentImpl& operator=(const CameraComponentImpl&) = delete;
        CameraComponentImpl(CameraComponentImpl&&) noexcept = default;
        CameraComponentImpl& operator=(CameraComponentImpl&&) noexcept = default;
        Math::Vector3 GetPosition() const noexcept
        {
            auto* transform = GetTransform();
            return transform != nullptr ? transform->GetPosition() : Math::Vector3{};
        }
        Math::Quaternion GetRotation() const noexcept
        {
            auto* transform = GetTransform();
            return transform != nullptr ? transform->GetRotation() : Math::Quaternion{};
        }

        Math::Matrix4 GetViewMatrix() const noexcept
        {
            auto* transform = GetTransform();
            return transform != nullptr ? transform->GetWorldToLocal() : Math::Matrix4::Identity;
        }
        Math::Matrix4 GetProjMatrix() const noexcept
        {
            return Math::GetProjMatrix(m_FovY, m_Aspect, m_ReversedZ ? m_FarZ : m_NearZ, m_ReversedZ ? m_NearZ : m_FarZ);
        }
        Math::Matrix4 GetViewProjMatrix() const noexcept { return GetViewMatrix() * GetProjMatrix(); }

        Math::Vector3 GetRightAxis() const noexcept
        {
            auto* transform = GetTransform();
            return transform != nullptr ? transform->GetRightAxis() : Math::Vector3{1, 0, 0};
        }
        Math::Vector3 GetUpAxis() const noexcept
        {
            auto* transform = GetTransform();
            return transform != nullptr ? transform->GetUpAxis() : Math::Vector3{0, 1, 0};
        }
        Math::Vector3 GetLookAxis() const noexcept
        {
            auto* transform = GetTransform();
            return transform != nullptr ? transform->GetForwardAxis() : Math::Vector3{0, 0, -1};
        }

        const Viewport& GetViewPort() const noexcept { return m_Viewport; }
        float GetNearZ() const noexcept { return m_NearZ; }
        float GetFarZ() const noexcept { return m_FarZ; }
        float GetFovY() const noexcept { return m_FovY; }
        float GetAspectRatio() const noexcept { return m_Aspect; }
        Math::Frustum GetFrustum() const noexcept { return Math::Frustum{GetProjMatrix()}; }

        void SetPosition(float x, float y, float z) noexcept
        {
            if (auto* transform = GetTransform()) {
                transform->SetPosition(x, y, z);
                SetDirty(true);
            }
        }
        void SetPosition(Math::Vector3 position) noexcept
        {
            if (auto* transform = GetTransform()) {
                transform->SetPosition(position);
                SetDirty(true);
            }
        }
        void SetRotation(float pitch, float yaw, float roll) noexcept
        {
            if (auto* transform = GetTransform()) {
                transform->SetRotation(pitch, yaw, roll);
                SetDirty(true);
            }
        }
        void SetRotation(Math::Quaternion rotation) noexcept
        {
            if (auto* transform = GetTransform()) {
                transform->SetRotation(rotation);
                SetDirty(true);
            }
        }

        void LookAt(Math::Vector3 target,Math::Vector3 up) noexcept
        {
            if (auto* transform = GetTransform()) {
                transform->LookAt(target, up);
                SetDirty(true);
            }
        }
        void LookTo(Math::Vector3 to, Math::Vector3 up) noexcept
        {
            if (auto* transform = GetTransform()) {
                transform->LookTo(to, up);
                SetDirty(true);
            }
        }
        void RotateX(float angle) noexcept
        {
            if (auto* transform = GetTransform()) {
                transform->Rotate(angle, 0, 0);
                SetDirty(true);
            }
        }
        void RotateY(float angle) noexcept
        {
            if (auto* transform = GetTransform()) {
                transform->Rotate(0, angle, 0);
                SetDirty(true);
            }
        }

        void Translate(Math::Vector3 translation) noexcept
        {
            if (auto* transform = GetTransform()) {
                transform->Translate(translation);
                SetDirty(true);
            }
        }

        // 设置视口
        void SetViewPort(const Viewport& viewport) noexcept { m_Viewport = viewport; SetDirty(true); }
        void SetViewPort(
            float topLeftX, float topLeftY,
            float width, float height,
            float minDepth = 0.0f, float maxDepth = 1.0f) noexcept
        {
            m_Viewport = {topLeftX, topLeftY, width, height, minDepth, maxDepth};
            SetDirty(true);
        }

        void SetFovY(float fovY) noexcept { m_FovY = fovY; SetDirty(true); }
        void SetNearZ(float nearZ) noexcept { m_NearZ = nearZ; SetDirty(true); }
        void SetFarZ(float farZ) noexcept { m_FarZ = farZ; SetDirty(true); }

        void SetFrustum(float fovY, float aspect, float nearZ, float farZ)
        {
			m_FovY = fovY;
			m_Aspect = aspect;
			m_NearZ = nearZ;
			m_FarZ = farZ;
            SetDirty(true);
        }

        void ReverseZ(bool enable) { m_ReversedZ = enable; SetDirty(true); }
        bool IsReversedZ() const { return m_ReversedZ; }

    protected:
        TransformComponentImpl* GetTransform() const noexcept
        {
            auto object = m_GameObject.lock();
            return object != nullptr
                ? object->GetComponent<TransformComponentImpl>()
                : nullptr;
        }

        Viewport m_Viewport{};
        float m_NearZ = 0.1f;
        float m_FarZ = 1000.0f;
        float m_Aspect = 1.0f;
        float m_FovY = std::numbers::pi * 0.5f;

        bool m_ReversedZ = false;
    };
} // namespace DSM



#endif // __CAMERA__H__

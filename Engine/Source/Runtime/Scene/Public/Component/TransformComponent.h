#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "ComponentTypeIds.h"
#include "Transform.h"

namespace DSM
{
    class DSM_SCENE_API TransformComponent
    {
    public:
        static constexpr ComponentTypeId TypeId = ComponentTypeIds::Transform;

        TransformComponent() = default;

        bool IsValid() const noexcept;

        Math::Vector3 GetPosition() const noexcept;
        Math::Vector3 GetScale() const noexcept;
        Math::Quaternion GetRotation() const noexcept;
        Math::Vector3 GetRightAxis() const noexcept;
        Math::Vector3 GetUpAxis() const noexcept;
        Math::Vector3 GetForwardAxis() const noexcept;
        Math::Matrix4 GetLocalMatrix() const noexcept;
        Math::Matrix4 GetWorldMatrix() const noexcept;

        void SetPosition(Math::Vector3 position) noexcept;
        void SetPosition(float x, float y, float z) noexcept;
        void SetScale(Math::Vector3 scale) noexcept;
        void SetScale(float x, float y, float z) noexcept;
        void SetRotation(Math::Quaternion rotation) noexcept;
        void SetRotation(float pitch, float yaw, float roll) noexcept;
        void SetFromMatrix(Math::Matrix4 matrix) noexcept;
        void Translate(Math::Vector3 translation) noexcept;

    private:
        friend class GameObject;
        explicit TransformComponent(ComponentHandle handle) noexcept
            : m_Handle(handle) {}

        ComponentHandle m_Handle{};
    };
}

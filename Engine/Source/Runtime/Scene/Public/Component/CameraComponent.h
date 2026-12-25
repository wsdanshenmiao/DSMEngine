#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "ComponentTypeIds.h"
#include "Component/TransformComponent.h"

namespace DSM
{
    class DSM_SCENE_API CameraComponent
    {
    public:
        static constexpr ComponentTypeId TypeId = ComponentTypeIds::Camera;

        CameraComponent() = default;

        bool IsValid() const noexcept;
        float GetFovY() const noexcept;
        float GetAspectRatio() const noexcept;
        float GetNearZ() const noexcept;
        float GetFarZ() const noexcept;
        bool IsReversedZ() const noexcept;

        void SetFovY(float fovY) noexcept;
        void SetNearZ(float nearZ) noexcept;
        void SetFarZ(float farZ) noexcept;
        void SetFrustum(float fovY, float aspect, float nearZ, float farZ) noexcept;
        void SetReversedZ(bool enabled) noexcept;

    private:
        friend class GameObject;
        explicit CameraComponent(ComponentHandle handle) noexcept
            : m_Handle(handle) {}

        ComponentHandle m_Handle{};
    };
}

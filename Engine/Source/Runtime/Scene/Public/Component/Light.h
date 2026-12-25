#pragma once

#include "DSM/Engine/ModuleExport.h"
#include "Collision/BoundingBox.h"
#include "MathCommon.h"
#include "ComponentTypeIds.h"

namespace DSM
{
    enum class LightType
    {
        Directional,
        Point,
        Spot
    };

    class DSM_SCENE_API Light
    {
    public:
        static constexpr ComponentTypeId TypeId = ComponentTypeIds::Light;

        Light() = default;

        bool IsValid() const noexcept;
        LightType GetType() const noexcept;
        Math::Vector4 GetColor() const noexcept;
        Math::Vector3 GetDirection() const noexcept;
        Math::Vector3 GetPosition() const noexcept;
        float GetRange() const noexcept;
        float GetInnerAngle() const noexcept;
        float GetOuterAngle() const noexcept;
        Math::AxisAlignedBox GetBounds() const noexcept;

        void SetType(LightType type) noexcept;
        void SetColor(Math::Vector4 color) noexcept;
        void SetDirection(Math::Vector3 direction) noexcept;
        void SetPosition(Math::Vector3 position) noexcept;
        void SetRange(float range) noexcept;
        void SetInnerAngle(float angle) noexcept;
        void SetOuterAngle(float angle) noexcept;

    private:
        friend class GameObject;
        explicit Light(ComponentHandle handle) noexcept
            : m_Handle(handle) {}

        ComponentHandle m_Handle{};
    };
}

#pragma once
#ifndef __LIGHTCOMPONENT_H__
#define __LIGHTCOMPONENT_H__

#include <cmath>
#include <limits>
#include "Component/TransformComponentImpl.h"
#include "Object/GameObjectImpl.h"
#include "Collision/BoundingBox.h"
#include "Component/Light.h"
#include "MathCommon.h"

namespace DSM {
    class LightImpl : public IComponent
    {
    public:
        LightImpl(std::shared_ptr<GameObjectImpl> gameObject)
            : IComponent(gameObject) {}
        LightImpl(const LightImpl&) = delete;
        LightImpl& operator=(const LightImpl&) = delete;
        LightImpl(LightImpl&&) noexcept = default;
        LightImpl& operator=(LightImpl&&) noexcept = default;

        LightType GetType() const noexcept { return lightType; }
        const Math::Vector4& GetColor() const noexcept { return color; }
        Math::Vector3 GetDirection() const noexcept
        {
            if(auto obj = m_GameObject.lock(); obj != nullptr) {
                if(auto transform = obj->GetComponent<TransformComponentImpl>(); transform != nullptr){
                    return transform->GetForwardAxis();
                }
            }
            return Math::Vector3{0, 0, -1};
        }
        Math::Vector3 GetPosition() const noexcept
        {
            if(auto obj = m_GameObject.lock(); obj != nullptr) {
                if(auto transform = obj->GetComponent<TransformComponentImpl>(); transform != nullptr){
                    return transform->GetPosition();
                }
            }
            return Math::Vector3{0, 0, 0};
        }
        float GetRange() const noexcept { return range; }
        float GetInnerAngle() const noexcept { return innerAngle; }
        float GetOuterAngle() const noexcept { return outerAngle; }
        const Math::AxisAlignedBox& GetBounds() const noexcept { return m_Bounds; }

        LightImpl& SetType(LightType type)
        {
            lightType = type;
            SetDirty(true);
            UpdateBounds();
            return *this;
        }
        LightImpl& SetRange(float r)
        {
            range = r; SetDirty(true);
            UpdateBounds();
            return *this;
        }
        LightImpl& SetInnerAngle(float angle)
        {
            innerAngle = angle;
            SetDirty(true);
            UpdateBounds();
            return *this;
        }
        LightImpl& SetOuterAngle(float angle)
        {
            outerAngle = angle;
            SetDirty(true);
            UpdateBounds();
            return *this;
        }
        LightImpl& SetColor(const Math::Vector4& c) { color = c; SetDirty(true); return *this; }

        LightImpl& SetDirection(const Math::Vector3& dir)
        {
            if(dir.NearZero())
                return *this;

            auto direction = dir.Normalized();
            if(auto obj = m_GameObject.lock(); obj != nullptr) {
                if(auto transform = obj->GetComponent<TransformComponentImpl>(); transform != nullptr) {
                    Math::Vector3 up{0, 1, 0};
                    if (std::abs(Math::Vector3::Dot(direction, up)) > 0.999f) {
                        up = Math::Vector3{0, 0, 1};
                    }
                    transform->LookTo(direction, up);
                }
            }

            SetDirty(true);
            UpdateBounds();
            return *this;
        }

        LightImpl& SetDirection(const Math::Quaternion& rot)
        {
            if(m_GameObject.expired()) {
                return *this;
            }
            auto transform = m_GameObject.lock()->GetComponent<TransformComponentImpl>();
            if(transform != nullptr){
                transform->SetRotation(rot);
            }
            SetDirty(true);
            UpdateBounds();
            return *this;
        }

        LightImpl& SetPosition(const Math::Vector3& pos)
        {
            if(auto obj = m_GameObject.lock(); obj != nullptr) {
                if(auto transform = obj->GetComponent<TransformComponentImpl>(); transform != nullptr){
                    transform->SetPosition(pos);
                }
            }
            SetDirty(true);
            UpdateBounds();
            return *this;
        }

    private:
        void UpdateBounds()
        {
            constexpr float kEpsilon = 1e-6f;

            const Math::Vector3 position = GetPosition();
            const float safeRange = std::max(0.0f, range);

            switch (lightType) {
            case LightType::Directional: {
                float max = std::numeric_limits<float>::max();
                float min = std::numeric_limits<float>::lowest();
                m_Bounds = Math::AxisAlignedBox(Math::Vector3(min), Math::Vector3(max));
                break;
            }
            case LightType::Point: {
                Math::Vector3 extents{safeRange, safeRange, safeRange};
                m_Bounds = Math::AxisAlignedBox(position - extents, position + extents);
                break;
            }
            case LightType::Spot: {
                if (safeRange <= kEpsilon) {
                    m_Bounds = Math::AxisAlignedBox{position, position};
                }
                else{
                    const Math::Vector3 lightDir = GetDirection().NearZero()
                        ? Math::Vector3{0, -1, 0}
                        : GetDirection().Normalized();

                    const float maxHalfAngle = std::numbers::pi_v<float> * 0.5f - 1e-4f;
                    const float halfAngle = std::clamp(outerAngle, 0.0f, maxHalfAngle);
                    const float radius = safeRange * std::tan(halfAngle);

                    const Math::Vector3 baseCenter = position + lightDir * safeRange;

                    auto axisExtent = [&](int axis) {
                        const float dirAxis = lightDir.Get(axis);
                        const float radial = radius * std::sqrt(std::max(0.0f, 1.0f - dirAxis * dirAxis));
                        const float apexVal = position.Get(axis);
                        const float baseVal = baseCenter.Get(axis);
                        const float minVal = std::min(apexVal, baseVal - radial);
                        const float maxVal = std::max(apexVal, baseVal + radial);
                        return Math::Vector2{minVal, maxVal};
                    };

                    const Math::Vector2 xBounds = axisExtent(0);
                    const Math::Vector2 yBounds = axisExtent(1);
                    const Math::Vector2 zBounds = axisExtent(2);
                    Math::Vector3 minPoint{xBounds.Get(0), yBounds.Get(0), zBounds.Get(0)};
                    Math::Vector3 maxPoint{xBounds.Get(1), yBounds.Get(1), zBounds.Get(1)};
                    m_Bounds = Math::AxisAlignedBox(minPoint, maxPoint);
                }
                break;
            }
            default:
                m_Bounds = Math::AxisAlignedBox{};
                break;
            }
        }

    private:
        Math::AxisAlignedBox m_Bounds{};
        LightType lightType = LightType::Directional;
        Math::Vector4 color{ 1, 1, 1, 1 };
        float range{};
        float innerAngle{};
        float outerAngle{};
    };
} // namespace DSM



#endif

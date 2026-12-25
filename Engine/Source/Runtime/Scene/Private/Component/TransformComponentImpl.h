#pragma once
#ifndef __TRANSFORMCOMPONENT_H__
#define __TRANSFORMCOMPONENT_H__

#include "Transform.h"
#include "Component/Component.h"
#include "Object/GameObjectImpl.h"

#include <utility>

namespace DSM {

    class TransformComponentImpl : public Math::Transform, public IComponent
    {
    public:
        TransformComponentImpl(std::shared_ptr<GameObjectImpl> gameObject)
            : IComponent(gameObject) {}
        TransformComponentImpl(
            std::shared_ptr<GameObjectImpl> gameObject,
            Math::Vector3 position,
            Math::Vector3 scale,
            Math::Quaternion rotation) noexcept
            : Math::Transform(position, scale, rotation),
              IComponent(gameObject) {}
        TransformComponentImpl(
            std::shared_ptr<GameObjectImpl> gameObject,
            Math::Matrix4 matrix)
            : Math::Transform(matrix),
              IComponent(gameObject) {}
        TransformComponentImpl(const TransformComponentImpl&) = delete;
        TransformComponentImpl& operator=(const TransformComponentImpl&) = delete;
        TransformComponentImpl(TransformComponentImpl&&) = default;
        TransformComponentImpl& operator=(TransformComponentImpl&&) = default;
        virtual ~TransformComponentImpl() = default;

        inline Math::Matrix4 GetWorldMatrix() const noexcept
        {
            Math::Matrix4 worldMatrix = GetLocalMatrix();
            auto gameObject = m_GameObject.lock();
            for (auto parent = gameObject != nullptr ? gameObject->GetParent() : nullptr;
                 parent != nullptr;
                 parent = parent->GetParent()) {
                if (auto parentTransform = parent->GetComponent<TransformComponentImpl>();
                    parentTransform != nullptr) {
                    // 采用行向量约定，子节点局部矩阵左乘父节点世界矩阵。
                    worldMatrix = worldMatrix * parentTransform->GetLocalMatrix();
                }
            }
            return worldMatrix;
        }

        inline Math::Matrix4 GetWorldToLocal() const noexcept
        {
            return Math::Matrix4::Inverse(GetWorldMatrix());
        }

        inline void SetPosition(Math::Vector3 position) noexcept
        {
            Math::Transform::SetPosition(std::move(position));
            SetDirty(true);
        }

        inline void SetPosition(float x, float y, float z) noexcept
        {
            Math::Transform::SetPosition(x, y, z);
            SetDirty(true);
        }

        inline void SetScale(Math::Vector3 scale) noexcept
        {
            Math::Transform::SetScale(std::move(scale));
            SetDirty(true);
        }

        inline void SetScale(float x, float y, float z) noexcept
        {
            Math::Transform::SetScale(x, y, z);
            SetDirty(true);
        }

        inline void SetRotation(Math::Quaternion rotation) noexcept
        {
            Math::Transform::SetRotation(std::move(rotation));
            SetDirty(true);
        }

        inline void SetRotation(float pitch, float yaw, float roll) noexcept
        {
            Math::Transform::SetRotation(pitch, yaw, roll);
            SetDirty(true);
        }

        inline void Translate(Math::Vector3 translation) noexcept
        {
            Math::Transform::Translate(std::move(translation));
            SetDirty(true);
        }

        inline void Rotate(const Math::Vector3& axis, float angle) noexcept
        {
            Math::Transform::Rotate(axis, angle);
            SetDirty(true);
        }

        inline void Rotate(const Math::Vector3& pyr)
        {
            Math::Transform::Rotate(pyr);
            SetDirty(true);
        }

        inline void Rotate(float pitch, float yaw, float roll) noexcept
        {
            Math::Transform::Rotate(pitch, yaw, roll);
            SetDirty(true);
        }

        void Rotate(
            Math::Vector3 point,
            Math::Vector3 axis,
            float angle) noexcept
        {
            Math::Transform::Rotate(std::move(point), std::move(axis), angle);
            SetDirty(true);
        }

        void LookAt(
            const Math::Vector3& target,
            Math::Vector3 up = Math::Vector3{0, 1, 0}) noexcept
        {
            Math::Transform::LookAt(target, std::move(up));
            SetDirty(true);
        }

        void LookTo(
            const Math::Vector3& direction,
            Math::Vector3 up = Math::Vector3{0, 1, 0}) noexcept
        {
            Math::Transform::LookTo(direction, std::move(up));
            SetDirty(true);
        }
    };
}

#endif

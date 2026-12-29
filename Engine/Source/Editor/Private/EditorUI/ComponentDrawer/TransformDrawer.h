#pragma once
#ifndef __TRANSFORM_DRAWER_H__
#define __TRANSFORM_DRAWER_H__

#include "ComponentDrawer.h"
#include "Component/Transform.h"

namespace DSM
{
    struct TransformDrawer : public IComponentDrawer
    {
        bool CanDraw(const GameObject& object) override
        {
            return object.Has<LocalTransformData>();
        }

        const char* GetName() override { return "Transform"; }

        void DrawUI(const GameObject& object) override
        {
            LocalTransformData* transform =
                object.TryGet<LocalTransformData>();
            if(transform == nullptr)
            {
                return;
            }
            (void)DrawVec3Control("Position", transform->position);
            Math::Vector3 degree = Math::RadiansToDegree(
                transform->rotation.ToEulerAngles());
            if(DrawVec3Control("Rotation", degree))
            {
                transform->rotation =
                    Math::Quaternion{Math::DegreeToRadians(degree)};
            }
            (void)DrawVec3Control("Scale", transform->scale, 1);
        }

        void AddComponent(const GameObject&) override {}
        void RemoveComponent(const GameObject&) override {}
    };
}

#endif

#pragma once
#ifndef __TRANSFORM_DRAWER_H__
#define __TRANSFORM_DRAWER_H__


#include "ComponentDrawer.h"


namespace DSM {
    struct TransformDrawer : public IComponentDrawer
    {
        bool CanDraw(const GameObject& object) override
        {
            return object.HasComponent<TransformComponent>();
        }
        inline const char* GetName() override { return "Transform"; }

        void DrawUI(const GameObject& object) override
        {
            if (!object.HasComponent<TransformComponent>()) {
                return;
            }

            TransformComponent transform = object.GetComponent<TransformComponent>();
            Math::Vector3 pos = transform.GetPosition();
            Math::Vector3 scale = transform.GetScale();
            Math::Vector3 degree = Math::RadiansToDegree(transform.GetRotation().ToEulerAngles());
            bool changed = DrawVec3Control("Position", pos);
            if(changed)
                transform.SetPosition(pos);
            changed = DrawVec3Control("Rotation", degree);
            if(changed)
                transform.SetRotation(Math::Quaternion{Math::DegreeToRadians(degree)});
            changed = DrawVec3Control("Scale", scale, 1);
            if(changed)
                transform.SetScale(scale);
        }
        void AddComponent(const GameObject& object) override
        {
            (void)object.AddComponent<TransformComponent>();
        }
        void RemoveComponent(const GameObject& object) override
        {
            (void)object.RemoveComponent<TransformComponent>();
        }
    };
}





#endif // __TRANSFORM_DRAWER_H__

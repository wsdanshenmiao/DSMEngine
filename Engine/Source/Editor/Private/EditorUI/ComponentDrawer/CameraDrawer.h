#pragma once
#ifndef __CAMERA_DRAWER_H__
#define __CAMERA_DRAWER_H__

#include "ComponentDrawer.h"
#include "Component/Camera.h"

namespace DSM
{
    struct CameraDrawer : public IComponentDrawer
    {
        bool CanDraw(const GameObject& object) override
        {
            return object.Has<CameraData>();
        }

        const char* GetName() override { return "Camera"; }

        void DrawUI(const GameObject& object) override
        {
            CameraData* camera = object.TryGet<CameraData>();
            if(camera == nullptr)
            {
                return;
            }
            ImGui::PushItemWidth(-FLT_MIN);

            float cameraFov = Math::RadiansToDegree(camera->fovY);
            float editedFov = DrawFloatControl(
                "Vertical Fov",
                cameraFov,
                1.0f,
                0.0f,
                360.0f);
            if(editedFov != cameraFov)
            {
                camera->fovY = Math::DegreeToRadians(editedFov);
            }

            float nearZ = camera->nearZ;
            float editedNearZ = DrawFloatControl(
                "Near Plane",
                nearZ,
                1.0f,
                0.001f,
                std::numeric_limits<float>::max());
            if(editedNearZ != nearZ)
            {
                camera->nearZ = editedNearZ;
            }

            float farZ = camera->farZ;
            float editedFarZ = DrawFloatControl(
                "Far Plane",
                farZ,
                1.0f,
                editedNearZ,
                std::numeric_limits<float>::max());
            if(editedFarZ != farZ)
            {
                camera->farZ = std::max(editedNearZ, editedFarZ);
            }

            bool reverse = camera->reversedZ;
            bool editedReverse = DrawBoolControl("Reverse Z", reverse);
            if(editedReverse != reverse)
            {
                camera->reversedZ = editedReverse;
            }
            ImGui::PopItemWidth();
        }

        void AddComponent(const GameObject& object) override
        {
            if(!object.Has<CameraData>())
            {
                (void)object.AddComponent<CameraData>();
            }
        }

        void RemoveComponent(const GameObject& object) override
        {
            object.RemoveComponent<CameraData>();
        }
    };
}

#endif

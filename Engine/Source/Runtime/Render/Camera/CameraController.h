#pragma once
#include "DSM/Engine/DSMEngineRuntimeApi.h"
#ifndef __CAMERACONTROLLER_H__
#define __CAMERACONTROLLER_H__

#include "Runtime/Render/Camera/Camera.h"


namespace DSM {
        
    class DSM_RUNTIME_API CameraController
    {
    public:
        CameraController() = default;
        CameraController(const CameraController&) = delete;
        CameraController& operator=(const CameraController&) = default;
        CameraController(CameraController&&) = default;
        CameraController& operator=(CameraController&&) = default;

        virtual ~CameraController() = default;
        
        void Update(float deltaTime);

        void InitCamera(Camera* pCamera);

        float GetMoveSpeed() const { return m_MoveSpeed; }
        void SetMouseSensitivity(float x, float y);
        void SetMoveSpeed(float speed);

    private:
        Camera* m_pCamera = nullptr;

        float m_MoveSpeed = 5.0f;
        float m_MouseSensitivityX = 0.005f;
        float m_MouseSensitivityY = 0.005f;

        float m_CurrentYaw = 0.0f;
        float m_CurrentPitch = 0.0f;

        Math::Vector3 m_MoveDir{};
        float m_MoveVelocity = 0.0f;
        float m_VelocityDrag = 0.0f;
        float m_TotalDragTimeToZero = 0.25f;
        float m_DragTimer = 0.0f;
        Math::Vector2 m_LastMousePosition{};
        bool m_HasMousePosition = false;
    };
} // namespace DSM 



#endif

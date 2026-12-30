#pragma once


namespace DSM
{
    struct CameraData
    {
        float fovY{};
        float aspectRatio{};
        float nearZ{};
        float farZ{};
        bool reversedZ{};
    };
}

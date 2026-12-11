#pragma once
#ifndef __UPSCALER_SETTINGS_H__
#define __UPSCALER_SETTINGS_H__

#include <cstdint>

namespace DSM {
    enum class UpscalerMode : uint8_t
    {
        Taa,
        DlssQuality,
        DlssBalanced,
        DlssPerformance,
        DlssUltraPerformance,
        Dlaa
    };

    struct RenderExtent
    {
        uint32_t width = 1;
        uint32_t height = 1;
    };

    [[nodiscard]] constexpr bool IsDlssMode(UpscalerMode mode) noexcept
    {
        return mode != UpscalerMode::Taa;
    }

    [[nodiscard]] constexpr const char* ToString(UpscalerMode mode) noexcept
    {
        switch (mode) {
        case UpscalerMode::Taa:
            return "TAA";
        case UpscalerMode::DlssQuality:
            return "DLSS Quality";
        case UpscalerMode::DlssBalanced:
            return "DLSS Balanced";
        case UpscalerMode::DlssPerformance:
            return "DLSS Performance";
        case UpscalerMode::DlssUltraPerformance:
            return "DLSS Ultra Performance";
        case UpscalerMode::Dlaa:
            return "DLAA";
        default:
            return "Unknown";
        }
    }
}

#endif // __UPSCALER_SETTINGS_H__

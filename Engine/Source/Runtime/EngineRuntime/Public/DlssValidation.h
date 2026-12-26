#pragma once
#ifndef __DLSS_VALIDATION_H__
#define __DLSS_VALIDATION_H__

#include "DSM/Engine/ModuleExport.h"
#include "Upscaler/UpscalerSettings.h"

#include <string>

namespace DSM
{
    class DSMEngine;

    enum class DlssValidationScenario : uint8_t
    {
        Benchmark,
        Events
    };

    struct DlssValidationOptions
    {
        std::string outputDirectory{".tmp/verification/dlss-validation"};
        std::string tag{"dlss-validation"};
        std::string pipeline{"Forward"};
        std::string scenePath{};
        std::string screenshotPath{};
        uint32_t screenshotFrames = 1;
        DlssValidationScenario scenario = DlssValidationScenario::Benchmark;
        UpscalerMode requestedUpscaler = UpscalerMode::Taa;
        uint32_t frames = 360;
        uint32_t warmupFrames = 60;
        bool animate = true;
        bool vsyncEnabled = true;
    };

    // 非交互运行固定帧数并写出逐帧 CSV 与统计 JSON；失败时 error 描述首个原因。
    DSM_RUNTIME_API bool RunDlssValidation(
        DSMEngine& engine,
        const DlssValidationOptions& options,
        std::string& error);
}

#endif // !__DLSS_VALIDATION_H__

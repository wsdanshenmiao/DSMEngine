#include "DlssValidation.h"

#include "DSMEngine.h"
#include "Macro.h"
#include "ProjectRuntime.h"
#include "Renderer/GraphicsRenderer.h"
#include "Scene.h"
#include "Component/NativeScriptComponent.h"
#include "Upscaler/UpscalerContext.h"
#include "Window.h"

#include <d3d12.h>
#include <dxgi1_6.h>
#ifndef PSAPI_VERSION
#define PSAPI_VERSION 2
#endif
#include <psapi.h>
#include <windows.h>
#include <wrl/client.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace DSM
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        struct MemorySample
        {
            uint64_t dxgiLocalUsage = 0;
            uint64_t dxgiLocalBudget = 0;
            uint64_t workingSet = 0;
            uint64_t privateBytes = 0;
        };

        struct EventRecord
        {
            uint32_t frame = 0;
            std::string name{};
        };

        std::string WideToUtf8(const wchar_t* text)
        {
            if (text == nullptr || text[0] == L'\0') {
                return {};
            }
            const int length = WideCharToMultiByte(
                CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
            if (length <= 1) {
                return {};
            }
            std::string result(static_cast<size_t>(length), '\0');
            WideCharToMultiByte(
                CP_UTF8, 0, text, -1, result.data(), length, nullptr, nullptr);
            result.resize(static_cast<size_t>(length - 1));
            return result;
        }

        std::string QueryGpuName(IDevice* device)
        {
            if (device == nullptr) {
                return {};
            }
            ID3D12Device* d3dDevice = device->GetNativeObject(
                ObjectTypes::D3D12_Device);
            if (d3dDevice == nullptr) {
                return {};
            }
            std::string name{};
            IDXGIAdapter* adapter = nullptr;
            IDXGIFactory4* factory = nullptr;
            if (SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) {
                factory->EnumAdapterByLuid(
                    d3dDevice->GetAdapterLuid(), IID_PPV_ARGS(&adapter));
                factory->Release();
            }
            if (adapter != nullptr) {
                DXGI_ADAPTER_DESC desc{};
                if (SUCCEEDED(adapter->GetDesc(&desc))) {
                    name = WideToUtf8(desc.Description);
                }
            }
            if (adapter != nullptr) {
                adapter->Release();
            }
            return name;
        }

        MemorySample SampleMemory(IDevice* device)
        {
            MemorySample sample{};
            if (device != nullptr) {
                ID3D12Device* d3dDevice = device->GetNativeObject(
                    ObjectTypes::D3D12_Device);
                IDXGIAdapter* adapter = nullptr;
                IDXGIFactory4* factory = nullptr;
                HRESULT factoryResult = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
                HRESULT adapterResult = E_NOINTERFACE;
                HRESULT adapter3Result = E_NOINTERFACE;
                HRESULT memoryResult = E_NOINTERFACE;
                if (d3dDevice != nullptr && SUCCEEDED(factoryResult)) {
                    adapterResult = factory->EnumAdapterByLuid(
                        d3dDevice->GetAdapterLuid(), IID_PPV_ARGS(&adapter));
                }
                if (factory != nullptr) {
                    factory->Release();
                }
                if (SUCCEEDED(adapterResult)) {
                    IDXGIAdapter3* adapter3 = nullptr;
                    adapter3Result =
                        adapter->QueryInterface(IID_PPV_ARGS(&adapter3));
                    if (SUCCEEDED(adapter3Result)) {
                        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
                        memoryResult = adapter3->QueryVideoMemoryInfo(
                            0,
                            DXGI_MEMORY_SEGMENT_GROUP_LOCAL,
                            &info);
                        if (SUCCEEDED(memoryResult)) {
                            sample.dxgiLocalUsage = info.CurrentUsage;
                            sample.dxgiLocalBudget = info.Budget;
                        }
                        adapter3->Release();
                    }
                }
                if (FAILED(memoryResult)) {
                    static bool warned = false;
                    if (!warned) {
                        DSM_CORE_WARN(
                            "DXGI 显存统计不可用：factory=0x{:08x} adapter=0x{:08x} "
                            "adapter3=0x{:08x} memory=0x{:08x}",
                            static_cast<uint32_t>(factoryResult),
                            static_cast<uint32_t>(adapterResult),
                            static_cast<uint32_t>(adapter3Result),
                            static_cast<uint32_t>(memoryResult));
                        warned = true;
                    }
                }
                if (adapter != nullptr) {
                    adapter->Release();
                }
            }

            PROCESS_MEMORY_COUNTERS_EX counters{};
            counters.cb = sizeof(counters);
            if (K32GetProcessMemoryInfo(
                    GetCurrentProcess(),
                    reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                    sizeof(counters))) {
                sample.workingSet = counters.WorkingSetSize;
                sample.privateBytes = counters.PrivateUsage;
            }
            return sample;
        }

        std::string SanitizeTag(std::string tag)
        {
            if (tag.empty()) {
                tag = "dlss-validation";
            }
            for (char& ch : tag) {
                const unsigned char value = static_cast<unsigned char>(ch);
                const bool allowed =
                    (value >= 'a' && value <= 'z') ||
                    (value >= 'A' && value <= 'Z') ||
                    (value >= '0' && value <= '9') ||
                    ch == '-' || ch == '_' || ch == '.';
                if (!allowed) {
                    ch = '_';
                }
            }
            return tag;
        }

        std::string EscapeJson(std::string_view text)
        {
            std::string result{};
            result.reserve(text.size() + 8);
            for (const unsigned char ch : text) {
                switch (ch) {
                case '\\': result += "\\\\"; break;
                case '"': result += "\\\""; break;
                case '\n': result += "\\n"; break;
                case '\r': result += "\\r"; break;
                case '\t': result += "\\t"; break;
                default:
                    if (ch < 0x20) {
                        result += std::format("\\u{:04x}", uint32_t(ch));
                    }
                    else {
                        result.push_back(static_cast<char>(ch));
                    }
                    break;
                }
            }
            return result;
        }

        bool CaptureFinalBackbuffer(
            GraphicsRenderer& renderer,
            const std::filesystem::path& outputPath,
            std::string& error)
        {
            IDevice* device = renderer.GetDevice();
            ITexture* backbuffer = renderer.GetCurrentBackBuffer();
            if (device == nullptr || backbuffer == nullptr) {
                error = "截取后备缓冲失败：Renderer 或 BackBuffer 无效";
                return false;
            }
            auto* d3dDevice = static_cast<ID3D12Device*>(
                device->GetNativeObject(ObjectTypes::D3D12_Device));
            auto* queue = static_cast<ID3D12CommandQueue*>(
                device->GetNativeObject(ObjectTypes::D3D12_CommandQueue));
            auto* backbufferResource = static_cast<ID3D12Resource*>(
                backbuffer->GetNativeObject(ObjectTypes::D3D12_Resource));
            if (d3dDevice == nullptr || queue == nullptr || backbufferResource == nullptr) {
                error = "截取后备缓冲失败：D3D12 原生对象为空";
                return false;
            }

            device->WaitForIdle();
            const D3D12_RESOURCE_DESC backbufferDesc = backbufferResource->GetDesc();
            const uint64_t rowPitch =
                (static_cast<uint64_t>(backbufferDesc.Width) * 4u +
                    D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u) &
                ~static_cast<uint64_t>(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
            const uint64_t readbackSize = rowPitch * backbufferDesc.Height;

            D3D12_HEAP_PROPERTIES readbackHeap{};
            readbackHeap.Type = D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC readbackDesc{};
            readbackDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            readbackDesc.Width = readbackSize;
            readbackDesc.Height = 1;
            readbackDesc.DepthOrArraySize = 1;
            readbackDesc.MipLevels = 1;
            readbackDesc.Format = DXGI_FORMAT_UNKNOWN;
            readbackDesc.SampleDesc.Count = 1;
            readbackDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

            using Microsoft::WRL::ComPtr;
            ComPtr<ID3D12Resource> readback;
            HRESULT hr = d3dDevice->CreateCommittedResource(
                &readbackHeap,
                D3D12_HEAP_FLAG_NONE,
                &readbackDesc,
                D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr,
                IID_PPV_ARGS(&readback));
            if (FAILED(hr)) {
                error = std::format("截取后备缓冲失败：读回资源创建 HRESULT=0x{:08x}", uint32_t(hr));
                return false;
            }

            ComPtr<ID3D12CommandAllocator> allocator;
            ComPtr<ID3D12GraphicsCommandList> commandList;
            hr = d3dDevice->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator));
            if (SUCCEEDED(hr)) {
                hr = d3dDevice->CreateCommandList(
                    0,
                    D3D12_COMMAND_LIST_TYPE_DIRECT,
                    allocator.Get(),
                    nullptr,
                    IID_PPV_ARGS(&commandList));
            }
            if (FAILED(hr)) {
                error = std::format("截取后备缓冲失败：命令列表创建 HRESULT=0x{:08x}", uint32_t(hr));
                return false;
            }

            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = backbufferResource;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
            commandList->ResourceBarrier(1, &barrier);

            D3D12_TEXTURE_COPY_LOCATION source{};
            source.pResource = backbufferResource;
            source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            source.SubresourceIndex = 0;
            D3D12_TEXTURE_COPY_LOCATION destination{};
            destination.pResource = readback.Get();
            destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            destination.PlacedFootprint.Offset = 0;
            destination.PlacedFootprint.Footprint.Format = backbufferDesc.Format;
            destination.PlacedFootprint.Footprint.Width =
                static_cast<uint32_t>(backbufferDesc.Width);
            destination.PlacedFootprint.Footprint.Height =
                static_cast<uint32_t>(backbufferDesc.Height);
            destination.PlacedFootprint.Footprint.Depth = 1;
            destination.PlacedFootprint.Footprint.RowPitch =
                static_cast<uint32_t>(rowPitch);
            commandList->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);

            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
            commandList->ResourceBarrier(1, &barrier);
            hr = commandList->Close();
            if (FAILED(hr)) {
                error = std::format("截取后备缓冲失败：命令列表关闭 HRESULT=0x{:08x}", uint32_t(hr));
                return false;
            }
            ID3D12CommandList* lists[] = {commandList.Get()};
            queue->ExecuteCommandLists(1, lists);
            device->WaitForIdle();

            D3D12_RANGE readRange{0, static_cast<SIZE_T>(readbackSize)};
            uint8_t* mapped = nullptr;
            hr = readback->Map(0, &readRange, reinterpret_cast<void**>(&mapped));
            if (FAILED(hr) || mapped == nullptr) {
                error = std::format("截取后备缓冲失败：映射 HRESULT=0x{:08x}", uint32_t(hr));
                return false;
            }

            const uint32_t width = static_cast<uint32_t>(backbufferDesc.Width);
            const uint32_t height = static_cast<uint32_t>(backbufferDesc.Height);
            std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4u);
            const bool isBgra =
                backbufferDesc.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
                backbufferDesc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
            for (uint32_t y = 0; y < height; ++y) {
                const uint8_t* sourceRow = mapped + static_cast<size_t>(y) * rowPitch;
                uint8_t* destinationRow =
                    rgba.data() + static_cast<size_t>(y) * width * 4u;
                for (uint32_t x = 0; x < width; ++x) {
                    const uint8_t* pixel = sourceRow + static_cast<size_t>(x) * 4u;
                    uint8_t* targetPixel = destinationRow + static_cast<size_t>(x) * 4u;
                    if (isBgra) {
                        targetPixel[0] = pixel[2];
                        targetPixel[1] = pixel[1];
                        targetPixel[2] = pixel[0];
                    }
                    else {
                        targetPixel[0] = pixel[0];
                        targetPixel[1] = pixel[1];
                        targetPixel[2] = pixel[2];
                    }
                    targetPixel[3] = 255;
                }
            }
            readback->Unmap(0, nullptr);

            std::error_code directoryError;
            if (!outputPath.parent_path().empty()) {
                std::filesystem::create_directories(
                    outputPath.parent_path(), directoryError);
            }
            if (directoryError ||
                stbi_write_png(
                    outputPath.string().c_str(),
                    int(width),
                    int(height),
                    4,
                    rgba.data(),
                    int(width * 4u)) == 0) {
                error = std::format("写入验证截图失败：{}", outputPath.string());
                return false;
            }
            return true;
        }

        double ComputePercentile(const std::vector<double>& sorted, double ratio)
        {
            if (sorted.empty()) {
                return 0.0;
            }
            const double position = std::clamp(ratio, 0.0, 1.0) *
                static_cast<double>(sorted.size() - 1);
            const size_t index = static_cast<size_t>(std::llround(position));
            return sorted[std::min(index, sorted.size() - 1)];
        }

        double Mean(const std::vector<double>& values)
        {
            if (values.empty()) {
                return 0.0;
            }
            double sum = 0.0;
            for (const double value : values) {
                sum += value;
            }
            return sum / static_cast<double>(values.size());
        }

        class ValidationDriver final
        {
        public:
            ValidationDriver(
                DSMEngine& engine,
                const DlssValidationOptions& options)
                : m_Engine(engine)
                , m_Options(options)
                , m_Renderer(GetEngineGlobalContext().renderer.get())
                , m_Window(GetEngineGlobalContext().window.get())
            {
                m_ReloadScenePath = options.scenePath;
                if (m_ReloadScenePath.empty()) {
                    const Scene scene = GetActiveScene();
                    if (scene.IsValid()) {
                        m_ReloadScenePath = std::string{scene.GetFilePath()};
                    }
                }
            }

            bool Run(std::string& error)
            {
                if (!m_Engine.IsRunning() || m_Renderer == nullptr || m_Window == nullptr) {
                    error = "DLSS 验证驱动缺少运行中的引擎、Renderer 或 Window";
                    return false;
                }
                if (m_Options.frames == 0) {
                    error = "DLSS 验证帧数必须大于 0";
                    return false;
                }

                std::error_code directoryError;
                std::filesystem::create_directories(
                    m_Options.outputDirectory, directoryError);
                if (directoryError) {
                    error = std::format(
                        "无法创建验证输出目录 {}: {}",
                        m_Options.outputDirectory,
                        directoryError.message());
                    return false;
                }

                m_Tag = SanitizeTag(m_Options.tag);
                m_CsvPath = BuildOutputPath(".csv");
                m_SummaryPath = BuildOutputPath(".json");

                std::ofstream csv(m_CsvPath, std::ios::binary | std::ios::trunc);
                if (!csv.is_open()) {
                    error = std::format("无法写入逐帧 CSV：{}", m_CsvPath.string());
                    return false;
                }
                csv << "frame,event,mode,render_width,render_height,"
                       "output_width,output_height,frame_ms,"
                       "dlss_estimated_vram_bytes,dxgi_local_usage_bytes,"
                       "dxgi_local_budget_bytes,process_working_set_bytes,"
                       "process_private_bytes,debug_layer_errors,"
                       "dlss_evaluations,dlss_failures,dlss_options_sets,"
                       "dlss_vram_warnings,dlss_state_valid\n";

                CaptureInitialState();
                m_StartEpochMs = CurrentEpochMilliseconds();
                const auto started = Clock::now();

                if (!m_Options.animate) {
                    m_BaseCameraPosition = m_Renderer->GetCamera().GetPosition();
                    m_BaseCameraEuler = m_Renderer->GetCamera().GetRotation().ToEulerAngles();
                }

                for (uint32_t frame = 0; frame < m_Options.warmupFrames; ++frame) {
                    ApplyAnimation(frame);
                    m_Engine.Update();
                    ClearSceneDirty();
                }
                m_Renderer->GetDevice()->WaitForIdle();

                const UpscalerRuntimeStats statsBefore =
                    UpscalerContext::Get().GetRuntimeStats();
                const uint64_t debugErrorsBefore =
                    m_Renderer->GetDevice()->GetDebugLayerErrorCount();
                m_FrameTimes.reserve(m_Options.frames);

                for (uint32_t sampleIndex = 0; sampleIndex < m_Options.frames; ++sampleIndex) {
                    const uint32_t timelineFrame =
                        m_Options.warmupFrames + sampleIndex;
                    ApplyAnimation(timelineFrame);
                    std::vector<std::string> events{};
                    if (m_Options.scenario == DlssValidationScenario::Events) {
                        ApplyLifecycleEvents(sampleIndex, events);
                    }

                    const auto frameStart = Clock::now();
                    m_Engine.Update();
                    // 防止 D3D12 队列深度把 GPU 成本伪装成 CPU 提交时间。
                    m_Renderer->GetDevice()->WaitForIdle();
                    ClearSceneDirty();
                    const auto frameEnd = Clock::now();
                    const double frameMs =
                        std::chrono::duration<double, std::milli>(frameEnd - frameStart).count();
                    m_FrameTimes.push_back(frameMs);

                    const UpscalerRuntimeStats stats =
                        UpscalerContext::Get().GetRuntimeStats();
                    const MemorySample memory = SampleMemory(m_Renderer->GetDevice());
                    const auto renderExtent = m_Renderer->GetRenderExtent();
                    const auto outputExtent = m_Renderer->GetOutputExtent();
                    const uint64_t debugErrors =
                        m_Renderer->GetDevice()->GetDebugLayerErrorCount();

                    m_DxgiUsagePeak = std::max(m_DxgiUsagePeak, memory.dxgiLocalUsage);
                    m_DxgiBudget = std::max(m_DxgiBudget, memory.dxgiLocalBudget);
                    m_WorkingSetPeak = std::max(m_WorkingSetPeak, memory.workingSet);
                    m_PrivateBytesPeak = std::max(m_PrivateBytesPeak, memory.privateBytes);
                    if (stats.estimatedVramValid) {
                        m_EstimatedVramPeak =
                            std::max(m_EstimatedVramPeak, stats.estimatedVramBytes);
                    }
                    m_LastEstimatedVram = stats.estimatedVramBytes;
                    m_LastEstimatedVramValid = stats.estimatedVramValid;

                    std::string eventText{};
                    for (const auto& event : events) {
                        if (!eventText.empty()) {
                            eventText += "|";
                        }
                        eventText += event;
                        m_EventRecords.push_back({sampleIndex, event});
                    }

                    csv << std::format(
                        "{},{},{},{},{},{},{},{:.6f},{},{},{},{},{},{},{},{},{},{},{}\n",
                        timelineFrame,
                        eventText,
                        ToString(m_Renderer->GetUpscalerMode()),
                        renderExtent.width,
                        renderExtent.height,
                        outputExtent.width,
                        outputExtent.height,
                        frameMs,
                        stats.estimatedVramValid ? stats.estimatedVramBytes : 0,
                        memory.dxgiLocalUsage,
                        memory.dxgiLocalBudget,
                        memory.workingSet,
                        memory.privateBytes,
                        debugErrors,
                        stats.evaluationCount,
                        stats.evaluationFailureCount,
                        stats.optionsSetCount,
                        stats.vramWarnCount,
                        stats.estimatedVramValid ? 1 : 0);
                }

                // 截图帧不计入样帧统计，避免读回等待污染帧时间和 Evaluate 计数。
                m_StatsBeforeSample = statsBefore;
                m_StatsAfterSample = UpscalerContext::Get().GetRuntimeStats();
                m_DebugErrorsBefore = debugErrorsBefore;

                if (!m_Options.screenshotPath.empty()) {
                    m_ScreenshotSucceeded = true;
                    m_ScreenshotError.clear();
                    const uint32_t screenshotCount =
                        std::max(m_Options.screenshotFrames, 1u);
                    const std::filesystem::path basePath{m_Options.screenshotPath};
                    for (uint32_t shot = 0; shot < screenshotCount; ++shot) {
                        std::filesystem::path shotPath = basePath;
                        if (screenshotCount > 1) {
                            shotPath = basePath.parent_path() /
                                (basePath.stem().string() +
                                    std::format("-{:02d}", shot) +
                                    basePath.extension().string());
                        }
                        if (!CaptureNextFrame(
                                m_Options.warmupFrames + m_Options.frames + shot,
                                shotPath,
                                m_ScreenshotError)) {
                            m_ScreenshotSucceeded = false;
                            break;
                        }
                    }
                    if (!m_ScreenshotSucceeded) {
                        DSM_CORE_WARN("DLSS 验证截图失败：{}", m_ScreenshotError);
                    }
                }

                m_DebugErrorsAfter =
                    m_Renderer->GetDevice()->GetDebugLayerErrorCount();
                m_ElapsedSeconds =
                    std::chrono::duration<double>(Clock::now() - started).count();

                csv.flush();
                if (!csv.good()) {
                    error = std::format("逐帧 CSV 写入失败：{}", m_CsvPath.string());
                    return false;
                }
                WriteSummary();
                if (!m_SummaryGood) {
                    error = std::format("统计 JSON 写入失败：{}", m_SummaryPath.string());
                    return false;
                }
                if (!m_Options.screenshotPath.empty() && !m_ScreenshotSucceeded) {
                    error = m_ScreenshotError;
                    return false;
                }

                DSM_CORE_INFO(
                    "DLSS 验证完成：{}，P50 {:.3f} ms，P90 {:.3f} ms，VRAM 告警 {} 次",
                    m_Tag,
                    MedianFrameMs(),
                    PercentileFrameMs(0.9),
                    m_StatsAfterSample.vramWarnCount);
                return true;
            }

        private:
            static uint64_t CurrentEpochMilliseconds()
            {
                return static_cast<uint64_t>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count());
            }

            std::filesystem::path BuildOutputPath(const char* extension) const
            {
                return std::filesystem::path{m_Options.outputDirectory} /
                    (m_Tag + extension);
            }

            void CaptureInitialState()
            {
                m_GpuName = QueryGpuName(m_Renderer->GetDevice());
                m_InitialMode = m_Renderer->GetUpscalerMode();
                m_InitialRenderExtent = m_Renderer->GetRenderExtent();
                m_InitialOutputExtent = m_Renderer->GetOutputExtent();
                m_InitialWindowWidth = m_Window->GetWidth();
                m_InitialWindowHeight = m_Window->GetHeight();
                RenderExtent ignoredExtent{};
                m_RequestedExtentInfo = {};
                UpscalerContext::Get().GetRenderExtent(
                    m_Options.requestedUpscaler,
                    m_InitialOutputExtent.width,
                    m_InitialOutputExtent.height,
                    ignoredExtent,
                    &m_RequestedExtentInfo);
                m_BaseCameraPosition = m_Renderer->GetCamera().GetPosition();
                m_BaseCameraEuler =
                    m_Renderer->GetCamera().GetRotation().ToEulerAngles();
                m_InitialCameraPosition = m_BaseCameraPosition;
                m_InitialCameraEuler = m_BaseCameraEuler;
                m_InitialFovY = m_Renderer->GetCamera().GetFovY();
                DetectFixtureScripts();
            }

            bool CaptureNextFrame(
                uint32_t timelineFrame,
                const std::filesystem::path& path,
                std::string& error)
            {
                ApplyAnimation(timelineFrame);
                bool captured = false;
                std::string captureError{};
                auto previousCallback = std::move(m_Renderer->afterRender);
                m_Renderer->afterRender = [&](
                    GraphicsRenderer& renderer,
                    uint32_t) {
                    if (!captured) {
                        captured = CaptureFinalBackbuffer(
                            renderer, path, captureError);
                    }
                };
                m_Engine.Update();
                ClearSceneDirty();
                m_Renderer->afterRender = std::move(previousCallback);
                if (!captured) {
                    error = captureError.empty()
                        ? std::format("未触发截图回调：{}", path.string())
                        : captureError;
                    return false;
                }
                return true;
            }

            void DetectFixtureScripts()
            {
                m_MovingScriptBound = false;
                m_TransparentScriptBound = false;
                const Scene scene = GetActiveScene();
                if (!scene.IsValid()) {
                    return;
                }
                scene.ForEachObjectWithComponent<NativeScriptComponent>(
                    [this](GameObject object) {
                        const NativeScriptComponent component =
                            object.GetComponent<NativeScriptComponent>();
                        const std::string_view name = object.GetName();
                        const std::string scriptType = component.GetScriptType();
                        if (name == "DlssValidation_Moving" &&
                            component.IsBound() &&
                            scriptType == "pbr.dlss-validation.motion") {
                            m_MovingScriptBound = true;
                        }
                        if (name == "DlssValidation_Transparent" &&
                            component.IsBound() &&
                            scriptType ==
                                "pbr.dlss-validation.transparent-motion") {
                            m_TransparentScriptBound = true;
                        }
                    });
            }

            void ApplyAnimation(uint32_t timelineFrame)
            {
                if (!m_Options.animate) {
                    return;
                }
                const float seconds = static_cast<float>(timelineFrame) / 60.0f;
                Camera& camera = m_Renderer->GetCamera();
                const Math::Vector3 cameraOffset{
                    0.28f * std::sin(seconds * 1.05f),
                    0.07f * std::sin(seconds * 1.65f),
                    0.12f * std::sin(seconds * 0.7f)};
                camera.SetPosition(m_BaseCameraPosition + cameraOffset);
                camera.SetRotation(
                    float(m_BaseCameraEuler.Get(0)) + 0.035f * std::sin(seconds * 1.3f),
                    float(m_BaseCameraEuler.Get(1)) + 0.10f * std::sin(seconds * 0.9f),
                    float(m_BaseCameraEuler.Get(2)));

                Scene scene = GetActiveScene();
                if (scene.IsValid()) {
                    scene.SetDirty(false);
                }
            }

            static void ClearSceneDirty()
            {
                const Scene scene = GetActiveScene();
                if (scene.IsValid()) {
                    scene.SetDirty(false);
                }
            }

            void ApplyLifecycleEvents(
                uint32_t sampleIndex,
                std::vector<std::string>& events)
            {
                const uint32_t frames = m_Options.frames;
                const uint32_t resizeToSmall = frames / 12u;
                const uint32_t resizeRestore = (frames * 2u) / 12u;
                const uint32_t teleport = (frames * 3u) / 12u;
                const uint32_t teleportRestore = (frames * 4u) / 12u;
                const uint32_t fovChange = (frames * 5u) / 12u;
                const uint32_t fovRestore = (frames * 6u) / 12u;
                const uint32_t switchStart = (frames * 7u) / 12u;
                const uint32_t reloadScene = (frames * 9u) / 12u;

                if (sampleIndex == resizeToSmall) {
                    m_Window->SetSize(960, 540);
                    events.emplace_back("resize_960x540");
                }
                if (sampleIndex == resizeRestore) {
                    m_Window->SetSize(m_InitialWindowWidth, m_InitialWindowHeight);
                    events.emplace_back("resize_restore");
                }
                if (sampleIndex == teleport) {
                    m_BaseCameraPosition = m_InitialCameraPosition + Math::Vector3{1.2f, 0.25f, 0.5f};
                    m_BaseCameraEuler = m_InitialCameraEuler + Math::Vector3{0.06f, 0.32f, 0.0f};
                    m_Renderer->GetCamera().SetPosition(m_BaseCameraPosition);
                    m_Renderer->GetCamera().SetRotation(
                        m_BaseCameraEuler.Get(0),
                        m_BaseCameraEuler.Get(1),
                        m_BaseCameraEuler.Get(2));
                    m_Renderer->RequestHistoryReset();
                    events.emplace_back("camera_teleport");
                }
                if (sampleIndex == teleportRestore) {
                    m_BaseCameraPosition = m_InitialCameraPosition;
                    m_BaseCameraEuler = m_InitialCameraEuler;
                    m_Renderer->GetCamera().SetPosition(m_BaseCameraPosition);
                    m_Renderer->GetCamera().SetRotation(
                        m_BaseCameraEuler.Get(0),
                        m_BaseCameraEuler.Get(1),
                        m_BaseCameraEuler.Get(2));
                    m_Renderer->RequestHistoryReset();
                    events.emplace_back("camera_restore");
                }
                if (sampleIndex == fovChange) {
                    m_Renderer->GetCamera().SetFovY(1.0f);
                    events.emplace_back("fov_change");
                }
                if (sampleIndex == fovRestore) {
                    m_Renderer->GetCamera().SetFovY(m_InitialFovY);
                    events.emplace_back("fov_restore");
                }

                static constexpr UpscalerMode switchModes[] = {
                    UpscalerMode::DlssQuality,
                    UpscalerMode::DlssBalanced,
                    UpscalerMode::DlssPerformance,
                    UpscalerMode::DlssUltraPerformance,
                    UpscalerMode::Dlaa,
                    UpscalerMode::Taa};
                if (sampleIndex >= switchStart &&
                    sampleIndex < switchStart + std::size(switchModes)) {
                    const size_t index = sampleIndex - switchStart;
                    const UpscalerMode target = switchModes[index];
                    if (!IsDlssMode(target) || m_Renderer->IsDlssSupported()) {
                        const bool changed = m_Renderer->SetUpscalerMode(target);
                        events.push_back(std::format(
                            "mode_switch_{}_{}",
                            ToString(target),
                            changed ? "ok" : "fallback"));
                    }
                }

                if (sampleIndex == reloadScene) {
                    if (m_ReloadScenePath.empty()) {
                        events.emplace_back("scene_reload_skipped");
                    }
                    else {
                        Scene current = GetActiveScene();
                        if (current.IsValid()) {
                            current.SetDirty(false);
                        }
                        DSM_CORE_INFO("DLSS 验证事件：重载场景 {}", m_ReloadScenePath);
                        if (Runtime::LoadScene(m_ReloadScenePath.c_str())) {
                            DetectFixtureScripts();
                            DSM_CORE_INFO("DLSS 验证事件：场景重载完成");
                            events.emplace_back("scene_reload");
                        }
                        else {
                            DSM_CORE_WARN("DLSS 验证事件：场景重载失败");
                            events.emplace_back("scene_reload_failed");
                        }
                    }
                }
            }

            double MedianFrameMs() const
            {
                std::vector<double> sorted = m_FrameTimes;
                std::sort(sorted.begin(), sorted.end());
                return ComputePercentile(sorted, 0.5);
            }

            double PercentileFrameMs(double ratio) const
            {
                std::vector<double> sorted = m_FrameTimes;
                std::sort(sorted.begin(), sorted.end());
                return ComputePercentile(sorted, ratio);
            }

            void WriteSummary()
            {
                std::vector<double> sorted = m_FrameTimes;
                std::sort(sorted.begin(), sorted.end());
                const double p50 = ComputePercentile(sorted, 0.5);
                const double p90 = ComputePercentile(sorted, 0.9);
                const double p99 = ComputePercentile(sorted, 0.99);
                const double maximum = sorted.empty() ? 0.0 : sorted.back();
                uint64_t longFrames = 0;
                uint64_t hitches = 0;
                for (const double value : m_FrameTimes) {
                    if (value > 33.3) {
                        ++longFrames;
                    }
                    if (p50 > 0.0 && value > p50 * 2.0) {
                        ++hitches;
                    }
                }

                const UpscalerRuntimeStats& after = m_StatsAfterSample;
                const UpscalerRuntimeStats& before = m_StatsBeforeSample;
                const uint64_t sampleEvaluations =
                    after.evaluationCount - before.evaluationCount;
                const uint64_t sampleFailures =
                    after.evaluationFailureCount - before.evaluationFailureCount;
                const uint64_t sampleOptionSets =
                    after.optionsSetCount - before.optionsSetCount;
                const uint64_t sampleVramWarnings =
                    after.vramWarnCount - before.vramWarnCount;
                const uint64_t sampleStateFailures =
                    after.stateQueryFailureCount - before.stateQueryFailureCount;

                std::ofstream out(m_SummaryPath, std::ios::binary | std::ios::trunc);
                if (!out.is_open()) {
                    m_SummaryGood = false;
                    return;
                }
                const std::string scenario = m_Options.scenario == DlssValidationScenario::Events
                    ? "events" : "benchmark";
                out << "{\n";
                out << std::format("  \"schemaVersion\": 1,\n");
                out << std::format("  \"tag\": \"{}\",\n", EscapeJson(m_Tag));
                out << std::format("  \"scenario\": \"{}\",\n", scenario);
                out << "  \"frameTimeMethod\": \"cpu-submit-and-device-idle\",\n";
                out << std::format("  \"pipeline\": \"{}\",\n", EscapeJson(m_Options.pipeline));
                out << std::format("  \"scene\": \"{}\",\n", EscapeJson(m_ReloadScenePath));
                out << std::format("  \"gpu\": \"{}\",\n", EscapeJson(m_GpuName));
                out << std::format(
                    "  \"requestedUpscaler\": \"{}\",\n",
                    ToString(m_Options.requestedUpscaler));
                out << std::format(
                    "  \"initialUpscaler\": \"{}\",\n",
                    ToString(m_InitialMode));
                out << std::format(
                    "  \"finalUpscaler\": \"{}\",\n",
                    ToString(m_Renderer->GetUpscalerMode()));
                out << std::format(
                    "  \"initialRenderExtent\": [{}, {}],\n",
                    m_InitialRenderExtent.width,
                    m_InitialRenderExtent.height);
                out << std::format(
                    "  \"initialOutputExtent\": [{}, {}],\n",
                    m_InitialOutputExtent.width,
                    m_InitialOutputExtent.height);
                out << std::format(
                    "  \"optimalSettings\": {{\"valid\": {}, \"result\": {}, "
                    "\"optimal\": [{}, {}], \"min\": [{}, {}], \"max\": [{}, {}]}},\n",
                    m_RequestedExtentInfo.valid ? "true" : "false",
                    m_RequestedExtentInfo.result,
                    m_RequestedExtentInfo.optimalExtent.width,
                    m_RequestedExtentInfo.optimalExtent.height,
                    m_RequestedExtentInfo.minimumExtent.width,
                    m_RequestedExtentInfo.minimumExtent.height,
                    m_RequestedExtentInfo.maximumExtent.width,
                    m_RequestedExtentInfo.maximumExtent.height);
                out << std::format("  \"frames\": {},\n", m_Options.frames);
                out << std::format("  \"warmupFrames\": {},\n", m_Options.warmupFrames);
                out << std::format("  \"animate\": {},\n", m_Options.animate ? "true" : "false");
                out << std::format(
                    "  \"vsyncEnabled\": {},\n",
                    m_Options.vsyncEnabled ? "true" : "false");
                out << std::format(
                    "  \"objects\": {{\"moving\": {}, \"transparent\": {}}},\n",
                    m_MovingScriptBound ? "true" : "false",
                    m_TransparentScriptBound ? "true" : "false");
                out << std::format(
                    "  \"elapsedSeconds\": {:.6f},\n", m_ElapsedSeconds);
                out << std::format(
                    "  \"startedAtEpochMs\": {},\n", m_StartEpochMs);
                out << std::format(
                    "  \"endedAtEpochMs\": {},\n", CurrentEpochMilliseconds());
                out << std::format(
                    "  \"frameMs\": {{\"mean\": {:.6f}, \"min\": {:.6f}, "
                    "\"p50\": {:.6f}, \"p90\": {:.6f}, \"p99\": {:.6f}, \"max\": {:.6f}}},\n",
                    Mean(m_FrameTimes),
                    sorted.empty() ? 0.0 : sorted.front(),
                    p50,
                    p90,
                    p99,
                    maximum);
                out << std::format(
                    "  \"stutters\": {{\"over33_3ms\": {}, \"over2xP50\": {}}},\n",
                    longFrames,
                    hitches);
                out << std::format(
                    "  \"debugLayer\": {{\"errorsBefore\": {}, \"errorsAfter\": {}, \"errorsDelta\": {}}},\n",
                    m_DebugErrorsBefore,
                    m_DebugErrorsAfter,
                    m_DebugErrorsAfter - m_DebugErrorsBefore);
                out << std::format(
                    "  \"dlss\": {{\"initialized\": {}, \"supported\": {}, "
                    "\"sessionEvaluations\": {}, \"sessionFailures\": {}, "
                    "\"sessionOptionSets\": {}, \"sessionVramWarnings\": {}, "
                    "\"firstVramWarnFrame\": {}, \"lastVramWarnFrame\": {}, "
                    "\"sampleEvaluations\": {}, \"sampleFailures\": {}, "
                    "\"sampleOptionSets\": {}, \"sampleVramWarnings\": {}, "
                    "\"sampleStateQueryFailures\": {}, "
                    "\"lastEvaluateResult\": {}, \"lastOptionsResult\": {}, "
                    "\"lastStateResult\": {}, "
                    "\"estimatedVramPeakBytes\": {}, \"estimatedVramLastBytes\": {}, "
                    "\"estimatedVramLastValid\": {}}},\n",
                    after.initialized ? "true" : "false",
                    after.dlssSupported ? "true" : "false",
                    after.evaluationCount,
                    after.evaluationFailureCount,
                    after.optionsSetCount,
                    after.vramWarnCount,
                    after.firstVramWarnFrame == UINT32_MAX ? 0 : after.firstVramWarnFrame,
                    after.lastVramWarnFrame == UINT32_MAX ? 0 : after.lastVramWarnFrame,
                    sampleEvaluations,
                    sampleFailures,
                    sampleOptionSets,
                    sampleVramWarnings,
                    sampleStateFailures,
                    after.lastEvaluateResult,
                    after.lastOptionsResult,
                    after.lastStateResult,
                    m_EstimatedVramPeak,
                    m_LastEstimatedVram,
                    m_LastEstimatedVramValid ? "true" : "false");
                out << std::format(
                    "  \"memory\": {{\"dxgiLocalUsagePeakBytes\": {}, "
                    "\"dxgiLocalBudgetBytes\": {}, \"processWorkingSetPeakBytes\": {}, "
                    "\"processPrivateBytesPeakBytes\": {}}},\n",
                    m_DxgiUsagePeak,
                    m_DxgiBudget,
                    m_WorkingSetPeak,
                    m_PrivateBytesPeak);
                out << std::format(
                    "  \"screenshot\": {{\"path\": \"{}\", \"frames\": {}, "
                    "\"success\": {}, \"error\": \"{}\"}},\n",
                    EscapeJson(m_Options.screenshotPath),
                    std::max(m_Options.screenshotFrames, 1u),
                    m_Options.screenshotPath.empty() || m_ScreenshotSucceeded
                        ? "true" : "false",
                    EscapeJson(m_ScreenshotError));
                out << "  \"events\": [";
                for (size_t index = 0; index < m_EventRecords.size(); ++index) {
                    if (index > 0) {
                        out << ", ";
                    }
                    out << std::format(
                        "{{\"frame\": {}, \"name\": \"{}\"}}",
                        m_EventRecords[index].frame,
                        EscapeJson(m_EventRecords[index].name));
                }
                out << "]\n";
                out << "}\n";
                out.flush();
                m_SummaryGood = out.good();
            }

            DSMEngine& m_Engine;
            DlssValidationOptions m_Options;
            GraphicsRenderer* m_Renderer = nullptr;
            Window* m_Window = nullptr;

            std::string m_Tag{};
            std::string m_ReloadScenePath{};
            std::string m_GpuName{};
            std::filesystem::path m_CsvPath{};
            std::filesystem::path m_SummaryPath{};

            uint32_t m_InitialWindowWidth = 1;
            uint32_t m_InitialWindowHeight = 1;
            float m_InitialFovY = 0.0f;
            UpscalerMode m_InitialMode = UpscalerMode::Taa;
            RenderExtent m_InitialRenderExtent{};
            RenderExtent m_InitialOutputExtent{};
            UpscalerExtentInfo m_RequestedExtentInfo{};
            Math::Vector3 m_InitialCameraPosition{};
            Math::Vector3 m_InitialCameraEuler{};
            Math::Vector3 m_BaseCameraPosition{};
            Math::Vector3 m_BaseCameraEuler{};

            bool m_MovingScriptBound = false;
            bool m_TransparentScriptBound = false;
            std::vector<double> m_FrameTimes{};
            std::vector<EventRecord> m_EventRecords{};

            UpscalerRuntimeStats m_StatsBeforeSample{};
            UpscalerRuntimeStats m_StatsAfterSample{};
            uint64_t m_DebugErrorsBefore = 0;
            uint64_t m_DebugErrorsAfter = 0;
            uint64_t m_StartEpochMs = 0;
            double m_ElapsedSeconds = 0.0;
            uint64_t m_DxgiUsagePeak = 0;
            uint64_t m_DxgiBudget = 0;
            uint64_t m_WorkingSetPeak = 0;
            uint64_t m_PrivateBytesPeak = 0;
            uint64_t m_EstimatedVramPeak = 0;
            uint64_t m_LastEstimatedVram = 0;
            bool m_LastEstimatedVramValid = false;
            bool m_SummaryGood = false;
            bool m_ScreenshotSucceeded = false;
            std::string m_ScreenshotError{};
        };
    }

    bool RunDlssValidation(
        DSMEngine& engine,
        const DlssValidationOptions& options,
        std::string& error)
    {
        ValidationDriver driver(engine, options);
        return driver.Run(error);
    }
}

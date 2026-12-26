#pragma once
#ifndef __WINDOW_H__
#define __WINDOW_H__

#include <string>
#include <functional>
#include <vector>
#include <filesystem>
#include <cstdint>
#include "DSM/Engine/ModuleExport.h"

struct GLFWwindow;

namespace DSM{
    class Event;

    struct WindowProps
    {
        std::string m_Title = "DSMEngine";
        uint32_t m_Width = 1600;
        uint32_t m_Height = 1024;
        // Window 只保存偏好，实际 VSync 由 Renderer 的交换链处理。
        bool m_VSync = true;
    };

    class Window
    {
    public:
        using EventCallbackFunc = std::function<void(Event&)>;
        Window(const WindowProps& desc);
        ~Window();
        void Update();

        uint32_t GetWidth() const { return m_Desc.width; }
        uint32_t GetHeight() const { return m_Desc.height; }
        const std::string& GetTitle() const { return m_Desc.title; }

        void SetTitle(const std::string& title);
        DSM_PLATFORM_API void SetSize(uint32_t width, uint32_t height);

        void SetEventCallback(const EventCallbackFunc& func) { m_Desc.callback = func;}
        // 垂直同步
		void SetVSync(bool enabled);
		bool IsVSync() const { return m_Desc.VSync; }
        GLFWwindow* GetNativeWindow() const { return m_Window; }
        DSM_PLATFORM_API void* GetNativeWindowHandle() const;

        // Consume OS-level dropped file/folder paths captured by GLFW drop callback.
        DSM_PLATFORM_API std::vector<std::filesystem::path> ConsumeDroppedPaths();

        bool IsMinimized() const;
        bool IsFullScreen() const;

    private:
        GLFWwindow* m_Window = nullptr;
        struct WindowData
        {
            uint32_t width, height;
            bool VSync = false;
            EventCallbackFunc callback;
            std::string title;
            std::vector<std::filesystem::path> droppedPaths{};
        } m_Desc;
    };


}


#endif

#pragma once
#ifndef __WINDOW_H__
#define __WINDOW_H__

#include <string>
#include <functional>
#include <vector>
#include <filesystem>
#include <cstdint>

struct GLFWwindow;

namespace DSM{
    class Event;

    struct WindowProps
    {
        std::string m_Title = "DSMEngine";
        uint32_t m_Width = 1600;
        uint32_t m_Height = 1024;
        // 与 Window 构造函数的历史行为一致（原先无条件 SetVSync(true)）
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

        void SetEventCallback(const EventCallbackFunc& func) { m_Desc.callback = func;}
        // 垂直同步
		void SetVSync(bool enabled);
		bool IsVSync() const { return m_Desc.VSync; }
        GLFWwindow* GetNativeWindow() const { return m_Window; }

        // Consume OS-level dropped file/folder paths captured by GLFW drop callback.
        std::vector<std::filesystem::path> ConsumeDroppedPaths();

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

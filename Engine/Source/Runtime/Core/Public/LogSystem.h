#pragma once
#ifndef __LOGSYSTEM_H__
#define __LOGSYSTEM_H__

#include "DSM/Engine/ModuleExport.h"

#include <format>
#include <filesystem>
#include <string>
#include <string_view>

namespace DSM {
    class LogSystem
    {
    public:
        enum LogLevel
        {
            Debug,
            Trace,
            Info,
            Warn,
            Error,
            Fatal,
            Count
        };

        using LogFunc = void (*)(LogLevel, const char*);

    public:
        DSM_CORE_API LogSystem();
        DSM_CORE_API ~LogSystem();
        LogSystem(const LogSystem&) = delete;
        LogSystem& operator=(const LogSystem&) = delete;

        DSM_CORE_API void SetLogFunc(LogFunc logFunc) noexcept;

        template<typename... Args>
        void CoreLog(LogLevel level, std::string_view fmt, Args&&... args)
        {
            std::string text;
            if constexpr (sizeof...(args) > 0) {
                text = std::vformat(fmt, std::make_format_args(args...));
            } else {
                text = std::string(fmt);
            }
            Emit(level, text.c_str(), true);
        }

        template<typename... Args>
        void Log(LogLevel level, std::string_view fmt, Args&&... args)
        {
            std::string text;
            if constexpr (sizeof...(args) > 0) {
                text = std::vformat(fmt, std::make_format_args(args...));
            }
            else {
                text = std::string(fmt);
            }
            Emit(level, text.c_str(), false);
        }

        // 追加文件 sink（幂等）。路径变化（切换项目）时先摘除旧 sink，
        // 避免旧项目的日志文件继续收到新项目的消息。
        DSM_CORE_API void AttachFileSink(const std::filesystem::path& logFile);

    private:
        DSM_CORE_API void Emit(LogLevel level, const char* message, bool coreLogger);

    private:
        struct Impl;
        Impl* m_Impl = nullptr;
    };

    DSM_CORE_API LogSystem* GetGlobalLogSystem() noexcept;
    DSM_CORE_API void SetGlobalLogSystem(LogSystem* logSystem) noexcept;

    // 把文件日志挂到 <项目根>/Saved/Logs/DSMEngine-YYYYMMDD.log。
    // 项目根为空时不做事；幂等，可在项目根变化与引擎启动时重复调用。
    DSM_CORE_API void AttachProjectFileSink(LogSystem& logSystem);

} // namespace DSM



#endif

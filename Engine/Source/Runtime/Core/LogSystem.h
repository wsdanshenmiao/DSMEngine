#pragma once
#ifndef __LOGSYSTEM_H__
#define __LOGSYSTEM_H__

#include "spdlog/spdlog.h"
#include "DSM/Engine/DSMEngineRuntimeApi.h"

#include <filesystem>

namespace DSM {
    class DSM_RUNTIME_API LogSystem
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

        using LogFunc = std::function<void(LogLevel, const std::string&)>;

    public:
        LogSystem();

        void SetLogFunc(LogFunc&& logFunc) { m_LogFunc = std::forward<LogFunc>(logFunc); }

        template<typename... Args>
        void CoreLog(LogLevel level, std::string_view fmt, Args&&... args)
        {
            std::string text;
            if constexpr (sizeof...(args) > 0) {
                text = std::vformat(fmt, std::make_format_args(args...));
            } else {
                text = std::string(fmt);
            }
            Log(m_CoreLogger, level, text);
            if(m_LogFunc != nullptr){
                m_LogFunc(level, text);
            }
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
            Log(m_ClientLogger, level, text);
            if(m_LogFunc != nullptr){
                m_LogFunc(level, text);
            }
        }

        std::shared_ptr<spdlog::logger> GetCoreLogger() { return m_CoreLogger; }
        std::shared_ptr<spdlog::logger> GetClientLogger() { return m_ClientLogger; }

        // 追加文件 sink（幂等）。路径变化（切换项目）时先摘除旧 sink，
        // 避免旧项目的日志文件继续收到新项目的消息。
        void AttachFileSink(const std::filesystem::path& logFile);

    private:
        void Log(std::shared_ptr<spdlog::logger> logger, LogLevel level, const std::string& msg);

    private:
        std::shared_ptr<spdlog::logger> m_CoreLogger = nullptr;
        std::shared_ptr<spdlog::logger> m_ClientLogger = nullptr;

        std::filesystem::path m_AttachedLogFile{};
        spdlog::sink_ptr m_FileSink{};

        LogFunc m_LogFunc{};
    };

    // 把文件日志挂到 <项目根>/Saved/Logs/DSMEngine-YYYYMMDD.log。
    // 项目根为空时不做事；幂等，可在项目根变化与引擎启动时重复调用。
    DSM_RUNTIME_API void AttachProjectFileSink(LogSystem& logSystem);

} // namespace DSM 



#endif

#include "LogSystem.h"
#include "Runtime/Core/ContentPaths.h"
#include "spdlog/sinks/stdout_color_sinks.h"
#include "spdlog/sinks/basic_file_sink.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <system_error>


namespace DSM {
    LogSystem::LogSystem()
    {
        spdlog::set_pattern("%^[%T] %n: %v%$");
        
        m_CoreLogger = spdlog::stdout_color_mt("DSMEngine");
        m_CoreLogger->set_level(spdlog::level::trace);

        m_ClientLogger = spdlog::stdout_color_mt("App");
        m_ClientLogger->set_level(spdlog::level::trace);
    }

    void LogSystem::Log(std::shared_ptr<spdlog::logger> logger, LogLevel level, const std::string &msg)
    {
        switch (level) {
        case LogLevel::Debug: logger->debug(msg); break;
        case LogLevel::Trace: logger->trace(msg); break;
        case LogLevel::Info: logger->info(msg); break;
        case LogLevel::Warn: logger->warn(msg); break;
        case LogLevel::Error: logger->error(msg); break;
        case LogLevel::Fatal: logger->critical(msg); break;
        }
    }

    void LogSystem::AttachFileSink(const std::filesystem::path& logFile)
    {
        if (!logFile.empty() && m_AttachedLogFile == logFile) {
            return;
        }

        // 路径变化或清空项目根：先摘除旧 sink，旧项目日志不再接收新消息
        if (m_FileSink != nullptr) {
            auto removeSink = [this](const std::shared_ptr<spdlog::logger>& logger) {
                auto& sinks = logger->sinks();
                sinks.erase(std::remove(sinks.begin(), sinks.end(), m_FileSink), sinks.end());
            };
            removeSink(m_CoreLogger);
            removeSink(m_ClientLogger);
            m_FileSink.reset();
            m_AttachedLogFile.clear();
        }
        if (logFile.empty()) {
            return;
        }

        std::error_code ec;
        std::filesystem::create_directories(logFile.parent_path(), ec);
        if (ec) {
            m_CoreLogger->warn("日志目录创建失败，文件日志未启用: {}", logFile.parent_path().generic_string());
            return;
        }

        // 追加模式：同一天的多次运行写进同一个文件
        m_FileSink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logFile.generic_string(), false);
        m_FileSink->set_level(spdlog::level::trace);
        m_CoreLogger->sinks().push_back(m_FileSink);
        m_ClientLogger->sinks().push_back(m_FileSink);
        m_AttachedLogFile = logFile;
        m_CoreLogger->info("文件日志已启用: {}", logFile.generic_string());
    }

    void AttachProjectFileSink(LogSystem& logSystem)
    {
        const auto& projectRoot = ContentPaths::GetProjectRoot();
        if (projectRoot.empty()) {
            logSystem.AttachFileSink({});
            return;
        }
        const auto logFile = projectRoot / "Saved" / "Logs" /
            std::format("DSMEngine-{:%Y%m%d}.log", std::chrono::system_clock::now());
        logSystem.AttachFileSink(logFile);
    }

} // namespace DSM

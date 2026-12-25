#include "LogSystem.h"
#include "ContentPaths.h"
#include "spdlog/spdlog.h"
#include "spdlog/sinks/stdout_color_sinks.h"
#include "spdlog/sinks/basic_file_sink.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <memory>
#include <system_error>


namespace DSM {
    struct LogSystem::Impl
    {
        std::shared_ptr<spdlog::logger> coreLogger{};
        std::shared_ptr<spdlog::logger> clientLogger{};
        std::filesystem::path attachedLogFile{};
        spdlog::sink_ptr fileSink{};
        LogFunc logFunc = nullptr;
    };

    namespace
    {
        LogSystem* g_GlobalLogSystem = nullptr;
    }

    LogSystem::LogSystem()
        : m_Impl(new Impl{})
    {
        spdlog::set_pattern("%^[%T] %n: %v%$");

        m_Impl->coreLogger = spdlog::stdout_color_mt("DSMEngine");
        m_Impl->coreLogger->set_level(spdlog::level::trace);

        m_Impl->clientLogger = spdlog::stdout_color_mt("App");
        m_Impl->clientLogger->set_level(spdlog::level::trace);
    }

    LogSystem::~LogSystem()
    {
        delete m_Impl;
    }

    void LogSystem::SetLogFunc(LogFunc logFunc) noexcept
    {
        m_Impl->logFunc = logFunc;
    }

    void LogSystem::Emit(LogLevel level, const char* message, bool coreLogger)
    {
        if (message == nullptr) {
            return;
        }
        auto& logger = coreLogger ? m_Impl->coreLogger : m_Impl->clientLogger;
        if (logger == nullptr) {
            return;
        }
        switch (level) {
        case LogLevel::Debug: logger->debug(message); break;
        case LogLevel::Trace: logger->trace(message); break;
        case LogLevel::Info: logger->info(message); break;
        case LogLevel::Warn: logger->warn(message); break;
        case LogLevel::Error: logger->error(message); break;
        case LogLevel::Fatal: logger->critical(message); break;
        }
        if (m_Impl->logFunc != nullptr) {
            m_Impl->logFunc(level, message);
        }
    }

    void LogSystem::AttachFileSink(const std::filesystem::path& logFile)
    {
        if (!logFile.empty() && m_Impl->attachedLogFile == logFile) {
            return;
        }

        // 路径变化或清空项目根：先摘除旧 sink，旧项目日志不再接收新消息
        if (m_Impl->fileSink != nullptr) {
            auto removeSink = [this](const std::shared_ptr<spdlog::logger>& logger) {
                auto& sinks = logger->sinks();
                sinks.erase(std::remove(sinks.begin(), sinks.end(), m_Impl->fileSink), sinks.end());
            };
            removeSink(m_Impl->coreLogger);
            removeSink(m_Impl->clientLogger);
            m_Impl->fileSink.reset();
            m_Impl->attachedLogFile.clear();
        }
        if (logFile.empty()) {
            return;
        }

        std::error_code ec;
        std::filesystem::create_directories(logFile.parent_path(), ec);
        if (ec) {
            m_Impl->coreLogger->warn(
                "日志目录创建失败，文件日志未启用: {}",
                logFile.parent_path().generic_string());
            return;
        }

        // 追加模式：同一天的多次运行写进同一个文件
        m_Impl->fileSink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(
            logFile.generic_string(),
            false);
        m_Impl->fileSink->set_level(spdlog::level::trace);
        m_Impl->coreLogger->sinks().push_back(m_Impl->fileSink);
        m_Impl->clientLogger->sinks().push_back(m_Impl->fileSink);
        m_Impl->attachedLogFile = logFile;
        m_Impl->coreLogger->info("文件日志已启用: {}", logFile.generic_string());
    }

    LogSystem* GetGlobalLogSystem() noexcept
    {
        return g_GlobalLogSystem;
    }

    void SetGlobalLogSystem(LogSystem* logSystem) noexcept
    {
        g_GlobalLogSystem = logSystem;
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

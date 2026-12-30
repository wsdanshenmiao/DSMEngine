#pragma once
#ifndef __MACRO_H__
#define __MACRO_H__

#include <format>
#include <source_location>
#include <cstdio>
#include <string_view>
#include "PlatformDetection.h"
#include "LogSystem.h"

#define BIT(x) (1 << x)

// Core log macros
#define DSM_CORE_DEBUG(...) ::DSM::Detail::CoreLog(DSM::LogSystem::Debug, __VA_ARGS__)
#define DSM_CORE_TRACE(...) ::DSM::Detail::CoreLog(DSM::LogSystem::Trace, __VA_ARGS__)
#define DSM_CORE_INFO(...) ::DSM::Detail::CoreLog(DSM::LogSystem::Info, __VA_ARGS__)
#define DSM_CORE_WARN(...) ::DSM::Detail::CoreLog(DSM::LogSystem::Warn, __VA_ARGS__)
#define DSM_CORE_ERROR(...) ::DSM::Detail::CoreLog(DSM::LogSystem::Error, __VA_ARGS__)
#define DSM_CORE_CRITICAL(...) ::DSM::Detail::CoreLog(DSM::LogSystem::Fatal, __VA_ARGS__)

// Client log macros
#define DSM_DEBUG(...) ::DSM::Detail::ClientLog(DSM::LogSystem::Debug, __VA_ARGS__)
#define DSM_TRACE(...) ::DSM::Detail::ClientLog(DSM::LogSystem::Trace, __VA_ARGS__)
#define DSM_INFO(...) ::DSM::Detail::ClientLog(DSM::LogSystem::Info, __VA_ARGS__)
#define DSM_WARN(...) ::DSM::Detail::ClientLog(DSM::LogSystem::Warn, __VA_ARGS__)
#define DSM_ERROR(...) ::DSM::Detail::ClientLog(DSM::LogSystem::Error, __VA_ARGS__)
#define DSM_CRITICAL(...) ::DSM::Detail::ClientLog(DSM::LogSystem::Fatal, __VA_ARGS__)

namespace DSM::Detail {

template <typename... Args>
inline void CoreLog(LogSystem::LogLevel level, std::string_view fmt, Args&&... args)
{
    if (auto* logSystem = GetGlobalLogSystem(); logSystem != nullptr) {
        logSystem->CoreLog(level, fmt, std::forward<Args>(args)...);
    }
}

template <typename... Args>
inline void ClientLog(LogSystem::LogLevel level, std::string_view fmt, Args&&... args)
{
    if (auto* logSystem = GetGlobalLogSystem(); logSystem != nullptr) {
        logSystem->Log(level, fmt, std::forward<Args>(args)...);
    }
}

enum class AssertLogTarget
{
    Core,
    Client
};

constexpr std::string_view GetAssertionMessage() noexcept { return {}; }

constexpr std::string_view GetAssertionMessage(std::string_view message) noexcept
{
    return message;
}

inline void ReportAssertionFailure(
    AssertLogTarget target,
    std::string_view expression,
    std::string_view message,
    std::source_location location = std::source_location::current())
{
    auto error = std::format(
        "\nAssertion failed in {} @ {}\n'{}' is false\n{}\n",
        location.file_name(),
        location.line(),
        expression,
        message);

    if (LogSystem* logSystem = GetGlobalLogSystem(); logSystem != nullptr) {
        if (target == AssertLogTarget::Core) {
            logSystem->CoreLog(LogSystem::Error, error);
        }
        else {
            logSystem->Log(LogSystem::Error, error);
        }
    }
    else {
        std::fputs(error.c_str(), stderr);
    }

    __debugbreak();
}

} // namespace DSM::Detail

#define DSM_ASSERT_IMPL(condition, message, target)                                                \
    do {                                                                                           \
        if (!static_cast<bool>(condition)) {                                                       \
            ::DSM::Detail::ReportAssertionFailure(target, #condition, message);                    \
        }                                                                                          \
    } while (false)

#define DSM_ASSERT(condition, ...)                                                                 \
    DSM_ASSERT_IMPL(                                                                               \
        condition,                                                                                 \
        ::DSM::Detail::GetAssertionMessage(__VA_ARGS__),                                           \
        ::DSM::Detail::AssertLogTarget::Client)

#define DSM_CORE_ASSERT(condition, ...)                                                            \
    DSM_ASSERT_IMPL(                                                                               \
        condition,                                                                                 \
        ::DSM::Detail::GetAssertionMessage(__VA_ARGS__),                                           \
        ::DSM::Detail::AssertLogTarget::Core)

#endif

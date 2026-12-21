#pragma once

#include <cstdint>

#if defined(_WIN32)
#if defined(DSM_RUNTIME_BUILD)
#define DSM_RUNTIME_API __declspec(dllexport)
#else
#define DSM_RUNTIME_API __declspec(dllimport)
#endif
#else
#define DSM_RUNTIME_API
#endif

#define DSM_RUNTIME_API_MAJOR 1u
#define DSM_RUNTIME_API_MINOR 0u

extern "C" {
DSM_RUNTIME_API std::uint32_t DSM_GetRuntimeApiVersion();
DSM_RUNTIME_API bool DSM_InitializeRuntimeModules();
}

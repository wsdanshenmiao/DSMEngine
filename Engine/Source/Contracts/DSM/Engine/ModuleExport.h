#pragma once

#if defined(_WIN32)
#if defined(DSM_RUNTIME_BUILD)
#define DSM_MODULE_API __declspec(dllexport)
#else
#define DSM_MODULE_API __declspec(dllimport)
#endif
#elif defined(__GNUC__)
#define DSM_MODULE_API __attribute__((visibility("default")))
#else
#define DSM_MODULE_API
#endif

#define DSM_CORE_API DSM_MODULE_API
#define DSM_MATH_API DSM_MODULE_API
#define DSM_PLATFORM_API DSM_MODULE_API
#define DSM_GRAPHICS_API DSM_MODULE_API
#define DSM_RENDER_CORE_API DSM_MODULE_API
#define DSM_ASSETS_API DSM_MODULE_API
#define DSM_SCENE_API DSM_MODULE_API
#define DSM_RENDER_API DSM_MODULE_API
#define DSM_PROJECT_API DSM_MODULE_API
#define DSM_RUNTIME_API DSM_MODULE_API

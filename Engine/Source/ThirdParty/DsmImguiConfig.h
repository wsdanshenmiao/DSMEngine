#pragma once
#ifndef __DSM_IMGUI_CONFIG_H__
#define __DSM_IMGUI_CONFIG_H__

#if defined(_WIN32) && !defined(IMGUI_API)
#if defined(ENGINETHIRDPARTY_EXPORTS)
#define IMGUI_API __declspec(dllexport)
#else
#define IMGUI_API __declspec(dllimport)
#endif
#endif

#endif

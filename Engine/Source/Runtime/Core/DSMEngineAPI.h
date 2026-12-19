#pragma once
#ifndef __DSMENGINE_API_H__
#define __DSMENGINE_API_H__

#if defined(_WIN32)
#if defined(DSMENGINE_EXPORTS)
#define DSMENGINE_API __declspec(dllexport)
#else
#define DSMENGINE_API __declspec(dllimport)
#endif
#else
#define DSMENGINE_API
#endif

#endif

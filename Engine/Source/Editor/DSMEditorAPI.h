#pragma once
#ifndef __DSMEDITOR_API_H__
#define __DSMEDITOR_API_H__

#if defined(_WIN32)
#if defined(DSMEDITOR_EXPORTS)
#define DSMEDITOR_API __declspec(dllexport)
#else
#define DSMEDITOR_API __declspec(dllimport)
#endif
#else
#define DSMEDITOR_API
#endif

#endif

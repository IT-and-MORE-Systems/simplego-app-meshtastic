// Reference harness stub (SimpleGo, AGPL-3.0).
#pragma once
#include <cstdio>
#define xstr(s) ystr(s)
#define ystr(s) #s
#define optstr(s) (xstr(s)[0] ? xstr(s) : "unset")
#ifndef APP_VERSION
#define APP_VERSION 2.8.3
#endif
#define LOG_DEBUG(...) do { } while (0)
#define LOG_INFO(...) do { } while (0)
#define LOG_TRACE(...) do { } while (0)
#define LOG_WARN(...) do { } while (0)
#define LOG_ERROR(...) do { } while (0)
#define LOG_DEBUG_RADIO(...) do { } while (0)

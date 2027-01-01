#pragma once
#ifdef __ANDROID__
#include <android/log.h>
#define JIT_TRACE(...) __android_log_print(ANDROID_LOG_INFO, "JDSP-JIT", __VA_ARGS__)
#else
#define JIT_TRACE(...) ((void)0)
#endif

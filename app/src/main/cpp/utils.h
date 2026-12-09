#include <assert.h>

#ifndef TAG
#define TAG "XCX JNI-UTILS: "
#endif

#ifndef LOG_NDEBUG
#define LOG_NDEBUG (false)
#endif

#include "android/log.h"
#define ALOGD(fmt, ...) /*if (LOG_NDEBUG)*/ __android_log_print(ANDROID_LOG_DEBUG, TAG, fmt, __VA_ARGS__)

#define TIME_ON
#define TIME_EVAL_START \
const auto begin = std::chrono::steady_clock::now();


#define TIME_EVAL_END(func) \
const auto end = std::chrono::steady_clock::now(); \
const float elapsed_seconds = std::chrono::duration_cast<std::chrono::milliseconds>(end - begin).count(); \
ALOGD("%s elapsed_seconds %f ms", func, elapsed_seconds);

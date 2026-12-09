#ifndef _UTIL_H_
#define _UTIL_H_

#include <stdlib.h>

#ifdef __cplusplus
extern "C"
{
#endif

#ifdef __ANDROID__
#include <android/log.h>
#ifndef LOG_TAG
#define LOG_TAG "[XCX] TAG-LOSS"
#endif
#define ALOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define xprint  ALOGD
#else
#define ALOGD(...);
#endif

#define eps (0.000000001)

/* calc x's diff1 */
void diff1(const float *x, size_t n, float *output);
/* calc x's diff1 and do binary operation*/
void diff1_binary(const float *x, size_t n, float *output, float threshold);
/* cosine similarity calc between two arrays */
float cos_corr_calc(const float *array1, const float *array2, size_t n);
/* padding  an array to a new length using center 0 padding*/
void padding(const float *ori_p, int ori_len, int pad_len, float *output);
/* a math description of an array which describe it's variation stability */
float variation_speed_calc(float *x, size_t n);

#ifdef __cplusplus
}
#endif

#endif

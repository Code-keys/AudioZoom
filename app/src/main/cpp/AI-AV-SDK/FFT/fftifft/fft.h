/**
 * @Author: yuanxi1
 * @Date: 22.11.01
 * FFT transform and magnitude calculation
 * Performance: fft~25us, magnitude calc~40us
 * */
#ifndef FFT_H_
#define FFT_H_

#include <string.h>
#include <stdlib.h>
#include <math.h>

#ifdef __cplusplus
extern "C"
{
#endif

/*!
 * @brief fft transform
 * @param real_part_pos real part start position
 * @param imag_part_pos imag part start position
 * @param fft_len fft length
 * @return output fft result to real_start_pos, the forehead fft_len elements are real, and after are imag
 *
 */
int fft(float *real_part_pos, float *imag_part_pos, int fft_len);

/*!
 * @brief magnitude calculation of signal
 * @param signal_t signal in time domain with length of fft_len.
 * @param magnitude magnitude result with length fft_len/2+1
 * @param fft_len the fft_len MUST be Nth power of 2
 * @return magnitude array with length fft_len/2+1
 */
int magnitude_calc(const float *signal_t, float *magnitude, int fft_len);

#ifdef __cplusplus
}
#endif

#endif
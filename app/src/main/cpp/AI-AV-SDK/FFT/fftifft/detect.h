#ifndef _MIS_DETECT_H_
#define _MIS_DETECT_H_

#include "util.h"
#include "fft.h"

/** Audio format related definitions */
#define S16_SMP_MAX (32768)
#define S24_SMP_MAX (2147483648)
#define S32_SMP_MAX (2147483648)

/** Detection related definitions */
#define DT_SIGNAL_IN_MS (200)
#define DT_SINGLE_FRAME_MS (30)   // frame duration 10 ms
#define DT_FRAME_OVERLAP_MS (7.5) // frame overlap
#define end_buf2_to_int16(_buf) (((_buf)[0]) | ((_buf)[1] << 8))
#define end_buf3_to_int(_buf) (((_buf)[0] << 8) | ((_buf)[1] << 16) | ((_buf)[2] << 24))
#define end_buf4_to_int(_buf) ((_buf)[0] | ((_buf)[1] << 8) | ((_buf)[2] << 16) | ((_buf)[3] << 24))

#ifdef __cplusplus
extern "C"
{
#endif

/** support audio data type */
enum DET_DTYPE {
    D_INT16 = 2, // signed int16, 16bits
    D_INT24,     // signed int24, 24bits
    D_FLOAT      // float32, 32bits
};

// DetectorParam
typedef struct detect_param {
    // 预处理：dtbufferfill  通道处理 -》1，fmt处理 -》float，samplerate不变。
    int sampleRate;
    int n_chs;
    int dtype;
    int regular_len;
    // 分帧 pad
    int nfeat, nsample_feat;
    int npad_sample_feat;
    // fft
    int nfft_feat; // fft number, MUST be the minimum Nth pow of 2

    float *regular_sig;
    float *feature_time;
    float *feature_fft;
} detect_param_t;

detect_param_t *alg_init(int sampleRate, int n_chs, int dtype);

void alg_release(detect_param_t *dt);

int format_source(float *data_buf_out, size_t out_buf_bytes,
                  const void *data_buf_in, size_t in_buf_bytes, int samplerate, int n_chs,
                  int bytes_sample);

int framing_pad(float *src, float *dst, int pad_sample_feat, int nfeat,
                int sample_rate, float frame_size_s, float frame_stride_s);

int get_feature(const void *data_buf_in, size_t n_buf_bytes,
                int sampleRate, int n_chs, int dtype,
                float *out_pdata, int *out_shape);

#ifdef __cplusplus
}
#endif
#endif
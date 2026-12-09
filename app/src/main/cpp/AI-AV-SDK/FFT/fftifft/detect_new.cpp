#include <string>
#include <unistd.h>
#include <stdio.h>
#include <assert.h>

#include "detect.h"

#ifdef DT_SINGLE_FRAME_MS
#undef DT_SINGLE_FRAME_MS
#define DT_SINGLE_FRAME_MS 8
#endif

#ifdef DT_FRAME_OVERLAP_MS
#undef DT_FRAME_OVERLAP_MS
#define DT_FRAME_OVERLAP_MS 4
#endif

void alg_release(detect_param_t *dt) {
    if (dt != nullptr)
        free(dt);
}

detect_param_t *alg_init(int sampleRate, int n_chs, int dtype) {
    detect_param_t *dt = (detect_param_t *) malloc(sizeof(detect_param_t));
    if (dt == NULL)
        return NULL;
    dt->sampleRate = sampleRate;
    dt->n_chs = n_chs;
    dt->dtype = dtype;

    dt->regular_len = (int) (sampleRate / 1000) * 1 * 1 * DT_SIGNAL_IN_MS;
    dt->nsample_feat = (int) (sampleRate / 1000) * DT_SINGLE_FRAME_MS;
    dt->npad_sample_feat = (int) (pow(2, ceil(log2(dt->nsample_feat)))); // ==  2**N

    dt->nfft_feat = dt->npad_sample_feat / 2;

    int signal_length = DT_SIGNAL_IN_MS * sampleRate,
            frame_length = DT_SINGLE_FRAME_MS * sampleRate,
            frame_step = DT_FRAME_OVERLAP_MS * sampleRate;
    dt->nfeat = int(ceil(float(signal_length - frame_length) / frame_step));
    if ((signal_length - frame_length) % frame_step)
        dt->nfeat++;

    ALOGD("alg_init: setAttrs: dt->nfeat %d, dt->regular_len %d dt->nsamples_feat %d dt->nfft_feat %d",
          dt->nfeat, dt->regular_len, dt->nsample_feat, dt->nfft_feat);
    return dt;
}

void pre_emphasis(float *signal, int signalLength, float preEmphasisFactor) {
    double previousSample = signal[0];
    for (int i = 1; i < signalLength; i++) {
        double currentSample = signal[i];
        signal[i] = currentSample - preEmphasisFactor * previousSample;
        previousSample = currentSample;
    }
}

int format_source(float *data_buf_out, size_t out_buf_bytes,
                  const void *data_buf_in, size_t in_buf_bytes,
                  int samplerate, int n_chs, int bytes_sample) {
    ALOGD("format_source Enter %d %d %d %d", in_buf_bytes, samplerate, n_chs, bytes_sample);
    char samp_buf[4];
    int interleaved = n_chs > 1 ? 1 : 0;   // multi-channel
    float *buf_start_pos = data_buf_out;
    assert(in_buf_bytes == (out_buf_bytes * n_chs * bytes_sample));
    for (int i = 0; i < out_buf_bytes; i++) {
        if (n_chs == 1) // not interleaved
            memcpy(samp_buf, ((char *) data_buf_in) + i * bytes_sample, bytes_sample);
        else // interleaved
            memcpy(samp_buf, ((char *) data_buf_in) + i * bytes_sample * n_chs + bytes_sample,
                   bytes_sample);
        switch (bytes_sample) {
            case 2: // D_INT16
                buf_start_pos[i] =
                        (int32_t) (short) (end_buf2_to_int16(samp_buf)) / (float) S16_SMP_MAX;
                break;
            case 3: // D_INT24
                buf_start_pos[i] = (int32_t) (end_buf3_to_int(samp_buf)) / (float) S32_SMP_MAX;
                break;
            case 4: // D_FLOAT
                buf_start_pos[i] = ((float *) samp_buf)[0];
                break;
            default: {
                ALOGD("format_source unkown format");
                return -2;
            }
        }
    }
    // preemphasis 预加重
    ALOGD("format_source pre_emphasis %d", out_buf_bytes);
    pre_emphasis(buf_start_pos, out_buf_bytes, 0.95);
    ALOGD("format_source format_source Exit");
    return 0;
}

int framing_fix(float *src, int src_len,
                float *dst, int nsample_feat, int nfeat,
                int sample_rate, float frame_size_s, float frame_stride_s) {
    ALOGD("framing_fix >>  %d, %d, %d, %d, %f, %f", src_len, nsample_feat, nfeat, sample_rate,
          frame_size_s, frame_stride_s);
    int samples_frame = (frame_size_s * sample_rate) / 1000;
    int samples_stride = (frame_stride_s * sample_rate) / 1000;
    // #program omp
    for (int h = 0; h < nfeat; h++) {
        assert((h * samples_stride + samples_frame) <= src_len);
        if ((h * samples_stride + samples_frame) <= src_len)
            memcpy(dst + h * samples_frame, src + h * samples_stride,
                   sizeof(float) * samples_frame);
        else
            memcpy(dst + h * samples_frame, src + (src_len - samples_frame),
                   sizeof(float) * samples_frame);
    }
    ALOGD("<< framing_fix");
    return 0;
}

int get_feature(const void *data_buf_in, size_t n_buf_bytes,
                int sampleRate, int n_chs, int dtype,
                float *out_pdata, int *out_shape) {
    ALOGD("get_feature >>: 0x%x %zu", data_buf_in, n_buf_bytes);
    static int is_init = 0;
    static int is_first = 0;
    static detect_param_t *dt = NULL;
    static int last_sr, last_n_chs, last_dtype;
    // detect whether data format is changed
    if ((last_sr != sampleRate) || (last_n_chs != n_chs) || (last_dtype != dtype) || is_init != 1) {
        if (dt != NULL) {
            if (dt->feature_time != nullptr)
                free(dt->feature_time);
            if (dt->regular_sig != nullptr)
                free(dt->feature_time);
            alg_release(dt);
        }
        dt = alg_init(sampleRate, n_chs, dtype);
        is_init = is_first = 1;
        last_sr = sampleRate;
        last_n_chs = n_chs;
        last_dtype = dtype;
        dt->regular_sig = (float *) malloc(sizeof(float) * dt->regular_len);
        dt->feature_time = (float *) malloc(sizeof(float) * dt->nfeat * dt->nsample_feat);
    } else
        is_first = 0;
    ALOGD("alg_init OK");

    int err = format_source(dt->regular_sig, dt->regular_len,
                            data_buf_in, n_buf_bytes,
                            sampleRate, n_chs, dtype);
    if (err != 0) return -1;
    ALOGD("format_source OK");
    /** padding */
    framing_fix(dt->regular_sig, dt->regular_len,
                dt->feature_time, dt->npad_sample_feat, dt->nfeat,
                dt->sampleRate, DT_SINGLE_FRAME_MS, DT_FRAME_OVERLAP_MS);
    static int deo = 0;
    if (!deo)
        for (int w = 0; w < dt->npad_sample_feat; w++)
            ALOGD(" %f ", *(dt->feature_time + 47 * dt->npad_sample_feat + w));
    deo++;
    ALOGD("framing_fix OK");
    /** magnitude calc */

    for (int w = 0; w < dt->nfeat; w++) {
        err = magnitude_calc(
                dt->feature_time + w * dt->npad_sample_feat,
                out_pdata + w * dt->nfft_feat,
                dt->npad_sample_feat); // rNFFT
//        if (is_first && w)
//            ALOGD("magnitude_calc:  %f %f %f", *(out_pdata + w * dt->nfft_feat-3 ), *(out_pdata + w * dt->nfft_feat-2 ), *(out_pdata + w * dt->nfft_feat-1 ) );
        if (err != 0) goto error;
    }
    ALOGD("magnitude_calc OK");

    out_shape[0] = dt->nfft_feat;  // 64
    out_shape[1] = dt->nfeat;   // 48
    out_shape[2] = 1;
    ALOGD("<< get_feature %d, %d", out_shape[0], out_shape[1]);
    return 0;

    error:
    last_sr = last_n_chs = last_dtype = -1;
    if (dt != NULL)
        alg_release(dt);
    is_init = is_first = 0;
    return -1;
}

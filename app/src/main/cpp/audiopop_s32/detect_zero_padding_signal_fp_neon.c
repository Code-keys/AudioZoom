//
// Created by mi on 2025/8/29.
// Ported from algo.py detect_zero_padding_signal()
//

#include "arm_neon_acc.h"
#include "detect_zero_padding_signal.h"

/*==============================================================================
  Copyright (c) 2025 XiaoMi Technologies, Inc.
  All rights reserved. XiaoMi Proprietary and Confidential.
==============================================================================*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ZPD_STAGE_SET (0x111)  /* bit0=cutoff, bit4=mute, bit8=pop */

/* ============================================================================
   Internal state — mirrors audio_det_hdr_t but adds dy/ddy buffers
   for the sigma-based POP detection from algo.py
   ========================================================================== */
typedef struct zpd_hdr
{
    uint32_t sr;           /* sample rate                          */
    uint32_t bw : 16;      /* bytes per sample (2/3/4)             */
    uint32_t ch : 16;      /* channel count                        */
    uint32_t status;       /* bit0: active                         */
    uint32_t window_ms;    /* analysis window in samples           */
    uint32_t max_size;     /* max buffer capacity (samples / ch)   */
    uint32_t buf_used;     /* samples currently buffered           */

    float    max_amp;      /* peak absolute amplitude so far       */
    float   *src_buf[6];   /* per-channel original audio           */
    float   *dy_buf[6];    /* per-channel 1st derivative           */
    float   *ddy_buf[6];   /* per-channel 2nd derivative           */
} zpd_hdr_t;

/* ============================================================================
   Helpers
   ========================================================================== */

static inline float32x4_t neon_get_mean_std_impl(const float* _a, int n)
{
    float32x4_t res = vdupq_n_f32(0); //   res = (float32x4_t) {__p0, __p0, __p0, __p0};
    float32x4_t v_sy0 = vdupq_n_f32(0);
    float32x4_t v_syy0 = vdupq_n_f32(0);
    float32x4_t v_max = vdupq_n_f32( _a[0] );

    for (int k = 0; k + 7 < n; k += 8) {
        float32x4_t _a0 = vld1q_f32(_a + k);
        float32x4_t _a1 = vld1q_f32(_a + k + 4);
        v_sy0 = vaddq_f32(v_sy0, _a0);
        v_sy0 = vaddq_f32(v_sy0, _a1);

        v_syy0 = vaddq_f32(v_syy0, vmulq_f32(_a0, _a0));
        v_syy0 = vaddq_f32(v_syy0, vmulq_f32(_a1, _a1));

        v_max = vmaxq_f32(v_max, vabsq_f32(_a0));
        v_max = vmaxq_f32(v_max, vabsq_f32(_a1));
    }

    res[0]  = 0;
    res[1]  = vmaxvq_f32(v_max);
    res[2]  += vaddvq_f32(v_sy0);
    res[3]  += vaddvq_f32(v_syy0);

    return  res;
}


static float zpd_meanpool(const float *data, int lo, int hi)
{
    int n = 0;
    double sum = 0.0;
    for (int i = lo; i < hi; i++)
    {
        if (data[i] != 0.0f)
        {
            n++;
            sum += fabsf(data[i]);
        }
    }
    return n ? (float)(sum / n) : 0.0f;
}

/* ============================================================================
   Streaming data ingest — identical to audio_anomaly_det_f32.c
   ========================================================================== */
static uint32_t zpd_float_data_preprocess(zpd_hdr_t *self,
                                          const void* in_buf_ptr,
                                          int ch_frames, int chs)
{
    int i, j;
    uint32_t buf_used = self->buf_used;
    switch (self->bw) {
        case 1:{
            int8_t max_samp = 0;
            for (i = 0; i < ch_frames; ++i)
            {
                const int8_t* cur = ((int8_t*)in_buf_ptr) + chs * i;
                for (j = 0; j < chs; ++j)
                {
                    max_samp = max_samp > cur[j] ? max_samp : cur[j];
                    self->src_buf[j][buf_used + i] = cur[j] / 128.0f;
                    if (self->src_buf[j][buf_used + i] > self->max_amp){
                        self->max_amp = self->src_buf[j][buf_used + i];
                    }
                }
            }
            ALOGD("[DB] zpd_float_data_preprocess max_amp       %f      %d", self->max_amp, max_samp);
        }   break;
        case 2:{
            int16_t max_samp = 0;
            for (i = 0; i < ch_frames; ++i)
            {
                const int16_t* cur = ((int16_t*)in_buf_ptr) + chs * i;
                for (j = 0; j < chs; ++j)
                {
                    max_samp = max_samp > cur[j] ? max_samp : cur[j];
                    self->src_buf[j][buf_used + i] = cur[j] / 32767.0f;
                    if (self->src_buf[j][buf_used + i] > self->max_amp){
                        self->max_amp = self->src_buf[j][buf_used + i];
                    }
                }
            }
            ALOGD("[DB] zpd_float_data_preprocess max_amp       %f      %d", self->max_amp, max_samp);
        }   break;
        case 4:{
            int32_t max_data = 0;
            for (i = 0; i < ch_frames; ++i)
            {
                const int32_t *cur = ((int32_t*)in_buf_ptr) + chs * i;
                for (j = 0; j < chs; ++j)
                {
                    max_data = max_data > cur[j] ? max_data: cur[j];
                    self->src_buf[j][buf_used + i] = cur[j] / 2147483647.0f;

                    if (self->src_buf[j][buf_used + i] > self->max_amp)
                        self->max_amp = self->src_buf[j][buf_used + i];
                }
            }
            ALOGD("[DB] zpd_float_data_preprocess max_amp   %f / %d,     %d", self->max_amp, ch_frames, max_data);
        }   break;
        case 3:{
            for (i = 0; i < ch_frames; ++i)
            {
                int32_t input_data = 0;
                const int8_t *cur = ((int8_t*)in_buf_ptr) + chs * i;
                for (j = 0; j < chs; ++j)
                {
                    input_data = *(int8_t *)(cur + 3 * j) << 24;
                    input_data += *(int8_t *)(cur + 3 * j + 1) << 16;
                    input_data += *(int8_t *)(cur + 3 * j + 2) << 8;

                    self->src_buf[j][buf_used + i] = input_data / 2147483647.0;
                    if (self->src_buf[j][buf_used + i] > self->max_amp)
                        self->max_amp = self->src_buf[j][buf_used + i];
                }
            }
            ALOGD("[DB] zpd_float_data_preprocess max_amp   %f", self->max_amp);
        }   break;
    }

    self->buf_used += ch_frames;
    return ch_frames;
}

/* ============================================================================
   Core detection — direct port of algo.py detect_zero_padding_signal()

   Anomaly taxonomy (algo.py labels → result codes):
     M1  = +1  mute-on   (signal → zeros)
     M2  = +2  mute-off  (zeros → signal)
     L1  = +3  long zero onset  (confirmed by meanpool)
     L2  = +4  long zero offset (confirmed by meanpool)
     P1  = +5  pop / click  (sigma outlier in y / dy / ddy)
     Cut = -1  cutoff  (repeated identical values)
   ========================================================================== */

static int32_t zpd_detect(zpd_hdr_t *self,
                          const float *audio,
                          const float *audio_dy,
                          const float *audio_ddy,
                          int len)
{
    /* ----              稳态 限制             ---- */
    int32_t found = 0;
    int windows = (int)self->window_ms;
    if (self->max_amp < 1e-3) return  found;

    /* ---- thresholds (identical to algo.py) ---- */
    float maxx   = self->max_amp;
    float minmin = fminf(maxx / 1000.0f, 4e-5f);   /* ~-60 dBFS */
    float maxmax = fmaxf(maxx / 100.0f,  4e-5f);   /* ~-40 dBFS */
    float pop_th = 3e-3f;                          /* ~-50 dBFS */

    /* ---- cutoff detection state ---- */
    int   cutoff_start = 0;
    int   cutoff_len   = 0;
    float cutoff_val   = 100.0f;
    float cutoff_prev  = 0.0f;

    ALOGD("zpd_detect at a new channel:  max_amp %f, minmin %f, maxmax %f, pop_th %f", maxx, minmin, maxmax, pop_th);

    for (int idx = 0; idx < len; idx++)
    {
        /* ============================================================
           1.  Cutoff detection (algo.py CutOFF)
           Repeated identical amplitude values → likely a digital
           artifact or channel stuck at a constant level.
           ============================================================ */
        if ((ZPD_STAGE_SET & 0x001) != 0)
        {
            float point = audio[idx];
            int is_same = (fabsf(point - cutoff_val) < 1e-10f);
            int is_amp  = (fabsf(point) > maxx / 10.0f);
            int is_jump = (fabsf(point - cutoff_prev) > pop_th);

            if (is_same && is_amp && is_jump)
            {
                cutoff_len++;
            }
            else
            {
                if (cutoff_len > 4)
                {
                    found += (1);  /* CutOFF */
                    ALOGD("\t[CutOFF] %.5f ~ %.5f  len=%d  val=%.6f\n",
                           (double)cutoff_start / self->sr,
                           (double)idx / self->sr,
                           cutoff_len, cutoff_val);
                }
                cutoff_prev = cutoff_val;
                cutoff_val  = point;
                cutoff_start = idx;
                cutoff_len  = 0;
            }
        }

        /* skip boundary samples (need idx-2 .. idx+2) */
        if (idx < 2 || idx > len - 3)   continue;

        /* ============================================================
           2.  Mute-zero detection  (algo.py M1 / M2 / L1 / L2)
           ============================================================ */
        /* 5-sample absolute window: [idx-2, idx-1, idx, idx+1, idx+2] */
        float a0, a1, a2 = fabsf(audio[idx]), a3, a4, wmax = a2;

#ifdef __ARM_NEON
        float32x4_t
        arr_4 = vabsq_f32( vld1q_f32(audio + idx - 2) );
        wmax = fmax(wmax, vmaxvq_f32( arr_4 ));
        a0 = arr_4[0], a1 = arr_4[1],   a3 = arr_4[2],a4 = arr_4[3];
        if (wmax < pop_th)              continue;
#else
        float a0 = fabsf(audio[idx - 2]);
        float a1 = fabsf(audio[idx - 1]);
        float a2 = fabsf(audio[idx]);
        float a3 = fabsf(audio[idx + 1]);
        float a4 = fabsf(audio[idx + 2]);

        wmax = a2;
        if (a1 > wmax) wmax = a1;
        if (a2 > wmax) wmax = a2;
        if (a3 > wmax) wmax = a3;
        if (a4 > wmax) wmax = a4;
        if (wmax < pop_th)              continue;
#endif
        /* centre sample below -60 dBFS → potential zero crossing */
        if (a2 <= minmin) {
            if ((ZPD_STAGE_SET & 0x010) == 0)   continue;

            /* M1: previous sample loud, next two silent (signal→zero) */
            if (a1 > maxmax &&  a3 <= minmin && a4 <= minmin) {
                ALOGD("\tChecking audiodata: [%f  %f  %f  %f  %f ]", a0, a1,a2,a3,a4);
                ALOGD("\t\t[M1] mute-on  at %.5f  jump=%.1f dBFS,  Found %d\n",
                      (double) idx / self->sr,
                      20.0 * log10(a1 > 1e-30f ? a1 : 1e-30f), ++found);
            }
            /* M2: first two silent, next sample loud (zero→signal) */
            else if (a0 <= minmin && a1 < minmin && a3 > maxmax) {
                ALOGD("\tChecking audiodata: [%f  %f  %f  %f  %f ]", a0, a1,a2,a3,a4);
                ALOGD("\t\t[M2] mute-off at %.5f  jump=%.1f dBFS,  Found %d\n",
                      (double) idx / self->sr,
                      20.0 * log10(a3 > 1e-30f ? a3 : 1e-30f), ++found);
            } else {
                continue;
            }

            /* L1 / L2: confirm with meanpool over ±window */
            if (idx >= windows && idx < len - windows) {
                float lm = zpd_meanpool(audio, idx - windows, idx);
                float rm = zpd_meanpool(audio, idx, idx + windows);

                if (lm > maxmax && rm < minmin) {
                    found += 1;  /* L1: long-time zero onset */
                    ALOGD("\t[L1] long-zero in  at %.5f\n",
                          (double) idx / self->sr);
                } else if (lm < minmin && rm > maxmax) {
                    found += 1;  /* L2: long-time zero offset */
                    ALOGD("\t[L2] long-zero out at %.5f\n",
                          (double) idx / self->sr);
                }
            }
        }

        /* ============================================================
           3.  Pop / click detection  (algo.py P1)
           Sigma outlier check on y, dy, ddy within ±window.
           Requires at least 2 of 3 sigma tests to pass.
           ============================================================ */

        else {
            if ((ZPD_STAGE_SET & 0x100) == 0) continue;

            if (idx < windows || idx >= len - windows)  continue;

            /* dy must exceed maxmax at current or previous index */
            if (fabsf(audio_dy[idx]) < maxmax || fabsf(audio_dy[idx - 1]) < maxmax) continue;

            int n = 2 * windows;
            float mean, meandy, meanddy;
            double std, stddy, stdddy;
            int sigma3Iy = 0, sigma3Idy = 0, sigma3Iddy = 0;

            /* ---- y sigma ---- */
            {
#ifdef __ARM_NEON
                float sy = 0.0, syy = 0.0, smax = fabsf(audio[idx]);

                const float* _a = audio + idx - windows;
                float32x4_t ret = neon_get_mean_std_impl(_a, n);
                if (ret[0])              continue;

                smax = ret[1], sy = ret[2], syy = ret[3];
                if (smax < maxmax)   continue;

                mean = (sy / (float)n);
                std = sqrt ( (syy / (float)n) - (double) mean * mean );
                if (audio[idx] > mean + 5 * std || audio[idx] < mean - 5 * std)     sigma3Iy = 1;
#else
                double sy = 0.0, syy = 0.0, smax = fabsf(audio[idx]);
                for (int k = idx - windows; k < idx + windows; k++)
                {
                    sy  += audio[k];
                    syy += (double) audio[k] * audio[k];
                    max = smax > fabsf(audio[k]) ? smax : fabsf(audio[k]);
                }
                if (smax < maxmax)   continue;
#endif
                mean = (float)(sy / n);
                double var  = (double)(syy / n - (double) mean * mean);
                std  = sqrt(var > 0 ? var : 0);
                if (audio[idx] > mean + 5 * std || audio[idx] < mean - 5 * std)     sigma3Iy = 1;
            }

            /* ---- dy sigma ---- */
            {
                double sy = 0.0, syy = 0.0;
#ifdef __ARM_NEON
                const float* _a = audio_dy + idx - windows;
                float32x4_t ret = neon_get_mean_std_impl(_a, n);
                if (ret[0])         continue;

                sy = ret[2], syy = ret[3];
#else
                for (int k = idx - windows; k < idx + windows; k++)
                {
                    sy  += audio_dy[k];
                    syy += (double) audio_dy[k] * audio_dy[k];
                }
#endif
                meandy = (float)(sy / n);
                double var  = (double)(syy / n - (double) meandy * meandy);
                stddy  = sqrt(var > 0 ? var : 0);
                if (audio_dy[idx] > meandy + 5 * stddy || audio_dy[idx] < meandy - 5 * stddy)   sigma3Idy = 1;
            }
            /* stationary-signal gate: skip if dy mean ≈ y mean */
            /*  # 稳态，变化不大， dy 都比较小  参数约大-越稳定  */
            if ( !sigma3Idy || fabsf(meandy) > fabsf(mean) / 10.0f )   continue;

//            ALOGD("\tChecking audiodata: [%f  %f  %f  %f  %f ]", a0, a1,a2,a3,a4);

            if (sigma3Idy) ALOGD("\tChecking POP3: piece_y %.5fs,  %f  %lf土%lf          %f",  idx * 1.0 /self->sr, audio[idx], mean, std, (audio[idx]-mean)/std );

            if (sigma3Idy) ALOGD("\t\tChecking POP3: audio_dy %.5fs,  %f  %lf土%lf       %f",  idx* 1.0 /self->sr, audio_dy[idx], meandy, stddy, (audio_dy[idx]-meandy)/stddy );

            /* ---- ddy sigma ---- */
            {
                double sy = 0.0, syy = 0.0;
#ifdef __ARM_NEON
                const float* _a = audio_ddy + idx - windows;

                float32x4_t ret = neon_get_mean_std_impl(_a, n);
                if (ret[0])         continue;

                sy = ret[2], syy = ret[3];
#else
                for (int k = idx - windows; k < idx + windows; k++)
                {
                    sy  += audio_ddy[k];
                    syy += (double)audio_ddy[k] * audio_ddy[k];
                }
#endif
                meanddy = (float)(sy / n);
                double var  = (double)(syy / n - (double)meanddy * meanddy);
                stdddy  = sqrt(var > 0 ? var : 0);
                if (audio_ddy[idx] > meanddy + 5 * stdddy || audio_ddy[idx] < meanddy - 5 * stdddy)
                    sigma3Iddy = 1;
            }
            if (sigma3Iddy) ALOGD("\t\t\tChecking POP3: audio_ddy %.5fs,  %f  %lf土%lf       %f",  idx * 1.0 /self->sr, audio_ddy[idx], meanddy, stdddy, (audio_ddy[idx] - meanddy) / stdddy );

            if (sigma3Iy + sigma3Idy + sigma3Iddy >= 2)
            {
                found += 1;  /* P1: pop / click */
                ALOGD("\t\t\t[P1] pop at %.5fs  sigma_y=%d sigma_dy=%d sigma_ddy=%d\n", idx * 1.0 / self->sr, sigma3Iy, sigma3Idy, sigma3Iddy);
            }
        }
    }

    /* handle trailing cutoff run */
    if ((ZPD_STAGE_SET & 0x001) != 0 && cutoff_len > 2)
    {
        found += (1);
        ALOGD("\t[CutOFF] %.5f ~ %.5f  len=%d  val=%.6f\n",
               (double)cutoff_start / self->sr,
               (double)len / self->sr,
               cutoff_len, cutoff_val);
    }

    if ( found ){
        static int i = 0;
        static char path[128];
        snprintf(path, 127, "/storage/emulated/0/Android/data/com.mi.kws_system/cache/audio_zero_pad_detect_plugin.fp32.%.5fth.%.5fnd.pcm", found * 1e-5, 1e-5 * ++i);
        FILE* fp = fopen(path, "wb");
        fwrite(audio, len, 4, fp);
        fclose(fp);
        ALOGD("audio_zero_pad_detect_plugin Dump to file:  %s", path);
    }
    return found;
}

/* ============================================================================
   Plugin entry point — called once per streaming buffer-full cycle
   ========================================================================== */
int32_t audio_zero_pad_detect_plugin_process(void *hdr, const void *buff,
                                             uint32_t ch_frames, uint32_t chs)
{
    int32_t result = 0;
    zpd_hdr_t *self = (zpd_hdr_t *)hdr;
    if (!(self->status & 0x1))
        return -1;

    if (ch_frames >= self->max_size) ch_frames = self->max_size;

    /* 1. accumulate samples */
    zpd_float_data_preprocess(self, buff, ch_frames, chs);

    /* 2. process when buffer is full */
    if (self->buf_used >= self->window_ms)
    {
        /* early exit if signal is essentially silent */
        if (self->max_amp < 4e-4f)
        {
            self->buf_used = 0;
            return 0;
        }

        for (int ch = 0; ch < (int)self->ch; ch++)
        {
            const
            float *x = self->src_buf[ch];
            float *dy  = self->dy_buf[ch];
            float *ddy = self->ddy_buf[ch];
            int N = (int) self->buf_used;

            /* 1st derivative:  dy[i] = x[i] - x[i-1] */
            dy[0] = 0.0f;
//            NEON_SUB_UNROLL_FP32(x, x-1, dy, N, 4);
            for (int i = 1; i < N; i++) dy[i] = (x[i] - x[i - 1]);

            /* 2nd derivative:  ddy[i] = x[i+1] - 2*x[i] + x[i-1] */
            ddy[0] = ddy[N - 1] = 0.0f;
            for (int i = 1; i < N - 1; i++) ddy[i] = (x[i + 1] - 2.0f * x[i] + x[i - 1]);

            /* run the full detector */
            result += zpd_detect(self, x, dy, ddy, N);
        }
        self->buf_used = 0;
    }
    return result;
}

/* ============================================================================
   Lifecycle
   ========================================================================== */
void audio_zero_pad_detect_plugin_reset(void *hdr)
{
    if (hdr != NULL)
    {
        zpd_hdr_t *self = (zpd_hdr_t *)hdr;
        self->buf_used = 0;
        self->max_amp  = 0.0f;
    }
}

void audio_zero_pad_detect_plugin_end(void *hdr)
{
    if (hdr != NULL)
    {
        zpd_hdr_t *self = (zpd_hdr_t *)hdr;
        for (int ch = 0; ch < (int)self->ch; ch++)
        {
            if (self->src_buf[ch])  free(self->src_buf[ch]);
            if (self->dy_buf[ch])   free(self->dy_buf[ch]);
            if (self->ddy_buf[ch])  free(self->ddy_buf[ch]);
        }
        free(self);
    }
    ALOGD("audio_zero_pad_detect_plugin_end %p\n", hdr);
}

void *audio_zero_pad_detect_plugin_init(uint32_t sr, uint32_t chs, uint32_t bw)
{
    zpd_hdr_t *hdr = (zpd_hdr_t *)calloc(1, sizeof(zpd_hdr_t));
    if (hdr == NULL)
    {
        ALOGD("audio_zero_pad_detect_plugin_init malloc failed %p\n", hdr);
        return NULL;
    }
    hdr->sr       = sr;
    hdr->ch       = chs;
    hdr->bw       = bw;
    hdr->buf_used = 0;
    hdr->max_amp  = 0.0f;
    /* 1-second circular buffer — matches algo.py behaviour */
    hdr->max_size = sr * 3;
    /* analysis window = 2 ms — matches algo.py windows_size = 1*sr//1000 */
    hdr->window_ms = sr * 1 / 1000;

    for (int ch = 0; ch < (int)chs; ch++)
    {
        hdr->src_buf[ch] = (float *)calloc(hdr->max_size, sizeof(float));
        hdr->dy_buf[ch]  = (float *)calloc(hdr->max_size, sizeof(float));
        hdr->ddy_buf[ch] = (float *)calloc(hdr->max_size, sizeof(float));
        if (!hdr->src_buf[ch] || !hdr->dy_buf[ch] || !hdr->ddy_buf[ch])
        {
            ALOGD("[ZPD] audio_zero_pad_detect_plugin_init malloc failed \n", 0);
            audio_zero_pad_detect_plugin_end((void *)hdr);
            return NULL;
        }
    }
    hdr->status = 0x1;
    ALOGD("audio_zero_pad_detect_plugin_init %p  sr=%u ch=%u bw=%u\n", hdr, sr, chs, bw);
    return hdr;
}


int audio_zero_pad_detect_plugin_demo(const char* wav_path)
{
    int ret = -1;

    wave_file_t audio;

    wave_file_read(&audio, wav_path);
    
    wave_header_dump(&audio.hdr);

    float* buffers = audio.pcm;

    void* hdr = audio_zero_pad_detect_plugin_init(audio.hdr.sampleRate, audio.hdr.numChannels, audio.hdr.bitsPerSample/8);

    int all_samples = audio.hdr.dataSize / audio.hdr.blockAlign;

    if (all_samples > audio.hdr.sampleRate * 3)
        for (int pt=0; pt < all_samples; pt += audio.hdr.sampleRate * 3)
            ret = audio_zero_pad_detect_plugin_process(hdr,
                        (char*) audio.pcm + pt*audio.hdr.blockAlign, audio.hdr.sampleRate * 3, audio.hdr.numChannels);
    else
        ret = audio_zero_pad_detect_plugin_process(hdr, audio.pcm, all_samples, audio.hdr.numChannels);

    audio_zero_pad_detect_plugin_end(hdr);

    wave_file_free(&audio);
    return ret;
}
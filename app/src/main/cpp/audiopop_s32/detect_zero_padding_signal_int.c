//
// Created by mi on 2025/8/29.
// Ported from algo.py detect_zero_padding_signal()
//

/*==============================================================================
  Copyright (c) 2025 XiaoMi Technologies, Inc.
  All rights reserved. XiaoMi Proprietary and Confidential.
==============================================================================*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#define ZPD_PROF 1
#if ZPD_PROF
#define PROF_DECL        struct timespec _ts0, _ts1
#define PROF_START(t)    clock_gettime(CLOCK_MONOTONIC, &(t))
#define PROF_US(t0, t1)  (((t1).tv_sec - (t0).tv_sec) * 1000000LL + ((t1).tv_nsec - (t0).tv_nsec) / 1000LL)
#else
#define PROF_DECL        do{}while(0)
#define PROF_START(t)    do{}while(0)
#define PROF_US(t0, t1)  0LL
#endif

#include "wave.h"
#include "arm_neon_acc.h"
#include "detect_zero_padding_signal.h"

#define S16_MAX (32767.0)
#define S32_MAX (2147483647.0)
#define zpd_int_STAGE_SET (0x111)  /* bit0=cutoff, bit4=mute, bit8=pop */

/* ============================================================================
   Internal state — mirrors audio_det_hdr_t but adds dy/ddy buffers
   for the sigma-based POP detection from algo.py
   ========================================================================== */
typedef struct zpd_int_hdr
{
    uint32_t bw;           /* bytes per sample (2/3/4)             */
    uint32_t ch;           /* channel count                        */
    uint32_t sr;           /* sample rate                          */
    uint32_t status;       /* bit0: active                         */
    uint32_t window_ms;    /* analysis window in samples           */
    uint32_t max_size;     /* max buffer capacity (samples / ch)   */
    uint32_t buf_used;     /* samples currently buffered           */
    int32_t    max_amp;      /* peak absolute amplitude so far       */

    int32_t   *src_buf[6];   /* per-channel original audio           */
    int32_t   *dy_buf[6];    /* per-channel 1st derivative           */
    int32_t   *ddy_buf[6];   /* per-channel 2nd derivative           */
} zpd_int_hdr_t;

/* ============================================================================
   Helpers
   ========================================================================== */
static int32_t zpd_int_meanpool(const int32_t *data, int lo, int hi)
{
    int n = 0, sum = 0;
    for (int i = lo; i < hi; i++)
    {
        if (data[i])
        {
            n++;
            sum += abs(data[i]);
        }
    }
    return n ? (sum / n) : 0;
}

/* ============================================================================
   Streaming data ingest — identical to audio_anomaly_det_f32.c
   ========================================================================== */
static uint32_t zpd_int_data_preprocess(zpd_int_hdr_t *self,
                                          const void* in_buf_ptr,
                                          int ch_frames, int chs)
{
    int i, j;
    uint32_t buf_used = self->buf_used;
    switch (self->bw) {
        case 1:{
            int32_t temp;
            for (i = 0; i < ch_frames; ++i)
            {
                const int8_t* cur = ((int8_t*)in_buf_ptr) + chs * i;
                for (j = 0; j < chs; ++j)
                {
                    temp = (cur[j] << 24);
                    self->src_buf[j][buf_used + i] = temp;
                    if (temp > self->max_amp){
                        self->max_amp = temp;
                    }
                }
            }
            ALOGD("[DB] zpd_int_data_preprocess max_amp   %f = %d", self->max_amp/S32_MAX, self->max_amp);
        }   break;
        case 2:{
            int32_t  temp;
            for (i = 0; i < ch_frames; ++i)
            {
                const int16_t* cur = ((int16_t *)in_buf_ptr) + chs * i;
                for (j = 0; j < chs; ++j)
                {
                    temp = cur[j] << 16;
                    self->src_buf[j][buf_used + i] = temp;
                    if (temp > self->max_amp){
                        self->max_amp = temp;
                    }
                }
            }
            ALOGD("[DB] zpd_int_data_preprocess max_amp   %f = %d", self->max_amp/S32_MAX, self->max_amp);
        }   break;
        case 4:{
            int32_t temp;
            for (i = 0; i < ch_frames; ++i)
            {
                const int32_t *cur = ((int32_t*)in_buf_ptr) + chs * i;
                for (j = 0; j < chs; ++j)
                {
                    temp = cur[j];
                    self->src_buf[j][buf_used + i] = temp;
                    if ( temp > self->max_amp)
                        self->max_amp = temp;
                }
            }
            ALOGD("[DB] zpd_int_data_preprocess max_amp   %f = %d", self->max_amp/S32_MAX, self->max_amp);
        }   break;
        case 3:{
            int32_t temp = 0;
            for (i = 0; i < ch_frames; ++i)
            {
                const int8_t *cur = ((int8_t*)in_buf_ptr) + chs * i * 3;
                for (j = 0; j < chs; ++j)
                {
                    temp = *(int16_t *)(cur + 3 * j) << 16;
//                    input_data += *(int8_t *)(cur + 3 * j + 1) << 16;
//                    input_data += *(int8_t *)(cur + 3 * j + 2) << 8;
                    self->src_buf[j][buf_used + i] = temp;
                    if (temp> self->max_amp)
                        self->max_amp = temp;
                }
            }
            ALOGD("[DB] zpd_int_data_preprocess max_amp   %f = %d", self->max_amp/S32_MAX, self->max_amp);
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
#define min(a,b) (a < b? (a):(b))
#define max(a,b) (a > b? (a):(b))

static int32_t zpd_int_detect(zpd_int_hdr_t *self,
                          const int32_t *audio,
                          const int32_t *audio_dy,
                          const int32_t *audio_ddy,
                          int len)
{
    /* ----              稳态 限制             ---- */
    int32_t found = 0;
    int windows = (int)self->window_ms;
    if (self->max_amp < 1e-3) return  found;
    PROF_DECL;
    int64_t prof_y_ns = 0, prof_dy_ns = 0, prof_ddy_ns = 0;
    int prof_y_cnt = 0, prof_dy_cnt = 0, prof_ddy_cnt = 0;
    struct timespec prof_fn0, prof_fn1;
    clock_gettime(CLOCK_MONOTONIC, &prof_fn0);

    /* ---- thresholds (identical to algo.py) ---- */
    int32_t maxx   = self->max_amp;
    int32_t minmin = min(maxx / 1000, 0x00020000);   /* ~-60 dBFS */
    int32_t maxmax = max(maxx / 100,  0x00020000);   /* ~-40 dBFS */
    int32_t pop_th = 0x620000;                       /* ~-50 dBFS */

    ALOGD("zpd_int_detect at a new channel:  max_amp %f, minmin %x, maxmax %x, pop_th %x, windowsz %d", maxx/S32_MAX, minmin, maxmax, pop_th, windows);

    for (int idx = 0; idx < len; idx++)
    {
        /* ============================================================
           1.  Cutoff detection (algo.py CutOFF)
           Repeated identical amplitude values → likely a digital
           artifact or channel stuck at a constant level.
           ============================================================ */
        /* skip boundary samples (need idx-2 .. idx+2) */
        if (idx < 2 || idx > len - 3)   continue;

        /* ============================================================
           2.  Mute-zero detection  (algo.py M1 / M2 / L1 / L2)
           ============================================================ */
        /* 5-sample absolute window: [idx-2, idx-1, idx, idx+1, idx+2] */
        int32_t a0 = abs(audio[idx - 2]);
        int32_t a1 = abs(audio[idx - 1]);
        int32_t a2 = abs(audio[idx]);
        int32_t a3 = abs(audio[idx + 1]);
        int32_t a4 = abs(audio[idx + 2]);

        /* entire 5-sample window must be above pop_aware */
        int32_t wmax = a0;
        if (a1 > wmax) wmax = a1;
        if (a2 > wmax) wmax = a2;
        if (a3 > wmax) wmax = a3;
        if (a4 > wmax) wmax = a4;
        if (wmax < pop_th)              continue;

        /* centre sample below -60 dBFS → potential zero crossing */
        if (a2 <= minmin) {
            if ((zpd_int_STAGE_SET & 0x010) == 0)   continue;

            /* M1: previous sample loud, next two silent (signal→zero) */
            if (a1 > maxmax &&  a3 <= minmin && a4 <= minmin) {
                ALOGD("\tChecking audiodata: [%d  %d  %d  %d  %d ]", a0, a1,a2,a3,a4);
                ALOGD("\t\t[M1] mute-on  at %.5f  jump=%.1f dBFS,  Found %d\n",
                      (double) idx / self->sr, 20.0 * log10(a1 / S32_MAX ), ++found);
            }
            /* M2: first two silent, next sample loud (zero→signal) */
            else if (a0 <= minmin && a1 < minmin && a3 > maxmax) {
                ALOGD("\tChecking audiodata: [%d  %d  %d  %d  %d ]", a0,a1,a2,a3,a4);
                ALOGD("\t\t[M2] mute-off at %.5f  jump=%.1f dBFS,  Found %d\n",
                      (double) idx / self->sr, 20.0 * log10(a3 / S32_MAX), ++found);
            } else {
                continue;
            }

            /* L1 / L2: confirm with meanpool over ±window */
            if (idx >= windows && idx < len - windows) {
                int32_t lm = zpd_int_meanpool(audio, idx - windows, idx);
                int32_t rm = zpd_int_meanpool(audio, idx, idx + windows);

                if (lm > maxmax && rm < minmin) {
                    found += 1;  /* L1: long-time zero onset */
                    ALOGD("\t[L1] long-zero in  at %.5f\n", (double ) idx / self->sr);
                } else if (lm < minmin && rm > maxmax) {
                    found += 1;  /* L2: long-time zero offset */
                    ALOGD("\t[L2] long-zero out at %.5f\n", (double ) idx / self->sr);
                }
            }
        }

        /* ============================================================
           3.  Pop / click detection  (algo.py P1)
           Sigma outlier check on y, dy, ddy within ±window.
           Requires at least 2 of 3 sigma tests to pass.
           ============================================================ */
        else {
            if ((zpd_int_STAGE_SET & 0x100) == 0) continue;

            if (idx < windows || idx >= len - windows)  continue;

            /* dy must exceed maxmax at current or previous index */
            if (abs(audio_dy[idx]) < maxmax || abs(audio_dy[idx - 1]) < maxmax) continue;

            int n = 2 * windows;
            int32_t mean, meandy, meanddy;
            int32_t std, stddy, stdddy;
            int32_t sigma3Iy = 0, sigma3Idy = 0, sigma3Iddy = 0;

            /* ---- y sigma ---- */
            {
                int k = 0;
                int smax = 0;
                int64_t sy = 0;
                int64_t syy = 0;

#ifdef __ARM_NEON
                const int32_t* _a = audio + idx - windows;
                int64x2_t v_sy0 = vdupq_n_s64(0);
                int64x2_t v_sy1 = vdupq_n_s64(0);
                uint32x4_t v_max = vdupq_n_u32(0);
                for (; k + 7 < n; k += 8) {
                    int32x4_t _a0 = vld1q_s32(_a + k);
                    int32x4_t _a1 = vld1q_s32(_a + k + 4);
                    v_sy0 = vaddw_s32(v_sy0, vget_low_s32(_a0));
                    v_sy1 = vaddw_s32(v_sy1, vget_high_s32(_a0));
                    v_sy0 = vaddw_s32(v_sy0, vget_low_s32(_a1));
                    v_sy1 = vaddw_s32(v_sy1, vget_high_s32(_a1));
                    v_max = vmaxq_u32(v_max, vreinterpretq_u32_s32(vabsq_s32(_a0)));
                    v_max = vmaxq_u32(v_max, vreinterpretq_u32_s32(vabsq_s32(_a1)));
                }
                smax  = vmaxvq_u32(v_max);
                if (smax < maxmax)   continue;
                sy  += vaddvq_s64(vaddq_s64(v_sy0, v_sy1));

                mean = (int32_t)(sy / n);

                int64x2_t v_syy0 = vdupq_n_s64(0);
                int64x2_t v_syy1 = vdupq_n_s64(0);
                int32x4_t v_mean = vdupq_n_s32(mean);
                for (k = 0; k + 7 < n; k += 8) {
                    int32x4_t _b0 = vsubq_s32(vld1q_s32(_a + k),     v_mean);
                    int32x4_t _b1 = vsubq_s32(vld1q_s32(_a + k + 4), v_mean);
                    v_syy0 = vaddw_s32(v_syy0, vget_low_s32(vabsq_s32(_b0)));
                    v_syy1 = vaddw_s32(v_syy1, vget_high_s32(vabsq_s32(_b0)));
                    v_syy0 = vaddw_s32(v_syy0, vget_low_s32(vabsq_s32(_b1)));
                    v_syy1 = vaddw_s32(v_syy1, vget_high_s32(vabsq_s32(_b1)));
                }
                syy  += vaddvq_s64(vaddq_s64(v_syy0, v_syy1));
                std = (int32_t)(syy / n);
#else
                syy = sy = smax = 0;
                for (int k = idx - windows; k < idx + windows; k++)
                {
                    sy  += audio[k];
                    syy += abs(audio[k] - mean);
                    if (abs(audio[k]) > smax) smax = abs(audio[k]);
                }
                mean = sy / n;
                std = syy / n;
#endif
                if (audio[idx] > mean + 5 * std || audio[idx] < mean - 5 * std)     sigma3Iy = 1;
//                ALOGD("\t[NO_ARM_NEON] piece_y %.5fs,  %d   %f,%f土%f,   %lf & %lf",
//                      idx * 1.0 /self->sr, audio[idx], smax / S32_MAX, mean / S32_MAX, std / S32_MAX, sy / S32_MAX, syy / S32_MAX);
            }

            /* ---- dy sigma ---- */
            {
                int64_t sy = 0, syy = 0, var;
                for (int k = idx - windows; k < idx + windows; k++)
                {
                    sy  += audio_dy[k];
                }
                meandy = (int32_t)(sy / n);
                for (int k = idx - windows; k < idx + windows; k++)
                {
                    syy += (audio_dy[k] - meandy) * (audio_dy[k] - meandy);
                }
                stddy  = sqrt( syy * 1.0 );
                if (audio_dy[idx] > meandy + 5 * stddy || audio_dy[idx] < meandy - 5 * stddy)   sigma3Idy = 1;
            }

            /* stationary-signal gate: skip if dy mean ≈ y mean */
            /*  # 稳态，变化不大， dy 都比较小  参数约大-越稳定  */
            if ( !sigma3Idy || abs(meandy) > abs(mean) / 10.0f )   continue;

            if (sigma3Idy) ALOGD("\tChecking audiodata: [%d  %d  %d  %d  %d ]", a0, a1, a2, a3, a4);

            if (sigma3Idy) ALOGD("\tChecking POP3: piece_y %.5fs,  %f  %f土%f   %d",  idx * 1.0 /self->sr, audio[idx] / S32_MAX, mean / S32_MAX, std / S32_MAX, sigma3Iy );

            if (sigma3Idy) ALOGD("\t\tChecking POP3: audio_dy %.5fs,  %f  %f土%f  %d",  idx* 1.0 /self->sr, audio_dy[idx] / S32_MAX, meandy / S32_MAX, stddy / S32_MAX, sigma3Idy );

            /* ---- ddy sigma ---- */
            {
                int64_t sy = 0, syy = 0;
                for (int k = idx - windows; k < idx + windows; k++)
                {
                    sy  += audio_ddy[k];
                    int64_t b = (int64_t)audio_ddy[k];
                    syy += b * b;
                }
                meanddy = (int32_t)(sy / n);
                int64_t var  = syy / n - (int64_t)meanddy * meanddy;
                stdddy  = sqrt(var > 0 ? (double)var : 0.0);
                if (audio_ddy[idx] > meanddy + 10 * stdddy || audio_ddy[idx] < meanddy - 10 * stdddy)
                    sigma3Iddy = 1;
            }
            if (sigma3Iddy) ALOGD("\t\t\tChecking POP3: audio_ddy %.5fs,  %d  %f土%f  %d",  idx * 1.0 /self->sr, audio_ddy[idx], meanddy / S32_MAX, stdddy / S32_MAX, sigma3Iddy );

            if (sigma3Idy && sigma3Iddy)
            {
                found += 1;  /* P1: pop / click */
                ALOGD("\t\t\t[P1] pop at %.5fs  sigma_y=%d sigma_dy=%d sigma_ddy=%d\n", idx * 1.0 / self->sr, sigma3Iy, sigma3Idy, sigma3Iddy);
            }
        }
    }
    if ( found ){
        static int i = 0;
        static char path[128];
        snprintf(path, 127, "/storage/emulated/0/Android/data/com.mi.kws_system/cache/audio_zero_pad_detect_plugin.int16.%.5fth.%.5fnd.pcm", found * 1e-5, 1e-5 * ++i);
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
    zpd_int_hdr_t *self = (zpd_int_hdr_t *)hdr;
    if (!(self->status & 0x1))      return -1;

    if (ch_frames >= self->max_size) ch_frames = self->max_size;

    /* 1. accumulate samples */
    zpd_int_data_preprocess(self, buff, ch_frames, chs);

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
            int32_t *x = self->src_buf[ch];
            int32_t *dy  = self->dy_buf[ch];
            int32_t *ddy = self->ddy_buf[ch];
            int N = (int) self->buf_used;

            dy[0] = ddy[0] = ddy[N - 1] = 0;
            /* 1st derivative:  dy[i] = x[i] - x[i-1] */
            for (int i = 1; i < N; i++) dy[i] = (x[i] - x[i - 1]);
            /* 2nd derivative:  ddy[i] = x[i+1] - 2*x[i] + x[i-1] */
            for (int i = 1; i < N - 1; i++) ddy[i] = (x[i + 1] - 2 * x[i] + x[i - 1]);

            /* run the full detector */
            result += zpd_int_detect(self, x, dy, ddy, N);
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
        zpd_int_hdr_t *self = (zpd_int_hdr_t *)hdr;
        self->buf_used = 0;
        self->max_amp  = 0.0f;
    }
}

void audio_zero_pad_detect_plugin_end(void *hdr)
{
    if (hdr != NULL)
    {
        zpd_int_hdr_t *self = (zpd_int_hdr_t *)hdr;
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
    zpd_int_hdr_t *hdr = (zpd_int_hdr_t *)calloc(1, sizeof(zpd_int_hdr_t));
    if (hdr == NULL)
    {
        ALOGD("audio_zero_pad_detect_plugin_init malloc failed %p\n", hdr);
        return NULL;
    }
    hdr->sr       = sr;
    hdr->ch       = chs;
    hdr->bw       = bw;
    hdr->buf_used = 0;
    hdr->max_amp  = 0;
    /* 1-second circular buffer — matches algo.py behaviour */
    hdr->max_size = sr * 3;
    /* analysis window = 2 ms — matches algo.py windows_size = 1*sr//1000 */
    hdr->window_ms = sr * 1 / 1000;

    for (int ch = 0; ch < (int)chs; ch++)
    {
        hdr->src_buf[ch] = (int32_t *)calloc(hdr->max_size, sizeof(int32_t));
        hdr->dy_buf[ch]  = (int32_t *)calloc(hdr->max_size, sizeof(int32_t));
        hdr->ddy_buf[ch] = (int32_t *)calloc(hdr->max_size, sizeof(int32_t));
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

    int32_t* buffers = audio.pcm;

    void* hdr = audio_zero_pad_detect_plugin_init(audio.hdr.sampleRate, audio.hdr.numChannels, audio.hdr.bitsPerSample/8);

    uint32_t all_samples = audio.hdr.dataSize / audio.hdr.blockAlign;

    if (all_samples > audio.hdr.sampleRate * 3)
        for (uint32_t pt=0; pt < all_samples; pt += audio.hdr.sampleRate * 3)
            ret = audio_zero_pad_detect_plugin_process(hdr,
                        (char*) audio.pcm + pt*audio.hdr.blockAlign, audio.hdr.sampleRate * 3, audio.hdr.numChannels);
    else
        ret = audio_zero_pad_detect_plugin_process(hdr, audio.pcm, all_samples, audio.hdr.numChannels);

    audio_zero_pad_detect_plugin_end(hdr);

    wave_file_free(&audio);
    return ret;
}

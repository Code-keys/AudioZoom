//
// Created by mi on 2025/8/29.
//

#include "audio_anomaly_det.h"
#ifdef USING_FLOAT32

/*==============================================================================
  Copyright (c) 2025 XiaoMi Technologies, Inc.
  All rights reserved. XiaoMi Proprietary and Confidential.
==============================================================================*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio_anomaly_det.h"

#define AUDIO_DET_STAGE_SET (0x011)

#include "utils.h"

typedef struct audio_det_hdr
{
    uint32_t sr;
    uint32_t bw : 16;
    uint32_t ch : 16;
    uint32_t status;
    uint32_t window_ms;
    uint32_t max_size;
    uint32_t buf_used;

    float  max_amp;
    float  *src_buf[6];
    float  *ddy_buf[6];
} audio_det_hdr_t;

uint32_t float_data_preprocess(audio_det_hdr_t *self, const float *in_buf_ptr, int ch_frames, int chs)
{
    int i, j;
    uint32_t buf_used = self->buf_used;
    for (i = 0; i < ch_frames; ++i)
    {
        float *cur_input_ptr = (float *)in_buf_ptr + chs * i;
        for (j = 0; j < chs; ++j)
        {
            self->src_buf[j][ buf_used + i ] = cur_input_ptr[j];
            self->max_amp = MAX(self->max_amp, cur_input_ptr[j]);
        }
    }
    self->buf_used += ch_frames;
    return ch_frames;
}
uint32_t data_preprocess_fp32(audio_det_hdr_t *self, const float **in_buf_ptr, int in_ch_frames, int chs)
{
    uint32_t i, j;
    uint32_t buf_used = self->buf_used;
    uint32_t max_size = self->max_size;
    uint32_t num_samples = (buf_used + in_ch_frames) > max_size ? (max_size - buf_used) : in_ch_frames;
    /* copy input buffer */
    switch (self->bw)
    {
        case 2:
        {
            for (i = 0; i < chs; ++i)
            {
                int16_t *input_ptr = (int16_t *) in_buf_ptr + in_ch_frames * i;
                int32_t *pre_inner_buf = self->src_buf[i] + buf_used;
                for (j = 0; j < num_samples; ++j)
                {
                    pre_inner_buf[j] = (abs(*input_ptr++) << 16) / (float)(S32_SMP_MAX);
                    self->max_amp = MAX(self->max_amp, pre_inner_buf[j]);
                }
            }
            break;
        }
        case 4:
        {
            for (i = 0; i < chs; ++i)
            {
                int32_t *input_ptr = (int32_t *)in_buf_ptr + in_ch_frames * i;
                int32_t *pre_inner_buf = self->src_buf[i] + buf_used;
                // memcpy( self->pre_inner_buf[i], input_ptr, num_samples * sizeof(int32_t));
                for (j = 0; j < num_samples; ++j)
                {
                    pre_inner_buf[j] = abs(*input_ptr++) / (float)(S32_SMP_MAX);
                    self->max_amp = MAX(self->max_amp, pre_inner_buf[j]);
                }
            }
            break;
        }
        case 3:
        {
            for (i = 0; i < chs; ++i)
            {
                int32_t input_data = 0;
                int32_t diff = i * in_ch_frames * 3;

                int32_t *pre_inner_buf = self->src_buf[i] + buf_used;
                for (j = 0; j < num_samples; ++j)
                {
#ifndef BIG_ENDIAN
                    input_data = *(int8_t *)(in_buf_ptr + diff + 3 * j) << 24; // input[0]->buf_ptr[i].data_ptr
                    input_data += *(int8_t *)(in_buf_ptr + diff + 3 * j + 1) << 16;
                    input_data += *(int8_t *)(in_buf_ptr + diff + 3 * j + 2) << 8;
#else
                    input_data = *(int8_t *)(in_buf_ptr[i] + 3 * j) << 8;
                input_data += *(int8_t *)(in_buf_ptr[i] + 3 * j + 1) << 16;
                input_data += *(int8_t *)(in_buf_ptr[i] + 3 * j + 2) << 24;
#endif
                    pre_inner_buf[j] = abs(input_data) / (float)(S32_SMP_MAX);
                    self->max_amp = MAX(self->max_amp, pre_inner_buf[j]);
                }
            }
            break;
        }
        default:
            return 0;
    }
    return num_samples;
}
void preemphasis_x2(const float *ndata, int len, float *out_data)
{
    for (int id = len - 2; id > 0; id--)
        out_data[id] = (ndata[id + 1] + ndata[id - 1]) - 2 * ndata[id];
}
double calculate_meanpool(float *numbers, int low, int high)
{
    int pass = 0;
    double sum = 0.0;
    for (int i = low; i < high; i++)
    {
        if (numbers[i])
        {
            pass++;
            sum += fabs(numbers[i]);
        }
    }
    if (pass == 0)
        return 0;
    return sum / pass;
}
float calculate_maxpool(float *numbers, int low, int high)
{
    float max = 0.0;
    for (int i = low; i < high; i++)
    {
        max = max > fabs(numbers[i]) ? max : fabs(numbers[i]);
    }
    return max;
}
static uint32_t sigma_score_by_step(void *hdr, float ddy_buffer[], float y_buffer[], int len)
{
    uint32_t found = 0;
    uint32_t tf_pop_type;
    audio_det_hdr_t *self = (audio_det_hdr_t *)hdr;

    const uint32_t DY_DELTA_RATIO = 50.0;
    const uint32_t DDY_DELTA_RATIO = 200.0;

    const uint32_t window_ms = self->window_ms;
    const float max_amp = MAX(self->max_amp / DY_DELTA_RATIO, 4e-4);
    const float zero_amp = MIN(self->max_amp * 0000.0,      3.1e-5);
    const float max_dify = MAX(self->max_amp / 10, 2e-3);

    float conv3[ 5 ] = {fabs(y_buffer[0]), fabs(y_buffer[1]), fabs(y_buffer[2]), fabs(y_buffer[3]), fabs(y_buffer[4])};

    for (int i = 2; i < len - 2; i++)
    {
        conv3[ (i + 2) % 5] = fabs(y_buffer[i + 2]) ;
        /***** Wave Match Filter ******/
        if (conv3[i % 5] <= zero_amp)
        {
            if (conv3[ (i-1) % 5 ] > max_amp && conv3[ (i+1) % 5 ] <= zero_amp && conv3[ (i+2) % 5 ] <= zero_amp)
            {
                found++;
                ALOGD("stage.1 [TF-PRE-POP] [SMALL_ZEROS] in %p  %d  %.7f  max:%.7f~%.7f", hdr, i, 20 * log10(conv3[ (i-1) % 5 ]), conv3[ (i-1) % 5 ], max_amp);
            }
            else if (conv3[(i-2) % 5] <= zero_amp && conv3[(i-1) % 5] <= zero_amp && conv3[(i+1) % 5] > max_amp)
            {
                found++;
                ALOGD("stage.1 [TF-PRE-POP] [SMALL_ZEROS] out %p %d  %.7f  max:%.7f~%.7f", hdr, i, 20 * log10(conv3[ (i+1) % 5 ]), conv3[(i+1) % 5], max_amp);
            }
            else
                continue;
            /***** Mean Match Filter ******/
            if ((AUDIO_DET_STAGE_SET & 0x010) != 0 && len - window_ms > i && i > window_ms)
            {
                double yl_mean = calculate_meanpool(y_buffer, i - window_ms, i);
                double yr_mean = calculate_meanpool(y_buffer, i, i + window_ms);
                if ((yl_mean != 0.0 && yr_mean <= zero_amp) || (yl_mean <= zero_amp && yr_mean != 0.0))
                {
                    ALOGD("stage.2 [TF-PRE-POP] [LONG_ZEROS ] \tto %d  yl_mean %.7f yr_mean %.7f", i, yl_mean, yr_mean);
                }
            }
        }
        else if ((AUDIO_DET_STAGE_SET & 0x100) != 0)
        {
            /***** SIGMA Filter ******/
            if (ddy_buffer == NULL)     continue;
            if (fabs(ddy_buffer[i]) < max_dify) continue;
            if (len - window_ms > i && i > window_ms)
            {
                float conv3_ddy[3] = {fabs(ddy_buffer[i - 1]), fabs(ddy_buffer[i]), fabs(ddy_buffer[i + 1])};
                float max_ddy_l = calculate_maxpool(ddy_buffer, i - window_ms, i - 2);
                float max_ddy_r = calculate_maxpool(ddy_buffer, i + 2, i + window_ms);
                float max_ddy =  DDY_DELTA_RATIO * fmax(max_ddy_l, max_ddy_r);
                if (conv3_ddy[0] > max_ddy/2 && conv3_ddy[1] > max_ddy && conv3_ddy[2] > max_ddy/2)
                {
                    found++;
                    ALOGD("stage.3 [TF-PRE-POP] [ JUMP_POPS ] at  %d, ddy %.7f  >>  y %.7f | %.7f", i, conv3_ddy[1], max_dify, max_ddy);
                }
            }
        }
    }
    return found;
}
int32_t audio_optim_of_zeros_plugin_process(void *hdr, const void * buff, uint32_t ch_frames, uint32_t chs)
{
    int32_t result = 0;
    audio_det_hdr_t *self = (audio_det_hdr_t *)hdr;
    if (!(self->status & 0x1))          return -1;
    {
        float_data_preprocess(self, buff, ch_frames, chs);
    }
    if (self->buf_used >= self->max_size)
    {
        for (int i = 0; i < 1; i++)
        {
            if (self->max_amp < 4e-4)  continue;
            preemphasis_x2(self->src_buf[i], self->buf_used, self->ddy_buf[i]);
            result += sigma_score_by_step(self, self->ddy_buf[i], self->src_buf[i], self->buf_used);
            FILE *f = fopen("/storage/emulated/0/Android/data/com.mi.scene_selector/cache/audio_out/dual.pcm", "ab+");
            fwrite(self->src_buf[i], self->buf_used, 4, f);
            fclose(f);
        }
        self->buf_used = 0;
    }
    return result;
};

void audio_optim_of_zeros_plugin_reset(void *hdr)
{
    if (hdr != NULL){
        audio_det_hdr_t *self = (audio_det_hdr_t *)hdr;
        ;self->buf_used = 0;
    }
}

void audio_optim_of_zeros_plugin_end(void *hdr)
{
    if (hdr != NULL)
    {
        audio_det_hdr_t *self = (audio_det_hdr_t *)hdr;
        for (int ch = 0; ch < self->ch; ch++)
        {
            if (self->src_buf[ch])
                free(self->src_buf[ch]);
            if (self->ddy_buf[ch])
                free(self->ddy_buf[ch]);
        }
        free(self);
    }
    ALOGD("audio_optim_of_zeros_plugin_end %p\n", hdr);
};

void *audio_optim_of_zeros_plugin_init(uint32_t sr, uint32_t chs, uint32_t bw)
{
    audio_det_hdr_t *hdr = (audio_det_hdr_t *)malloc(sizeof(audio_det_hdr_t));
    if (hdr == NULL)
    {
        ALOGD("audio_optim_of_zeros_plugin_init malloc failed\n");
        return NULL;
    }
    hdr->sr = sr;
    hdr->ch = chs;
    hdr->bw = bw;
    hdr->buf_used = 0;
    hdr->max_size = sr * 1000 / 1000;
    hdr->window_ms = sr * 2 / 1000;
    for (int ch = 0; ch < chs; ch++)
    {
        hdr->src_buf[ch] = (float *)malloc(hdr->max_size * sizeof(float));
        hdr->ddy_buf[ch] = (float *)malloc(hdr->max_size * sizeof(float));
        if (hdr->src_buf[ch] == NULL || hdr->ddy_buf[ch] == NULL)
        {
            ALOGD("[TF-FUNC] audio_optim_of_zeros_plugin_init malloc failed\n");
            audio_optim_of_zeros_plugin_end((void *)hdr);
            return NULL;
        }
        memset(hdr->src_buf[ch], 0, hdr->max_size * sizeof(float));
        memset(hdr->ddy_buf[ch], 0, hdr->max_size * sizeof(float));
    }
    hdr->status = 0x1;
    ALOGD("audio_optim init with %p  %lu %lu %lu, ret: %lu", hdr, sr, chs, bw, hdr->status);
    return hdr;
};
// audio_optim_of_zeros_plugin_set_param();
// audio_optim_of_zeros_plugin_get_param();
// audio_optim_of_zeros_plugin_set_properties();
// audio_optim_of_zeros_plugin_get_properties();

#endif

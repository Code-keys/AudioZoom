//
// Created by mi on 2025/8/29.
//

#include "audio_anomaly_det.h"
#ifdef USING_UINT32

/*==============================================================================
  Copyright (c) 2025 XiaoMi Technologies, Inc.
  All rights reserved. XiaoMi Proprietary and Confidential.
==============================================================================*/
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio_anomaly_det.h"
#define DATA_LOGGING_ENABLE       0
#define AUDIO_DET_STAGE_SET  (0x011)
typedef struct audio_det_hdr
{
    uint32_t sr;
    uint32_t bw : 16;
    uint32_t ch : 16;
    uint32_t status;
    uint32_t window_ms;
    uint32_t max_size;
    uint32_t buf_used;
    int32_t max_amp;
    int32_t *src_buf[6];
    int32_t *ddy_buf[6];
} audio_det_hdr_t;

// ---------------------------------------  DATA-MEM Transfor && de-Transfor  END ------------------------------

uint32_t data_preprocess_s32(audio_det_hdr_t *self, const int8_t *in_buf_ptr, uint32_t in_ch_frames, uint32_t chs)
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
                pre_inner_buf[j] = abs(*input_ptr++) << 16; // / (float)(S16_SMP_MAX);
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
                pre_inner_buf[j] = abs(*input_ptr++); /// / (float)(S32_SMP_MAX);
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
                pre_inner_buf[j] = abs(input_data); // (float)(S32_SMP_MAX);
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
int64_t calculate_meanpool(int32_t *numbers, int low, int high)
{
    int pass = 0;
    int64_t sum = 0;
    for (int i = low; i < high; i++)
    {
        if (numbers[i])
        {
            pass++;
            sum += numbers[i];
        }
    }
    if (pass == 0) return 0;
    return sum / pass;
}
static uint32_t sigma_score_by_step(void *hdr, int32_t ddy_buffer[], int32_t y_buffer[], int len)
{
    uint32_t found = 0;
    uint32_t tf_pop_type;
    if (len < 4) return found;
    audio_det_hdr_t *self = (audio_det_hdr_t *)hdr;
    const uint32_t window_ms = self->window_ms;
    const int32_t max_amp = MAX(self->max_amp >> 6, 4294967);
    const int32_t zero_amp = MIN(/*self->max_amp*/0, 655340);
    for (int i = 2; i < len - 2; i++)
    {
        tf_pop_type = 0;
        /***** Wave Match Filter ******/
        if ((AUDIO_DET_STAGE_SET & 0x001) != 0 && y_buffer[i] == zero_amp)
        {
            if (y_buffer[i-1] > max_amp && y_buffer[i+1] == zero_amp && y_buffer[i+2] == zero_amp)
            {
                tf_pop_type = 1;
            }
            else if (y_buffer[i-2] == zero_amp && y_buffer[i-1] == zero_amp && y_buffer[i+1] > max_amp)
            {
                tf_pop_type = 2;
            }
            else
                continue;
            /***** Mean Match Filter ******/
            if ((AUDIO_DET_STAGE_SET & 0x010) != 0 && len - window_ms > i && i > window_ms)
            {
                int64_t yl_mean = calculate_meanpool(y_buffer, i - window_ms, i);
                int64_t yr_mean = calculate_meanpool(y_buffer, i, i + window_ms);
                if ((yl_mean != 0 && yr_mean == zero_amp) || (yl_mean == zero_amp && yr_mean != 0))
                {
                    printf("stage.2 [PRE-TF-POP] [LONG_ZEROS ] \tto %d  yl_mean %lld yr_mean %lld", i, yl_mean, yr_mean);
                }
            }
        }
        if (tf_pop_type > 0) found++;
    }
    return found;
}

int32_t audio_optim_of_zeros_plugin_process(void *hdr, const int8_t *buff, uint32_t ch_frames, uint32_t chs)
{
    int32_t result = 0;
    audio_det_hdr_t *self = (audio_det_hdr_t *) hdr;
    if (!(self->status & 0x1)) return -1;
    {
        result = data_preprocess_s32(self, buff, ch_frames, chs);
        if (result <= 0)
        {
            self->max_amp = 0;
            self->buf_used = 0;
            return result;
        }
        else
        {
            self->buf_used += result;
            result = 0;
            if (self->buf_used >= self->max_size)
            {
                for (int i = 0; i < 1 /*self->ch*/; i++)
                {
                    if ( (self->max_amp >> 20) == 0) continue;
                    result = sigma_score_by_step(self, NULL/*self->ddy_buf[i]*/, self->src_buf[i], self->buf_used);
                }
                self->max_amp = 0;
                self->buf_used = 0;
            }
        }
    }
    return result;
};
void audio_optim_of_zeros_plugin_end(void *hdr)
{
    if (hdr != NULL)
    {
        audio_det_hdr_t *self = (audio_det_hdr_t *)hdr;
        self->status = 0x0;
        for (int ch = 0; ch < self->ch; ch++)
        {
            if (self->src_buf[ch])
                free(self->src_buf[ch]);
            if (self->ddy_buf[ch])
                free(self->ddy_buf[ch]);
        }
        free(self);
    }
    printf( "audio_optim_of_zeros_plugin_end %p\n", hdr);
};

void* audio_optim_of_zeros_plugin_init(uint32_t sr, uint32_t chs, uint32_t bw)
{
    audio_det_hdr_t *hdr = (audio_det_hdr_t *) malloc(sizeof(audio_det_hdr_t));
    if (hdr == NULL)
    {
        printf("audio_optim_of_zeros_plugin_init malloc failed\n");
        return NULL;
    }
    hdr->sr = sr;
    hdr->ch = chs;
    hdr->bw = bw;
    hdr->max_amp = 0;
    hdr->buf_used = 0;
    hdr->max_size = sr * 40 / 1000;
    hdr->window_ms = sr * 1 / 1000;
    for (int ch = 0; ch < chs; ch++)
    {
        hdr->src_buf[ch] = (int32_t *)malloc(hdr->max_size * sizeof(int32_t));
        hdr->ddy_buf[ch] = (int32_t *)malloc(hdr->max_size * sizeof(int32_t));
        if (hdr->src_buf[ch] == NULL || hdr->ddy_buf[ch] == NULL)
        {
            printf("[TF-FUNC] audio_optim_of_zeros_plugin_init malloc failed\n");
            audio_optim_of_zeros_plugin_end((void *)hdr);
            return NULL;
        }
        memset(hdr->src_buf[ch], 0, hdr->max_size * sizeof(int32_t));
        memset(hdr->ddy_buf[ch], 0, hdr->max_size * sizeof(int32_t));
    }
    hdr->status = 0x1;
    printf("audio_optim init with %p  %lu %lu %lu, ret: %lu", hdr, sr, chs, bw, hdr->status);
    return hdr;
};
// audio_optim_of_zeros_plugin_set_param();
// audio_optim_of_zeros_plugin_get_param();
// audio_optim_of_zeros_plugin_set_properties();
// audio_optim_of_zeros_plugin_get_properties();

#endif

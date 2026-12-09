//
// Created by mi on 2025/8/29.
//
#ifndef SCENE_SELECTOR_AUDIO_ANOMALY_DET_DSP_S32_H
#define SCENE_SELECTOR_AUDIO_ANOMALY_DET_DSP_S32_H
#define S16_SMP_MAX (32768 - 1)
#define S24_SMP_MAX (8388608 - 1)
#define S32_SMP_MAX (2147483648 - 1)
#define MAX(a, b) ((a > b) ? (a) : (b))
#define MIN(a, b) ((a < b) ? (a) : (b))
#include <stdint.h>


#define  USING_FLOAT32
//#define  USING_UINT32

#ifdef __cplusplus
extern "C"
{
#endif //__cplusplus

int32_t audio_optim_of_zeros_plugin_process(void *hdr, const void *buff, uint32_t ch_frames, uint32_t chs);

void *audio_optim_of_zeros_plugin_init(uint32_t sr, uint32_t ch, uint32_t bw);

void audio_optim_of_zeros_plugin_reset(void *hdr);

void audio_optim_of_zeros_plugin_end(void *hdr);

// audio_optim_of_zeros_plugin_set_param();
// audio_optim_of_zeros_plugin_get_param();
// audio_optim_of_zeros_plugin_set_properties();
// audio_optim_of_zeros_plugin_get_properties();

#ifdef __cplusplus
}
#endif
#endif //SCENE_SELECTOR_AUDIO_ANOMALY_DET_DSP_S32_H

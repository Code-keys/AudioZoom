//
// Created by mi on 2025/8/29.
//
#ifndef SCENE_SELECTOR_DETECT_ZERO_PADDING_SIGNAL_H
#define SCENE_SELECTOR_DETECT_ZERO_PADDING_SIGNAL_H

#include <stdint.h>
#include <wave.h>
#include "utils.h"

#ifdef __cplusplus
extern "C"
{
#endif //__cplusplus

int32_t audio_zero_pad_detect_plugin_process(void *hdr, const void *buff, uint32_t ch_frames, uint32_t chs);

void *audio_zero_pad_detect_plugin_init(uint32_t sr, uint32_t ch, uint32_t bw);

void audio_zero_pad_detect_plugin_reset(void *hdr);

void audio_zero_pad_detect_plugin_end(void *hdr);

int  audio_zero_pad_detect_plugin_demo(const char* wav_path);

#ifdef __cplusplus
}
#endif

#endif /* DETECT_ZERO_PADDING_SIGNAL_H */

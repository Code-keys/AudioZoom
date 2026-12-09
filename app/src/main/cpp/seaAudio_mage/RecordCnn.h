//
// Created by mi on 2026/7/16.
//

#ifndef KWS_SYSTEM_RECORDCNN_H
#define KWS_SYSTEM_RECORDCNN_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "utils.h"
// #include <Android/log.h>
#define FORMAT_FLAG_FLOAT 0x00010000
#define FORMAT_MASK_WIDTH 0x0000FFFF

#ifdef __cplusplus
extern "C" {
#endif

void* mirecord_api_init(const char *modelPath, uint32_t samplerate, uint32_t channels, uint32_t bit_width, uint32_t fade_nums);

void mirecord_api_process(void *_me_ptr, const void *in, void *out, size_t bytesize, bool enable_flag, bool seek_flag);

void mirecord_api_deinit(void *_me_ptr);

#ifdef __cplusplus
}
#endif
#endif
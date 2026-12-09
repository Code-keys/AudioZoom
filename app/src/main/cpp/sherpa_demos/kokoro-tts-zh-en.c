//
// Created by mi on 2026/1/19.
//
// c-api-examples/kokoro-tts-zh-en.c
//
// Copyright (c)  2025  Xiaomi Corporation

// This file shows how to use sherpa-onnx C API
// for English + Chinese TTS with Kokoro.
//
// clang-format off
/*
Usage

wget https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/kokoro-multi-lang-v1_0.tar.bz2
tar xf kokoro-multi-lang-v1_0.tar.bz2
rm kokoro-multi-lang-v1_0.tar.bz2

./kokoro-tts-zh-en-c-api

 */
// clang-format on

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sherpa-onnx/c-api/c-api.h"

#include "android/log.h"
#define ALOGD(fmt, ...) __android_log_print(ANDROID_LOG_DEBUG, "XCX Sherpa:", fmt, __VA_ARGS__)

static int32_t ProgressCallback(const float *samples, int32_t num_samples, float progress)
{
    ALOGD("Progress: %.3f%%\n", progress * 100);

    // AudioTrack::write(samples, num_samples, samples);

    // return 1 to continue generating
    // return 0 to stop generating
    return 1;
}

void* tts_init(const char* model_root)
{
    SherpaOnnxOfflineTtsConfig config;
    memset(&config, 0, sizeof(config));

    config.model.debug              = 1;
    config.model.num_threads        = 2;
    config.model.kokoro.model       = "/sdcard/Android/data/com.mi.kws_system/cache/kokoro-multi-lang-v1_0/model.onnx";
    config.model.kokoro.voices      = "/sdcard/Android/data/com.mi.kws_system/cache/kokoro-multi-lang-v1_0/voices.bin";
    config.model.kokoro.tokens      = "/sdcard/Android/data/com.mi.kws_system/cache/kokoro-multi-lang-v1_0/tokens.txt";
    config.model.kokoro.data_dir    = "/sdcard/Android/data/com.mi.kws_system/cache/kokoro-multi-lang-v1_0/espeak-ng-data";
    config.model.kokoro.dict_dir    = "/sdcard/Android/data/com.mi.kws_system/cache/kokoro-multi-lang-v1_0/dict";
    config.model.kokoro.lexicon     = "/sdcard/Android/data/com.mi.kws_system/cache/kokoro-multi-lang-v1_0/lexicon-zh.txt";
                                      //sdcard/Android/data/com.mi.kws_system/cache/kokoro-multi-lang-v1_0/lexicon-us-en.txt,
    const SherpaOnnxOfflineTts *tts = SherpaOnnxCreateOfflineTts(&config);

    ALOGD("SherpaOnnxOfflineTts, tts_init %s to %p", model_root, tts);

    return (void*) tts;
}

void* tts_infer(const void* hdr, const char *text, int32_t sid, float speed, const char *filename)
{
    const SherpaOnnxOfflineTts *tts = (const SherpaOnnxOfflineTts*) hdr;
    speed   = (speed >= 1) ? speed : 1.f;   // there are 53 speakers
    sid     = (sid >= 0) ? sid : 0;         // larger -> faster in speech speed
#if 0
    const SherpaOnnxGeneratedAudio *audio = SherpaOnnxOfflineTtsGenerate(tts, text, sid, speed);
#else
    const SherpaOnnxGeneratedAudio *audio = SherpaOnnxOfflineTtsGenerateWithProgressCallback(tts, text, sid, speed,ProgressCallback);
#endif
    if (filename != NULL)                   // "./generated-kokoro-zh-en.wav";
    {
        SherpaOnnxWriteWave(audio->samples, audio->n, audio->sample_rate, filename);
    }
    ALOGD("SherpaOnnxOfflineTts, tts_infer %s to %p, using %p", text, audio, hdr);
    return audio;
}

void  tts_exit(void *hdr)
{
    SherpaOnnxDestroyOfflineTts((const SherpaOnnxOfflineTts*)hdr);
};

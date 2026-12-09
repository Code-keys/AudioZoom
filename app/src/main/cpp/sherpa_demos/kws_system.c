//
// Created by mi on 2025/9/24.
//
// c-api-examples/kws-c-api.c
//
// Copyright (c)  2025  Xiaomi Corporation
//
// This file demonstrates how to use keywords spotter with sherpa-onnx's C
// clang-format off
//
// Usage
//
// wget https://github.com/k2-fsa/sherpa-onnx/releases/download/kws-models/sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01-mobile.tar.bz2
// tar xvf sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01-mobile.tar.bz2
// rm sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01-mobile.tar.bz2
//
// ./kws-c-api
//
// clang-format on
#include <stdio.h>
#include <stdlib.h>  // exit
#include <string.h>  // memset

#include "sherpa-onnx/c-api/c-api.h"

#include "android/log.h"
#define ALOGD(fmt, ...) __android_log_print(ANDROID_LOG_DEBUG, "XCX ", fmt, __VA_ARGS__)

static char custom_wakeup_kws[128];

extern
void* mi_kws_init(const char* encoder, const char* decoder, const char* joiner, const char* tokens, const char* kws, const char* custom)
{
    ALOGD("mi_kws_init %s %s %s %s %s %s ", encoder, decoder, joiner, tokens, kws, custom);

    SherpaOnnxKeywordSpotterConfig config;
    memset(&config, 0, sizeof(config));
    config.model_config.debug = 1;
    config.model_config.provider = "cpu";
    config.model_config.num_threads = 1;

    config.keywords_file = kws;
    config.model_config.tokens = tokens;
    config.model_config.transducer.encoder  = encoder;
    config.model_config.transducer.decoder = decoder;
    config.model_config.transducer.joiner = joiner;

    memcpy(custom_wakeup_kws, custom, sizeof (custom));


    const SherpaOnnxKeywordSpotter *p_kws = SherpaOnnxCreateKeywordSpotter(&config);
    if (!p_kws) {
        ALOGD("Please check your config %p", p_kws);
        return NULL;
    }
    ALOGD("mi_kws_init success at %p", p_kws);
    return (void*)p_kws;
};

extern
int   mi_kws_infer(const void* kws, const float* data, const int samples, const int sr, char* result){
    int wakeup_count = 0;
    const static float tail_paddings[8000] = {0};  // 0.5 seconds
    if (!kws) return -1;
    const SherpaOnnxOnlineStream* stream = SherpaOnnxCreateKeywordStream((const SherpaOnnxKeywordSpotter*) kws);
    if (!stream) {
        fprintf(stderr, "Failed to create stream\n");
        return -2;
    }

    stream = SherpaOnnxCreateKeywordStreamWithKeywords(kws, custom_wakeup_kws);

    const SherpaOnnxWave wave_st = { data, sr, samples };
    const SherpaOnnxWave* wave =  &wave_st;
    SherpaOnnxOnlineStreamAcceptWaveform(stream, wave->sample_rate, wave->samples,
                                         wave->num_samples);

    SherpaOnnxOnlineStreamAcceptWaveform(stream, wave->sample_rate, tail_paddings,
                                         sizeof(tail_paddings) / sizeof(float));
    SherpaOnnxOnlineStreamInputFinished(stream);

    while (SherpaOnnxIsKeywordStreamReady(kws, stream))
    {
        SherpaOnnxDecodeKeywordStream(kws, stream);
        const SherpaOnnxKeywordResult *r = SherpaOnnxGetKeywordResult(kws, stream);
        if (r){
            ALOGD("Detected keyword: %s, %s", r->keyword, r->json);
            if(r->json && strlen(r->keyword)) {
                memcpy(result, r->json, 512);
                ALOGD("Detected keyword: %d, %s ", wakeup_count++, r->json);
                SherpaOnnxResetKeywordStream(kws, stream);
            }
        }
        SherpaOnnxDestroyKeywordResult(r);
    }
    SherpaOnnxDestroyOnlineStream(stream);

    return 0;
};

extern
void  mi_kws_exit(void* kws){
    if(kws) free(kws);
};


int32_t main_c(const char* encoder, const char* decoder, const char* joiner, const char* tokens, const char* kwsf) {
    SherpaOnnxKeywordSpotterConfig config;

    memset(&config, 0, sizeof(config));
    config.model_config.transducer.encoder =
            "./sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01-mobile/"
            "encoder-epoch-12-avg-2-chunk-16-left-64.int8.onnx";

    config.model_config.transducer.decoder =
            "./sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01-mobile/"
            "decoder-epoch-12-avg-2-chunk-16-left-64.onnx";

    config.model_config.transducer.joiner =
            "./sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01-mobile/"
            "joiner-epoch-12-avg-2-chunk-16-left-64.int8.onnx";

    config.model_config.tokens =
            "./sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01-mobile/"
            "tokens.txt";

    config.model_config.provider = "cpu";
    config.model_config.num_threads = 1;
    config.model_config.debug = 1;

    config.keywords_file =
            "./sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01-mobile/"
            "test_wavs/test_keywords.txt";

    const SherpaOnnxKeywordSpotter *kws = SherpaOnnxCreateKeywordSpotter(&config);
    if (!kws) {
        fprintf(stderr, "Please check your config");
        exit(-1);
    }

    fprintf(stderr,
            "--Test pre-defined keywords from test_wavs/test_keywords.txt--\n");

    const char *wav_filename =
            "./sherpa-onnx-kws-zipformer-wenetspeech-3.3M-2024-01-01-mobile/"
            "test_wavs/3.wav";

    float tail_paddings[8000] = {0};  // 0.5 seconds

    const SherpaOnnxWave *wave = SherpaOnnxReadWave(wav_filename);
    if (wave == NULL) {
        fprintf(stderr, "Failed to read %s\n", wav_filename);
        exit(-1);
    }

    const SherpaOnnxOnlineStream *stream = SherpaOnnxCreateKeywordStream(kws);
    if (!stream) {
        fprintf(stderr, "Failed to create stream\n");
        exit(-1);
    }

    SherpaOnnxOnlineStreamAcceptWaveform(stream, wave->sample_rate, wave->samples,
                                         wave->num_samples);

    SherpaOnnxOnlineStreamAcceptWaveform(stream, wave->sample_rate, tail_paddings,
                                         sizeof(tail_paddings) / sizeof(float));
    SherpaOnnxOnlineStreamInputFinished(stream);
    while (SherpaOnnxIsKeywordStreamReady(kws, stream)) {
        SherpaOnnxDecodeKeywordStream(kws, stream);
        const SherpaOnnxKeywordResult *r = SherpaOnnxGetKeywordResult(kws, stream);
        if (r && r->json && strlen(r->keyword)) {
            fprintf(stderr, "Detected keyword: %s\n", r->json);
            // Remember to reset the keyword stream right after a keyword is detected
            SherpaOnnxResetKeywordStream(kws, stream);
        }
        SherpaOnnxDestroyKeywordResult(r);
    }
    SherpaOnnxDestroyOnlineStream(stream);

    // --------------------------------------------------------------------------

    fprintf(stderr, "--Use pre-defined keywords + add a new keyword--\n");

    stream = SherpaOnnxCreateKeywordStreamWithKeywords(kws, "y ǎn y uán @演员");

    SherpaOnnxOnlineStreamAcceptWaveform(stream, wave->sample_rate, wave->samples,
                                         wave->num_samples);

    SherpaOnnxOnlineStreamAcceptWaveform(stream, wave->sample_rate, tail_paddings,
                                         sizeof(tail_paddings) / sizeof(float));
    SherpaOnnxOnlineStreamInputFinished(stream);
    while (SherpaOnnxIsKeywordStreamReady(kws, stream)) {
        SherpaOnnxDecodeKeywordStream(kws, stream);
        const SherpaOnnxKeywordResult *r = SherpaOnnxGetKeywordResult(kws, stream);
        if (r && r->json && strlen(r->keyword)) {
            fprintf(stderr, "Detected keyword: %s\n", r->json);

            // Remember to reset the keyword stream
            SherpaOnnxResetKeywordStream(kws, stream);
        }
        SherpaOnnxDestroyKeywordResult(r);
    }
    SherpaOnnxDestroyOnlineStream(stream);

    // --------------------------------------------------------------------------

    fprintf(stderr, "--Use pre-defined keywords + add two new keywords--\n");

    stream = SherpaOnnxCreateKeywordStreamWithKeywords(
            kws, "y ǎn y uán @演员/zh ī m íng @知名");

    SherpaOnnxOnlineStreamAcceptWaveform(stream, wave->sample_rate, wave->samples,
                                         wave->num_samples);

    SherpaOnnxOnlineStreamAcceptWaveform(stream, wave->sample_rate, tail_paddings,
                                         sizeof(tail_paddings) / sizeof(float));
    SherpaOnnxOnlineStreamInputFinished(stream);
    while (SherpaOnnxIsKeywordStreamReady(kws, stream)) {
        SherpaOnnxDecodeKeywordStream(kws, stream);
        const SherpaOnnxKeywordResult *r = SherpaOnnxGetKeywordResult(kws, stream);
        if (r && r->json && strlen(r->keyword)) {
            fprintf(stderr, "Detected keyword: %s\n", r->json);

            // Remember to reset the keyword stream
            SherpaOnnxResetKeywordStream(kws, stream);
        }
        SherpaOnnxDestroyKeywordResult(r);
    }
    SherpaOnnxDestroyOnlineStream(stream);

    SherpaOnnxFreeWave(wave);
    SherpaOnnxDestroyKeywordSpotter(kws);

    return 0;
}
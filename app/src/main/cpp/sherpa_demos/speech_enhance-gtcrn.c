//
// Created by 陈家 on 2025/9/27.
//
// c-api-examples/speech-enhancement-gtcrn-c-api.c
//
// Copyright (c)  2025  Xiaomi Corporation
//
// We assume you have pre-downloaded model
// from
// https://github.com/k2-fsa/sherpa-onnx/releases/tag/speech-enhancement-models
//
//
// An example command to download
// clang-format off
/*
    wget https://github.com/k2-fsa/sherpa-onnx/releases/download/speech-enhancement-models/gtcrn_simple.onnx
    wget https://github.com/k2-fsa/sherpa-onnx/releases/download/speech-enhancement-models/inp_16k.wav
*/
// clang-format on
#include <stdio.h>
#include <string.h>

#include "sherpa-onnx/c-api/c-api.h"
#include <jni.h>

void* sd_gtcrn_init(const char* model){
    SherpaOnnxOfflineSpeechDenoiser *sd_gtcrn = NULL;
    if(sd_gtcrn != NULL)
            SherpaOnnxDestroyOfflineSpeechDenoiser(sd_gtcrn);
    SherpaOnnxOfflineSpeechDenoiserConfig config;
    config.model.gtcrn.model = model;
    config.model.debug = 1;
    config.model.provider = "cpu";
    config.model.num_threads = 1;
    sd_gtcrn = SherpaOnnxCreateOfflineSpeechDenoiser(&config);
    return (void*) sd_gtcrn;
}

int   sd_gtcrn_infer(const void* sd, const float* data_in, const int samples, const int sr, float* data_out)
{
    SherpaOnnxOfflineSpeechDenoiser * self = (SherpaOnnxOfflineSpeechDenoiser*) sd;
    const SherpaOnnxWave wave_st = { data_in, sr, samples };
    const SherpaOnnxWave* wave =  &wave_st;
    const SherpaOnnxDenoisedAudio *denoised = SherpaOnnxOfflineSpeechDenoiserRun(
            self, wave->samples, wave->num_samples, wave->sample_rate);
    memcpy(data_out, denoised->samples, denoised->n * sizeof(float));

    SherpaOnnxDestroyDenoisedAudio(denoised);
}

void  sd_gtcrn_exit(void* sd){
    SherpaOnnxOfflineSpeechDenoiser * self = (SherpaOnnxOfflineSpeechDenoiser*) sd;
    SherpaOnnxDestroyOfflineSpeechDenoiser(self);
}




int32_t main_gtcrn() {
    SherpaOnnxOfflineSpeechDenoiserConfig config;
    const char *wav_filename = "./inp_16k.wav";
    const char *out_wave_filename = "./enhanced_16k.wav";

    memset(&config, 0, sizeof(config));
    config.model.gtcrn.model = "./gtcrn_simple.onnx";

    const SherpaOnnxOfflineSpeechDenoiser *sd =
            SherpaOnnxCreateOfflineSpeechDenoiser(&config);
    if (!sd) {
        fprintf(stderr, "Please check your config");
        return -1;
    }

    const SherpaOnnxWave *wave = SherpaOnnxReadWave(wav_filename);
    if (wave == NULL) {
        SherpaOnnxDestroyOfflineSpeechDenoiser(sd);
        fprintf(stderr, "Failed to read %s\n", wav_filename);
        return -1;
    }

    const SherpaOnnxDenoisedAudio *denoised = SherpaOnnxOfflineSpeechDenoiserRun(
            sd, wave->samples, wave->num_samples, wave->sample_rate);

    SherpaOnnxWriteWave(denoised->samples, denoised->n, denoised->sample_rate,
                        out_wave_filename);

    SherpaOnnxDestroyDenoisedAudio(denoised);
    SherpaOnnxFreeWave(wave);
    SherpaOnnxDestroyOfflineSpeechDenoiser(sd);

    fprintf(stdout, "Saved to %s\n", out_wave_filename);
}

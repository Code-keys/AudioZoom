//
// Created by mi on 2025/10/16.
//
#include <math.h>

#ifndef M_LN10
#define M_LN10 2.30258509299404568402
#endif

typedef struct {
    // 用户参数
    float threshold;    // dB
    float ratio;        // 压缩比
    float attack_time;  // 秒
    float release_time; // 秒
    float makeup_gain;  // dB
    float knee_width;   // dB

    // 内部状态
    float sample_rate;
    float envelope;     // 当前包络
    float gain;         // 当前增益
    float attack_coef;
    float release_coef;
} DRCCompressor;

void drc_init(DRCCompressor *comp, float sample_rate) {
    comp->sample_rate = sample_rate;
    comp->envelope = 0.0f;
    comp->gain = 1.0f;

    // 设置默认参数
    comp->threshold = -20.0f;
    comp->ratio = 4.0f;
    comp->attack_time = 0.005f;   // 5ms
    comp->release_time = 0.100f;  // 100ms
    comp->makeup_gain = 0.0f;
    comp->knee_width = 5.0f;

    // 计算系数
    comp->attack_coef = expf(-1.0f / (comp->attack_time * sample_rate));
    comp->release_coef = expf(-1.0f / (comp->release_time * sample_rate));
}

void drc_set_params(DRCCompressor *comp, float threshold, float ratio,
                    float attack, float release, float makeup, float knee) {
    comp->threshold = threshold;
    comp->ratio = ratio;
    comp->attack_time = attack;
    comp->release_time = release;
    comp->makeup_gain = makeup;
    comp->knee_width = knee;

    // 重新计算系数
    comp->attack_coef = expf(-1.0f / (comp->attack_time * comp->sample_rate));
    comp->release_coef = expf(-1.0f / (comp->release_time * comp->sample_rate));
}

// dB 转线性
static float db_to_linear(float db) {
    return powf(10.0f, db / 20.0f);
}

// 线性转 dB
static float linear_to_db(float linear) {
    return 20.0f * log10f(linear + 1e-9f);
}

float drc_process(DRCCompressor *comp, float input) {
    // 1. 计算输入电平 (RMS 或峰值检测)
    float input_level = fabsf(input);

    // 2. 包络检测 (峰值保持)
    float alpha = (input_level > comp->envelope) ? comp->attack_coef : comp->release_coef;
    comp->envelope = alpha * comp->envelope + (1.0f - alpha) * input_level;

    // 3. 转换为 dB
    float envelope_db = linear_to_db(comp->envelope);

    // 4. 计算压缩量 (软膝曲线)
    float compression_db = 0.0f;

    if (envelope_db <= comp->threshold - comp->knee_width / 2.0f) {
        // 低于膝区，无压缩
        compression_db = 0.0f;
    } else if (envelope_db < comp->threshold + comp->knee_width / 2.0f) {
        // 膝区内，平滑过渡
        float overshoot = envelope_db - (comp->threshold - comp->knee_width / 2.0f);
        float knee_factor = overshoot / comp->knee_width;
        compression_db = (1.0f / comp->ratio - 1.0f) * knee_factor * overshoot;
    } else {
        // 高于膝区，完全压缩
        float overshoot = envelope_db - comp->threshold;
        compression_db = (1.0f / comp->ratio - 1.0f) * overshoot;
    }

    // 5. 计算目标增益
    float target_gain_db = compression_db + comp->makeup_gain;
    float target_gain = db_to_linear(target_gain_db);

    // 6. 平滑增益变化
    alpha = (target_gain < comp->gain) ? comp->attack_coef : comp->release_coef;
    comp->gain = alpha * comp->gain + (1.0f - alpha) * target_gain;

    // 7. 应用增益
    return input * comp->gain;
}
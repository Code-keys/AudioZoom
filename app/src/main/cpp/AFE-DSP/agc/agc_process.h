//
// Created by mi on 2026/12/2.
//

#ifndef KWS_SYSTEM_AGC_PROCESS_H
#define KWS_SYSTEM_AGC_PROCESS_H
#include <stdint.h>

typedef struct {
    // 压缩器参数
    float threshold;         // 线性幅值
    float ratio;
    float knee_width;        // dB
    float makeup_gain;       // 线性增益
    float makeup_db;         // dB（噪声门反向抵消用）
    float rms_alpha;

    // 噪声门 / 向下扩展
    float gate_threshold;    // 线性幅值
    float gate_ratio;

    // 时间常数
    float attack_coeff;
    float release_coeff;
} AGC_DRC;

void agc_drc_init(AGC_DRC *d,
              float threshold, float ratio,
              float attack, float release,
              float knee_width, float makeup_gain,
              float rms_alpha, int sample_rate,
              float gate_threshold, float gate_ratio);

void agc_drc_process(const AGC_DRC *d, const float *signal, float *output, size_t n);

#endif //KWS_SYSTEM_AGC_PROCESS_H

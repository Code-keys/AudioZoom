/**
 * aec.c — 基于 NLMS 自适应滤波器的声学回声消除 (AEC)
 *
 * 核心算法:
 *   y_hat[n] = sum(w[k] * ref[n-k])      (估计回声)
 *   e[n]     = ne[n] - y_hat[n]           (误差/输出)
 *   w[k]    += μ * e[n] * ref[n-k] / (ref_power + δ)  (NLMS 更新)
 *
 * 双讲检测:
 *   当近端能量远大于参考能量时，冻结自适应滤波器更新
 *
 * 编译: gcc -O2 -Wall -o aec_demo main.c aec.c -lm
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "classic_aec.h"
/* ================================================================
 * 创建 / 销毁 / 重置
 * ================================================================ */

AEC *aec_create(uint32_t filter_len, uint32_t frame_size, float step_size, float reg)
{
    AEC *aec = (AEC *)calloc(1, sizeof(AEC));
    if (!aec) return NULL;

    /* 参数 */
    aec->filter_len      = filter_len;
    aec->frame_size      = frame_size;
    aec->step_size       = step_size;
    aec->regularization  = reg;

    /* 滤波器系数 */
    aec->w = (float *)calloc(filter_len, sizeof(float));
    /* 参考信号延迟线（环形缓冲） */
    aec->ref_delay = (float *)calloc(filter_len, sizeof(float));
    aec->ref_pos   = 0;

    /* 双讲检测 */
    aec->ref_energy       = 0.0f;
    aec->ne_energy        = 0.0f;
    aec->dt_threshold     = AEC_DT_THRESHOLD;
    aec->dt_hangover      = 0;
    aec->dt_hangover_max  = AEC_DT_HANGOVER;
    aec->is_double_talk   = 0;

    /* 统计 */
    aec->frame_count      = 0;
    aec->avg_error_power  = 0.0f;
    aec->avg_ref_power    = 0.0f;

    /* 历史记录 */
    aec->history_capacity = 4096;
    aec->history_count    = 0;
    aec->err_power_history = (float *)malloc(aec->history_capacity * sizeof(float));
    aec->ref_power_history = (float *)malloc(aec->history_capacity * sizeof(float));
    aec->dt_history        = (int *)malloc(aec->history_capacity * sizeof(int));

    if (!aec->w || !aec->ref_delay ||
        !aec->err_power_history || !aec->ref_power_history || !aec->dt_history) {
        aec_destroy(aec);
        return NULL;
    }

    return aec;
}

void aec_destroy(AEC *aec)
{
    if (!aec) return;
    free(aec->w);
    free(aec->ref_delay);
    free(aec->err_power_history);
    free(aec->ref_power_history);
    free(aec->dt_history);
    free(aec);
}

void aec_reset(AEC *aec)
{
    if (!aec) return;
    memset(aec->w, 0, aec->filter_len * sizeof(float));
    memset(aec->ref_delay, 0, aec->filter_len * sizeof(float));
    aec->ref_pos         = 0;
    aec->ref_energy      = 0.0f;
    aec->ne_energy       = 0.0f;
    aec->is_double_talk  = 0;
    aec->dt_hangover     = 0;
    aec->frame_count     = 0;
    aec->avg_error_power = 0.0f;
    aec->avg_ref_power   = 0.0f;
    aec->history_count   = 0;
}

/* ================================================================
 * 历史记录
 * ================================================================ */

static void aec_push_history(AEC *aec, float err_power, float ref_power, int dt)
{
    if (aec->history_count >= aec->history_capacity) {
        aec->history_capacity *= 2;
        aec->err_power_history = (float *)realloc(aec->err_power_history,
                                                   aec->history_capacity * sizeof(float));
        aec->ref_power_history = (float *)realloc(aec->ref_power_history,
                                                   aec->history_capacity * sizeof(float));
        aec->dt_history        = (int *)realloc(aec->dt_history,
                                                 aec->history_capacity * sizeof(int));
    }
    aec->err_power_history[aec->history_count] = err_power;
    aec->ref_power_history[aec->history_count] = ref_power;
    aec->dt_history[aec->history_count]         = dt;
    aec->history_count++;
}

/* ================================================================
 * 帧能量计算
 * ================================================================ */

static float frame_energy(const float *x, uint32_t n)
{
    double sum = 0.0;
    for (uint32_t i = 0; i < n; i++) {
        double v = (double)x[i];
        sum += v * v;
    }
    return (float)(sum / n + 1e-10);
}

/* ================================================================
 * 双讲检测 (Double-Talk Detector)
 *
 * 原理:
 *   - 参考信号 (far-end) 有能量时，近端 (mic) 应该主要包含回声
 *   - 如果近端能量突然远大于参考能量，说明有近端说话人在说话
 *   - 此时应冻结自适应滤波器，避免发散
 *
 * 判据:
 *   ne_energy_smooth / ref_energy_smooth > threshold → 双讲
 *   加滞后 (hangover) 防止频繁切换
 * ================================================================ */

static void aec_detect_double_talk(AEC *aec, float ref_energy, float ne_energy)
{
    /* 指数平滑 */
    const float alpha_ref = 0.95f;   /* 参考能量平滑系数（慢） */
    const float alpha_ne  = 0.90f;   /* 近端能量平滑系数（快） */

    aec->ref_energy = alpha_ref * aec->ref_energy + (1.0f - alpha_ref) * ref_energy;
    aec->ne_energy  = alpha_ne  * aec->ne_energy  + (1.0f - alpha_ne)  * ne_energy;

    /* 判断 */
    int detected = 0;
    if (aec->ref_energy > 1e-10f) {
        float ratio = aec->ne_energy / aec->ref_energy;
        if (ratio > aec->dt_threshold) {
            detected = 1;
        }
    }

    /* 滞后逻辑 */
    if (detected) {
        aec->dt_hangover = aec->dt_hangover_max;
        aec->is_double_talk = 1;
    } else if (aec->dt_hangover > 0) {
        aec->dt_hangover--;
        aec->is_double_talk = 1;
    } else {
        aec->is_double_talk = 0;
    }
}

/* ================================================================
 * NLMS 自适应滤波器 — 核心处理
 *
 * 对每个样本:
 *   1. 将参考信号写入环形延迟线
 *   2. 计算 y_hat = dot(w, ref_delay) — 估计回声
 *   3. 计算 e = ne - y_hat — 误差信号（输出）
 *   4. 若非双讲: w += μ * e * ref_delay / (ref_power + δ)
 * ================================================================ */

void aec_process_frame(AEC *aec, const float *ref, const float *ne,
                       float *out, uint32_t n)
{
    if (!aec || !ref || !ne || !out) return;

    const uint32_t L   = aec->filter_len;
    const float    mu  = aec->step_size;
    const float    eps = aec->regularization;

    double frame_ref_energy = 0.0;
    double frame_err_energy = 0.0;

    for (uint32_t i = 0; i < n; i++) {
        /* 1. 写入环形延迟线 */
        aec->ref_delay[aec->ref_pos] = ref[i];

        /* 2. 计算 y_hat = dot(w, ref_delay) */
        float y_hat = 0.0f;
        uint32_t pos = aec->ref_pos;
        for (uint32_t k = 0; k < L; k++) {
            y_hat += aec->w[k] * aec->ref_delay[pos];
            pos = (pos == 0) ? (L - 1) : (pos - 1);
        }

        /* 3. 误差信号 */
        float e = ne[i] - y_hat;
        out[i] = e;

        /* 统计 */
        frame_ref_energy += (double)ref[i] * ref[i];
        frame_err_energy += (double)e * e;

        /* 4. NLMS 权重更新（仅在非双讲时） */
        if (!aec->is_double_talk) {
            /* 计算参考信号功率 */
            float ref_power = 0.0f;
            pos = aec->ref_pos;
            for (uint32_t k = 0; k < L; k++) {
                float v = aec->ref_delay[pos];
                ref_power += v * v;
                pos = (pos == 0) ? (L - 1) : (pos - 1);
            }

            /* NLMS 更新: w += μ * e * ref_delay / (ref_power + δ) */
            float scale = mu * e / (ref_power + eps);
            pos = aec->ref_pos;
            for (uint32_t k = 0; k < L; k++) {
                aec->w[k] += scale * aec->ref_delay[pos];
                pos = (pos == 0) ? (L - 1) : (pos - 1);
            }
        }

        /* 更新环形缓冲位置 */
        aec->ref_pos = (aec->ref_pos + 1) % L;
    }

    /* 帧级统计 */
    float f_ref_energy = (float)(frame_ref_energy / n + 1e-10);
    float f_err_energy = (float)(frame_err_energy / n + 1e-10);
    float f_ne_energy  = frame_energy(ne, n);

    /* 双讲检测 */
    aec_detect_double_talk(aec, f_ref_energy, f_ne_energy);

    /* 更新平滑统计 */
    if (aec->frame_count == 0) {
        aec->avg_error_power = f_err_energy;
        aec->avg_ref_power   = f_ref_energy;
    } else {
        aec->avg_error_power = 0.99f * aec->avg_error_power + 0.01f * f_err_energy;
        aec->avg_ref_power   = 0.99f * aec->avg_ref_power   + 0.01f * f_ref_energy;
    }

    /* 记录历史 */
    aec_push_history(aec, f_err_energy, f_ref_energy, aec->is_double_talk);

    aec->frame_count++;
}

/* ================================================================
 * CSV 输出
 * ================================================================ */

void aec_write_history_csv(const AEC *aec, const char *csv_path)
{
    if (!aec || !csv_path) return;
    FILE *fp = fopen(csv_path, "w");
    if (!fp) { fprintf(stderr, "无法写入 CSV: %s\n", csv_path); return; }

    fprintf(fp, "frame,err_power,ref_power,double_talk\n");
    for (size_t i = 0; i < aec->history_count; i++) {
        fprintf(fp, "%zu,%.8f,%.8f,%d\n",
                i, aec->err_power_history[i],
                aec->ref_power_history[i], aec->dt_history[i]);
    }
    fclose(fp);
    printf("历史数据已写入 %s (共 %zu 帧)\n", csv_path, aec->history_count);
}

/* ================================================================
 * 状态摘要
 * ================================================================ */

void aec_print_summary(const AEC *aec)
{
    if (!aec) return;
    printf("=== AEC 状态摘要 ===\n");
    printf("  滤波器阶数: %u (%.1fms)\n", aec->filter_len,
           (float)aec->filter_len / AEC_SAMPLE_RATE * 1000.0f);
    printf("  帧长:       %u (%.1fms)\n", aec->frame_size,
           (float)aec->frame_size / AEC_SAMPLE_RATE * 1000.0f);
    printf("  步长 μ:     %.4f\n", aec->step_size);
    printf("  正则化 δ:   %.1e\n", aec->regularization);
    printf("  已处理帧数: %u\n", aec->frame_count);
    printf("  平均误差功率: %.8f\n", aec->avg_error_power);
    printf("  平均参考功率: %.8f\n", aec->avg_ref_power);
    if (aec->avg_ref_power > 1e-10f) {
        printf("  回声回损增强 (ERLE est): %.1f dB\n",
               10.0f * log10f(aec->avg_ref_power / (aec->avg_error_power + 1e-10f)));
    }
    printf("  双讲检测:   %s\n", aec->is_double_talk ? "是" : "否");
    printf("====================\n");
}

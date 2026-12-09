/**
 * aec.h — 基于 NLMS 自适应滤波器的声学回声消除 (AEC)
 *
 * 输入:  float* 喇叭数据 (far-end reference) + float* 麦克风数据 (near-end)
 * 输出:  float* 回声消除后的信号 (error = near-end - estimated_echo)
 *
 * 算法:  NLMS (Normalized Least Mean Squares)
 * 特性:  双讲检测 (double-talk detection)
 */

#ifndef AEC_H
#define AEC_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 默认参数
 * ================================================================ */

#define AEC_SAMPLE_RATE      16000   /* 采样率 */
#define AEC_FRAME_SIZE       160     /* 帧长 (10ms @ 16kHz) */
#define AEC_FILTER_LEN       2048    /* 滤波器阶数 (128ms 回声尾) */
#define AEC_STEP_SIZE        0.5f    /* NLMS 步长 μ */
#define AEC_REGULARIZATION   1e-6f   /* 正则化 δ (防止除零) */
#define AEC_DT_THRESHOLD     2.0f    /* 双讲检测阈值 */
#define AEC_DT_HANGOVER      16      /* 双讲检测滞后帧数 */

/* ================================================================
 * AEC 结构体
 * ================================================================ */

typedef struct {
    /* --- 参数 --- */
    uint32_t filter_len;         /* 滤波器阶数 */
    uint32_t frame_size;         /* 每帧样本数 */
    float    step_size;          /* NLMS 步长 μ (0 < μ < 2) */
    float    regularization;    /* 正则化 δ */

    /* --- 自适应滤波器状态 --- */
    float *w;                    /* 滤波器系数 [filter_len] */
    float *ref_delay;            /* 参考信号延迟线 [filter_len] (环形缓冲) */
    uint32_t ref_pos;            /* 延迟线写入位置 */

    /* --- 双讲检测 --- */
    float    ref_energy;         /* 参考信号平滑能量 */
    float    ne_energy;          /* 近端信号平滑能量 */
    float    dt_threshold;       /* 双讲检测阈值 */
    uint32_t dt_hangover;        /* 滞后计数器 */
    uint32_t dt_hangover_max;    /* 最大滞后帧数 */
    int      is_double_talk;     /* 当前帧是否双讲 */

    /* --- 统计 --- */
    uint32_t frame_count;        /* 已处理帧数 */
    float    avg_error_power;    /* 平均误差功率（用于监控收敛） */
    float    avg_ref_power;      /* 平均参考功率 */

    /* --- 历史记录（可选，用于调试/绘图） --- */
    float *err_power_history;    /* 误差功率历史 */
    float *ref_power_history;    /* 参考功率历史 */
    int   *dt_history;           /* 双讲检测历史 */
    size_t history_count;
    size_t history_capacity;
} AEC;

/* ================================================================
 * API
 * ================================================================ */

/**
 * 创建 AEC 实例
 *
 * @param filter_len   滤波器阶数（默认 AEC_FILTER_LEN = 2048）
 * @param frame_size   帧长（默认 AEC_FRAME_SIZE = 160）
 * @param step_size    NLMS 步长（默认 AEC_STEP_SIZE = 0.5）
 * @param reg          正则化参数（默认 AEC_REGULARIZATION = 1e-6）
 * @return             AEC 实例，失败返回 NULL
 */
AEC *aec_create(uint32_t filter_len, uint32_t frame_size,
                float step_size, float reg);

/**
 * 销毁 AEC 实例
 */
void aec_destroy(AEC *aec);

/**
 * 重置 AEC 状态（保留参数，清零滤波器和缓冲区）
 */
void aec_reset(AEC *aec);

/**
 * 处理一帧音频
 *
 * @param aec    AEC 实例
 * @param ref    喇叭/远端参考信号 [frame_size]
 * @param ne     麦克风/近端信号 [frame_size]
 * @param out    输出：回声消除后的信号 [frame_size]
 * @param n      帧长
 */
void aec_process_frame(AEC *aec, const float *ref, const float *ne,
                       float *out, uint32_t n);

/**
 * 将历史数据写入 CSV 文件（可选，用于调试/绘图）
 */
void aec_write_history_csv(const AEC *aec, const char *csv_path);

/**
 * 打印 AEC 状态摘要
 */
void aec_print_summary(const AEC *aec);

#ifdef __cplusplus
}
#endif

#endif /* AEC_H */

/**
 * webrtc_aec.h — WebRTC AEC (PBFDAF + NLP) C 实现
 *
 * 忠实移植自 webrtc/modules/audio_processing/aec/aec_core.c
 *
 * 架构:
 *   1. PBFDAF  — 分区块频域自适应滤波器 (线性回声消除)
 *   2. NLP     — 非线性处理 (基于相干性的残余回声抑制)
 *   3. Comfort Noise — 舒适噪声注入，避免音乐噪声
 *
 * FFT: 使用 kiss_fft (kiss_fftr)
 */

#ifndef WEBRTC_AEC_H
#define WEBRTC_AEC_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * Constants (from aec_core.c / aec_core_internal.h)
 * ================================================================ */

#define WAEC_SAMPLE_RATE     16000
#define WAEC_FRAME_LEN       80       /* 10ms at 8kHz */
#define WAEC_PART_LEN        64       /* processing partition */
#define WAEC_PART_LEN2       128      /* FFT length */
#define WAEC_PART_LEN1       65       /* unique FFT bins (PART_LEN + 1) */

#define WAEC_NORMAL_PARTS    12
#define WAEC_EXTENDED_PARTS  32

/* NLP modes */
#define WAEC_NLP_CONSERVATIVE  0
#define WAEC_NLP_MODERATE      1
#define WAEC_NLP_AGGRESSIVE    2

/* ================================================================
 * WebRTC AEC 结构体
 * ================================================================ */

typedef struct {
    /* --- 参数 --- */
    int   sr;                    /* 采样率 */
    int   nlp_mode;              /* NLP 模式 0/1/2 */
    int   extended_filter;       /* 是否使用扩展滤波器 (32 partitions) */
    int   mult;                  /* sr / 8000 (or 2 for 32kHz) */
    int   num_partitions;        /* 12 or 32 */

    float normal_mu;
    float normal_error_threshold;

    /* --- PBFDAF 状态 --- */
    float *xfBuf;                /* [2][num_partitions * PART_LEN1] 远端频域环形缓冲 */
    int    xfBufBlockPos;

    float *wfBuf;                /* [2][num_partitions * PART_LEN1] 自适应滤波器权重 */

    float  dBuf[WAEC_PART_LEN2]; /* 近端时域缓冲 */
    float  eBuf[WAEC_PART_LEN2]; /* 误差时域缓冲 */
    float  outBuf[WAEC_PART_LEN];/* 输出重叠缓冲 */

    /* --- NLP 状态 --- */
    float *xfwBuf;               /* [num_partitions][2][PART_LEN1] 加窗远端频域缓冲 */

    float  xPow[WAEC_PART_LEN1]; /* 远端功率谱 */
    float  dPow[WAEC_PART_LEN1]; /* 近端功率谱 */

    float  dMinPow[WAEC_PART_LEN1];
    float  dInitMinPow[WAEC_PART_LEN1];
    float *noisePow;             /* 指向 dInitMinPow 或 dMinPow */
    int    noiseEstCtr;

    /* 相干性估计 */
    float  sde[WAEC_PART_LEN1 * 2]; /* [PART_LEN1][2] */
    float  sxd[WAEC_PART_LEN1 * 2]; /* [PART_LEN1][2] */
    float  sx[WAEC_PART_LEN1];
    float  sd[WAEC_PART_LEN1];
    float  se[WAEC_PART_LEN1];

    float  hNs[WAEC_PART_LEN1];
    float  hNlFbMin;
    float  hNlFbLocalMin;
    float  hNlXdAvgMin;
    int    hNlNewMin;
    int    hNlMinCtr;
    float  overDrive;
    float  overDriveSm;
    int    delayIdx;

    int    stNearState;
    int    echoState;
    int    divergeState;

    /* --- 平滑系数 --- */
    float  gCoh[2];              /* [0]=slow, [1]=fast */
    float  minOverDrive[3];
    int    prefBandSize;
    int    minPrefBand;

    /* --- 延迟估计 --- */
    int    delayEstCtr;

    /* --- 随机数种子 --- */
    uint32_t seed;

    /* --- FFT 计划 (kiss_fft) --- */
    void  *fft_cfg;              /* kiss_fftr_cfg for 128-point */
    void  *ifft_cfg;
} WebRTCAEC;

/* ================================================================
 * API
 * ================================================================ */

/**
 * 创建 WebRTC AEC 实例
 *
 * @param sr              采样率 (8000/16000/32000/48000)
 * @param nlp_mode        NLP 模式 (0=conservative, 1=moderate, 2=aggressive)
 * @param extended_filter 是否使用扩展滤波器 (32 partitions)
 * @return                AEC 实例，失败返回 NULL
 */
WebRTCAEC *webrtc_aec_create(int sr, int nlp_mode, int extended_filter);

/**
 * 销毁 WebRTC AEC 实例
 */
void webrtc_aec_destroy(WebRTCAEC *aec);

/**
 * 重置 WebRTC AEC 状态
 */
void webrtc_aec_reset(WebRTCAEC *aec);

/**
 * 处理完整信号 (离线模式)
 *
 * 自动做延迟对齐，然后逐块处理。
 *
 * @param aec       AEC 实例
 * @param x         远端参考信号 (float, [-1,1])
 * @param d         近端麦克风信号 (float, [-1,1])
 * @param len_x     远端信号长度
 * @param len_d     近端信号长度
 * @param e_out     输出: 回声消除后的信号 (需预分配足够空间)
 * @param delay_out 输出: 估计的延迟 (samples)，可为 NULL
 * @return          输出样本数
 */
int webrtc_aec_process(WebRTCAEC *aec,
                       const float *x, const float *d,
                       int len_x, int len_d,
                       float *e_out, int *delay_out);

/**
 * 计算 ERLE (Echo Return Loss Enhancement)
 *
 * @param d    近端信号
 * @param e    误差/输出信号
 * @param len  信号长度
 * @return     ERLE (dB)
 */
float webrtc_aec_erle(const float *d, const float *e, int len);

/**
 * 计算逐块 ERLE
 *
 * @param d           近端信号
 * @param e           误差/输出信号
 * @param len         信号长度
 * @param block_size  块大小 (通常 64)
 * @param erle_out    输出 ERLE 数组
 * @return            输出块数
 */
int webrtc_aec_erle_per_block(const float *d, const float *e,
                              int len, int block_size,
                              float *erle_out);

#ifdef __cplusplus
}
#endif

#endif /* WEBRTC_AEC_H */

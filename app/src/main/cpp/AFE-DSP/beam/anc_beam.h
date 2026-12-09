/**
 * anc_beam.h — 双麦克风波束成形 (Beamforming)
 *
 * 算法: 频域 delay-and-sum + 相位一致性空间滤波
 * 目标: 增强麦克法线 ±30° 内的音频信号，抑制侧向噪声
 *
 * 麦克间距: d = 14.5cm, 空间混叠频率 f_alias = c/(2d) ≈ 1183Hz
 * FFT引擎:  FFTW3 (double 精度, 与 HRIR.cpp 一致)
 *
 * 原理:
 *   1) STFT 将双路时域信号变换到频域
 *   2) 对每个频率 bin k 施加相位补偿 exp(+j·φ_k),
 *      其中 φ_k = 2π·k·d·sin(θ)·fs / (N·c), 使目标方向信号同相叠加
 *   3) 计算实测相位差与目标方向期望相位差的偏差 R(k)
 *   4) 施加空间增益 G(k) = [cos(π/2 · min(R(k),1))]^exp
 *   5) IFFT + overlap-add 重建时域信号
 *
 * 2-mic 物理限制:
 *   低频 (f << f_alias ≈ 1183Hz) 相位差极小, 空间滤波效果有限;
 *   高频 (f > f_alias) 出现空间混叠, 需额外处理。
 *   本实现覆盖全频段, 在中高频段 (500Hz–4kHz) 效果最佳。
 */

#ifndef KWS_SYSTEM_ANC_BEAM_H
#define KWS_SYSTEM_ANC_BEAM_H

#include <stdint.h>

#include "FFT/fftw3/fftw3.h"
#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * 默认参数
 * ================================================================ */

#define BEAM_FFT_SIZE        512    /* FFT 点数 */
#define BEAM_HOP_SIZE        128    /* 帧移 (75% overlap) */
#define BEAM_SPEED_OF_SOUND  343.0f /* 声速 m/s */
#define BEAM_MIC_SPACING     0.145f /* 麦克间距 14.5cm */
#define BEAM_SAMPLE_RATE     16000  /* 采样率 */
#define BEAM_TARGET_ANGLE    30.0f  /* 目标增强角度 ±30° */
#define BEAM_GAIN_EXPONENT   2.0f   /* 空间增益指数 (越大抑制越强) */
#define BEAM_GAIN_FLOOR      0.05f  /* 增益下限 (防止完全静音) */

/* ================================================================
 * AudioBeam 结构体
 * ================================================================ */

typedef struct {
    /* --- 参数 --- */
    uint32_t fft_size;           /* FFT 点数 (512) */
    uint32_t hop_size;           /* 帧移 (128) */
    uint32_t sample_rate;        /* 采样率 (16000) */
    float    mic_spacing;        /* 麦克间距 (0.145m) */
    float    target_angle_deg;   /* 目标方向角度 (30°) */
    float    gain_exponent;      /* 空间增益指数 */
    float    gain_floor;         /* 增益下限 */
    float    speed_of_sound;     /* 声速 (343 m/s) */

    /* --- FFTW3 计划和缓冲区 (double 精度, 与 HRIR.cpp 一致) --- */
    fftw_complex *fft_buf1;      /* mic1 频域缓冲 [fft_size] (in-place R2C/C2R) */
    fftw_complex *fft_buf2;      /* mic2 频域缓冲 [fft_size] */
    fftw_complex *fft_buf_y;     /* beamformer 频域输出 [fft_size] */
    fftw_plan     plan_fwd1;     /* mic1 正向 R2C FFT plan */
    fftw_plan     plan_fwd2;     /* mic2 正向 R2C FFT plan */
    fftw_plan     plan_inv;      /* 逆向 C2R FFT plan */

    /* --- 窗函数和预计算 --- */
    double *window;              /* Hann 窗 [fft_size] */
    double *phase_comp_sin;      /* 相位补偿 sin 表 [n_freq] */
    double *phase_comp_cos;      /* 相位补偿 cos 表 [n_freq] */

    /* --- overlap-add 状态 --- */
    double *overlap;             /* 重叠缓冲区 [fft_size] */

    /* --- 统计 --- */
    uint32_t frame_count;        /* 已处理帧数 */
} AudioBeam;

/* ================================================================
 * API
 * ================================================================ */

/**
 * 创建 AudioBeam 实例
 *
 * @param sample_rate   采样率 (默认 16000)
 * @param mic_spacing   麦克间距米 (默认 0.145)
 * @param target_deg    目标增强角度 (默认 30.0)
 * @return              AudioBeam 实例，失败返回 NULL
 */
AudioBeam *beam_create(uint32_t sample_rate, float mic_spacing, float target_deg);

/**
 * 销毁 AudioBeam 实例
 */
void beam_destroy(void *beam);

/**
 * 重置 overlap-add 状态
 */
void beam_reset(void *beam);

/**
 * 处理一帧双麦克音频 (STFT beamforming + overlap-add)
 *
 * @param beam   AudioBeam 实例
 * @param mic1   麦克风1 信号 [hop_size]
 * @param mic2   麦克风2 信号 [hop_size]
 * @param out    输出信号 [hop_size]
 * @param n      帧长 (必须 == hop_size)
 */
void beam_process_frame(void *hdr, const float *mic1, const float *mic2, float *out, uint32_t n);

#ifdef __cplusplus
}
#endif

#endif /* KWS_SYSTEM_ANC_BEAM_H */

/**
 * anc_beam.c — 双麦克风波束成形 (Beamforming) 实现
 *
 * 频域 delay-and-sum + 相位一致性空间滤波
 * 使用 FFTW3 (double 精度), overlap-add 重建
 *
 * 麦克间距 d = 14.5cm, 采样率 16kHz
 * 目标: 增强法线 ±30° 内信号
 *
 * 算法流程 (每帧 hop_size 样本):
 *   1. 加 Hann 窗 → FFT (R2C)
 *   2. 相位补偿: Y(k) = 0.5·[X1(k) + X2(k)·e^{j·φ_k}]
 *      φ_k = 2π·k·d·sin(θ)·fs / (N·c)   (延迟求和波束)
 *   3. 空间增益: Δφ(k) = ∠X1(k) - ∠X2(k)
 *      R(k) = |Δφ(k)| / φ_target(k)      (相位偏差归一化)
 *      G(k) = max(gain_floor, cos(π/2·min(R,1))^exp)
 *      Y(k) *= G(k)                        (二次滤波)
 *   4. IFFT (C2R) → overlap-add 重建
 *
 * 性能: FFT 512点 ~50us/frame, 总计 ~100us/frame @ 16kHz
 */

#include "anc_beam.h"
#include "FFT/fftw3/fftw3.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define TAG "XCX BEAM: "

#ifdef __ANDROID__
#include <android/log.h>
#define ALOGD(fmt, ...) __android_log_print(ANDROID_LOG_DEBUG, TAG, fmt, ##__VA_ARGS__)
#else
#define ALOGD(fmt, ...) do { printf(fmt "\n", ##__VA_ARGS__); } while(0)
#endif

/* ================================================================
 * 辅助: 检查是否为2的幂
 * ================================================================ */
static int is_power_of_2(uint32_t n)
{
    return n > 0 && (n & (n - 1)) == 0;
}

/* ================================================================
 * beam_create — 创建 AudioBeam 实例
 * ================================================================ */
AudioBeam *beam_create(uint32_t sample_rate, float mic_spacing, float target_deg)
{
    AudioBeam *beam = (AudioBeam *)calloc(1, sizeof(AudioBeam));
    if (!beam) return NULL;

    /* 参数 */
    beam->fft_size         = BEAM_FFT_SIZE;
    beam->hop_size         = BEAM_HOP_SIZE;
    beam->sample_rate      = sample_rate  > 0 ? sample_rate  : BEAM_SAMPLE_RATE;
    beam->mic_spacing      = mic_spacing  > 0 ? mic_spacing  : BEAM_MIC_SPACING;
    beam->target_angle_deg = target_deg   > 0 ? target_deg   : BEAM_TARGET_ANGLE;
    beam->gain_exponent    = BEAM_GAIN_EXPONENT;
    beam->gain_floor       = BEAM_GAIN_FLOOR;
    beam->speed_of_sound   = BEAM_SPEED_OF_SOUND;

    if (!is_power_of_2(beam->fft_size)) {
        ALOGD("ERROR: fft_size must be power of 2, got %u", beam->fft_size);
        goto error;
    }

    uint32_t N = beam->fft_size;
    uint32_t n_freq = N / 2 + 1;   /* R2C 频域 bin 数 */

    /* ----------------------------------------------------------
     * FFTW3 缓冲区: in-place R2C/C2R
     *   fftw_complex = double[2], fft_size 个复数元素
     *   R2C 使用 [0..N/2], C2R 使用 [0..N-1] (in-place)
     * ---------------------------------------------------------- */
    beam->fft_buf1 = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * N);
    beam->fft_buf2 = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * N);
    beam->fft_buf_y = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * N);
    if (!beam->fft_buf1 || !beam->fft_buf2 || !beam->fft_buf_y)
        goto error;

    /* ----------------------------------------------------------
     * FFTW3 plans (in-place):
     *   R2C: double[N] → fftw_complex[N/2+1] (复用同一缓冲)
     *   C2R: fftw_complex[N/2+1] → double[N] (复用同一缓冲)
     * ---------------------------------------------------------- */
    beam->plan_fwd1 = fftw_plan_dft_r2c_1d(N, (double *)beam->fft_buf1,
                                            beam->fft_buf1, FFTW_ESTIMATE);
    beam->plan_fwd2 = fftw_plan_dft_r2c_1d(N, (double *)beam->fft_buf2,
                                            beam->fft_buf2, FFTW_ESTIMATE);
    beam->plan_inv  = fftw_plan_dft_c2r_1d(N, beam->fft_buf_y,
                                           (double *)beam->fft_buf_y, FFTW_ESTIMATE);
    if (!beam->plan_fwd1 || !beam->plan_fwd2 || !beam->plan_inv)
        goto error;

    /* ----------------------------------------------------------
     * Hann 窗
     * ---------------------------------------------------------- */
    beam->window = (double *)malloc(sizeof(double) * N);
    if (!beam->window) goto error;
    for (uint32_t i = 0; i < N; i++) {
        beam->window[i] = 0.5 * (1.0 - cos(2.0 * M_PI * i / (N - 1)));
    }

    /* ----------------------------------------------------------
     * 相位补偿系数 (delay-and-sum steering)
     *
     * φ_k = 2π · k · d · sin(θ) · fs / (N · c)
     * 预计算 sin(φ_k) 和 cos(φ_k) 用于频域旋转
     * ---------------------------------------------------------- */
    beam->phase_comp_sin = (double *)malloc(sizeof(double) * n_freq);
    beam->phase_comp_cos = (double *)malloc(sizeof(double) * n_freq);
    if (!beam->phase_comp_sin || !beam->phase_comp_cos)
        goto error;

    double theta = beam->target_angle_deg * M_PI / 180.0;
    double sin_theta = sin(theta);
    /* φ_k = 2π · k · d · sin(θ) · fs / (N · c) */
    double phase_per_bin = 2.0 * M_PI * beam->mic_spacing * sin_theta
                           * beam->sample_rate / ((double)N * beam->speed_of_sound);

    for (uint32_t k = 0; k < n_freq; k++) {
        double phi = k * phase_per_bin;
        beam->phase_comp_sin[k] = sin(phi);
        beam->phase_comp_cos[k] = cos(phi);
    }

    /* ----------------------------------------------------------
     * overlap-add 缓冲区
     * ---------------------------------------------------------- */
    beam->overlap = (double *)calloc(N, sizeof(double));
    if (!beam->overlap) goto error;

    beam->frame_count = 0;

    ALOGD("beam_create: sr=%u, d=%.3fm, θ=±%.1f°, N=%u, hop=%u, f_alias=%.0fHz, φ_max=%.2frad",
          beam->sample_rate, beam->mic_spacing, beam->target_angle_deg,
          N, beam->hop_size,
          beam->speed_of_sound / (2.0f * beam->mic_spacing),
          n_freq > 1 ? (n_freq - 1) * phase_per_bin : 0.0);

    return beam;

error:
    beam_destroy(beam);
    return NULL;
}

/* ================================================================
 * beam_destroy — 销毁 AudioBeam 实例
 * ================================================================ */
void beam_destroy(void *hdr)
{
    AudioBeam *beam = (AudioBeam *) hdr;
    if (!beam) return;

    if (beam->plan_fwd1) fftw_destroy_plan(beam->plan_fwd1);
    if (beam->plan_fwd2) fftw_destroy_plan(beam->plan_fwd2);
    if (beam->plan_inv)  fftw_destroy_plan(beam->plan_inv);

    if (beam->fft_buf1) fftw_free(beam->fft_buf1);
    if (beam->fft_buf2) fftw_free(beam->fft_buf2);
    if (beam->fft_buf_y) fftw_free(beam->fft_buf_y);

    if (beam->window)         free(beam->window);
    if (beam->phase_comp_sin) free(beam->phase_comp_sin);
    if (beam->phase_comp_cos) free(beam->phase_comp_cos);
    if (beam->overlap)        free(beam->overlap);

    free(beam);
}

/* ================================================================
 * beam_reset — 重置 overlap-add 状态
 * ================================================================ */
void beam_reset(void*hdr)
{
    AudioBeam *beam = (AudioBeam *) hdr;
    if (!beam) return;
    if (beam->overlap) memset(beam->overlap, 0, sizeof(double) * beam->fft_size);
    beam->frame_count = 0;
}

/* ================================================================
 * beam_process_frame — 处理一帧双麦克音频
 *
 * STFT-domain beamforming + overlap-add
 * ================================================================ */
void beam_process_frame(void *hdr, const float *mic1, const float *mic2,
                        float *out, uint32_t n)
{
    AudioBeam *beam = (AudioBeam *) hdr;
    if (!beam || !mic1 || !mic2 || !out) return;

    uint32_t N      = beam->fft_size;
    uint32_t hop    = beam->hop_size;
    uint32_t n_freq = N / 2 + 1;

    double *buf1  = (double *)beam->fft_buf1;   /* mic1 时域/频域 in-place */
    double *buf2  = (double *)beam->fft_buf2;   /* mic2 时域/频域 in-place */
    double *buf_y = (double *)beam->fft_buf_y;  /* 输出时域/频域 in-place */

    float gain_exp   = beam->gain_exponent;
    float gain_floor = beam->gain_floor;

    /* ============================================================
     * 1. 加窗 + 复制到 FFTW 缓冲区 (float → double)
     *    剩余部分零填充
     * ============================================================ */
    uint32_t copy_len = (n < N) ? n : N;
    for (uint32_t i = 0; i < copy_len; i++) {
        buf1[i] = (double)(mic1[i] * beam->window[i]);
        buf2[i] = (double)(mic2[i] * beam->window[i]);
    }
    for (uint32_t i = copy_len; i < N; i++) {
        buf1[i] = 0.0;
        buf2[i] = 0.0;
    }

    /* ============================================================
     * 2. FFT: 时域 → 频域 (R2C, in-place)
     *    输出: fft_buf[0..N/2] = {re,im} 对
     * ============================================================ */
    fftw_execute(beam->plan_fwd1);
    fftw_execute(beam->plan_fwd2);

    /* ============================================================
     * 3. 频域波束成形
     *
     *    对每个频率 bin k:
     *    a) delay-and-sum (相位对齐求和):
     *       Y(k) = 0.5 · [X1(k) + X2(k) · e^{j·φ_k}]
     *       φ_k = 2π·k·d·sin(θ)·fs / (N·c)
     *
     *    b) 相位一致性空间滤波:
     *       Δφ = ∠X1 - ∠X2 (实测相位差)
     *       φ_target(k) = k · 2π·d·sin(θ)·fs/(N·c) (期望相位差)
     *       R = |Δφ| / φ_target  (归一化偏差, φ_target < 0.01 时跳过)
     *       G = max(gain_floor, cos(π/2 · min(R, 1))^exp)
     *       Y(k) *= G
     * ============================================================ */
    /* k=0: DC 分量, 无相位差, 简单求和 */
    {
        buf_y[0] = 0.5 * (buf1[0] + buf2[0]);
    }

    /* k = 1 .. N/2-1: 中间频率 bins */
    for (uint32_t k = 1; k < n_freq - 1; k++) {
        /* --- 读取 X1(k), X2(k) --- */
        double re1 = buf1[2 * k];
        double im1 = buf1[2 * k + 1];
        double re2 = buf2[2 * k];
        double im2 = buf2[2 * k + 1];

        /* --- a) delay-and-sum: 对齐求和 --- */
        double cs = beam->phase_comp_cos[k];
        double sn = beam->phase_comp_sin[k];
        /* X2 rotated: X2 · e^{jφ_k} = (re2·cs - im2·sn) + j(re2·sn + im2·cs) */
        double y_re = 0.5 * (re1 + re2 * cs - im2 * sn);
        double y_im = 0.5 * (im1 + re2 * sn + im2 * cs);

        /* --- b) 相位一致性空间滤波 --- */
        /* 实测相位差: Δφ = ∠X1 - ∠X2 */
        double phase1 = atan2(im1, re1);
        double phase2 = atan2(im2, re2);
        double delta_phase = phase1 - phase2;
        /* 归一化到 [-π, π] */
        while (delta_phase >  M_PI) delta_phase -= 2.0 * M_PI;
        while (delta_phase < -M_PI) delta_phase += 2.0 * M_PI;

        /* 期望相位差: φ_target(k) = phase_per_bin * k */
        double phi_target = k * 2.0 * M_PI * beam->mic_spacing
                            * sin(beam->target_angle_deg * M_PI / 180.0)
                            * beam->sample_rate
                            / ((double)N * beam->speed_of_sound);

        /* 空间增益 */
        double G;
        if (phi_target < 0.01) {
            /* 低频: 相位差太小无法分辨方向, 不做空间滤波 */
            G = 1.0;
        } else {
            double R = fabs(delta_phase) / phi_target;
            if (R > 1.0) R = 1.0;
            /* G = [cos(π/2 · R)]^exp */
            G = pow(cos(0.5 * M_PI * R), gain_exp);
            if (G < gain_floor) G = gain_floor;
        }

        buf_y[2 * k]     = y_re * G;
        buf_y[2 * k + 1] = y_im * G;
    }

    /* k = N/2: Nyquist bin (R2C Nyquist: imag = 0) */
    {
        buf_y[N]     = 0.5 * (buf1[N] + buf2[N]);
        buf_y[N + 1] = 0.0;
    }

    /* ============================================================
     * 4. IFFT: 频域 → 时域 (C2R, in-place)
     *    FFTW3 C2R 会覆盖输入缓冲, 输出在 buf_y[0..N-1]
     * ============================================================ */
    fftw_execute(beam->plan_inv);

    /* ============================================================
     * 5. overlap-add 重建 + 归一化
     *
     *    FFTW3 IFFT 不做归一化, 需手动 /N
     *    overlap 缓冲区存放上一帧 IFFT 尾部 [hop..N) 的叠加残余
     * ============================================================ */
    double inv_N = 1.0 / (double)N;

    /* 输出当前帧: overlap[0..hop-1] + IFFT[0..hop-1] */
    for (uint32_t i = 0; i < hop; i++) {
        out[i] = (float)(buf_y[i] * inv_N + beam->overlap[i]);
    }

    /* 更新 overlap: shift + add
     * 新 overlap[i] = 旧overlap[i+hop] + IFFT[i+hop]/N  (i = 0..remain-1)
     * 新 overlap[i] = 0                                    (i = remain..N-1)
     *
     * 先读旧 overlap 再写, 避免 in-place 冲突
     */
    uint32_t remain = N - hop;
    for (uint32_t i = 0; i < remain; i++) {
        beam->overlap[i] = beam->overlap[i + hop] + buf_y[i + hop] * inv_N;
    }
    for (uint32_t i = remain; i < N; i++) {
        beam->overlap[i] = 0.0;
    }

    beam->frame_count++;
}

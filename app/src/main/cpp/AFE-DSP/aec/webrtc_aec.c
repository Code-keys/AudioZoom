/**
 * webrtc_aec.c — WebRTC AEC (PBFDAF + NLP) C 实现
 *
 * 忠实移植自:
 *   webrtc/modules/audio_processing/aec/aec_core.c
 *   webrtc/modules/audio_processing/aec/echo_cancellation.c
 *
 * FFT: kiss_fft (kiss_fftr for 128-point real FFT)
 *
 * 编译示例:
 *   gcc -O2 -Wall -I../kiss_fft -o webrtc_aec_demo \
 *       webrtc_aec.c webrtc_aec_demo.c ../kiss_fft/kiss_fft.c ../kiss_fft/kiss_fftr.c -lm
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "webrtc_aec.h"
#include "FFT/kiss_fft/kiss_fftr.h"

/* ================================================================
 * sqrt(Hanning) window, 65 points (from aec_core.c)
 * ================================================================ */

static const float sqrtHanning[65] = {
    0.00000000000000f, 0.02454122852291f, 0.04906767432742f, 0.07356456359967f,
    0.09801714032956f, 0.12241067519922f, 0.14673047445536f, 0.17096188876030f,
    0.19509032201613f, 0.21910124015687f, 0.24298017990326f, 0.26671275747490f,
    0.29028467725446f, 0.31368174039889f, 0.33688985339222f, 0.35989503653499f,
    0.38268343236509f, 0.40524131400499f, 0.42755509343028f, 0.44961132965461f,
    0.47139673682600f, 0.49289819222978f, 0.51410274419322f, 0.53499761988710f,
    0.55557023301960f, 0.57580819141785f, 0.59569930449243f, 0.61523159058063f,
    0.63439328416365f, 0.65317284295378f, 0.67155895484702f, 0.68954054473707f,
    0.70710678118655f, 0.72424708295147f, 0.74095112535496f, 0.75720884650648f,
    0.77301045336274f, 0.78834642762661f, 0.80320753148064f, 0.81758481315158f,
    0.83146961230255f, 0.84485356524971f, 0.85772861000027f, 0.87008699110871f,
    0.88192126434835f, 0.89322430119552f, 0.90398929312344f, 0.91420975570353f,
    0.92387953251129f, 0.93299279883474f, 0.94154406518302f, 0.94952818059304f,
    0.95694033573221f, 0.96377606579544f, 0.97003125319454f, 0.97570213003853f,
    0.98078528040323f, 0.98527764238894f, 0.98917650996478f, 0.99247953459871f,
    0.99518472667220f, 0.99729045667869f, 0.99879545620517f, 0.99969881869620f,
    1.00000000000000f,
};

/* weightCurve for NLP subband weighting (from aec_core.c) */
static const float weightCurve[65] = {
    0.0000f, 0.1000f, 0.1378f, 0.1535f, 0.1655f, 0.1756f, 0.1845f, 0.1926f,
    0.2000f, 0.2069f, 0.2134f, 0.2195f, 0.2254f, 0.2309f, 0.2363f, 0.2414f,
    0.2464f, 0.2512f, 0.2558f, 0.2604f, 0.2648f, 0.2690f, 0.2732f, 0.2773f,
    0.2813f, 0.2852f, 0.2890f, 0.2927f, 0.2964f, 0.3000f, 0.3035f, 0.3070f,
    0.3104f, 0.3138f, 0.3171f, 0.3204f, 0.3236f, 0.3268f, 0.3299f, 0.3330f,
    0.3360f, 0.3390f, 0.3420f, 0.3449f, 0.3478f, 0.3507f, 0.3535f, 0.3563f,
    0.3591f, 0.3619f, 0.3646f, 0.3673f, 0.3699f, 0.3726f, 0.3752f, 0.3777f,
    0.3803f, 0.3828f, 0.3854f, 0.3878f, 0.3903f, 0.3928f, 0.3952f, 0.3976f,
    0.4000f,
};

/* overDriveCurve for NLP frequency-dependent overdrive (from aec_core.c) */
static const float overDriveCurve[65] = {
    1.0000f, 1.1250f, 1.1768f, 1.2165f, 1.2500f, 1.2795f, 1.3062f, 1.3307f,
    1.3536f, 1.3750f, 1.3953f, 1.4146f, 1.4330f, 1.4507f, 1.4677f, 1.4841f,
    1.5000f, 1.5154f, 1.5303f, 1.5449f, 1.5590f, 1.5728f, 1.5863f, 1.5995f,
    1.6124f, 1.6250f, 1.6374f, 1.6495f, 1.6614f, 1.6731f, 1.6847f, 1.6960f,
    1.7071f, 1.7181f, 1.7289f, 1.7395f, 1.7500f, 1.7603f, 1.7706f, 1.7806f,
    1.7906f, 1.8004f, 1.8101f, 1.8197f, 1.8292f, 1.8385f, 1.8478f, 1.8570f,
    1.8660f, 1.8750f, 1.8839f, 1.8927f, 1.9014f, 1.9100f, 1.9186f, 1.9270f,
    1.9354f, 1.9437f, 1.9520f, 1.9601f, 1.9682f, 1.9763f, 1.9843f, 1.9922f,
    2.0000f,
};

/* Target suppression levels for NLP modes (log domain) */
static const float kTargetSupp[3] = { -6.9f, -11.5f, -18.4f };

/* Min overdrive per mode */
static const float kNormalMinOverDrive[3]  = { 1.0f, 2.0f, 5.0f };
static const float kExtendedMinOverDrive[3] = { 3.0f, 6.0f, 15.0f };

/* Smoothing coefficients [mult-1][0=slow, 1=fast] */
static const float kNormalSmoothing[2][2]  = { {0.9f, 0.1f}, {0.93f, 0.07f} };
static const float kExtendedSmoothing[2][2] = { {0.9f, 0.1f}, {0.92f, 0.08f} };

#define kPrefBandSize 24

/* ================================================================
 * 辅助宏
 * ================================================================ */

#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define CLAMP(x, lo, hi) ((x) < (lo) ? (lo) : ((x) > (hi) ? (hi) : (x)))

/* ================================================================
 * 简易延迟估计器 (交叉相关)
 * ================================================================ */

static int estimate_delay(const float *x, const float *d, int len, int sr)
{
    int max_lag = sr / 10;  /* 100ms */
    if (len < 100) return 0;

    /* 降采样加速 */
    int ds = len / 4000;
    if (ds < 1) ds = 1;
    int n_ds = len / ds;
    if (n_ds < 50) return 0;

    /* 搜索最佳延迟 */
    float best_corr = 0;
    int best_lag = 0;

    for (int lag = -max_lag; lag <= max_lag; lag += ds) {
        double corr = 0;
        double ex = 0;
        double ed = 0;
        int count = 0;
        for (int i = 0; i < n_ds; i++) {
            int idx_x = i * ds;
            int idx_d = idx_x + lag;
            if (idx_d < 0 || idx_d >= len) continue;
            float xv = x[idx_x];
            float dv = d[idx_d];
            corr += (double)xv * dv;
            ex += (double)xv * xv;
            ed += (double)dv * dv;
            count++;
        }
        double norm = sqrt(ex * ed) + 1e-10;
        float nc = (float)(corr / norm);
        if (nc > best_corr) {
            best_corr = nc;
            best_lag = lag;
        }
    }
    return best_lag;
}

/* ================================================================
 * FFT helpers (kiss_fft wrappers)
 * ================================================================ */

/**
 * 128-point real FFT → Ooura interleaved format:
 * [Re0, ReN/2, Re1, Im1, Re2, Im2, ...]
 */
static void rdft_forward(WebRTCAEC *aec, const float *time_in, float *out)
{
    kiss_fft_cpx freq[WAEC_PART_LEN1];
    kiss_fftr((kiss_fftr_cfg)aec->fft_cfg, time_in, freq);

    out[0] = freq[0].r;
    out[1] = freq[WAEC_PART_LEN].r;
    for (int i = 1; i < WAEC_PART_LEN; i++) {
        out[2 * i]     = freq[i].r;
        out[2 * i + 1] = freq[i].i;
    }
}

/**
 * Inverse: Ooura interleaved → 128-point real IFFT
 */
static void rdft_inverse(WebRTCAEC *aec, const float *in, float *time_out)
{
    kiss_fft_cpx freq[WAEC_PART_LEN1];
    freq[0].r = in[0];              freq[0].i = 0;
    freq[WAEC_PART_LEN].r = in[1]; freq[WAEC_PART_LEN].i = 0;
    for (int i = 1; i < WAEC_PART_LEN; i++) {
        freq[i].r = in[2 * i];
        freq[i].i = in[2 * i + 1];
    }
    kiss_fftri((kiss_fftr_cfg)aec->ifft_cfg, freq, time_out);

    /* kiss_fftri in float mode returns N * true_inverse (C_FIXDIV is NOOP).
     * Normalize by 1/N to match numpy's irfft behavior. */
    float inv_n = 1.0f / WAEC_PART_LEN2;
    for (int i = 0; i < WAEC_PART_LEN2; i++) {
        time_out[i] *= inv_n;
    }
}

/**
 * 时域 → 频域 (re, im 分离)
 */
static void time_to_frequency(WebRTCAEC *aec, const float *time_data,
                              int window, float *freq_re, float *freq_im)
{
    float x[WAEC_PART_LEN2];
    memcpy(x, time_data, sizeof(float) * WAEC_PART_LEN2);

    if (window) {
        for (int i = 0; i < WAEC_PART_LEN; i++) {
            x[i] *= sqrtHanning[i];
            x[WAEC_PART_LEN + i] *= sqrtHanning[WAEC_PART_LEN - i];
        }
    }

    float fft_out[WAEC_PART_LEN2];
    rdft_forward(aec, x, fft_out);

    freq_im[0] = 0;
    freq_im[WAEC_PART_LEN] = 0;
    freq_re[0] = fft_out[0];
    freq_re[WAEC_PART_LEN] = fft_out[1];
    for (int i = 1; i < WAEC_PART_LEN; i++) {
        freq_re[i] = fft_out[2 * i];
        freq_im[i] = fft_out[2 * i + 1];
    }
}

/* ================================================================
 * 创建 / 销毁 / 重置
 * ================================================================ */

WebRTCAEC *webrtc_aec_create(int sr, int nlp_mode, int extended_filter)
{
    WebRTCAEC *aec = (WebRTCAEC *)calloc(1, sizeof(WebRTCAEC));
    if (!aec) return NULL;

    aec->sr = sr;
    aec->nlp_mode = CLAMP(nlp_mode, 0, 2);
    aec->extended_filter = extended_filter;
    aec->mult = sr / 8000;
    if (sr == 32000) aec->mult = 2;
    if (aec->mult < 1) aec->mult = 1;
    if (aec->mult > 6) aec->mult = 6;

    if (extended_filter) {
        aec->normal_mu = 0.4f;
        aec->normal_error_threshold = 1.0e-6f;
    } else if (sr == 8000) {
        aec->normal_mu = 0.6f;
        aec->normal_error_threshold = 2e-6f;
    } else {
        aec->normal_mu = 0.5f;
        aec->normal_error_threshold = 1.5e-6f;
    }

    aec->num_partitions = extended_filter ? WAEC_EXTENDED_PARTS : WAEC_NORMAL_PARTS;
    int N = aec->num_partitions;

    /* 平滑系数 */
    int mi = aec->mult - 1;
    if (mi < 0) mi = 0;
    if (mi > 1) mi = 1;
    if (extended_filter) {
        aec->gCoh[0] = kExtendedSmoothing[mi][0];
        aec->gCoh[1] = kExtendedSmoothing[mi][1];
        memcpy(aec->minOverDrive, kExtendedMinOverDrive, sizeof(float) * 3);
    } else {
        aec->gCoh[0] = kNormalSmoothing[mi][0];
        aec->gCoh[1] = kNormalSmoothing[mi][1];
        memcpy(aec->minOverDrive, kNormalMinOverDrive, sizeof(float) * 3);
    }

    aec->prefBandSize = kPrefBandSize / aec->mult;
    if (aec->prefBandSize < 1) aec->prefBandSize = 1;
    aec->minPrefBand = 4 / aec->mult;
    if (aec->minPrefBand < 0) aec->minPrefBand = 0;

    /* 分配频域缓冲 */
    aec->xfBuf = (float *)calloc(2 * N * WAEC_PART_LEN1, sizeof(float));
    aec->wfBuf = (float *)calloc(2 * N * WAEC_PART_LEN1, sizeof(float));
    aec->xfwBuf = (float *)calloc(N * 2 * WAEC_PART_LEN1, sizeof(float));

    /* FFT plans */
    aec->fft_cfg  = kiss_fftr_alloc(WAEC_PART_LEN2, 0, NULL, NULL);
    aec->ifft_cfg = kiss_fftr_alloc(WAEC_PART_LEN2, 1, NULL, NULL);

    if (!aec->xfBuf || !aec->wfBuf || !aec->xfwBuf ||
        !aec->fft_cfg || !aec->ifft_cfg) {
        webrtc_aec_destroy(aec);
        return NULL;
    }

    webrtc_aec_reset(aec);
    return aec;
}

void webrtc_aec_destroy(WebRTCAEC *aec)
{
    if (!aec) return;
    free(aec->xfBuf);
    free(aec->wfBuf);
    free(aec->xfwBuf);
    if (aec->fft_cfg)  KISS_FFT_FREE(aec->fft_cfg);
    if (aec->ifft_cfg) KISS_FFT_FREE(aec->ifft_cfg);
    free(aec);
}

void webrtc_aec_reset(WebRTCAEC *aec)
{
    if (!aec) return;
    int N = aec->num_partitions;
    int sz = 2 * N * WAEC_PART_LEN1;

    memset(aec->xfBuf, 0, sz * sizeof(float));
    memset(aec->wfBuf, 0, sz * sizeof(float));
    memset(aec->xfwBuf, 0, N * 2 * WAEC_PART_LEN1 * sizeof(float));

    aec->xfBufBlockPos = 0;

    memset(aec->dBuf, 0, sizeof(aec->dBuf));
    memset(aec->eBuf, 0, sizeof(aec->eBuf));
    memset(aec->outBuf, 0, sizeof(aec->outBuf));

    memset(aec->xPow, 0, sizeof(aec->xPow));
    memset(aec->dPow, 0, sizeof(aec->dPow));

    for (int i = 0; i < WAEC_PART_LEN1; i++) {
        aec->dMinPow[i] = 1.0e6f;
        aec->dInitMinPow[i] = 0;
    }
    aec->noisePow = aec->dInitMinPow;
    aec->noiseEstCtr = 0;

    memset(aec->sde, 0, sizeof(aec->sde));
    memset(aec->sxd, 0, sizeof(aec->sxd));
    for (int i = 0; i < WAEC_PART_LEN1; i++) {
        aec->sx[i] = 1.0f;
        aec->sd[i] = 1.0f;
    }
    memset(aec->se, 0, sizeof(aec->se));

    memset(aec->hNs, 0, sizeof(aec->hNs));
    aec->hNlFbMin = 1.0f;
    aec->hNlFbLocalMin = 1.0f;
    aec->hNlXdAvgMin = 1.0f;
    aec->hNlNewMin = 0;
    aec->hNlMinCtr = 0;
    aec->overDrive = 2.0f;
    aec->overDriveSm = 2.0f;
    aec->delayIdx = 0;

    aec->stNearState = 0;
    aec->echoState = 0;
    aec->divergeState = 0;

    aec->delayEstCtr = 0;
    aec->seed = 777;
}

/* ================================================================
 * 随机数 (LCG, 与 Python 版一致)
 * ================================================================ */

static float rand_uniform(WebRTCAEC *aec)
{
    aec->seed = (aec->seed * 1103515245u + 12345u) & 0x7FFFFFFFu;
    /* 简单映射到 [0,1) */
    return (float)(aec->seed & 0xFFFF) / 65536.0f;
}

/* ================================================================
 * 处理单个 PART_LEN 块
 * ================================================================ */

static void process_block(WebRTCAEC *aec, const float *d_new,
                          const float *xf_re, const float *xf_im,
                          const float *xfw_re, const float *xfw_im,
                          float *output)
{
    int N = aec->num_partitions;
    int P1 = WAEC_PART_LEN1;
    int P2 = WAEC_PART_LEN2;
    int PL = WAEC_PART_LEN;

    /* Update dBuf */
    memcpy(aec->dBuf, aec->dBuf + PL, sizeof(float) * PL);
    memcpy(aec->dBuf + PL, d_new, sizeof(float) * PL);

    /* Near-end FFT (unwindowed) */
    float df_re[WAEC_PART_LEN1], df_im[WAEC_PART_LEN1];
    time_to_frequency(aec, aec->dBuf, 0, df_re, df_im);

    /* Power smoothing */
    for (int i = 0; i < P1; i++) {
        float far_spec = xf_re[i] * xf_re[i] + xf_im[i] * xf_im[i];
        aec->xPow[i] = 0.9f * aec->xPow[i] + 0.1f * N * far_spec;

        float near_spec = df_re[i] * df_re[i] + df_im[i] * df_im[i];
        aec->dPow[i] = 0.9f * aec->dPow[i] + 0.1f * near_spec;
    }

    /* Noise estimation (minimum statistics) */
    int noiseInitBlocks = 500 * aec->mult;
    float step = 0.1f;
    float ramp = 1.0002f;

    if (aec->noiseEstCtr > 50) {
        for (int i = 0; i < P1; i++) {
            if (aec->dPow[i] < aec->dMinPow[i]) {
                aec->dMinPow[i] = (aec->dPow[i] + step * (aec->dMinPow[i] - aec->dPow[i])) * ramp;
            } else {
                aec->dMinPow[i] *= ramp;
            }
        }
    }

    if (aec->noiseEstCtr < noiseInitBlocks) {
        aec->noiseEstCtr++;
        for (int i = 0; i < P1; i++) {
            if (aec->dMinPow[i] > aec->dInitMinPow[i]) {
                aec->dInitMinPow[i] = 0.999f * aec->dInitMinPow[i] + 0.001f * aec->dMinPow[i];
            } else {
                aec->dInitMinPow[i] = aec->dMinPow[i];
            }
        }
        aec->noisePow = aec->dInitMinPow;
    } else {
        aec->noisePow = aec->dMinPow;
    }

    /* Update xfBuf ring buffer position */
    aec->xfBufBlockPos--;
    if (aec->xfBufBlockPos < 0) aec->xfBufBlockPos = N - 1;

    int pos = aec->xfBufBlockPos * P1;
    memcpy(aec->xfBuf + pos, xf_re, sizeof(float) * P1);
    memcpy(aec->xfBuf + N * P1 + pos, xf_im, sizeof(float) * P1);

    /* Store windowed far-end in xfwBuf ring buffer */
    /* Shift xfwBuf: move all partitions up by 1 */
    memmove(aec->xfwBuf + 2 * P1, aec->xfwBuf,
            (N - 1) * 2 * P1 * sizeof(float));
    memcpy(aec->xfwBuf, xfw_re, sizeof(float) * P1);
    memcpy(aec->xfwBuf + P1, xfw_im, sizeof(float) * P1);

    /* ---- FilterFar: partitioned convolution ---- */
    float yf_re[WAEC_PART_LEN1] = {0};
    float yf_im[WAEC_PART_LEN1] = {0};

    for (int i = 0; i < N; i++) {
        int xPos = (i + aec->xfBufBlockPos) * P1;
        if (i + aec->xfBufBlockPos >= N) xPos -= N * P1;
        int wPos = i * P1;

        for (int j = 0; j < P1; j++) {
            float xr = aec->xfBuf[xPos + j];
            float xi = aec->xfBuf[N * P1 + xPos + j];
            float wr = aec->wfBuf[wPos + j];
            float wi = aec->wfBuf[N * P1 + wPos + j];
            yf_re[j] += xr * wr - xi * wi;
            yf_im[j] += xr * wi + xi * wr;
        }
    }

    /* IFFT to get echo estimate y[n] */
    float fft_y[WAEC_PART_LEN2];
    fft_y[0] = yf_re[0];
    fft_y[1] = yf_re[PL];
    for (int i = 1; i < PL; i++) {
        fft_y[2 * i]     = yf_re[i];
        fft_y[2 * i + 1] = yf_im[i];
    }

    float y[WAEC_PART_LEN2];
    rdft_inverse(aec, fft_y, y);
    /* scale and take second half */
    float y_scaled[WAEC_PART_LEN];
    float scale = 2.0f / P2;
    for (int i = 0; i < PL; i++) {
        y_scaled[i] = y[PL + i] * scale;
    }

    /* Error signal */
    float e[WAEC_PART_LEN];
    for (int i = 0; i < PL; i++) {
        e[i] = d_new[i] - y_scaled[i];
    }

    /* Update eBuf */
    memcpy(aec->eBuf, aec->eBuf + PL, sizeof(float) * PL);
    memcpy(aec->eBuf + PL, e, sizeof(float) * PL);

    /* Error FFT */
    float fft_err[WAEC_PART_LEN2] = {0};
    memcpy(fft_err + PL, e, sizeof(float) * PL);
    float fft_err_out[WAEC_PART_LEN2];
    rdft_forward(aec, fft_err, fft_err_out);

    float ef_re[WAEC_PART_LEN1], ef_im[WAEC_PART_LEN1];
    ef_im[0] = 0;
    ef_im[PL] = 0;
    ef_re[0] = fft_err_out[0];
    ef_re[PL] = fft_err_out[1];
    for (int i = 1; i < PL; i++) {
        ef_re[i] = fft_err_out[2 * i];
        ef_im[i] = fft_err_out[2 * i + 1];
    }

    /* ---- ScaleErrorSignal ---- */
    float mu = aec->normal_mu;
    float error_threshold = aec->normal_error_threshold;

    for (int i = 0; i < P1; i++) {
        float xp = aec->xPow[i] + 1e-10f;
        ef_re[i] /= xp;
        ef_im[i] /= xp;

        float abs_ef = sqrtf(ef_re[i] * ef_re[i] + ef_im[i] * ef_im[i]);
        float scl = (abs_ef > error_threshold) ? (error_threshold / (abs_ef + 1e-10f)) : 1.0f;
        ef_re[i] *= scl * mu;
        ef_im[i] *= scl * mu;
    }

    /* ---- FilterAdaptation: time-constrained NLMS ---- */
    for (int i = 0; i < N; i++) {
        int xPos = (i + aec->xfBufBlockPos) * P1;
        if (i + aec->xfBufBlockPos >= N) xPos -= N * P1;
        int wPos = i * P1;

        /* X* .* E (conjugate multiply) */
        float grad_re[WAEC_PART_LEN1], grad_im[WAEC_PART_LEN1];
        for (int j = 0; j < P1; j++) {
            float xr = aec->xfBuf[xPos + j];
            float xi = aec->xfBuf[N * P1 + xPos + j];
            grad_re[j] = xr * ef_re[j] + xi * ef_im[j];
            grad_im[j] = -xi * ef_re[j] + xr * ef_im[j];
        }

        /* IFFT to time domain */
        float fft_grad[WAEC_PART_LEN2];
        fft_grad[0] = grad_re[0];
        fft_grad[1] = grad_re[PL];
        for (int j = 1; j < PL; j++) {
            fft_grad[2 * j]     = grad_re[j];
            fft_grad[2 * j + 1] = grad_im[j];
        }

        float grad_td[WAEC_PART_LEN2];
        rdft_inverse(aec, fft_grad, grad_td);

        /* Zero second half, scale first half */
        for (int j = PL; j < P2; j++) grad_td[j] = 0;
        for (int j = 0; j < PL; j++) grad_td[j] *= (2.0f / P2);

        /* FFT back */
        float grad_fft[WAEC_PART_LEN2];
        rdft_forward(aec, grad_td, grad_fft);

        /* Update weights */
        aec->wfBuf[wPos] += grad_fft[0];
        aec->wfBuf[wPos + PL] += grad_fft[1];
        for (int j = 1; j < PL; j++) {
            aec->wfBuf[wPos + j] += grad_fft[2 * j];
            aec->wfBuf[N * P1 + wPos + j] += grad_fft[2 * j + 1];
        }
    }

    /* ---- NonLinearProcessing ---- */

    /* Delay estimation: find partition with max filter energy */
    aec->delayEstCtr++;
    int delayEstInterval = 10 * aec->mult;
    if (aec->delayEstCtr >= delayEstInterval) {
        aec->delayEstCtr = 0;
        float wfEnMax = 0;
        aec->delayIdx = 0;
        for (int i = 0; i < N; i++) {
            int p = i * P1;
            float wfEn = 0;
            for (int j = 0; j < P1; j++) {
                float wr = aec->wfBuf[p + j];
                float wi = aec->wfBuf[N * P1 + p + j];
                wfEn += wr * wr + wi * wi;
            }
            if (wfEn > wfEnMax) {
                wfEnMax = wfEn;
                aec->delayIdx = i;
            }
        }
    }

    int delayIdx = MIN(aec->delayIdx, N - 1);
    float xfw_d_re[WAEC_PART_LEN1], xfw_d_im[WAEC_PART_LEN1];
    memcpy(xfw_d_re, aec->xfwBuf + delayIdx * 2 * P1, sizeof(float) * P1);
    memcpy(xfw_d_im, aec->xfwBuf + delayIdx * 2 * P1 + P1, sizeof(float) * P1);

    /* Windowed near-end FFT */
    float fft_d[WAEC_PART_LEN2];
    for (int i = 0; i < PL; i++) {
        fft_d[i]      = aec->dBuf[i] * sqrtHanning[i];
        fft_d[PL + i] = aec->dBuf[PL + i] * sqrtHanning[PL - i];
    }
    float fft_d_out[WAEC_PART_LEN2];
    rdft_forward(aec, fft_d, fft_d_out);

    float dfw_re[WAEC_PART_LEN1], dfw_im[WAEC_PART_LEN1];
    dfw_im[0] = 0;
    dfw_im[PL] = 0;
    dfw_re[0] = fft_d_out[0];
    dfw_re[PL] = fft_d_out[1];
    for (int i = 1; i < PL; i++) {
        dfw_re[i] = fft_d_out[2 * i];
        dfw_im[i] = fft_d_out[2 * i + 1];
    }

    /* Windowed error FFT */
    float fft_e[WAEC_PART_LEN2];
    for (int i = 0; i < PL; i++) {
        fft_e[i]      = aec->eBuf[i] * sqrtHanning[i];
        fft_e[PL + i] = aec->eBuf[PL + i] * sqrtHanning[PL - i];
    }
    float fft_e_out[WAEC_PART_LEN2];
    rdft_forward(aec, fft_e, fft_e_out);

    float efw_re[WAEC_PART_LEN1], efw_im[WAEC_PART_LEN1];
    efw_im[0] = 0;
    efw_im[PL] = 0;
    efw_re[0] = fft_e_out[0];
    efw_re[PL] = fft_e_out[1];
    for (int i = 1; i < PL; i++) {
        efw_re[i] = fft_e_out[2 * i];
        efw_im[i] = fft_e_out[2 * i + 1];
    }

    /* Smoothed PSD */
    float g0 = aec->gCoh[0];
    float g1 = aec->gCoh[1];

    for (int i = 0; i < P1; i++) {
        aec->sd[i] = g0 * aec->sd[i] + g1 * (dfw_re[i] * dfw_re[i] + dfw_im[i] * dfw_im[i]);
        aec->se[i] = g0 * aec->se[i] + g1 * (efw_re[i] * efw_re[i] + efw_im[i] * efw_im[i]);

        float xd2 = xfw_d_re[i] * xfw_d_re[i] + xfw_d_im[i] * xfw_d_im[i];
        aec->sx[i] = g0 * aec->sx[i] + g1 * fmaxf(xd2, 15.0f);

        aec->sde[i * 2]     = g0 * aec->sde[i * 2]     + g1 * (dfw_re[i] * efw_re[i] + dfw_im[i] * efw_im[i]);
        aec->sde[i * 2 + 1] = g0 * aec->sde[i * 2 + 1] + g1 * (dfw_re[i] * efw_im[i] - dfw_im[i] * efw_re[i]);

        aec->sxd[i * 2]     = g0 * aec->sxd[i * 2]     + g1 * (dfw_re[i] * xfw_d_re[i] + dfw_im[i] * xfw_d_im[i]);
        aec->sxd[i * 2 + 1] = g0 * aec->sxd[i * 2 + 1] + g1 * (dfw_re[i] * xfw_d_im[i] - dfw_im[i] * xfw_d_re[i]);
    }

    float sdSum = 0, seSum = 0;
    for (int i = 0; i < P1; i++) {
        sdSum += aec->sd[i];
        seSum += aec->se[i];
    }

    /* Divergent filter safeguard */
    if (aec->divergeState == 0) {
        if (seSum > sdSum) aec->divergeState = 1;
    } else {
        if (seSum * 1.05f < sdSum) aec->divergeState = 0;
    }

    if (aec->divergeState == 1) {
        memcpy(efw_re, dfw_re, sizeof(float) * P1);
        memcpy(efw_im, dfw_im, sizeof(float) * P1);
    }

    if (!aec->extended_filter) {
        if (seSum > 19.95f * sdSum) {
            memset(aec->wfBuf, 0, 2 * N * P1 * sizeof(float));
        }
    }

    /* Subband coherence */
    float cohde[WAEC_PART_LEN1], cohxd[WAEC_PART_LEN1];
    for (int i = 0; i < P1; i++) {
        float sde2 = aec->sde[i * 2] * aec->sde[i * 2] + aec->sde[i * 2 + 1] * aec->sde[i * 2 + 1];
        cohde[i] = sde2 / (aec->sd[i] * aec->se[i] + 1e-10f);

        float sxd2 = aec->sxd[i * 2] * aec->sxd[i * 2] + aec->sxd[i * 2 + 1] * aec->sxd[i * 2 + 1];
        cohxd[i] = sxd2 / (aec->sx[i] * aec->sd[i] + 1e-10f);
    }

    int mb = aec->minPrefBand;
    int pb = aec->prefBandSize;
    if (mb + pb > P1) pb = P1 - mb;

    float hNlXdAvg = 0, hNlDeAvg = 0;
    for (int i = mb; i < mb + pb; i++) {
        hNlXdAvg += (1.0f - cohxd[i]);
        hNlDeAvg += cohde[i];
    }
    if (pb > 0) {
        hNlXdAvg /= pb;
        hNlDeAvg /= pb;
    }

    if (hNlXdAvg < 0.75f && hNlXdAvg < aec->hNlXdAvgMin) {
        aec->hNlXdAvgMin = hNlXdAvg;
    }

    if (hNlDeAvg > 0.98f && hNlXdAvg > 0.9f) {
        aec->stNearState = 1;
    } else if (hNlDeAvg < 0.95f || hNlXdAvg < 0.8f) {
        aec->stNearState = 0;
    }

    float hNl[WAEC_PART_LEN1];
    float hNlFb = 0, hNlFbLow = 0;
    float prefBandQuant = 0.75f;
    float prefBandQuantLow = 0.5f;

    if (aec->hNlXdAvgMin == 1.0f) {
        aec->echoState = 0;
        aec->overDrive = aec->minOverDrive[aec->nlp_mode];
        if (aec->stNearState == 1) {
            memcpy(hNl, cohde, sizeof(float) * P1);
            hNlFb = hNlDeAvg;
            hNlFbLow = hNlDeAvg;
        } else {
            for (int i = 0; i < P1; i++) hNl[i] = 1.0f - cohxd[i];
            hNlFb = hNlXdAvg;
            hNlFbLow = hNlXdAvg;
        }
    } else {
        if (aec->stNearState == 1) {
            aec->echoState = 0;
            memcpy(hNl, cohde, sizeof(float) * P1);
            hNlFb = hNlDeAvg;
            hNlFbLow = hNlDeAvg;
        } else {
            aec->echoState = 1;
            for (int i = 0; i < P1; i++) {
                hNl[i] = fminf(cohde[i], 1.0f - cohxd[i]);
            }

            /* Sort pref band and pick quantiles */
            float tmp[WAEC_PART_LEN1];
            int sz = pb;
            memcpy(tmp, hNl + mb, sizeof(float) * sz);

            /* Simple insertion sort (small array) */
            for (int i = 1; i < sz; i++) {
                float key = tmp[i];
                int j = i - 1;
                while (j >= 0 && tmp[j] > key) {
                    tmp[j + 1] = tmp[j];
                    j--;
                }
                tmp[j + 1] = key;
            }

            int idx75 = (int)(prefBandQuant * (sz - 1));
            int idx50 = (int)(prefBandQuantLow * (sz - 1));
            if (idx75 >= sz) idx75 = sz - 1;
            if (idx50 >= sz) idx50 = sz - 1;
            if (idx75 < 0) idx75 = 0;
            if (idx50 < 0) idx50 = 0;
            hNlFb = tmp[idx75];
            hNlFbLow = tmp[idx50];
        }
    }

    /* Track local minimum for overdrive */
    if (hNlFbLow < 0.6f && hNlFbLow < aec->hNlFbLocalMin) {
        aec->hNlFbLocalMin = hNlFbLow;
        aec->hNlFbMin = hNlFbLow;
        aec->hNlNewMin = 1;
        aec->hNlMinCtr = 0;
    }

    aec->hNlFbLocalMin = fminf(aec->hNlFbLocalMin + 0.0008f / aec->mult, 1.0f);
    aec->hNlXdAvgMin = fminf(aec->hNlXdAvgMin + 0.0006f / aec->mult, 1.0f);

    if (aec->hNlNewMin == 1) aec->hNlMinCtr++;
    if (aec->hNlMinCtr == 2) {
        aec->hNlNewMin = 0;
        aec->hNlMinCtr = 0;
        float fbMinLog = logf(aec->hNlFbMin + 1e-10f) + 1e-10f;
        float od = kTargetSupp[aec->nlp_mode] / fbMinLog;
        aec->overDrive = fmaxf(od, aec->minOverDrive[aec->nlp_mode]);
    }

    /* Smooth overdrive */
    if (aec->overDrive < aec->overDriveSm) {
        aec->overDriveSm = 0.99f * aec->overDriveSm + 0.01f * aec->overDrive;
    } else {
        aec->overDriveSm = 0.9f * aec->overDriveSm + 0.1f * aec->overDrive;
    }

    /* OverdriveAndSuppress */
    for (int i = 0; i < P1; i++) {
        if (hNl[i] > hNlFb) {
            hNl[i] = weightCurve[i] * hNlFb + (1.0f - weightCurve[i]) * hNl[i];
        }
        hNl[i] = powf(hNl[i], aec->overDriveSm * overDriveCurve[i]);

        efw_re[i] *= hNl[i];
        efw_im[i] *= hNl[i];
        efw_im[i] *= -1.0f;  /* Ooura sign convention */
    }

    /* Comfort noise */
    float u_re[WAEC_PART_LEN1] = {0};
    float u_im[WAEC_PART_LEN1] = {0};
    for (int i = 1; i < P1; i++) {
        float tmp = 2.0f * (float)M_PI * rand_uniform(aec);
        float noise = sqrtf(aec->noisePow[i]);
        u_re[i] = noise * cosf(tmp);
        u_im[i] = -noise * sinf(tmp);
    }
    u_im[PL] = 0;

    for (int i = 0; i < P1; i++) {
        float tmp = sqrtf(fmaxf(1.0f - hNl[i] * hNl[i], 0));
        efw_re[i] += tmp * u_re[i];
        efw_im[i] += tmp * u_im[i];
    }

    /* IFFT and overlap-add */
    float fft_out[WAEC_PART_LEN2];
    fft_out[0] = efw_re[0];
    fft_out[1] = efw_re[PL];
    for (int i = 1; i < PL; i++) {
        fft_out[2 * i]     = efw_re[i];
        fft_out[2 * i + 1] = efw_im[i];
    }

    float td[WAEC_PART_LEN2];
    rdft_inverse(aec, fft_out, td);
    float sc = 2.0f / P2;

    for (int i = 0; i < PL; i++) {
        td[i] *= sc;
        output[i] = td[i] * sqrtHanning[i] + aec->outBuf[i];
        td[PL + i] *= sc;
        aec->outBuf[i] = td[PL + i] * sqrtHanning[PL - i];
    }

    /* Clip output */
    for (int i = 0; i < PL; i++) {
        output[i] = CLAMP(output[i], -32768.0f, 32767.0f);
    }
}

/* ================================================================
 * 离线处理 (主入口)
 * ================================================================ */

int webrtc_aec_process(WebRTCAEC *aec,
                       const float *x, const float *d,
                       int len_x, int len_d,
                       float *e_out, int *delay_out)
{
    webrtc_aec_reset(aec);

    /* 缩放到 int16 范围 */
    float *x_f = (float *)malloc(len_x * sizeof(float));
    float *d_f = (float *)malloc(len_d * sizeof(float));
    if (!x_f || !d_f) { free(x_f); free(d_f); return 0; }

    for (int i = 0; i < len_x; i++) x_f[i] = x[i] * 32768.0f;
    for (int i = 0; i < len_d; i++) d_f[i] = d[i] * 32768.0f;

    /* 延迟估计 */
    int seg_len = len_x < len_d ? len_x : len_d;
    int half_sr = aec->sr / 2;
    if (seg_len > half_sr) seg_len = half_sr;

    int delay = estimate_delay(x_f, d_f, seg_len, aec->sr);
    if (delay_out) *delay_out = delay;

    /* 对齐 */
    int L;
    const float *x_aligned, *d_aligned;
    if (delay > 0) {
        x_aligned = x_f + delay;
        d_aligned = d_f;
        L = len_x - delay;
        if (L > len_d) L = len_d;
    } else if (delay < 0) {
        x_aligned = x_f;
        d_aligned = d_f - delay;
        L = len_x;
        if (L > len_d + delay) L = len_d + delay;
    } else {
        x_aligned = x_f;
        d_aligned = d_f;
        L = len_x < len_d ? len_x : len_d;
    }

    int n_blocks = (L - WAEC_PART_LEN) / WAEC_PART_LEN;
    if (n_blocks < 0) n_blocks = 0;

    int P2 = WAEC_PART_LEN2;
    int PL = WAEC_PART_LEN;

    float xf_re[WAEC_PART_LEN1], xf_im[WAEC_PART_LEN1];
    float xfw_re[WAEC_PART_LEN1], xfw_im[WAEC_PART_LEN1];

    int out_count = 0;

    for (int blk = 0; blk < n_blocks; blk++) {
        int far_start = blk * PL;
        if (far_start + P2 > L) break;

        /* Far-end FFT (unwindowed) */
        time_to_frequency(aec, x_aligned + far_start, 0, xf_re, xf_im);

        /* Far-end FFT (windowed) for NLP */
        time_to_frequency(aec, x_aligned + far_start, 1, xfw_re, xfw_im);

        /* Process one block */
        process_block(aec, d_aligned + blk * PL,
                      xf_re, xf_im, xfw_re, xfw_im,
                      e_out + out_count);
        out_count += PL;
    }

    /* 缩放回 [-1,1] */
    for (int i = 0; i < out_count; i++) {
        e_out[i] /= 32768.0f;
    }

    free(x_f);
    free(d_f);
    return out_count;
}

/* ================================================================
 * ERLE 计算
 * ================================================================ */

float webrtc_aec_erle(const float *d, const float *e, int len)
{
    double d_energy = 0, e_energy = 0;
    for (int i = 0; i < len; i++) {
        d_energy += (double)d[i] * d[i];
        e_energy += (double)e[i] * e[i];
    }
    if (e_energy < 1e-10) return 100.0f;
    return (float)(10.0 * log10((d_energy + 1e-10) / (e_energy + 1e-10)));
}

int webrtc_aec_erle_per_block(const float *d, const float *e,
                              int len, int block_size,
                              float *erle_out)
{
    int L = (len / block_size) * block_size;
    int n = L / block_size;

    for (int i = 0; i < n; i++) {
        int idx = i * block_size;
        double d_e = 0, e_e = 0;
        for (int j = 0; j < block_size; j++) {
            d_e += (double)d[idx + j] * d[idx + j];
            e_e += (double)e[idx + j] * e[idx + j];
        }
        erle_out[i] = (float)(10.0 * log10((d_e + 1e-20) / (e_e + 1e-20)));
    }
    return n;
}


int webrtc_demo(int argc, char *argv[])
{
    int ch = 2;
    int sr = 16000;
    int num_samples = 10240;
    float data[ num_samples * sizeof(float) * ch];

    /* 分离通道 */
    float *d = (float *)malloc(num_samples * sizeof(float)); /* MIC */
    float *x = (float *)malloc(num_samples * sizeof(float)); /* PA/EC */
    for (int i = 0; i < num_samples; i++) {
        d[i] = data[i * 2];       /* ch0 = MIC */
        x[i] = data[i * 2 + 1];   /* ch1 = PA/EC */
    }

    /* 原始 ERLE */
    int L0 = num_samples;
    float orig_erle = webrtc_aec_erle(d, x, L0);
    printf("  原始 ERLE = %.1f dB,  长度 = %d samples\n", orig_erle, L0);

    /* ---- WebRTC AEC (normal mode) ---- */
    printf("\n--- WebRTC AEC (normal, %d partitions, NLP mode=1) ---\n",
           WAEC_NORMAL_PARTS);

    WebRTCAEC *aec = webrtc_aec_create(sr, WAEC_NLP_MODERATE, 0);
    if (!aec) { fprintf(stderr, "创建 AEC 失败\n"); return 1; }

    int delay = 0;
    float *e_out = (float *)malloc(num_samples * sizeof(float));
    int out_len = webrtc_aec_process(aec, x, d, num_samples, num_samples, e_out, &delay);
    printf("  延迟: %d samples (%.1f ms)\n", delay, (float)delay / sr * 1000);

    int L1 = out_len;
    float *d_aligned = d;
    if (delay > 0) d_aligned = d + delay;
    else if (delay < 0) d_aligned = d - delay;
    int d_avail = num_samples - abs(delay);
    if (L1 > d_avail) L1 = d_avail;

    float aec_erle = webrtc_aec_erle(d_aligned, e_out, L1);
    printf("  AEC ERLE = %.1f dB,  aligned length = %d samples\n", aec_erle, L1);
    webrtc_aec_destroy(aec);

    /* ---- WebRTC AEC (extended mode) ---- */
    printf("\n--- WebRTC AEC (extended, %d partitions, NLP mode=1) ---\n", WAEC_EXTENDED_PARTS);

    aec = webrtc_aec_create(sr, WAEC_NLP_MODERATE, 1);
    float *e_ext = (float *)malloc(num_samples * sizeof(float));
    int delay_ext = 0;
    int out_len_ext = webrtc_aec_process(aec, x, d, num_samples, num_samples,
                                         e_ext, &delay_ext);
    int L2 = out_len_ext;
    float *d_aligned_ext = d;
    if (delay_ext > 0) d_aligned_ext = d + delay_ext;
    else if (delay_ext < 0) d_aligned_ext = d - delay_ext;
    int d_avail_ext = num_samples - abs(delay_ext);
    if (L2 > d_avail_ext) L2 = d_avail_ext;

    float ext_erle = webrtc_aec_erle(d_aligned_ext, e_ext, L2);
    printf("  AEC Extended ERLE = %.1f dB,  aligned length = %d samples\n",
           ext_erle, L2);
    webrtc_aec_destroy(aec);

    /* ---- WebRTC AEC (aggressive) ---- */
    printf("\n--- WebRTC AEC (normal, NLP mode=2 Aggressive) ---\n");

    aec = webrtc_aec_create(sr, WAEC_NLP_AGGRESSIVE, 0);
    float *e_agg = (float *)malloc(num_samples * sizeof(float));
    int delay_agg = 0;
    int out_len_agg = webrtc_aec_process(aec, x, d, num_samples, num_samples,
                                         e_agg, &delay_agg);

    int L3 = out_len_agg;
    float *d_aligned_agg = d;
    if (delay_agg > 0) d_aligned_agg = d + delay_agg;
    else if (delay_agg < 0) d_aligned_agg = d - delay_agg;
    int d_avail_agg = num_samples - abs(delay_agg);
    if (L3 > d_avail_agg) L3 = d_avail_agg;

    float agg_erle = webrtc_aec_erle(d_aligned_agg, e_agg, L3);
    printf("  AEC Aggressive ERLE = %.1f dB,  aligned length = %d samples\n",
           agg_erle, L3);
    webrtc_aec_destroy(aec);

    /* ---- Summary ---- */
    printf("\n============================================================\n");
    printf("  %-40s %10s\n", "Algorithm", "ERLE (dB)");
    printf("============================================================\n");
    printf("  %-40s %10.1f\n", "Original (no processing)", orig_erle);
    printf("  %-40s %10.1f\n", "WebRTC AEC (normal, NLP=1)", aec_erle);
    printf("  %-40s %10.1f\n", "WebRTC AEC (extended, NLP=1)", ext_erle);
    printf("  %-40s %10.1f\n", "WebRTC AEC (normal, NLP=2)", agg_erle);
    printf("============================================================\n");

    /* Convergence curve */
    int block_size = 64;
    int n_blocks_curve = L1 / block_size;
    if (n_blocks_curve > 0) {
        float *erle_curve = (float *)malloc(n_blocks_curve * sizeof(float));
        webrtc_aec_erle_per_block(d_aligned, e_out, L1, block_size, erle_curve);
        printf("\nERLE 收敛曲线 (normal mode):\n");
        int indices[] = {0, 10, 50, 100, 200, 500, 1000, 2000, 5000};
        for (int k = 0; k < 9; k++) {
            int i = indices[k];
            if (i < n_blocks_curve) {
                printf("  %.2fs: ERLE = %.1f dB\n",
                       (float)i * block_size / sr, erle_curve[i]);
            }
        }
        printf("  %.2fs: ERLE = %.1f dB\n",
               (float)n_blocks_curve * block_size / sr,
               erle_curve[n_blocks_curve - 1]);
        free(erle_curve);
    }
    free(e_out);
    free(e_ext);
    free(e_agg);
    free(d);
    free(x);
    return 0;
}

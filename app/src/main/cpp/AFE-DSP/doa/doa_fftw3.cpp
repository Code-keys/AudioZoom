/*
 * doa_c.cpp - 基于 fftw3 的流式 GCC-PHAT DOA (C++), 复现 JNI case 0x8
 *
 * API 接口与 sharpa_jni_hw.cpp case 0x8 的调用形态一致:
 *   io 为 float 双通道交织数组 [L0,R0,L1,R1,...], sz1 = 数组总长(浮点数);
 *   每批 80ms (16kHz -> 1280样本/声道 -> sz1 = 2560), DOA 帧长 0.16s (两批一帧):
 *     if(anc_hdr == nullptr) anc_hdr = doa_stream_create( 16000, 0.165, 0.16, 30, 0 );
 *     if ( doa_stream_feed( (DoaStream*)anc_hdr, source_buf, sz1 ) )
 *         ALOGD(" doa_stream_enhanced ret  %d",
 *               doa_stream_enhanced( (DoaStream*) anc_hdr, 90, sink_buf, sz1 ));
 * 注意(与 doa_stream.h 的差异): 为使上面的JNI调用语义正确,
 *   feed/enhanced 的第三参数按 JNI 的 sz1(交织 float 数)解释, 不是每声道样本数。
 * 对JNI源码的两处修正(原代码跑不起来):
 *   1) doa_stream_create 返回值未存入 anc_hdr(句柄永远为空, 每次只重建不喂数据);
 *   2) 首包只建不喂 -> 建完即喂, 丢 80ms 会与 check_doa.py 的帧错位。
 * enhanced 语义: 输出"本批"80ms 双通道交织增强音频(sz1 个 float 回写 sink_buf),
 *   最简角度门控: 帧DOA角度命中 target±7.5°(或 target=NaN)则语音通过, 否则置零。
 *
 * GCC-PHAT 数学(除频带外与 check_doa.py 一致):
 *   n_fft = 4*next_pow2(n), rfft/irfft, PHAT 加权 conj(X1)*X2/(|..|+1e-10),
 *   频带: 仅 0~DOA_BAND_HZ(1024Hz) 语音带参与估计(阵列混叠 c/(2d)=1039Hz
 *   之下, 高频栅瓣不进估计) —— 全带参考 check_doa.py 的角度会因此有小偏差。
 *   lag = peak - max_delay, 峰值3点抛物线插值, 静音门限 mean(ch0^2) > 1e-6,
 *   角度 = deg(asin(lag/SR * 343 / spacing)), |sin|>1 时返回 0。
 *   逐帧角度(度)写 CSV: 静音帧为 nan, 列 3 为角度(check_doa.py 的 r[2])。
 *
 */
#include <fftw3.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

#define SR            16000.0
#define C_SOUND       343.0
#define FRAME_SEC     0.16
#define ENERGY_THRESH 1e-6
#define CHUNK_MS      80
#define ANGLE_THRESH  7.5   /* enhanced 角度门控容差(度) */
#define DOA_BAND_HZ   4000.0 /* DOA 估计频带上限: 语音带 0~1024Hz,
                              * 在阵列混叠 c/(2d)=1039Hz 之下, 高频栅瓣不进估计 */

#ifndef DOA_PI
#define DOA_PI 3.14159265358979323846
#endif

#include "utils.h"
#include "doa_fftw3.h"

/* ------------------------------------------------------------------ */
/* doa_c.h  实现                                                       */
/* ------------------------------------------------------------------ */

struct DoaStream {
    double spacing = 0;
    int     maxframes = 0;
    int    frame_size = 0;           /* 每声道每帧样本数 = 2560 */
    std::vector<double> p1, p2;      /* 帧组装缓冲 */
    int64_t pend_n = 0;
    std::vector<double> angles;      /* 帧角度(NAN=静音), 只保留最近 keep_frames 帧,
                                      * 防止长跑内存无限增长 */
    int64_t frames = 0;              /* 累计完成帧数(全局帧号) */
    int64_t keep_frames = 0;         /* 角度历史保留上限(帧), 由 max_sec 换算 */
    std::vector<double> last1, last2;/* 最近一批(80ms)数据 */
    int last_n = 0;
    int64_t fed = 0;                 /* 已喂入样本数(每声道) */
};

/* int64 帧计数 -> API 的 int 返回值, 饱和不回绕 */
static int frames_to_int(int64_t f)
{
    return (f > 0x7fffffffLL) ? 0x7fffffff : (int)f;
}

static int fft_next_pow2(int x)
{
    int p = 1;
    while (p < x)
        p <<= 1;
    return p;
}

/*
 * 在 cc 的 lag 窗 [-w,+w] 内找 |峰| 并做3点抛物线插值, 返回插值lag。
 * 负lag折回数组尾部; 峰在窗边时不插值(与 check_doa.py 一致)。
 */
static double cc_peak_lag(const double *cc, int n_fft, int w)
{
    int win_len = 2 * w + 1;
    int peak = 0;
    double best = -1.0;
    for (int i = 0; i < win_len; i++) {
        int idx = (int)(((int64_t)(i - w) % n_fft + n_fft) % n_fft);
        double a = fabs(cc[idx]);
        if (a > best) {
            best = a;
            peak = i;
        }
    }
    double lag = peak - w;
    if (peak > 0 && peak < win_len - 1) {
        int i0 = (int)(((int64_t)(peak - 1 - w) % n_fft + n_fft) % n_fft);
        int i2 = (int)(((int64_t)(peak + 1 - w) % n_fft + n_fft) % n_fft);
        double y0 = fabs(cc[i0]);
        double y1 = fabs(cc[i2]);
        double den = y0 + y1 - 2.0 * best;
        if (den != 0.0)
            lag += 0.5 * (y0 - y1) / den;
    }
    return lag;
}

/*
 * 单帧 GCC-PHAT -> DOA角度(度)。
 * FFT 用 fftw3 实数变换(r2c/c2r), cc 按 1/n_fft 归一化对齐 numpy irfft。
 */
static double gcc_phat_doa(const double *s1, const double *s2, int n,
                           double spacing)
{
    int n_fft = fft_next_pow2(n) * 4;
    int nb = n_fft / 2 + 1;

    auto       *in = (double *)fftw_malloc(sizeof(double) * n_fft);
    auto       *cc = (double *)fftw_malloc(sizeof(double) * n_fft);
    auto *X1 = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * nb);
    auto *X2 = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * nb);
    auto *Y  = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * nb);
    if (!in || !cc || !X1 || !X2 || !Y) {
        fftw_free(in); fftw_free(cc); fftw_free(X1); fftw_free(X2); fftw_free(Y);
        return 0.0;
    }

    fftw_plan p_f1  = fftw_plan_dft_r2c_1d(n_fft, in, X1, FFTW_ESTIMATE);
    fftw_plan p_f2  = fftw_plan_dft_r2c_1d(n_fft, in, X2, FFTW_ESTIMATE);
    fftw_plan p_inv = fftw_plan_dft_c2r_1d(n_fft, Y, cc, FFTW_ESTIMATE);

    memset(in, 0, sizeof(double) * n_fft);          /* 零填充 */
    memcpy(in, s1, sizeof(double) * n);
    fftw_execute(p_f1);
    memcpy(in, s2, sizeof(double) * n);
    fftw_execute(p_f2);

    /* PHAT: Y = conj(X1)*X2 / (|conj(X1)*X2| + 1e-10)
     * 仅 0~DOA_BAND_HZ 语音带参与(对应 bin 0..k_band), 其余 bin 置 0 */
    int k_band = (int)(DOA_BAND_HZ * n_fft / SR);   /* 最后纳入的bin */
    if (k_band >= nb)   k_band = nb - 1;
    for (int k = 0; k <= k_band; k++) {
        double re = X1[k][0] * X2[k][0] + X1[k][1] * X2[k][1];
        double im = X1[k][0] * X2[k][1] - X1[k][1] * X2[k][0];
        double mag = sqrt(re * re + im * im) + 1e-10;
        Y[k][0] = re / mag;
        Y[k][1] = im / mag;
    }
    for (int k = k_band + 1; k < nb; k++)
        Y[k][0] = Y[k][1] = 0.0;
    fftw_execute(p_inv);
    for (int i = 0; i < n_fft; i++)
        cc[i] /= n_fft;                             /* c2r 不带归一化 */

    fftw_destroy_plan(p_f1);
    fftw_destroy_plan(p_f2);
    fftw_destroy_plan(p_inv);

    /* lag窗 ±int(spacing*SR/C) 内取插值峰 -> 角度 */
    double lag = cc_peak_lag(cc, n_fft, (int)(spacing * SR / C_SOUND));
    double sv = lag / SR * C_SOUND / spacing;
    double ang = (fabs(sv) <= 1.0) ? asin(sv) * 180.0 / DOA_PI : 0.0;

    fftw_free(in); fftw_free(cc);
    fftw_free(X1); fftw_free(X2); fftw_free(Y);
    return ang;
}

static void process_frame(DoaStream *st)
{
    double e = 0.0;
    for (int i = 0; i < st->frame_size; i++)
        e += st->p1[i]*st->p1[i] + st->p2[i]*st->p2[i];
    e /= (double) 2 * st->frame_size;
    st->angles.push_back((e > ENERGY_THRESH)
                             ? gcc_phat_doa(st->p1.data(), st->p2.data(),
                                            st->frame_size, st->spacing) : NAN);
//    int i = 0;
//    ALOGD("%.2lf %.2lf %.2lf %.2lf %.2lf %.2lf %.2lf %.2lf", st->angles[i++], st->angles[i++] st->angles[i++], st->angles[i++], st->angles[i++], st->angles[i++], st->angles[i++], st->angles[i++]);
    st->frames++;
}

DoaStream *doa_stream_create(double sample_rate, double mic_spacing,
                             double frame_sec, double max_sec, int sz)
{
    if (sample_rate <= 0.0 || mic_spacing <= 0.0 || frame_sec <= 0.0)
        return nullptr;
    int frame_size = (int)(sample_rate * frame_sec);
    if (frame_size < 2)
        return nullptr;
    DoaStream *st = new DoaStream();
    st->maxframes = sz;
    st->spacing = mic_spacing;
    st->frame_size = frame_size;
    st->p1.resize(frame_size);
    st->p2.resize(frame_size);
    ALOGD("doa_stream_create: st=%p, sample_rate=%f, maxframes=%d, mic_spacing=%f, frame_size=%d",
          st, sample_rate, st->maxframes, mic_spacing, frame_size);
    return st;
}

void doa_stream_destroy(DoaStream *st)
{
    delete st;
}

void doa_stream_reset(DoaStream *st)
{
    if (!st)
        return;
    st->angles.clear();
    st->pend_n = 0;
    st->last_n = 0;
    st->fed = 0;
    st->frames = 0;
    st->maxframes = 0;
}

int doa_stream_feed(DoaStream *st, const float *data, int sz1)
{
    if (!st || !data || sz1 != st->maxframes)   return -1;
    int ns = sz1 / 2;
    st->angles.clear();
    st->last1.clear();
    st->last2.clear();
    for (int i = 0; i < ns; i++) {
        double l = data[2 * i];
        double r = data[2 * i + 1];

        st->last1.push_back(l);
        st->last2.push_back(r);

        st->p1[st->pend_n] = l;
        st->p2[st->pend_n] = r;
        if (++st->pend_n == st->frame_size) {
            process_frame(st);
            st->pend_n = 0;
        }
    }
    ALOGD("gcc_phat_doa         of  %zu                       %.2f    %.2f   %.2f   %.2f",
          st->angles.size(), st->angles[0], st->angles[1], st->angles[2], st->angles[3]);

    st->maxframes = sz1;
    st->last_n = ns;
    st->fed = ns;
    return frames_to_int(st->frames);   /* 累计帧数, int64->int 饱和不回绕 */
}

int doa_stream_enhanced(DoaStream *st, double target_deg, float *out, int sz1)
{
    float kept = 0;
    if (!st || !out || st->last_n <= 0 || st->angles.empty() || sz1 != st->maxframes)   return -1;

    for (int i = 0; i < st->last_n; i++) {
        int64_t idx = i / st->frame_size;
        double a = st->angles[idx];
        double g = (!isnan(a) && (isnan(target_deg) || fabs(a - target_deg) <= ANGLE_THRESH)) ? 10.0 : 0.0;
        out[2 * i]     = (float)(st->last1[i] * g);
        out[2 * i + 1] = (float)(st->last2[i] * g);
        if (g != 0.0)       kept+=1;
    }
    return kept;
}

int doa_stream_frame_angles(DoaStream *st, double *out, int cap)
{
    if (!st || !out || cap < 0)
        return -1;
    int n = (int)st->angles.size();
    int m = (n < cap) ? n : cap;
    memcpy(out, st->angles.data(), sizeof(double) * m);
    return frames_to_int(st->frames);
}

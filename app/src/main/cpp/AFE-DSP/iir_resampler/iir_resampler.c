/*
 * iir_resampler.c — Butterworth IIR anti-aliasing filter + integer decimation.
 *
 * Filter design (self-contained, no external dependencies):
 *   1. Prewarp the cutoff with the bilinear transform: w = tan(pi*fc/fs)
 *   2. Analog Butterworth prototype poles:
 *          s_k = w * exp(j*pi*(2k + N - 1) / (2N)),  k = 1..N
 *      which lie in the left half-plane and come in conjugate pairs
 *      (plus one real pole at -w when N is odd).
 *   3. Bilinear transform with T = 2:  z_k = (1 + s_k) / (1 - s_k)
 *      This maps the N zeros at infinity to N zeros at z = -1, so each
 *      conjugate pair becomes a biquad with numerator (1 + z^-1)^2 and the
 *      optional real pole becomes a first-order section (stored as a
 *      degenerate biquad with b2 = a2 = 0).
 *   4. Scale the numerators so the cascade has unity DC gain, distributing
 *      the gain evenly over the sections for good float32 dynamic range.
 *
 * The filter runs at the input rate (an IIR cannot skip inputs); the output
 * is then decimated by keeping every `decim`-th sample, starting at input
 * sample 0.
 */
#include "iir_resampler.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ------------------------------------------------------------------ design */

int iir_resampler_init(IirResampler *r, float fs_in, float fs_out,
                       float cutoff_hz, int order)
{
    if (!r) return -1;
    if (!(fs_in > 0.0f) || !(fs_out > 0.0f)) return -2;
    if (order < 1 || order > IIR_RS_MAX_ORDER) return -3;
    if (!(cutoff_hz > 0.0f)) return -4;

    /* integer decimation factor, e.g. 48000 / 16000 -> 3 */
    const double ratio = (double)fs_in / (double)fs_out;
    const int decim = (int)(ratio + 0.5);
    if (decim < 1 || fabs(ratio - (double)decim) > 1e-6) return -5;

    /* cutoff must sit below the output Nyquist, otherwise decimation
     * aliases the passband itself */
    if (!(cutoff_hz < 0.5f * fs_out)) return -6;

    memset(r, 0, sizeof(*r));
    r->order = order;
    r->num_sections = (order + 1) / 2;
    r->decim = decim;
    r->fs_in = fs_in;
    r->cutoff_hz = cutoff_hz;

    /* prewarped analog prototype scale */
    const double w = tan(M_PI * (double)cutoff_hz / (double)fs_in);
    int ns = 0;

    /* odd order: one real pole -> first-order section */
    if (order % 2) {
        const double z = (1.0 - w) / (1.0 + w);
        r->sos[ns][0] = 1.0f;                  /* b0 */
        r->sos[ns][1] = 1.0f;                  /* b1 (zero at -1) */
        r->sos[ns][2] = 0.0f;                  /* b2 */
        r->sos[ns][3] = (float)(-z);           /* a1 */
        r->sos[ns][4] = 0.0f;                  /* a2 */
        ns++;
    }

    /* conjugate pole pairs -> biquads (k and order+1-k are conjugates,
     * so k = 1..order/2 covers every pair exactly once) */
    for (int k = 1; k <= order / 2; k++) {
        const double ang = M_PI * (double)(2 * k + order - 1)
                                   / (2.0 * (double)order);
        const double sr = w * cos(ang);
        const double si = w * sin(ang);
        /* z = (1 + s) / (1 - s) */
        const double den = (1.0 - sr) * (1.0 - sr) + si * si;
        const double zr = (1.0 - sr * sr - si * si) / den;
        const double zi = (2.0 * si) / den;
        /* (1 - zr z^-1)^2 + (zi z^-1)^2 = 1 - 2 zr z^-1 + |z|^2 z^-2 */
        r->sos[ns][0] = 1.0f;                        /* b0 of (1+z^-1)^2 */
        r->sos[ns][1] = 2.0f;                        /* b1 */
        r->sos[ns][2] = 1.0f;                        /* b2 */
        r->sos[ns][3] = (float)(-2.0 * zr);          /* a1 */
        r->sos[ns][4] = (float)(zr * zr + zi * zi);  /* a2 */
        ns++;
    }

    /* unity DC gain, distributed evenly across sections */
    double g = 1.0;
    for (int s = 0; s < ns; s++) {
        const double bn = (double)r->sos[s][0] + (double)r->sos[s][1]
                        + (double)r->sos[s][2];
        const double ad = 1.0 + (double)r->sos[s][3] + (double)r->sos[s][4];
        g *= ad / bn;
    }
    const double pg = pow(g, 1.0 / (double)ns);
    for (int s = 0; s < ns; s++) {
        r->sos[s][0] = (float)(pg * (double)r->sos[s][0]);
        r->sos[s][1] = (float)(pg * (double)r->sos[s][1]);
        r->sos[s][2] = (float)(pg * (double)r->sos[s][2]);
    }

    iir_resampler_reset(r);
    return 0;
}

IirResampler *iir_resampler_create(float fs_in, float fs_out,
                                   float cutoff_hz, int order)
{
    IirResampler *r = (IirResampler *)malloc(sizeof(IirResampler));
    if (!r) return NULL;
    if (iir_resampler_init(r, fs_in, fs_out, cutoff_hz, order) != 0) {
        free(r);
        return NULL;
    }
    return r;
}

void iir_resampler_destroy(IirResampler *r)
{
    free(r);
}

void iir_resampler_reset(IirResampler *r)
{
    if (!r) return;
    memset(r->state, 0, sizeof(r->state));
    r->phase = 0;
}

/* ------------------------------------------------------------------ run */

int iir_resampler_max_out(const IirResampler *r, int n_in)
{
    if (!r || n_in <= 0) return 0;
    return (n_in + r->decim - 1) / r->decim;   /* ceil(n_in / decim) */
}

int iir_resampler_out_count(const IirResampler *r, int n_in)
{
    if (!r || n_in <= 0) return 0;
    /* first output lands on the smallest i in [0, n_in) with
     * (phase + i) % decim == 0, i.e. i == m := (decim - phase) % decim */
    const int m = (r->decim - r->phase) % r->decim;
    if (n_in <= m) return 0;
    return (n_in - 1 - m) / r->decim + 1;
}

int iir_resampler_process(IirResampler *r, const float *in, int n_in, float *out)
{
    if (!r || n_in < 0) return -1;
    if (n_in > 0 && (!in || !out)) return -1;

    const int ns = r->num_sections;
    const int decim = r->decim;
    int phase = r->phase;
    int n_out = 0;

    for (int i = 0; i < n_in; i++) {
        float x = in[i];
        /* Direct Form II Transposed cascade */
        for (int s = 0; s < ns; s++) {
            const float *c = r->sos[s];        /* b0 b1 b2 a1 a2 */
            float *st = r->state[s];           /* z1 z2 */
            const float y = c[0] * x + st[0];
            st[0] = c[1] * x - c[3] * y + st[1];
            st[1] = c[2] * x - c[4] * y;
            x = y;
        }
        if (phase == 0) out[n_out++] = x;
        if (++phase == decim) phase = 0;
    }

    r->phase = phase;
    return n_out;
}

int iir_resampler_process_offline(const float *in, int n_in, float fs_in,
                                  float fs_out, float cutoff_hz, int order,
                                  float *out)
{
    if (n_in < 0) return -1;
    if (n_in > 0 && (!in || !out)) return -1;

    IirResampler r;
    if (iir_resampler_init(&r, fs_in, fs_out, cutoff_hz, order) != 0)
        return -2;
    return iir_resampler_process(&r, in, n_in, out);
}

/* ------------------------------------------------------------- 16-bit PCM */

/*
 * int16 -> float and float -> int16 helpers.
 *
 * The scale 1/32768 maps [-32768, 32767] to [-1.0, +0.99997], so a
 * full-scale square wave clips symmetrically and DC zero maps exactly.
 * On the way back, round-half-away-from-zero then clamp: the filter can
 * overshoot past full scale (IIR ringing), and silent wrap-around would
 * sound like a nasty glitch rather than mild distortion.
 */

static inline float s16_to_float(int16_t v)
{
    return (float)v * (1.0f / 32768.0f);
}

static inline int16_t float_to_s16(float v)
{
    float scaled = v * 32768.0f;
    /* round-half-away-from-zero */
    float rounded = (scaled >= 0.0f) ? floorf(scaled + 0.5f)
                                     : ceilf(scaled - 0.5f);
    if (rounded >  32767.0f) rounded =  32767.0f;
    if (rounded < -32768.0f) rounded = -32768.0f;
    return (int16_t)rounded;
}

int iir_resampler_process_s16(IirResampler *r, const int16_t *in, int n_in,
                              int16_t *out)
{
    if (!r || n_in < 0) return -1;
    if (n_in > 0 && (!in || !out)) return -1;

    const int ns = r->num_sections;
    const int decim = r->decim;
    int phase = r->phase;
    int n_out = 0;

    for (int i = 0; i < n_in; i++) {
        float x = s16_to_float(in[i]);
        for (int s = 0; s < ns; s++) {
            const float *c = r->sos[s];
            float *st = r->state[s];
            const float y = c[0] * x + st[0];
            st[0] = c[1] * x - c[3] * y + st[1];
            st[1] = c[2] * x - c[4] * y;
            x = y;
        }
        if (phase == 0) out[n_out++] = float_to_s16(x);
        if (++phase == decim) phase = 0;
    }

    r->phase = phase;
    return n_out;
}

int iir_resampler_process_offline_s16(const int16_t *in, int n_in,
                                      float fs_in, float fs_out,
                                      float cutoff_hz, int order,
                                      int16_t *out)
{
    if (n_in < 0) return -1;
    if (n_in > 0 && (!in || !out)) return -1;

    IirResampler r;
    if (iir_resampler_init(&r, fs_in, fs_out, cutoff_hz, order) != 0)
        return -2;
    return iir_resampler_process_s16(&r, in, n_in, out);
}

/* ------------------------------------------------------------- Q31 (int32) */

/*
 * Q31 <-> float helpers.
 *
 * Q31 full scale is [-2^31, 2^31-1] mapping to [-1.0, +1.0).
 * The conversion goes through double because float32 has only 24 bits of
 * mantissa — a direct (float)q31 cast would lose the bottom 8 bits before
 * we even divide. The filter itself runs in float32 anyway, so this is
 * not a precision bottleneck; it just avoids a second gratuitous rounding
 * on the way in.
 */

static inline float q31_to_float(int32_t v)
{
    return (float)((double)v * (1.0 / 2147483648.0));
}

static inline int32_t float_to_q31(float v)
{
    double scaled = (double)v * 2147483648.0;
    double rounded = (scaled >= 0.0) ? floor(scaled + 0.5)
                                     : ceil(scaled - 0.5);
    if (rounded >  2147483647.0) rounded =  2147483647.0;
    if (rounded < -2147483648.0) rounded = -2147483648.0;
    return (int32_t)rounded;
}

int iir_resampler_process_q31(IirResampler *r, const int32_t *in, int n_in,
                              int32_t *out)
{
    if (!r || n_in < 0) return -1;
    if (n_in > 0 && (!in || !out)) return -1;

    const int ns = r->num_sections;
    const int decim = r->decim;
    int phase = r->phase;
    int n_out = 0;

    for (int i = 0; i < n_in; i++) {
        float x = q31_to_float(in[i]);
        for (int s = 0; s < ns; s++) {
            const float *c = r->sos[s];
            float *st = r->state[s];
            const float y = c[0] * x + st[0];
            st[0] = c[1] * x - c[3] * y + st[1];
            st[1] = c[2] * x - c[4] * y;
            x = y;
        }
        if (phase == 0) out[n_out++] = float_to_q31(x);
        if (++phase == decim) phase = 0;
    }

    r->phase = phase;
    return n_out;
}

int iir_resampler_process_offline_q31(const int32_t *in, int n_in,
                                      float fs_in, float fs_out,
                                      float cutoff_hz, int order,
                                      int32_t *out)
{
    if (n_in < 0) return -1;
    if (n_in > 0 && (!in || !out)) return -1;

    IirResampler r;
    if (iir_resampler_init(&r, fs_in, fs_out, cutoff_hz, order) != 0)
        return -2;
    return iir_resampler_process_q31(&r, in, n_in, out);
}

/* ------------------------------------------------------------- Q23 (int24) */

/*
 * Q23 <-> float helpers.
 *
 * Q23 is 24-bit audio stored in an int32_t container: range
 * [-2^23, 2^23-1] = [-8388608, 8388607], mapping to [-1.0, +1.0).
 * Since 2^23 < 2^24 (float32 mantissa width), every Q23 value is exactly
 * representable as float32 and the scale factor 1/2^23 is exact, so the
 * conversion is lossless in both directions (up to output rounding).
 */

static inline float q23_to_float(int32_t v)
{
    return (float)v * (1.0f / 8388608.0f);
}

static inline int32_t float_to_q23(float v)
{
    float scaled = v * 8388608.0f;
    float rounded = (scaled >= 0.0f) ? floorf(scaled + 0.5f)
                                     : ceilf(scaled - 0.5f);
    if (rounded >  8388607.0f) rounded =  8388607.0f;
    if (rounded < -8388608.0f) rounded = -8388608.0f;
    return (int32_t)rounded;
}

int iir_resampler_process_q23(IirResampler *r, const int32_t *in, int n_in,
                              int32_t *out)
{
    if (!r || n_in < 0) return -1;
    if (n_in > 0 && (!in || !out)) return -1;

    const int ns = r->num_sections;
    const int decim = r->decim;
    int phase = r->phase;
    int n_out = 0;

    for (int i = 0; i < n_in; i++) {
        float x = q23_to_float(in[i]);
        for (int s = 0; s < ns; s++) {
            const float *c = r->sos[s];
            float *st = r->state[s];
            const float y = c[0] * x + st[0];
            st[0] = c[1] * x - c[3] * y + st[1];
            st[1] = c[2] * x - c[4] * y;
            x = y;
        }
        if (phase == 0) out[n_out++] = float_to_q23(x);
        if (++phase == decim) phase = 0;
    }

    r->phase = phase;
    return n_out;
}

int iir_resampler_process_offline_q23(const int32_t *in, int n_in,
                                      float fs_in, float fs_out,
                                      float cutoff_hz, int order,
                                      int32_t *out)
{
    if (n_in < 0) return -1;
    if (n_in > 0 && (!in || !out)) return -1;

    IirResampler r;
    if (iir_resampler_init(&r, fs_in, fs_out, cutoff_hz, order) != 0)
        return -2;
    return iir_resampler_process_q23(&r, in, n_in, out);
}

int iir_resampler_get_sos(const IirResampler *r, float *sos_out)
{
    if (!r || !sos_out) return -1;
    memcpy(sos_out, r->sos, (size_t)r->num_sections * 5 * sizeof(float));
    return r->num_sections;
}

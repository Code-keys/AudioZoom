/*
 * iir_resampler.h — 48 kHz -> 16 kHz IIR resampler (decimate by 3)
 *
 * Structure: cascaded biquad Butterworth low-pass (Direct Form II
 * Transposed) running at the input rate, then keep every 3rd sample.
 *
 * Both streaming (arbitrary chunk sizes, state carried across calls) and
 * offline (whole signal in one call) processing are supported. The
 * resampler is single-channel; instantiate one per channel.
 */
#ifndef IIR_RESAMPLER_H
#define IIR_RESAMPLER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IIR_RS_MAX_ORDER    16   /* max Butterworth order  */
#define IIR_RS_MAX_SECTIONS ((IIR_RS_MAX_ORDER + 1) / 2)

typedef struct {
    int   order;          /* Butterworth order, 1..IIR_RS_MAX_ORDER          */
    int   num_sections;   /* ceil(order / 2)                                 */
    int   decim;          /* integer decimation factor (3 for 48k -> 16k)    */
    float fs_in;          /* input sample rate, e.g. 48000                   */
    float cutoff_hz;      /* -3 dB cutoff of the low-pass, must be < fs_out/2*/
    /* sos[i] = {b0, b1, b2, a1, a2}, a0 normalised to 1                      */
    float sos[IIR_RS_MAX_SECTIONS][5];
    /* DF2T delay line, state[i] = {z1, z2}                                   */
    float state[IIR_RS_MAX_SECTIONS][2];
    int   phase;          /* input-sample counter modulo decim (next output
                             is produced when phase wraps to 0)              */
} IirResampler;

/*
 * Design the Butterworth low-pass and zero the state.
 * fs_out must divide fs_in exactly (48000 / 16000 -> decim = 3).
 * Returns 0 on success, negative error code otherwise.
 */
int  iir_resampler_init(IirResampler *r, float fs_in, float fs_out,
                        float cutoff_hz, int order);

/* Heap-allocate + init. Returns NULL on design failure. */
IirResampler *iir_resampler_create(float fs_in, float fs_out,
                                   float cutoff_hz, int order);
void          iir_resampler_destroy(IirResampler *r);

/* Clear filter memory and phase; coefficients are kept. */
void iir_resampler_reset(IirResampler *r);

/*
 * Safe output-buffer size for a call feeding n_in inputs, valid for any
 * current phase: ceil(n_in / decim).
 */
int iir_resampler_max_out(const IirResampler *r, int n_in);

/*
 * Exact number of outputs that will be produced for n_in inputs from the
 * current phase. Always <= iir_resampler_max_out().
 */
int iir_resampler_out_count(const IirResampler *r, int n_in);

/*
 * Streaming: filter + decimate n_in input samples.
 * out must hold iir_resampler_max_out(r, n_in) floats; in/out must not alias.
 * Returns the number of outputs written, or negative on error.
 */
int iir_resampler_process(IirResampler *r, const float *in, int n_in,
                          float *out);

/*
 * Offline convenience: design internally, process the whole signal.
 * out must hold ceil(n_in / 3) floats.
 * Returns the number of outputs written, or negative on error.
 */
int iir_resampler_process_offline(const float *in, int n_in, float fs_in,
                                  float fs_out, float cutoff_hz, int order,
                                  float *out);

/*
 * Streaming, 16-bit integer I/O: identical filtering and decimation to
 * iir_resampler_process, but accepts and produces int16_t PCM.
 *
 * Conversion convention (full-scale sine in -> full-scale sine out):
 *   in  -> float:  x = (float)s16 * (1.0f / 32768.0f)    [-32768, 32767] -> [-1, +0.99997]
 *   float -> out:  round-half-away-from-zero, then clamp to [-32768, 32767]
 *
 * The filter state is shared with the float API — a single IirResampler
 * handle can serve both, but not concurrently.
 *
 * out must hold iir_resampler_max_out(r, n_in) int16_t; in/out must not alias.
 * Returns the number of outputs written, or negative on error.
 */
int iir_resampler_process_s16(IirResampler *r, const int16_t *in, int n_in,
                              int16_t *out);

/*
 * Offline convenience, 16-bit integer I/O.
 * out must hold ceil(n_in / 3) int16_t.
 * Returns the number of outputs written, or negative on error.
 */
int iir_resampler_process_offline_s16(const int16_t *in, int n_in,
                                      float fs_in, float fs_out,
                                      float cutoff_hz, int order,
                                      int16_t *out);

/*
 * Streaming, Q31 fixed-point I/O (int32_t, range [-2^31, 2^31-1]).
 *
 * Conversion convention (full-scale sine in -> full-scale sine out):
 *   in  -> float:  x = (float)((double)q31 / 2147483648.0)
 *                   [-2147483648, 2147483647] -> [-1.0, +0.9999999995]
 *   float -> out:  round-half-away-from-zero, clamp to [-2^31, 2^31-1]
 *
 * Note: float32 has only 24 bits of mantissa, so the innermost 8 bits of
 * Q31 input are quantised on the way in. The filter itself runs in
 * float32 regardless; this is not a precision loss relative to the
 * existing float API.
 *
 * out must hold iir_resampler_max_out(r, n_in) int32_t; in/out must not alias.
 * Returns the number of outputs written, or negative on error.
 */
int iir_resampler_process_q31(IirResampler *r, const int32_t *in, int n_in,
                              int32_t *out);

/*
 * Offline convenience, Q31 fixed-point I/O.
 * out must hold ceil(n_in / 3) int32_t.
 * Returns the number of outputs written, or negative on error.
 */
int iir_resampler_process_offline_q31(const int32_t *in, int n_in,
                                      float fs_in, float fs_out,
                                      float cutoff_hz, int order,
                                      int32_t *out);

/*
 * Streaming, Q23 fixed-point I/O (24-bit audio stored in int32_t,
 * range [-2^23, 2^23-1] = [-8388608, 8388607]).
 *
 * Conversion convention (full-scale sine in -> full-scale sine out):
 *   in  -> float:  x = (float)q23 * (1.0f / 8388608.0f)
 *                   [-8388608, 8388607] -> [-1.0, +0.99999988]
 *   float -> out:  round-half-away-from-zero, clamp to [-2^23, 2^23-1]
 *
 * Q23 fits exactly in float32 mantissa (2^23 < 2^24), so the conversion
 * is lossless in both directions (up to rounding on the way out).
 *
 * out must hold iir_resampler_max_out(r, n_in) int32_t; in/out must not alias.
 * Returns the number of outputs written, or negative on error.
 */
int iir_resampler_process_q23(IirResampler *r, const int32_t *in, int n_in,
                              int32_t *out);

/*
 * Offline convenience, Q23 fixed-point I/O.
 * out must hold ceil(n_in / 3) int32_t.
 * Returns the number of outputs written, or negative on error.
 */
int iir_resampler_process_offline_q23(const int32_t *in, int n_in,
                                      float fs_in, float fs_out,
                                      float cutoff_hz, int order,
                                      int32_t *out);

/*
 * Copy the designed SOS coefficients (num_sections rows of 5: b0 b1 b2 a1 a2)
 * out to the caller. Returns num_sections, or negative on error.
 * Intended for verification / introspection.
 */
int iir_resampler_get_sos(const IirResampler *r, float *sos_out);

#ifdef __cplusplus
}
#endif
#endif /* IIR_RESAMPLER_H */

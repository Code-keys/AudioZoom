/**
 * webrtc_agc.h — WebRTC AGC (Automatic Gain Control) C Implementation
 *
 * Ported from the WebRTC C source at:
 *   modules/audio_processing/agc/{analog,digital}_agc.{c,h}
 *   modules/audio_processing/agc/include/gain_control.h
 *
 * Supports 8 kHz, 16 kHz, and 32 kHz sample rates.
 * Three modes:
 *   kAgcModeUnchanged        = 0  — only saturation protection
 *   kAgcModeAdaptiveAnalog   = 1  — adaptive analog gain + digital AGC
 *   kAgcModeAdaptiveDigital  = 2  — adaptive digital AGC only
 *   kAgcModeFixedDigital     = 3  — fixed digital gain
 *
 * Dependencies: kiss_fft (optional, for spectral processing)
 */

#ifndef WEBRTC_AGC_H
#define WEBRTC_AGC_H

#include <stdint.h>
#include <stdbool.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * Constants
 * ========================================================================= */

#define AGC_UNSPECIFIED_ERROR       18000
#define AGC_UNINITIALIZED_ERROR     18002
#define AGC_BAD_PARAMETER_ERROR     18004

#define AGC_DEFAULT_TARGET_LEVEL    1       /* -1 dBOv */
#define AGC_DEFAULT_COMP_GAIN       9       /* 9 dB */

#define ANALOG_TARGET_LEVEL         11
#define ANALOG_TARGET_LEVEL_2       5
#define OFFSET_ENV_TO_RMS           9
#define DIGITAL_REF_AT_0_COMP_GAIN  4
#define DIFF_REF_TO_ANALOG          5
#define RXX_BUFFER_LEN              10

#define K_MSEC_SPEECH_INNER         520
#define K_MSEC_SPEECH_OUTER         340
#define K_NORMAL_VAD_THRESHOLD      400
#define K_ALPHA_SHORT_TERM          6
#define K_ALPHA_LONG_TERM           10
#define K_AVG_DECAY_TIME            250
#define K_MUTE_GUARD_TIME_MS        8000
#define K_INIT_CHECK                42
#define GAIN_TBL_LEN                32

/* AGC Modes */
typedef enum {
    kAgcModeUnchanged       = 0,
    kAgcModeAdaptiveAnalog  = 1,
    kAgcModeAdaptiveDigital = 2,
    kAgcModeFixedDigital    = 3
} AgcMode;

/* =========================================================================
 * Gain/Suppression Tables (Q-format constants)
 * ========================================================================= */

/* Gen function table (Q8) */
extern const uint16_t k_gen_func_table[128];

/* Analog gain table (Q12) — 32 entries */
extern const int32_t k_gain_table_analog[32];

/* Virtual mic gain table (Q10) — 128 entries */
extern const int32_t k_gain_table_virtual_mic[128];

/* Virtual mic suppression table (Q10) — 128 entries */
extern const int32_t k_suppression_table_virtual_mic[128];

/* Target energy level table (Q(-7)) — 64 entries */
extern const int32_t k_target_level_table[64];

/* Slopes and offsets for exponential curve (Q13 / Q14) */
extern const int16_t k_slope1[8];
extern const int16_t k_offset1[8];
extern const int16_t k_slope2[8];
extern const int16_t k_offset2[8];

/* =========================================================================
 * SPL Helper Macros
 * ========================================================================= */

static inline int32_t spl_mul_16_16(int16_t a, int16_t b) {
    return (int32_t)a * (int32_t)b;
}

static inline int32_t spl_mul_16_u16(int16_t a, uint16_t b) {
    return (int32_t)a * (int32_t)b;
}

static inline int32_t spl_mul_32_16(int32_t a, int16_t b) {
    return a * (int32_t)b;
}

static inline int32_t spl_rshift_w16(int32_t val, int shift) {
    if (shift <= 0) return val;
    return val >> shift;
}

static inline int32_t spl_lshift_w16(int32_t val, int shift) {
    if (shift <= 0) return val;
    return val << shift;
}

static inline int32_t spl_rshift_w32(int32_t val, int shift) {
    if (shift <= 0) return val;
    return val >> shift;
}

static inline int32_t spl_lshift_w32(int32_t val, int shift) {
    if (shift <= 0) return val;
    return val << shift;
}

static inline uint32_t spl_rshift_u32(uint32_t val, int shift) {
    if (shift <= 0) return val;
    return val >> shift;
}

static inline int32_t spl_abs_w32(int32_t val) {
    return val < 0 ? -val : val;
}

static inline int16_t spl_min(int16_t a, int16_t b) {
    return a < b ? a : b;
}

static inline int16_t spl_max(int16_t a, int16_t b) {
    return a > b ? a : b;
}

static inline int32_t spl_add_sat_w16(int32_t a, int32_t b) {
    int32_t r = a + b;
    if (r > 32767) return 32767;
    if (r < -32768) return -32768;
    return r;
}

static inline int32_t spl_mul_16_16_rsft(int16_t a, int16_t b, int shift) {
    return ((int32_t)a * (int32_t)b) >> shift;
}

static inline int32_t spl_umul_32_16(uint32_t a, uint16_t b) {
    return (int32_t)(a * (uint32_t)b);
}

static inline int32_t spl_shift_w32(int32_t val, int shift) {
    if (shift > 0) return val << shift;
    if (shift < 0) return val >> (-shift);
    return val;
}

/* Count leading zeros in a 32-bit unsigned value */
static inline int norm_u32(uint32_t val) {
    if (val == 0) return 31;
    int count = 0;
    uint32_t v = val;
    if ((v & 0xFFFF0000) == 0) { count += 16; v <<= 16; }
    if ((v & 0xFF000000) == 0) { count += 8;  v <<= 8; }
    if ((v & 0xF0000000) == 0) { count += 4;  v <<= 4; }
    if ((v & 0xC0000000) == 0) { count += 2;  v <<= 2; }
    if ((v & 0x80000000) == 0) { count += 1; }
    return count;
}

/* Count leading zeros of a signed 32-bit integer (bit pattern) */
static inline int norm_w32(int32_t val) {
    if (val == 0) return 31;
    if (val < 0) return 0;
    return norm_u32((uint32_t)val);
}

/* Integer square root (WebRtcSpl_Sqrt) */
static inline int32_t spl_sqrt(int32_t val) {
    if (val <= 0) return 0;
    return (int32_t)(sqrt((double)val) + 0.5);
}

/* Divide int32 by int16 */
static inline int32_t spl_div_w32_w16(int32_t num, int16_t den) {
    if (den == 0) return num >= 0 ? 0x7FFFFFFF : -0x80000000;
    return num / den;
}

/* Divide int32 by int16, return int16 result */
static inline int16_t spl_div_w32_w16_res_w16(int32_t num, int16_t den) {
    if (den == 0) return 0x7FFF;
    int32_t r = num / den;
    if (r > 32767) return 32767;
    if (r < -32768) return -32768;
    return (int16_t)r;
}

/* AGC macros */
static inline int32_t agc_mul32(int32_t a, int32_t b) {
    return ((b >> 13) * a + ((0x00001FFF & b) * a)) >> 13;
}

static inline int32_t agc_scalediff32(int32_t a, int32_t b, int32_t c) {
    return c + ((b >> 16) * a + (((0x0000FFFF & b) * a) >> 16));
}

/* =========================================================================
 * VAD (Voice Activity Detection)
 * ========================================================================= */

#define AGC_VAD_DOWN_STATE_SIZE 8

typedef struct {
    int32_t hp_state;          /* High-pass filter state */
    int32_t log_ratio;         /* log(P(active)/P(inactive)), Q10 */
    int32_t mean_long_term;    /* Q10 */
    int32_t variance_long_term;/* Q8 */
    int32_t std_long_term;
    int32_t mean_short_term;   /* Q10 */
    int32_t variance_short_term;/* Q8 */
    int32_t std_short_term;
    int32_t counter;
    int32_t down_state[AGC_VAD_DOWN_STATE_SIZE];
} AgcVad;

void agc_vad_init(AgcVad *state);
int32_t agc_vad_process(AgcVad *state, const int16_t *signal, int nr_samples);

/* =========================================================================
 * Digital AGC
 * ========================================================================= */

typedef struct {
    int32_t capacitor_slow;
    int32_t capacitor_fast;
    int32_t gain;
    int32_t gain_table[GAIN_TBL_LEN];
    int32_t gate_previous;
    int32_t agc_mode;
    AgcVad  vad_nearend;
    AgcVad  vad_farend;
} DigitalAgc;

int  digital_agc_init(DigitalAgc *state, int agc_mode);
void digital_agc_add_farend(DigitalAgc *state, const int16_t *in_far, int nr_samples);
int  digital_agc_process(DigitalAgc *state, const int16_t *in_near,
                         int16_t *out, int fs, bool low_level_signal);

/* =========================================================================
 * AGC Configuration
 * ========================================================================= */

typedef struct {
    bool    limiter_enable;
    int16_t target_level_dbfs;
    int16_t compression_gain_db;
} AgcConfig;

/* =========================================================================
 * Full AGC State
 * ========================================================================= */

typedef struct {
    int32_t fs;
    int16_t compression_gain_db;
    int16_t target_level_dbfs;
    int32_t agc_mode;
    bool    limiter_enable;
    AgcConfig default_config;
    AgcConfig used_config;
    int32_t init_flag;
    int32_t last_error;

    /* Target level parameters */
    int32_t analog_target_level;
    int32_t start_upper_limit;
    int32_t start_lower_limit;
    int32_t upper_primary_limit;
    int32_t lower_primary_limit;
    int32_t upper_secondary_limit;
    int32_t lower_secondary_limit;
    int32_t target_idx;
    int32_t analog_target;

    /* Filter state */
    int32_t filter_state[8];
    int32_t upper_limit;
    int32_t lower_limit;
    int32_t rxx160w32;
    int32_t rxx16_lp_w32;
    int32_t rxx160_lp_w32;
    int32_t rxx16_lp_w32_max;
    int32_t rxx16_vector[RXX_BUFFER_LEN];
    int32_t rxx16w32_array[2][5];
    int32_t env[2][10];

    int32_t rxx16pos;
    int32_t env_sum;
    int32_t vad_threshold;
    int32_t in_active;
    int32_t ms_too_low;
    int32_t ms_too_high;
    int32_t change_to_slow_mode;
    int32_t first_call;
    int32_t ms_zero;
    int32_t msec_speech_outer_change;
    int32_t msec_speech_inner_change;
    int32_t active_speech;
    int32_t mute_guard_ms;
    int32_t in_queue;

    /* Mic level variables */
    int32_t mic_ref;
    int32_t gain_table_idx;
    int32_t mic_gain_idx;
    int32_t mic_vol;
    int32_t max_level;
    int32_t max_analog;
    int32_t max_init;
    int32_t min_level;
    int32_t min_output;
    int32_t zero_ctrl_max;
    int32_t scale;

    AgcVad      vad_mic;
    DigitalAgc  digital_agc;
    bool        low_level_signal;
} AgcState;

/* =========================================================================
 * Main AGC API
 * ========================================================================= */

/**
 * Create a new AGC instance.
 * @return Pointer to allocated AgcState, or NULL on failure.
 */

AgcState *webrtc_agc_create(int sample_rate, int kAgcMode, int target_lv, int gain);

/**
 * Destroy an AGC instance.
 */
void webrtc_agc_destroy(AgcState *stt);

/**
 * Initialize AGC instance.
 * @param stt       AGC state
 * @param min_level Minimum mic level (0 for digital modes)
 * @param max_level Maximum mic level (255 for digital modes)
 * @param agc_mode  One of AgcMode values
 * @param fs        Sample rate: 8000, 16000, or 32000
 * @return 0 on success, -1 on failure
 */
int webrtc_agc_init(AgcState *stt, int min_level, int max_level,
             int agc_mode, int fs);

/**
 * Set AGC configuration.
 * @param stt    AGC state
 * @param config Configuration parameters
 * @return 0 on success, -1 on failure
 */
int agc_set_config(AgcState *stt, const AgcConfig *config);

/**
 * Add microphone input and compute envelope/energy.
 * @param stt     AGC state
 * @param in_mic  Input samples (int16_t)
 * @param samples Number of samples
 * @return 0 on success, -1 on failure
 */
int agc_add_mic(AgcState *stt, const int16_t *in_mic, int samples);

/**
 * Process one frame through AGC.
 * @param stt              AGC state
 * @param in_near          Input samples (int16_t)
 * @param samples          Number of samples
 * @param in_mic_level     Current mic level
 * @param echo             Echo flag (0 or 1)
 * @param out              Output samples (int16_t, can be same as in_near)
 * @param out_mic_level    [out] Updated mic level
 * @param saturation_warning [out] true if saturation detected
 * @return 0 on success, -1 on failure
 */
int webrtc_agc_process(AgcState *stt, const int16_t *in_near, int samples,
                int in_mic_level, int echo,
                int16_t *out, int *out_mic_level, bool *saturation_warning);
int webrtc_agc_process_fp32(AgcState *stt, const float *in_near, int samples,
                int in_mic_level, int echo,
                float *out, int *out_mic_level, bool *saturation_warning);

/**
 * Calculate the compressor gain table.
 * @param gain_table       Output gain table (Q16 values)
 * @param dig_comp_gain_db Digital compression gain in dB
 * @param target_level_dbfs Target level in dBFS
 * @param limiter_enable   Enable limiter
 * @param analog_target    Analog target level
 * @return 0 on success, -1 on failure
 */
int calculate_gain_table(int32_t *gain_table, int16_t dig_comp_gain_db,
                         int16_t target_level_dbfs, bool limiter_enable,
                         int16_t analog_target);


#ifdef __cplusplus
}
#endif

#endif /* WEBRTC_AGC_H */

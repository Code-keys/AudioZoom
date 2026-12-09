/**
 * webrtc_agc.c — WebRTC AGC (Automatic Gain Control) C Implementation
 *
 * Ported from the WebRTC C source at:
 *   modules/audio_processing/agc/{analog,digital}_agc.{c,h}
 *   modules/audio_processing/agc/include/gain_control.h
 *
 * Supports 8 kHz, 16 kHz, and 32 kHz sample rates.
 *
 * Dependencies: kiss_fft (optional, for spectral processing)
 */

#include "webrtc_agc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* =========================================================================
 * Gain/Suppression Tables
 * ========================================================================= */

const uint16_t k_gen_func_table[128] = {
    256,   485,   786,  1126,  1484,  1849,  2217,  2586,
    2955,  3324,  3693,  4063,  4432,  4801,  5171,  5540,
    5909,  6279,  6648,  7017,  7387,  7756,  8125,  8495,
    8864,  9233,  9603,  9972, 10341, 10711, 11080, 11449,
    11819, 12188, 12557, 12927, 13296, 13665, 14035, 14404,
    14773, 15143, 15512, 15881, 16251, 16620, 16989, 17359,
    17728, 18097, 18466, 18836, 19205, 19574, 19944, 20313,
    20682, 21052, 21421, 21790, 22160, 22529, 22898, 23268,
    23637, 24006, 24376, 24745, 25114, 25484, 25853, 26222,
    26592, 26961, 27330, 27700, 28069, 28438, 28808, 29177,
    29546, 29916, 30285, 30654, 31024, 31393, 31762, 32132,
    32501, 32870, 33240, 33609, 33978, 34348, 34717, 35086,
    35456, 35825, 36194, 36564, 36933, 37302, 37672, 38041,
    38410, 38780, 39149, 39518, 39888, 40257, 40626, 40996,
    41365, 41734, 42104, 42473, 42842, 43212, 43581, 43950,
    44320, 44689, 45058, 45428, 45797, 46166, 46536, 46905
};

const int32_t k_gain_table_analog[32] = {
    4096, 4251, 4412, 4579, 4752, 4932, 5118, 5312, 5513, 5722,
    5938, 6163, 6396, 6638, 6889, 7150, 7420, 7701, 7992, 8295,
    8609, 8934, 9273, 9623, 9987, 10365, 10758, 11165, 11587,
    12025, 12480, 12953
};

const int32_t k_gain_table_virtual_mic[128] = {
    1052, 1081, 1110, 1141, 1172, 1204, 1237, 1271, 1305, 1341,
    1378, 1416, 1454, 1494, 1535, 1577, 1620, 1664, 1710, 1757,
    1805, 1854, 1905, 1957, 2010, 2065, 2122, 2180, 2239, 2301,
    2364, 2428, 2495, 2563, 2633, 2705, 2779, 2855, 2933, 3013,
    3096, 3180, 3267, 3357, 3449, 3543, 3640, 3739, 3842, 3947,
    4055, 4166, 4280, 4397, 4517, 4640, 4767, 4898, 5032, 5169,
    5311, 5456, 5605, 5758, 5916, 6078, 6244, 6415, 6590, 6770,
    6956, 7146, 7341, 7542, 7748, 7960, 8178, 8402, 8631, 8867,
    9110, 9359, 9615, 9878, 10148, 10426, 10711, 11004, 11305,
    11614, 11932, 12258, 12593, 12938, 13292, 13655, 14029, 14412,
    14807, 15212, 15628, 16055, 16494, 16945, 17409, 17885, 18374,
    18877, 19393, 19923, 20468, 21028, 21603, 22194, 22801, 23425,
    24065, 24724, 25400, 26095, 26808, 27541, 28295, 29069, 29864,
    30681, 31520, 32382
};

const int32_t k_suppression_table_virtual_mic[128] = {
    1024, 1006, 988, 970, 952, 935, 918, 902, 886, 870,
    854, 839, 824, 809, 794, 780, 766, 752, 739, 726,
    713, 700, 687, 675, 663, 651, 639, 628, 616, 605,
    594, 584, 573, 563, 553, 543, 533, 524, 514, 505,
    496, 487, 478, 470, 461, 453, 445, 437, 429, 421,
    414, 406, 399, 392, 385, 378, 371, 364, 358, 351,
    345, 339, 333, 327, 321, 315, 309, 304, 298, 293,
    288, 283, 278, 273, 268, 263, 258, 254, 249, 244,
    240, 236, 232, 227, 223, 219, 215, 211, 208, 204,
    200, 197, 193, 190, 186, 183, 180, 176, 173, 170,
    167, 164, 161, 158, 155, 153, 150, 147, 145, 142,
    139, 137, 134, 132, 130, 127, 125, 123, 121, 118,
    116, 114, 112, 110, 108, 106, 104, 102
};

const int32_t k_target_level_table[64] = {
    134209536, 106606424, 84680493, 67264106,
    53429779, 42440782, 33711911, 26778323, 21270778, 16895980,
    13420954, 10660642, 8468049, 6726411, 5342978, 4244078,
    3371191, 2677832, 2127078, 1689598, 1342095, 1066064,
    846805, 672641, 534298, 424408, 337119, 267783, 212708,
    168960, 134210, 106606, 84680, 67264, 53430, 42441,
    33712, 26778, 21271, 16896, 13421, 10661, 8468, 6726,
    5343, 4244, 3371, 2678, 2127, 1690, 1342, 1066, 847,
    673, 534, 424, 337, 268, 213, 169, 134, 107, 85, 67
};

const int16_t k_slope1[8] = {21793, 12517, 7189, 4129, 2372, 1362, 472, 78};
const int16_t k_offset1[8] = {25395, 23911, 22206, 20737, 19612, 18805, 17951, 17367};
const int16_t k_slope2[8] = {2063, 1731, 1452, 1218, 1021, 857, 597, 337};
const int16_t k_offset2[8] = {18432, 18379, 18290, 18177, 18052, 17920, 17670, 17286};

/* =========================================================================
 * VAD (Voice Activity Detection)
 * ========================================================================= */

void agc_vad_init(AgcVad *state) {
    state->hp_state = 0;
    state->log_ratio = 0;
    state->mean_long_term = 15 << 10;
    state->variance_long_term = 500 << 8;
    state->std_long_term = 0;
    state->mean_short_term = 15 << 10;
    state->variance_short_term = 500 << 8;
    state->std_short_term = 0;
    state->counter = 3;
    memset(state->down_state, 0, sizeof(state->down_state));
}

/* 4-tap downsampling filter (used in VAD) */
static void downsample_4tap(const int16_t *in_data, int16_t *out_data, int32_t *state) {
    for (int i = 0; i < 4; i++) {
        int idx = 2 * i;
        int32_t tmp = state[0] + (int32_t)in_data[idx] + (int32_t)in_data[idx + 1];
        out_data[i] = (int16_t)((tmp >> 1) & 0xFFFF);
        state[0] = (int32_t)in_data[idx + 1] << 1;
    }
}

int32_t agc_vad_process(AgcVad *state, const int16_t *signal, int nr_samples) {
    int64_t nrg = 0;
    int32_t hp_state = state->hp_state;
    int sig_ptr = 0;

    /* Process in 10 sub-frames of 1ms */
    for (int subfr = 0; subfr < 10; subfr++) {
        int16_t buf1[8];
        int16_t buf2[4];

        if (nr_samples == 160) {
            for (int k = 0; k < 8; k++) {
                int32_t tmp32 = (int32_t)signal[sig_ptr + 2 * k] +
                                (int32_t)signal[sig_ptr + 2 * k + 1];
                buf1[k] = (int16_t)(tmp32 >> 1);
            }
            sig_ptr += 16;
            downsample_4tap(buf1, buf2, state->down_state);
        } else {
            for (int k = 0; k < 8; k++) {
                buf1[k] = signal[sig_ptr + k];
            }
            sig_ptr += 8;
            downsample_4tap(buf1, buf2, state->down_state);
        }

        /* High-pass filter and energy computation */
        for (int k = 0; k < 4; k++) {
            int32_t out_val = (int32_t)buf2[k] + hp_state;
            int32_t tmp32 = 600 * out_val;
            hp_state = (tmp32 >> 10) - buf2[k];
            nrg += ((int64_t)out_val * out_val) >> 6;
        }
    }

    state->hp_state = hp_state;

    /* Find number of leading zeros */
    if (nrg < 0) nrg = 0;
    uint32_t nrg_u = (uint32_t)(nrg & 0xFFFFFFFF);
    int zeros = norm_u32(nrg_u);

    /* Energy level in Q10 */
    int32_t dB = (15 - zeros) << 11;

    /* Update statistics */
    if (state->counter < K_AVG_DECAY_TIME) {
        state->counter++;
    }

    /* Short-term mean (Q10) */
    int32_t tmp32 = (state->mean_short_term * 15 + dB);
    state->mean_short_term = tmp32 >> 4;

    /* Short-term variance (Q8) */
    tmp32 = ((int64_t)dB * dB) >> 12;
    tmp32 += state->variance_short_term * 15;
    state->variance_short_term = tmp32 >> 4;

    /* Short-term std (Q10) */
    tmp32 = (int64_t)state->mean_short_term * state->mean_short_term;
    tmp32 = ((int64_t)state->variance_short_term << 12) - tmp32;
    state->std_short_term = spl_sqrt(tmp32);

    /* Long-term mean (Q10) */
    tmp32 = (int64_t)state->mean_long_term * state->counter + dB;
    state->mean_long_term = spl_div_w32_w16_res_w16(
        tmp32, spl_add_sat_w16(state->counter, 1));

    /* Long-term variance (Q8) */
    tmp32 = ((int64_t)dB * dB) >> 12;
    tmp32 += (int64_t)state->variance_long_term * state->counter;
    state->variance_long_term = spl_div_w32_w16(
        tmp32, spl_add_sat_w16(state->counter, 1));

    /* Long-term std (Q10) */
    tmp32 = (int64_t)state->mean_long_term * state->mean_long_term;
    tmp32 = ((int64_t)state->variance_long_term << 12) - tmp32;
    state->std_long_term = spl_sqrt(tmp32);

    /* Voice activity measure (Q10) */
    int32_t tmp16 = 3 << 12;  /* Q12 */
    if (state->std_long_term > 0) {
        tmp32 = ((int64_t)tmp16 * (dB - state->mean_long_term)) / state->std_long_term;
    } else {
        tmp32 = 0;
    }
    int32_t tmpU16 = 13 << 12;  /* Q12 */
    int32_t tmp32b = (int64_t)state->log_ratio * tmpU16;
    tmp32 += tmp32b >> 10;

    state->log_ratio = tmp32 >> 6;

    /* Clamp */
    if (state->log_ratio > 2048) state->log_ratio = 2048;
    if (state->log_ratio < -2048) state->log_ratio = -2048;

    return state->log_ratio;
}

/* =========================================================================
 * Digital AGC
 * ========================================================================= */

int digital_agc_init(DigitalAgc *state, int agc_mode) {
    if (agc_mode == kAgcModeFixedDigital) {
        state->capacitor_slow = 0;
    } else {
        state->capacitor_slow = 134217728;  /* 0.125 * 32768 * 32768 */
    }
    state->capacitor_fast = 0;
    state->gain = 65536;
    state->gate_previous = 0;
    state->agc_mode = agc_mode;
    agc_vad_init(&state->vad_nearend);
    agc_vad_init(&state->vad_farend);
    return 0;
}

void digital_agc_add_farend(DigitalAgc *state, const int16_t *in_far, int nr_samples) {
    agc_vad_process(&state->vad_farend, in_far, nr_samples);
}

int calculate_gain_table(int32_t *gain_table, int16_t dig_comp_gain_db,
                         int16_t target_level_dbfs, bool limiter_enable,
                         int16_t analog_target) {
    int32_t k_log10 = 54426;      /* log2(10) in Q14 */
    int32_t k_log10_2 = 49321;    /* 10*log10(2) in Q14 */
    int32_t k_log_e_1 = 23637;    /* log2(e) in Q14 */
    int16_t k_comp_ratio = 3;
    int16_t k_soft_limiter_left = 1;
    int32_t limiter_offset = 0;

    /* Calculate max digital gain and zero gain level */
    int32_t tmp32no1 = spl_mul_16_16(dig_comp_gain_db - analog_target, k_comp_ratio - 1);
    int16_t tmp16no1 = analog_target - target_level_dbfs;
    tmp16no1 += spl_div_w32_w16_res_w16(tmp32no1 + (k_comp_ratio >> 1), k_comp_ratio);
    int16_t max_gain = spl_max(tmp16no1, analog_target - target_level_dbfs);
    tmp32no1 = spl_mul_16_16(max_gain, k_comp_ratio);
    int16_t zero_gain_lvl = dig_comp_gain_db;
    zero_gain_lvl -= spl_div_w32_w16_res_w16(
        tmp32no1 + ((k_comp_ratio - 1) >> 1), k_comp_ratio - 1);
    if ((dig_comp_gain_db <= analog_target) && limiter_enable) {
        zero_gain_lvl += (analog_target - dig_comp_gain_db + k_soft_limiter_left);
        limiter_offset = 0;
    }

    /* diffGain = (compRatio-1)*digCompGaindB/compRatio */
    tmp32no1 = spl_mul_16_16(dig_comp_gain_db, k_comp_ratio - 1);
    int16_t diff_gain = spl_div_w32_w16_res_w16(
        tmp32no1 + (k_comp_ratio >> 1), k_comp_ratio);
    if (diff_gain < 0 || diff_gain >= 128) return -1;

    /* Limiter level */
    int16_t limiter_lvl_x = analog_target - (int16_t)limiter_offset;
    int limiter_idx = 2 + spl_div_w32_w16_res_w16(
        spl_lshift_w32(limiter_lvl_x, 13),
        spl_rshift_u32(k_log10_2, 1));
    tmp16no1 = spl_div_w32_w16_res_w16(
        (int32_t)limiter_offset + (k_comp_ratio >> 1), k_comp_ratio);
    int16_t limiter_lvl = target_level_dbfs + tmp16no1;

    /* constMaxGain = log2(1+2^(log2(e)*diffGain)) in Q8 */
    int32_t const_max_gain = k_gen_func_table[diff_gain];

    /* constLinApprox */
    int32_t const_lin_approx = 22817;  /* Q14 */

    /* den = 20*constMaxGain in Q8 */
    int32_t den = spl_mul_16_u16(20, (uint16_t)const_max_gain);

    for (int i = 0; i < 32; i++) {
        /* Scaled input level (compressor) */
        int16_t tmp16 = spl_mul_16_16(k_comp_ratio - 1, i - 1);  /* Q0 */
        int32_t tmp32_val = spl_mul_16_u16(tmp16, (uint16_t)k_log10_2) + 1;  /* Q14 */
        int32_t in_level = spl_div_w32_w16(tmp32_val, k_comp_ratio);  /* Q14 */

        /* diffGain - inLevel */
        in_level = spl_lshift_w32(diff_gain, 14) - in_level;  /* Q14 */

        /* abs(in_level) */
        int32_t abs_in_level = abs(in_level);

        /* LUT with interpolation */
        int int_part = abs_in_level >> 14;

        uint16_t tmp_u16;
        if (int_part + 1 < 128) {
            tmp_u16 = k_gen_func_table[int_part + 1] - k_gen_func_table[int_part];
        } else {
            tmp_u16 = 0;
        }
        uint32_t tmp_u32no1 = spl_mul_16_u16(tmp16, tmp_u16);
        tmp_u32no1 += (uint32_t)k_gen_func_table[int_part] << 14;
        uint32_t log_approx = tmp_u32no1 >> 8;  /* Q14 */

        /* Compensate for negative exponent */
        if (in_level < 0) {
            int zeros_count = norm_u32((uint32_t)abs_in_level);
            int zeros_scale = 0;
            uint32_t tmp_u32no2_val = 0;
            uint32_t tmp_u32no1_adj;
            if (zeros_count < 15) {
                tmp_u32no2_val = (uint32_t)abs_in_level >> (15 - zeros_count);
                tmp_u32no2_val = spl_umul_32_16(tmp_u32no2_val, (uint16_t)k_log_e_1);
                if (zeros_count < 9) {
                    tmp_u32no1_adj = tmp_u32no1 >> (9 - zeros_count);
                    zeros_scale = 9 - zeros_count;
                } else {
                    tmp_u32no2_val = tmp_u32no2_val >> (zeros_count - 9);
                    tmp_u32no1_adj = tmp_u32no1;
                }
            } else {
                tmp_u32no2_val = spl_umul_32_16(
                    (uint32_t)abs_in_level, (uint16_t)k_log_e_1);
                tmp_u32no2_val = tmp_u32no2_val >> 6;
                tmp_u32no1_adj = tmp_u32no1;
            }

            log_approx = 0;
            if (tmp_u32no2_val < tmp_u32no1_adj) {
                log_approx = (tmp_u32no1_adj - tmp_u32no2_val) >> (8 - zeros_scale);
            }
        }

        int32_t num_fix = spl_lshift_w32(
            spl_mul_16_u16(max_gain, (uint16_t)const_max_gain), 6);
        num_fix -= spl_mul_32_16((int32_t)log_approx, diff_gain);

        /* Calculate ratio */
        int zeros_count;
        if (num_fix > (den >> 8)) {
            zeros_count = norm_w32(num_fix);
        } else {
            zeros_count = norm_w32(den) + 8;
        }

        num_fix = spl_lshift_w32(num_fix, zeros_count);
        int32_t tmp32no1_shifted = spl_shift_w32(den, zeros_count - 8);

        if (num_fix < 0) {
            num_fix -= tmp32no1_shifted >> 1;
        } else {
            num_fix += tmp32no1_shifted >> 1;
        }

        int32_t y32;
        if (tmp32no1_shifted != 0) {
            y32 = num_fix / tmp32no1_shifted;
        } else {
            y32 = 0;
        }

        if (limiter_enable && (i < limiter_idx)) {
            int32_t tmp32_lim = spl_mul_16_u16(i - 1, (uint16_t)k_log10_2);
            tmp32_lim -= spl_lshift_w32(limiter_lvl, 14);
            y32 = spl_div_w32_w16(tmp32_lim + 10, 20);
        }

        int32_t tmp32_out;
        if (y32 > 39000) {
            tmp32_out = spl_mul_16_16(y32 >> 1, k_log10) + 4096;
            tmp32_out = spl_rshift_w32(tmp32_out, 13);
        } else {
            tmp32_out = spl_mul_16_16(y32, k_log10) + 8192;
            tmp32_out = spl_rshift_w32(tmp32_out, 14);
        }

        tmp32_out += 16 << 14;  /* Q14 */

        /* Calculate power (2^x) */
        if (tmp32_out > 0) {
            int int_part2 = tmp32_out >> 14;
            int32_t frac_part2 = tmp32_out & 0x3FFF;
            int32_t frac_part_out;
            if (frac_part2 >> 13) {
                int32_t tmp16_val = (2 << 14) - const_lin_approx;
                int32_t tmp32no2 = (1 << 14) - frac_part2;
                tmp32no2 = spl_mul_32_16(tmp32no2, (int16_t)tmp16_val);
                tmp32no2 = spl_rshift_w32(tmp32no2, 13);
                tmp32no2 = (1 << 14) - tmp32no2;
                frac_part_out = tmp32no2;
            } else {
                int32_t tmp16_val = const_lin_approx - (1 << 14);
                int32_t tmp32no2 = spl_mul_32_16(frac_part2, (int16_t)tmp16_val);
                tmp32no2 = spl_rshift_w32(tmp32no2, 13);
                frac_part_out = tmp32no2;
            }
            gain_table[i] = spl_lshift_w32(1, int_part2) +
                            spl_shift_w32(frac_part_out, int_part2 - 14);
        } else {
            gain_table[i] = 0;
        }
    }

    return 0;
}

int digital_agc_process(DigitalAgc *state, const int16_t *in_near,
                        int16_t *out, int fs, bool low_level_signal) {
    int32_t gains[11];
    int32_t env[10];

    /* Determine samples per ms */
    int L, L2;
    if (fs == 8000) {
        L = 8; L2 = 3;
    } else if (fs == 16000 || fs == 32000) {
        L = 16; L2 = 4;
    } else {
        return -1;
    }

    int frame_len = 10 * L;

    /* Copy input to output */
    if (in_near != out) {
        memcpy(out, in_near, frame_len * sizeof(int16_t));
    }

    /* VAD for near end */
    int32_t log_ratio = agc_vad_process(&state->vad_nearend, out, frame_len);

    /* Account for far end VAD */
    if (state->vad_farend.counter > 10) {
        int32_t tmp32 = 3 * log_ratio;
        log_ratio = (tmp32 - state->vad_farend.log_ratio) >> 2;
    }

    /* Determine decay factor */
    int32_t upper_thr = 1024;  /* Q10 */
    int32_t lower_thr = 0;     /* Q10 */
    int32_t decay;
    if (log_ratio > upper_thr) {
        decay = -65;
    } else if (log_ratio < lower_thr) {
        decay = 0;
    } else {
        int32_t tmp32 = (lower_thr - log_ratio) * 65;
        decay = tmp32 >> 10;
    }

    /* Adjust decay for long silence */
    if (state->agc_mode != kAgcModeFixedDigital) {
        if (state->vad_nearend.std_long_term < 4000) {
            decay = 0;
        } else if (state->vad_nearend.std_long_term < 8096) {
            int32_t tmp32 = (state->vad_nearend.std_long_term - 4000) * decay;
            decay = tmp32 >> 12;
        }
        if (low_level_signal) decay = 0;
    }

    /* Find max amplitude per sub-frame */
    for (int k = 0; k < 10; k++) {
        int32_t max_nrg = 0;
        for (int n = 0; n < L; n++) {
            int idx = k * L + n;
            int32_t nrg = (int32_t)out[idx] * (int32_t)out[idx];
            if (nrg > max_nrg) max_nrg = nrg;
        }
        env[k] = max_nrg;
    }

    /* Calculate gain per sub-frame */
    gains[0] = state->gain;
    int zeros_count = 0;
    int32_t frac = 0;

    for (int k = 0; k < 10; k++) {
        /* Fast envelope follower (decay ~131ms) */
        state->capacitor_fast = agc_scalediff32(
            -1000, state->capacitor_fast, state->capacitor_fast);
        if (env[k] > state->capacitor_fast) {
            state->capacitor_fast = env[k];
        }

        /* Slow envelope follower */
        if (env[k] > state->capacitor_slow) {
            state->capacitor_slow = agc_scalediff32(
                500, env[k] - state->capacitor_slow, state->capacitor_slow);
        } else {
            state->capacitor_slow = agc_scalediff32(
                decay, state->capacitor_slow, state->capacitor_slow);
        }

        /* Use max of both capacitors */
        int32_t cur_level = state->capacitor_fast > state->capacitor_slow ?
                            state->capacitor_fast : state->capacitor_slow;

        /* Translate signal level into gain */
        if (cur_level > 0) {
            zeros_count = norm_u32((uint32_t)cur_level);
        } else {
            zeros_count = 31;
        }
        int32_t tmp32 = spl_lshift_w32(cur_level, zeros_count) & 0x7FFFFFFF;
        frac = spl_rshift_w32(tmp32, 19);  /* Q12 */
        if (zeros_count - 1 >= 0 && zeros_count < 32) {
            int32_t tmp32_val = spl_mul_16_16(
                state->gain_table[zeros_count - 1] - state->gain_table[zeros_count], frac);
            gains[k + 1] = state->gain_table[zeros_count] +
                           spl_rshift_w32(tmp32_val, 12);
        } else if (zeros_count >= 32) {
            gains[k + 1] = state->gain_table[0];
        } else {
            gains[k + 1] = state->gain_table[0];
        }
    }

    /* Gate processing */
    int32_t zeros_combined = spl_lshift_w16(zeros_count, 9) - spl_rshift_w16(frac, 3);
    int zeros_fast;
    if (state->capacitor_fast > 0) {
        zeros_fast = norm_u32((uint32_t)state->capacitor_fast);
    } else {
        zeros_fast = 31;
    }
    int32_t tmp32 = spl_lshift_w32(state->capacitor_fast, zeros_fast) & 0x7FFFFFFF;
    int32_t zeros_fast_combined = spl_lshift_w16(zeros_fast, 9);
    zeros_fast_combined -= spl_rshift_w32(tmp32, 22);

    int32_t gate = 1000 + zeros_fast_combined - zeros_combined -
                   state->vad_nearend.std_short_term;

    if (gate < 0) {
        state->gate_previous = 0;
    } else {
        tmp32 = state->gate_previous * 7;
        gate = (gate + tmp32) >> 3;
        state->gate_previous = gate;
    }

    if (gate > 0) {
        int32_t gain_adj;
        if (gate < 2500) {
            gain_adj = (2500 - gate) >> 5;
        } else {
            gain_adj = 0;
        }
        for (int k = 0; k < 10; k++) {
            if ((gains[k + 1] - state->gain_table[0]) > 8388608) {
                tmp32 = spl_rshift_w32(gains[k + 1] - state->gain_table[0], 8);
                tmp32 = spl_mul_16_16(tmp32, 178 + gain_adj);
            } else {
                tmp32 = spl_mul_16_16(gains[k + 1] - state->gain_table[0], 178 + gain_adj);
                tmp32 = spl_rshift_w32(tmp32, 8);
            }
            gains[k + 1] = state->gain_table[0] + tmp32;
        }
    }

    /* Limit gain to avoid overload */
    for (int k = 0; k < 10; k++) {
        zeros_count = 10;
        if (gains[k + 1] > 47453132) {
            zeros_count = 16 - norm_w32(gains[k + 1]);
        }
        int32_t gain32 = spl_rshift_w32(gains[k + 1], zeros_count) + 1;
        gain32 = gain32 * gain32;
        while (agc_mul32(spl_rshift_w32(env[k], 12) + 1, gain32) >
               spl_shift_w32(32767, 2 * (1 - zeros_count + 10))) {
            if (gains[k + 1] > 8388607) {
                gains[k + 1] = spl_mul_16_16(spl_rshift_w32(gains[k + 1], 8), 253);
            } else {
                gains[k + 1] = spl_rshift_w32(spl_mul_16_16(gains[k + 1], 253), 8);
            }
            gain32 = spl_rshift_w32(gains[k + 1], zeros_count) + 1;
            gain32 = gain32 * gain32;
        }
    }

    /* Gain reductions 1ms earlier than increases */
    for (int k = 1; k < 10; k++) {
        if (gains[k] > gains[k + 1]) {
            gains[k] = gains[k + 1];
        }
    }

    /* Save start gain for next frame */
    state->gain = gains[10];

    /* Apply gain to first sub-frame */
    int32_t delta = spl_lshift_w32(gains[1] - gains[0], 4 - L2);
    int32_t gain32_val = spl_lshift_w32(gains[0], 4);
    for (int n = 0; n < L; n++) {
        int idx = n;
        int32_t sample_val = (int32_t)out[idx];
        tmp32 = spl_mul_16_16(sample_val, spl_rshift_w32(gain32_val + 127, 7));
        int32_t out_tmp = spl_rshift_w32(tmp32, 16);
        if (out_tmp > 4095) {
            out[idx] = 32767;
        } else if (out_tmp < -4096) {
            out[idx] = -32768;
        } else {
            tmp32 = spl_mul_16_16(sample_val, spl_rshift_w32(gain32_val, 4));
            int32_t result = spl_rshift_w32(tmp32, 16) & 0xFFFF;
            if (result > 32767) result -= 65536;
            if (result > 32767) result = 32767;
            if (result < -32768) result = -32768;
            out[idx] = (int16_t)result;
        }
        gain32_val += delta;
    }

    /* Apply gain to remaining sub-frames */
    for (int k = 1; k < 10; k++) {
        delta = spl_lshift_w32(gains[k + 1] - gains[k], 4 - L2);
        gain32_val = spl_lshift_w32(gains[k], 4);
        for (int n = 0; n < L; n++) {
            int idx = k * L + n;
            int32_t sample_val = (int32_t)out[idx];
            tmp32 = spl_mul_16_16(sample_val, spl_rshift_w32(gain32_val, 4));
            int32_t result = spl_rshift_w32(tmp32, 16) & 0xFFFF;
            if (result > 32767) result -= 65536;
            if (result > 32767) result = 32767;
            if (result < -32768) result = -32768;
            out[idx] = (int16_t)result;
            gain32_val += delta;
        }
    }

    return 0;
}

/* =========================================================================
 * Analog AGC
 * ========================================================================= */

static void update_agc_thresholds(AgcState *stt) {
    int16_t tmp16 = (DIFF_REF_TO_ANALOG * stt->compression_gain_db) + ANALOG_TARGET_LEVEL_2;
    tmp16 = spl_div_w32_w16_res_w16(tmp16, ANALOG_TARGET_LEVEL);
    stt->analog_target = DIGITAL_REF_AT_0_COMP_GAIN + tmp16;
    if (stt->analog_target < DIGITAL_REF_AT_0_COMP_GAIN) {
        stt->analog_target = DIGITAL_REF_AT_0_COMP_GAIN;
    }
    if (stt->agc_mode == kAgcModeFixedDigital) {
        stt->analog_target = stt->compression_gain_db;
    }

    stt->target_idx = ANALOG_TARGET_LEVEL + OFFSET_ENV_TO_RMS;

    /* Clamp target_idx to valid range */
    int ti = stt->target_idx;
    if (ti < 0) ti = 0;
    if (ti > 62) ti = 62;

    stt->analog_target_level = RXX_BUFFER_LEN * k_target_level_table[ti];
    int idx;

    idx = ti - 1; if (idx < 0) idx = 0;
    stt->start_upper_limit = RXX_BUFFER_LEN * k_target_level_table[idx];

    idx = ti + 1; if (idx > 62) idx = 62;
    stt->start_lower_limit = RXX_BUFFER_LEN * k_target_level_table[idx];

    idx = ti - 2; if (idx < 0) idx = 0;
    stt->upper_primary_limit = RXX_BUFFER_LEN * k_target_level_table[idx];

    idx = ti + 2; if (idx > 62) idx = 62;
    stt->lower_primary_limit = RXX_BUFFER_LEN * k_target_level_table[idx];

    idx = ti - 5; if (idx < 0) idx = 0;
    stt->upper_secondary_limit = RXX_BUFFER_LEN * k_target_level_table[idx];

    idx = ti + 5; if (idx > 62) idx = 62;
    stt->lower_secondary_limit = RXX_BUFFER_LEN * k_target_level_table[idx];

    stt->upper_limit = stt->start_upper_limit;
    stt->lower_limit = stt->start_lower_limit;
}

static int exp_curve(int32_t volume) {
    if (volume > 5243) {
        if (volume > 7864) {
            if (volume > 12124) return 7;
            return 6;
        }
        if (volume > 6554) return 5;
        return 4;
    }
    if (volume > 2621) {
        if (volume > 3932) return 3;
        return 2;
    }
    if (volume > 1311) return 1;
    return 0;
}

static int process_analog(AgcState *stt, int in_mic_level, int *out_mic_level,
                          int32_t vad_log_ratio, int echo, int *saturation_warning) {
    int32_t in_mic_level_tmp = in_mic_level << stt->scale;

    if (in_mic_level_tmp > stt->max_analog || in_mic_level_tmp < stt->min_level) {
        return -1;
    }

    if (stt->first_call == 0) {
        stt->first_call = 1;
        int32_t tmp32 = spl_rshift_w32(
            (int64_t)(stt->max_level - stt->min_level) * 51, 9);
        int32_t tmp_vol = stt->min_level + tmp32;
        if ((in_mic_level_tmp < tmp_vol) &&
            (stt->agc_mode == kAgcModeAdaptiveAnalog)) {
            in_mic_level_tmp = tmp_vol;
        }
        stt->mic_vol = in_mic_level_tmp;
    }

    if ((in_mic_level_tmp == stt->max_analog) && (stt->mic_vol > stt->max_analog)) {
        in_mic_level_tmp = stt->mic_vol;
    }

    if ((in_mic_level_tmp != stt->mic_vol) && (in_mic_level_tmp < stt->min_output)) {
        int32_t tmp32 = spl_rshift_w32(
            (int64_t)(stt->max_level - stt->min_level) * 51, 9);
        in_mic_level_tmp = stt->min_level + tmp32;
        stt->mic_vol = in_mic_level_tmp;
    }

    if (in_mic_level_tmp != stt->mic_vol) {
        stt->mic_vol = in_mic_level_tmp;
    }

    if (in_mic_level_tmp > stt->max_level) {
        stt->max_level = in_mic_level_tmp;
    }

    int32_t last_mic_vol = stt->mic_vol;

    /* Saturation control */
    int saturated = 0;
    for (int i = 0; i < 10; i++) {
        int16_t tmp_w16 = spl_rshift_w32(stt->env[0][i], 20);
        if (tmp_w16 > 875) {
            stt->env_sum += tmp_w16;
        }
    }
    if (stt->env_sum > 25000) {
        saturated = 1;
        stt->env_sum = 0;
    }
    stt->env_sum = spl_mul_16_16_rsft(stt->env_sum, 32440, 15);

    if (saturated) {
        stt->rxx160_lp_w32 = spl_mul_16_16(spl_rshift_w32(stt->rxx160_lp_w32, 3), 7);
        stt->zero_ctrl_max = stt->mic_vol;
        int32_t tmp32 = in_mic_level_tmp - stt->min_level;
        uint32_t tmp_u32 = 29591 * (uint32_t)tmp32;
        stt->mic_vol = spl_rshift_u32(tmp_u32, 15) + stt->min_level;
        if (stt->mic_vol > last_mic_vol - 2) {
            stt->mic_vol = last_mic_vol - 2;
        }
        in_mic_level_tmp = stt->mic_vol;
        if (stt->mic_vol < stt->min_output) {
            *saturation_warning = 1;
        }
        stt->ms_too_high = -100;
        stt->active_speech = 0;
        stt->rxx16_lp_w32_max = 0;
        stt->msec_speech_inner_change = K_MSEC_SPEECH_INNER;
        stt->msec_speech_outer_change = K_MSEC_SPEECH_OUTER;
        stt->change_to_slow_mode = 0;
        stt->mute_guard_ms = 0;
        stt->upper_limit = stt->start_upper_limit;
        stt->lower_limit = stt->start_lower_limit;
    }

    /* Zero control */
    int32_t tmp32_env = 0;
    for (int i = 0; i < 10; i++) {
        tmp32_env += stt->env[0][i];
    }
    if (tmp32_env < 500) {
        stt->ms_zero += 10;
    } else {
        stt->ms_zero = 0;
    }

    if (stt->mute_guard_ms > 0) {
        stt->mute_guard_ms -= 10;
    }

    if (stt->ms_zero > 500) {
        stt->ms_zero = 0;
        int32_t mid_val = spl_rshift_w32(stt->max_analog + stt->min_level + 1, 1);
        if (in_mic_level_tmp < mid_val) {
            int32_t tmp32 = spl_mul_16_16(1126, in_mic_level_tmp);
            in_mic_level_tmp = spl_rshift_w32(tmp32, 10);
            if (in_mic_level_tmp > stt->zero_ctrl_max) {
                in_mic_level_tmp = stt->zero_ctrl_max;
            }
            stt->mic_vol = in_mic_level_tmp;
        }
        stt->active_speech = 0;
        stt->rxx16_lp_w32_max = 0;
        stt->mute_guard_ms = K_MUTE_GUARD_TIME_MS;
    }

    /* Process 5 blocks of 16 samples */
    for (int i = 0; i < 5; i++) {
        int32_t rxx16w32 = stt->rxx16w32_array[0][i];
        int32_t tmp32 = spl_rshift_w32(
            rxx16w32 - stt->rxx16_vector[stt->rxx16pos], 3);
        stt->rxx160w32 += tmp32;
        stt->rxx16_vector[stt->rxx16pos] = rxx16w32;
        stt->rxx16pos++;
        if (stt->rxx16pos == RXX_BUFFER_LEN) stt->rxx16pos = 0;

        tmp32 = spl_rshift_w32(rxx16w32 - stt->rxx16_lp_w32, K_ALPHA_SHORT_TERM);
        stt->rxx16_lp_w32 += tmp32;

        if (vad_log_ratio > stt->vad_threshold) {
            if (stt->active_speech < 250) {
                stt->active_speech += 2;
                if (stt->rxx16_lp_w32 > stt->rxx16_lp_w32_max) {
                    stt->rxx16_lp_w32_max = stt->rxx16_lp_w32;
                }
            } else if (stt->active_speech == 250) {
                stt->active_speech += 2;
                tmp32 = spl_rshift_w32(stt->rxx16_lp_w32_max, 3);
                stt->rxx160_lp_w32 = spl_mul_16_16(tmp32, RXX_BUFFER_LEN);
            }

            tmp32 = spl_rshift_w32(
                stt->rxx160w32 - stt->rxx160_lp_w32, K_ALPHA_LONG_TERM);
            stt->rxx160_lp_w32 += tmp32;

            if (stt->rxx160_lp_w32 > stt->upper_secondary_limit) {
                stt->ms_too_high += 2;
                stt->ms_too_low = 0;
                stt->change_to_slow_mode = 0;
                if (stt->ms_too_high > stt->msec_speech_outer_change) {
                    stt->ms_too_high = 0;
                    tmp32 = spl_rshift_w32(stt->rxx160_lp_w32, 6);
                    stt->rxx160_lp_w32 = spl_mul_16_16(tmp32, 53);
                    tmp32 = 15 * stt->max_level + stt->mic_vol;
                    stt->max_level = spl_rshift_w32(tmp32, 4);
                    if (stt->max_level < stt->max_analog) {
                        stt->max_level = stt->max_analog;
                    }
                    stt->zero_ctrl_max = stt->mic_vol;
                    tmp32 = in_mic_level_tmp - stt->min_level;
                    uint32_t tmp_u32 = 31130 * (uint32_t)tmp32;
                    stt->mic_vol = spl_rshift_u32(tmp_u32, 15) + stt->min_level;
                    if (stt->mic_vol > last_mic_vol - 1) {
                        stt->mic_vol = last_mic_vol - 1;
                    }
                    in_mic_level_tmp = stt->mic_vol;
                    stt->active_speech = 0;
                    stt->rxx16_lp_w32_max = 0;
                }
            } else if (stt->rxx160_lp_w32 > stt->upper_limit) {
                stt->ms_too_high += 2;
                stt->ms_too_low = 0;
                stt->change_to_slow_mode = 0;
                if (stt->ms_too_high > stt->msec_speech_inner_change) {
                    stt->ms_too_high = 0;
                    tmp32 = spl_rshift_w32(stt->rxx160_lp_w32, 6);
                    stt->rxx160_lp_w32 = spl_mul_16_16(tmp32, 53);
                    tmp32 = 15 * stt->max_level + stt->mic_vol;
                    stt->max_level = spl_rshift_w32(tmp32, 4);
                    if (stt->max_level < stt->max_analog) {
                        stt->max_level = stt->max_analog;
                    }
                    stt->zero_ctrl_max = stt->mic_vol;
                    uint32_t tmp_u32 = 31621 * (uint32_t)(in_mic_level_tmp - stt->min_level);
                    stt->mic_vol = spl_rshift_u32(tmp_u32, 15) + stt->min_level;
                    if (stt->mic_vol > last_mic_vol - 1) {
                        stt->mic_vol = last_mic_vol - 1;
                    }
                    in_mic_level_tmp = stt->mic_vol;
                }
            } else if (stt->rxx160_lp_w32 < stt->lower_secondary_limit) {
                stt->ms_too_high = 0;
                stt->change_to_slow_mode = 0;
                stt->ms_too_low += 2;
                if (stt->ms_too_low > stt->msec_speech_outer_change) {
                    stt->ms_too_low = 0;
                    tmp32 = spl_lshift_w32(in_mic_level_tmp - stt->min_level, 14);
                    int32_t vol_norm;
                    if (stt->max_init != stt->min_level) {
                        vol_norm = spl_div_w32_w16_res_w16(
                            tmp32, stt->max_init - stt->min_level);
                    } else {
                        vol_norm = 16384;
                    }
                    int idx = exp_curve(vol_norm);
                    int32_t weight = k_offset1[idx] -
                                     spl_mul_16_16_rsft(k_slope1[idx], vol_norm, 13);
                    tmp32 = spl_rshift_w32(stt->rxx160_lp_w32, 6);
                    stt->rxx160_lp_w32 = spl_mul_16_16(tmp32, 67);
                    uint32_t tmp_u32 = (uint32_t)weight *
                                       (uint32_t)(in_mic_level_tmp - stt->min_level);
                    stt->mic_vol = spl_rshift_u32(tmp_u32, 14) + stt->min_level;
                    if (stt->mic_vol < last_mic_vol + 2) {
                        stt->mic_vol = last_mic_vol + 2;
                    }
                    in_mic_level_tmp = stt->mic_vol;
                }
            } else if (stt->rxx160_lp_w32 < stt->lower_limit) {
                stt->ms_too_high = 0;
                stt->change_to_slow_mode = 0;
                stt->ms_too_low += 2;
                if (stt->ms_too_low > stt->msec_speech_inner_change) {
                    stt->ms_too_low = 0;
                    tmp32 = spl_lshift_w32(in_mic_level_tmp - stt->min_level, 14);
                    int32_t vol_norm;
                    if (stt->max_init != stt->min_level) {
                        vol_norm = spl_div_w32_w16_res_w16(
                            tmp32, stt->max_init - stt->min_level);
                    } else {
                        vol_norm = 16384;
                    }
                    int idx = exp_curve(vol_norm);
                    int32_t weight = k_offset2[idx] -
                                     spl_mul_16_16_rsft(k_slope2[idx], vol_norm, 13);
                    tmp32 = spl_rshift_w32(stt->rxx160_lp_w32, 6);
                    stt->rxx160_lp_w32 = spl_mul_16_16(tmp32, 67);
                    uint32_t tmp_u32 = (uint32_t)weight *
                                       (uint32_t)(in_mic_level_tmp - stt->min_level);
                    stt->mic_vol = spl_rshift_u32(tmp_u32, 14) + stt->min_level;
                    if (stt->mic_vol < last_mic_vol + 1) {
                        stt->mic_vol = last_mic_vol + 1;
                    }
                    in_mic_level_tmp = stt->mic_vol;
                }
            } else {
                if (stt->change_to_slow_mode > 4000) {
                    stt->msec_speech_inner_change = 1000;
                    stt->msec_speech_outer_change = 500;
                    stt->upper_limit = stt->upper_primary_limit;
                    stt->lower_limit = stt->lower_primary_limit;
                } else {
                    stt->change_to_slow_mode += 2;
                }
                stt->ms_too_low = 0;
                stt->ms_too_high = 0;
                stt->mic_vol = in_mic_level_tmp;
            }
        }
    }

    /* Prevent gain increase during echo or mute guard */
    if (echo == 1 || (0 < stt->mute_guard_ms && stt->mute_guard_ms < K_MUTE_GUARD_TIME_MS)) {
        if (stt->mic_vol > last_mic_vol) {
            stt->mic_vol = last_mic_vol;
        }
    }

    /* Limit gain */
    if (stt->mic_vol > stt->max_level) {
        stt->mic_vol = stt->max_level;
    } else if (stt->mic_vol < stt->min_output) {
        stt->mic_vol = stt->min_output;
    }

    *out_mic_level = spl_rshift_w32(stt->mic_vol, stt->scale);
    if (*out_mic_level > spl_rshift_w32(stt->max_analog, stt->scale)) {
        *out_mic_level = spl_rshift_w32(stt->max_analog, stt->scale);
    }

    return 0;
}

/* =========================================================================
 * Main AGC API
 * ========================================================================= */
#include "utils.h"
AgcState *webrtc_agc_create(int sample_rate, int kAgcMode, int target_lv, int gain) {
    AgcState *agc = (AgcState *)calloc(1, sizeof(AgcState));

    /* Initialize AGC */
    int ret = webrtc_agc_init(agc, 0, 255, kAgcMode, sample_rate);
    if (ret != 0) {
        fprintf(stderr, "Failed to initialize AGC: %d\n", ret);
        webrtc_agc_destroy(agc);
        return 0;
    }

    /* Set configuration */
    AgcConfig config;
    config.limiter_enable = true;
    config.target_level_dbfs = target_lv;                   /* -1 dBOv */
    config.compression_gain_db = gain;                      /* 20 dB — enough to boost quiet signals to -1 dBFS */

    ret = agc_set_config(agc, &config);
    if (ret != 0) {
        fprintf(stderr, "Failed to set AGC config: %d\n", ret);
        webrtc_agc_destroy(agc);
        return 0;
    }
    ALOGD("AGC Configuration: Sample Rate: %d Hz\n", sample_rate);
    ALOGD("  Target Level: %d dBFS\n", config.target_level_dbfs);
    ALOGD("  Comp Gain:    %d dB\n\n", config.compression_gain_db);

    return agc;
}

void webrtc_agc_destroy(AgcState *stt) {
    if (stt) free(stt);
}

int webrtc_agc_init(AgcState *stt, int min_level, int max_level,
             int agc_mode, int fs) {
    if (!stt) return -1;

    if (digital_agc_init(&stt->digital_agc, agc_mode) != 0) {
        stt->last_error = AGC_UNINITIALIZED_ERROR;
        return -1;
    }

    stt->env_sum = 0;

    if (agc_mode < kAgcModeUnchanged || agc_mode > kAgcModeFixedDigital) {
        return -1;
    }

    stt->agc_mode = agc_mode;
    stt->fs = fs;
    agc_vad_init(&stt->vad_mic);

    /* Scale calculation (simplified: scale = 0 always) */
    stt->scale = 0;
    max_level <<= stt->scale;
    min_level <<= stt->scale;

    if (agc_mode == kAgcModeAdaptiveDigital) {
        min_level = 0;
        max_level = 255;
        stt->scale = 0;
    }

    int max_add = spl_rshift_w32(max_level - min_level, 2);

    stt->min_level = min_level;
    stt->max_analog = max_level;
    stt->max_level = max_level + max_add;
    stt->max_init = stt->max_level;
    stt->zero_ctrl_max = stt->max_analog;

    stt->mic_vol = stt->max_analog;
    if (agc_mode == kAgcModeAdaptiveDigital) {
        stt->mic_vol = 127;
    }
    stt->mic_ref = stt->mic_vol;
    stt->mic_gain_idx = 127;

    int32_t tmp32 = spl_rshift_w32(
        (int64_t)(stt->max_level - stt->min_level) * 10, 8);
    stt->min_output = stt->min_level + tmp32;

    stt->ms_too_low = 0;
    stt->ms_too_high = 0;
    stt->change_to_slow_mode = 0;
    stt->first_call = 0;
    stt->ms_zero = 0;
    stt->mute_guard_ms = 0;
    stt->gain_table_idx = 0;
    stt->msec_speech_inner_change = K_MSEC_SPEECH_INNER;
    stt->msec_speech_outer_change = K_MSEC_SPEECH_OUTER;
    stt->active_speech = 0;
    stt->rxx16_lp_w32_max = 0;
    stt->vad_threshold = K_NORMAL_VAD_THRESHOLD;
    stt->in_active = 0;

    for (int i = 0; i < RXX_BUFFER_LEN; i++) {
        stt->rxx16_vector[i] = 1000;
    }
    stt->rxx160w32 = 125 * RXX_BUFFER_LEN;
    stt->rxx16pos = 0;
    stt->rxx16_lp_w32 = 16284;

    for (int i = 0; i < 5; i++) {
        stt->rxx16w32_array[0][i] = 0;
    }
    for (int i = 0; i < 10; i++) {
        stt->env[0][i] = 0;
        stt->env[1][i] = 0;
    }
    stt->in_queue = 0;

    memset(stt->filter_state, 0, sizeof(stt->filter_state));

    stt->init_flag = K_INIT_CHECK;
    stt->default_config.limiter_enable = true;
    stt->default_config.target_level_dbfs = AGC_DEFAULT_TARGET_LEVEL;
    stt->default_config.compression_gain_db = AGC_DEFAULT_COMP_GAIN;

    if (agc_set_config(stt, &stt->default_config) == -1) {
        stt->last_error = AGC_UNSPECIFIED_ERROR;
        return -1;
    }
    stt->rxx160_lp_w32 = stt->analog_target_level;
    stt->low_level_signal = false;

    if (min_level >= max_level || (max_level & 0xFC000000)) {
        return -1;
    }
    return 0;
}

int agc_set_config(AgcState *stt, const AgcConfig *config) {
    if (stt->init_flag != K_INIT_CHECK) {
        stt->last_error = AGC_UNINITIALIZED_ERROR;
        return -1;
    }

    stt->limiter_enable = config->limiter_enable;
    stt->compression_gain_db = config->compression_gain_db;
    int16_t target = config->target_level_dbfs;
    if (target < 0 || target > 31) {
        stt->last_error = AGC_BAD_PARAMETER_ERROR;
        return -1;
    }
    stt->target_level_dbfs = target;

    if (stt->agc_mode == kAgcModeFixedDigital) {
        stt->compression_gain_db += target;
    }

    update_agc_thresholds(stt);

    if (calculate_gain_table(
            stt->digital_agc.gain_table,
            stt->compression_gain_db,
            stt->target_level_dbfs,
            stt->limiter_enable,
            stt->analog_target) == -1) {
        return -1;
    }

    stt->used_config.compression_gain_db = config->compression_gain_db;
    stt->used_config.limiter_enable = config->limiter_enable;
    stt->used_config.target_level_dbfs = config->target_level_dbfs;
    return 0;
}

/* Downsample 16 samples to 8 using simple averaging */
static void downsample_16_to_8(const int16_t *in_data, int16_t *out_data,
                               int32_t *state) {
    (void)state;  /* Unused in this simplified version */
    for (int i = 0; i < 8; i++) {
        int idx = 2 * i;
        out_data[i] = (int16_t)(((int32_t)in_data[idx] + (int32_t)in_data[idx + 1]) >> 1);
    }
}

int agc_add_mic(AgcState *stt, const int16_t *in_mic, int samples) {
    int M = 10;
    int L = 16;
    int sub_frames = 160;

    if (stt->fs == 8000) {
        if (samples == 80) {
            sub_frames = 80; M = 10; L = 8;
        } else if (samples == 160) {
            sub_frames = 80; M = 20; L = 8;
        } else {
            return -1;
        }
    } else if (stt->fs == 16000) {
        if (samples == 160) {
            sub_frames = 160; M = 10; L = 16;
        } else if (samples == 320) {
            sub_frames = 160; M = 20; L = 16;
        } else {
            return -1;
        }
    } else if (stt->fs == 32000) {
        if (samples == 160) {
            sub_frames = 160; M = 10; L = 16;
        } else {
            return -1;
        }
    }

    if (!in_mic) return -1;

    /* Make a working copy for gain application */
    int16_t *work_buf = (int16_t *)malloc(samples * sizeof(int16_t));
    if (!work_buf) return -1;
    memcpy(work_buf, in_mic, samples * sizeof(int16_t));

    /* Apply slowly varying digital gain if micVol > maxAnalog */
    if (stt->mic_vol > stt->max_analog) {
        int16_t tmp16 = stt->mic_vol - stt->max_analog;
        int32_t tmp32 = spl_mul_16_16(GAIN_TBL_LEN - 1, tmp16);
        int16_t tmp16_div = stt->max_level - stt->max_analog;
        int target_gain_idx = spl_div_w32_w16(tmp32, tmp16_div);
        if (target_gain_idx < 0) target_gain_idx = 0;
        if (target_gain_idx > GAIN_TBL_LEN - 1) target_gain_idx = GAIN_TBL_LEN - 1;

        if (stt->gain_table_idx < target_gain_idx) {
            stt->gain_table_idx++;
        } else if (stt->gain_table_idx > target_gain_idx) {
            stt->gain_table_idx--;
        }

        int32_t gain = k_gain_table_analog[stt->gain_table_idx];
        for (int i = 0; i < samples; i++) {
            int32_t sample = spl_rshift_w32(
                spl_mul_16_u16(work_buf[i], (uint16_t)gain), 12);
            if (sample > 32767) work_buf[i] = 32767;
            else if (sample < -32768) work_buf[i] = -32768;
            else work_buf[i] = (int16_t)sample;
        }
    } else {
        stt->gain_table_idx = 0;
    }

    /* Compute envelope */
    int env_ptr;
    if ((M == 10) && (stt->in_queue > 0)) {
        env_ptr = 1;
    } else {
        env_ptr = 0;
    }

    for (int i = 0; i < M; i++) {
        int32_t max_nrg = 0;
        for (int n = 0; n < L; n++) {
            int idx = i * L + n;
            if (idx < samples) {
                int32_t nrg = (int32_t)work_buf[idx] * (int32_t)work_buf[idx];
                if (nrg > max_nrg) max_nrg = nrg;
            }
        }
        stt->env[env_ptr][i] = max_nrg;
    }

    /* Compute energy */
    int e_ptr;
    if ((M == 10) && (stt->in_queue > 0)) {
        e_ptr = 1;
    } else {
        e_ptr = 0;
    }

    for (int i = 0; i < M / 2; i++) {
        int16_t tmp_speech[16];
        if (stt->fs == 16000) {
            /* DownsampleBy2: 32 -> 16 */
            int16_t ds_buf[32];
            for (int j = 0; j < 32; j++) {
                int idx = i * 32 + j;
                ds_buf[j] = (idx < samples) ? work_buf[idx] : 0;
            }
            downsample_16_to_8(ds_buf, tmp_speech, stt->filter_state);
            /* Fill remaining 8 with zeros */
            memset(tmp_speech + 8, 0, 8 * sizeof(int16_t));
        } else {
            int start = i * 16;
            for (int j = 0; j < 16; j++) {
                int idx = start + j;
                tmp_speech[j] = (idx < samples) ? work_buf[idx] : 0;
            }
        }

        /* Dot product with scale */
        int32_t dot = 0;
        for (int j = 0; j < 16; j++) {
            dot += (int32_t)tmp_speech[j] * (int32_t)tmp_speech[j];
        }
        stt->rxx16w32_array[e_ptr][i] = dot >> 4;  /* scale 4 */
    }

    /* Update queue */
    if ((stt->in_queue == 0) && (M == 10)) {
        stt->in_queue = 1;
    } else {
        stt->in_queue = 2;
    }

    /* Call VAD */
    for (int i = 0; i < samples; i += sub_frames) {
        int len = sub_frames;
        if (i + len > samples) len = samples - i;
        agc_vad_process(&stt->vad_mic, work_buf + i, len);
    }

    free(work_buf);
    return 0;
}

int webrtc_agc_process_fp32(AgcState *stt, const float *frame, int samples,
                      int in_mic_level, int echo,
                      float *out, int *out_mic_level, bool *saturation_warning)
{
    int16_t f1[samples], f2[samples];
    for (int i = 0; i < samples; ++i) {
        float s = frame[i] * 32768.0f;
        if (s > 32767.0f) s = 32767.0f;
        if (s < -32768.0f) s = -32768.0f;
        f1[i] = (int16_t)s;
    }
    int ret = webrtc_agc_process(stt,
                 f1, samples, in_mic_level, echo,
                 f2, out_mic_level, saturation_warning);
    for (int i = 0; i < samples; ++i) out[i] = f2[i] / 32768.0f;
    return ret;
}

int webrtc_agc_process(AgcState *stt, const int16_t *in_near, int samples,
                int in_mic_level, int echo,
                int16_t *out, int *out_mic_level, bool *saturation_warning) {
    int sub_frames = 0;
    if (stt->fs == 8000) {
        if (samples != 80 && samples != 160) return -1;
        sub_frames = 80;
    } else if (stt->fs == 16000) {
        if (samples != 160 && samples != 320) return -1;
        sub_frames = 160;
    } else if (stt->fs == 32000) {
        if (samples != 160 && samples != 320) return -1;
        sub_frames = 160;
    }

    int sat_warn = 0;
    *out_mic_level = in_mic_level;

    /* Copy input to output */
    memcpy(out, in_near, samples * sizeof(int16_t));

    /* Process each sub-frame */
    for (int i = 0; i < samples; i += sub_frames) {
        /* Digital AGC */
        int16_t *sub_out = out + i;
        digital_agc_process(&stt->digital_agc, sub_out, sub_out,
                            stt->fs, stt->low_level_signal);

        /* Analog AGC (for adaptive modes) */
        if (stt->agc_mode < kAgcModeFixedDigital) {
            process_analog(stt, in_mic_level, out_mic_level,
                           stt->vad_mic.log_ratio, echo, &sat_warn);
        }

        /* Update queue */
        if (stt->in_queue > 1) {
            memcpy(stt->env[0], stt->env[1], 10 * sizeof(int32_t));
            memcpy(stt->rxx16w32_array[0], stt->rxx16w32_array[1], 5 * sizeof(int32_t));
        }
        if (stt->in_queue > 0) {
            stt->in_queue--;
        }

        in_mic_level = *out_mic_level;
    }

    *saturation_warning = (sat_warn == 1);
    return 0;
}

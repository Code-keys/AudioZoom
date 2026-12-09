/*
 * WebRTC VAD — C faithful port of webrtc/common_audio/vad/
 *
 * Algorithm: 6-band GMM-based Likelihood Ratio Test (LRT)
 *   1. Downsample to 8 kHz (allpass half-band filter)
 *   2. Extract 6 sub-band log-energies via binary-tree allpass filterbank
 *   3. GMM likelihood ratio test per band → global weighted decision
 *   4. Adaptive model update + overhang hysteresis
 *
 * License: BSD-3 (same as original WebRTC code)
 */

#include "webrtc_vad.h"
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 *  Aggressiveness mode tables
 * ============================================================================ */

typedef struct {
    int32_t over_hang_1[3];   /* 10ms, 20ms, 30ms */
    int32_t over_hang_2[3];
    int32_t local_thr[3];
    int32_t global_thr[3];
} ModeTable;

static const ModeTable MODE_TABLES[4] = {
    /* 0: Quality */
    { {8, 4, 3}, {14, 7, 5}, {24, 21, 24}, {57, 48, 57} },
    /* 1: Low bitrate */
    { {8, 4, 3}, {14, 7, 5}, {37, 32, 37}, {100, 80, 100} },
    /* 2: Aggressive */
    { {6, 3, 2}, {9, 5, 3}, {82, 78, 82}, {285, 260, 285} },
    /* 3: Very aggressive */
    { {6, 3, 2}, {9, 5, 3}, {94, 94, 94}, {1100, 1050, 1100} },
};

/* ============================================================================
 *  Helper: fixed-point division
 * ============================================================================ */

static int16_t WebRtcSpl_DivW32W16(int32_t num, int16_t den)
{
    if (den == 0)
        return (num >= 0) ? 0x7FFF : -0x8000;
    int32_t result = num / den;
    if (result > 0x7FFF)  return 0x7FFF;
    if (result < -0x8000) return -0x8000;
    return (int16_t)result;
}

static int32_t WebRtcSpl_NormW32(int32_t value)
{
    int32_t zeros = 0;
    if (value == 0) return 31;
    if (value < 0) value = ~value;
    for (int32_t i = 31; i >= 0; i--) {
        if (value & (1 << i)) break;
        zeros++;
    }
    return zeros;
}

static int32_t WebRtcSpl_NormU32(uint32_t value)
{
    int32_t zeros = 0;
    if (value == 0) return 32;
    for (int32_t i = 31; i >= 0; i--) {
        if (value & (1u << i)) break;
        zeros++;
    }
    return zeros;
}

/* ============================================================================
 *  Downsampling — allpass-based 2:1 decimation
 * ============================================================================ */

static void WebRtcVad_Downsampling(const int16_t *signal_in, int32_t *signal_out,
                                   int32_t filter_state[2], int in_len)
{
    int half_len = in_len >> 1;
    int32_t s0 = filter_state[0];
    int32_t s1 = filter_state[1];

    for (int n = 0; n < half_len; n++) {
        int32_t tmp1 = (s0 >> 1) + ((ALLPASS_COEFS_Q13[0] * (int32_t)signal_in[2 * n]) >> 14);
        if (tmp1 > 0x7FFF)  tmp1 = 0x7FFF;
        if (tmp1 < -0x8000) tmp1 = -0x8000;
        signal_out[n] = tmp1;
        s0 = (int32_t)signal_in[2 * n] - ((ALLPASS_COEFS_Q13[0] * tmp1) >> 12);

        int32_t tmp2 = (s1 >> 1) + ((ALLPASS_COEFS_Q13[1] * (int32_t)signal_in[2 * n + 1]) >> 14);
        if (tmp2 > 0x7FFF)  tmp2 = 0x7FFF;
        if (tmp2 < -0x8000) tmp2 = -0x8000;
        signal_out[n] += tmp2;
        s1 = (int32_t)signal_in[2 * n + 1] - ((ALLPASS_COEFS_Q13[1] * tmp2) >> 12);
    }

    filter_state[0] = s0;
    filter_state[1] = s1;
}

/* ============================================================================
 *  Allpass filter for filterbank splitting
 * ============================================================================ */

static void WebRtcVad_AllpassFilter(const int16_t *data_in, int data_len,
                                    int32_t coef, int32_t *filter_state,
                                    int32_t *data_out)
{
    int32_t state32 = (*filter_state) << 16;  /* Q15 */

    for (int i = 0; i < data_len; i++) {
        int32_t tmp32 = state32 + coef * (int32_t)data_in[i];
        int32_t tmp16 = tmp32 >> 16;  /* Q(-1) */
        data_out[i] = tmp16;
        state32 = ((int32_t)data_in[i] << 14) - coef * tmp16;
        state32 <<= 1;  /* Q15 */
    }

    *filter_state = state32 >> 16;
}

/* ============================================================================
 *  Split filter — divide signal into HP and LP halves
 * ============================================================================ */

static void WebRtcVad_SplitFilter(const int16_t *data_in, int data_len,
                                  int32_t *upper_state, int32_t *lower_state,
                                  int16_t *hp_out, int16_t *lp_out)
{
    int half_len = data_len >> 1;
    /* De-interleave even/odd samples */
    int16_t *even = (int16_t *)malloc(half_len * sizeof(int16_t));
    int16_t *odd  = (int16_t *)malloc(half_len * sizeof(int16_t));
    int32_t *hp   = (int32_t *)malloc(half_len * sizeof(int32_t));
    int32_t *lp   = (int32_t *)malloc(half_len * sizeof(int32_t));

    for (int i = 0; i < half_len; i++) {
        even[i] = data_in[2 * i];
        odd[i]  = data_in[2 * i + 1];
    }

    WebRtcVad_AllpassFilter(even, half_len, ALLPASS_COEFS_Q15[0], upper_state, hp);
    WebRtcVad_AllpassFilter(odd,  half_len, ALLPASS_COEFS_Q15[1], lower_state, lp);

    for (int i = 0; i < half_len; i++) {
        int32_t h = hp[i] - lp[i];
        int32_t l = hp[i] + lp[i];
        hp_out[i] = (int16_t)(h > 0x7FFF ? 0x7FFF : (h < -0x8000 ? -0x8000 : h));
        lp_out[i] = (int16_t)(l > 0x7FFF ? 0x7FFF : (l < -0x8000 ? -0x8000 : l));
    }

    free(even);
    free(odd);
    free(hp);
    free(lp);
}

/* ============================================================================
 *  High-pass filter (2nd-order IIR, 80 Hz cutoff @ 500 Hz)
 * ============================================================================ */

static void WebRtcVad_HighPassFilter(const int16_t *data_in, int data_len,
                                     int32_t filter_state[4], int16_t *data_out)
{
    for (int i = 0; i < data_len; i++) {
        int32_t tmp32 = HP_ZERO_COEFS[0] * (int32_t)data_in[i];
        tmp32 += HP_ZERO_COEFS[1] * filter_state[0];
        tmp32 += HP_ZERO_COEFS[2] * filter_state[1];
        filter_state[1] = filter_state[0];
        filter_state[0] = (int32_t)data_in[i];

        tmp32 -= HP_POLE_COEFS[1] * filter_state[2];
        tmp32 -= HP_POLE_COEFS[2] * filter_state[3];
        filter_state[3] = filter_state[2];
        filter_state[2] = tmp32 >> 14;
        data_out[i] = (int16_t)filter_state[2];
    }
}

/* ============================================================================
 *  Log of energy for one sub-band
 * ============================================================================ */

static int32_t WebRtcVad_LogOfEnergy(const int16_t *data_in, int data_len,
                                     int32_t offset, int32_t *total_energy)
{
    if (data_len == 0)
        return offset;

    /* Compute energy as int64 */
    int64_t energy = 0;
    for (int i = 0; i < data_len; i++) {
        int32_t val = (int32_t)data_in[i];
        energy += (int64_t)val * val;
    }

    if (energy == 0)
        return offset;

    /* Normalize energy to 15 bits */
    int32_t tot_rshifts = 0;
    int32_t norm_shifts = 17 - WebRtcSpl_NormU32((uint32_t)(energy & 0xFFFFFFFF));
    tot_rshifts += norm_shifts;

    if (norm_shifts < 0)
        energy <<= -norm_shifts;
    else
        energy >>= norm_shifts;

    energy &= 0x7FFF;

    /* log2(energy) in Q10 */
    int32_t log2_energy = K_LOG_ENERGY_INT + (((int32_t)energy & 0x3FFF) >> 4);

    /* 10 * log10(true_energy) in Q4 */
    int32_t log_energy = ((K_LOG_CONST * log2_energy) >> 19) + ((tot_rshifts * K_LOG_CONST) >> 9);

    if (log_energy < 0)
        log_energy = 0;

    log_energy += offset;

    /* Update total_energy */
    if (*total_energy <= MIN_ENERGY) {
        if (tot_rshifts >= 0)
            *total_energy += MIN_ENERGY + 1;
        else
            *total_energy += (int32_t)(energy >> (-tot_rshifts));
    }

    return log_energy;
}

/* ============================================================================
 *  Calculate features — 6 sub-band log-energies
 * ============================================================================ */

static void WebRtcVad_CalculateFeatures(FilterbankState *fb_state,
                                        const int16_t *data_in, int data_len,
                                        int32_t *total_power, int32_t features[NUM_CHANNELS])
{
    int half_len = data_len >> 1;
    int16_t *hp_buf = (int16_t *)malloc(half_len * sizeof(int16_t));
    int16_t *lp_buf = (int16_t *)malloc(half_len * sizeof(int16_t));

    int32_t total_energy = 0;

    /* Level 0: split at 2000 Hz */
    WebRtcVad_SplitFilter(data_in, data_len,
                          &fb_state->upper_state[0], &fb_state->lower_state[0],
                          hp_buf, lp_buf);

    /* Upper branch (2000-4000 Hz): split at 3000 Hz */
    int q_len = half_len >> 1;
    int16_t *hp1 = (int16_t *)malloc(q_len * sizeof(int16_t));
    int16_t *lp1 = (int16_t *)malloc(q_len * sizeof(int16_t));
    WebRtcVad_SplitFilter(hp_buf, half_len,
                          &fb_state->upper_state[1], &fb_state->lower_state[1],
                          hp1, lp1);
    /* features[5] = 3000-4000 Hz */
    features[5] = WebRtcVad_LogOfEnergy(hp1, q_len, OFFSET_VECTOR[5], &total_energy);
    /* features[4] = 2000-3000 Hz */
    features[4] = WebRtcVad_LogOfEnergy(lp1, q_len, OFFSET_VECTOR[4], &total_energy);

    /* Lower branch (0-2000 Hz): split at 1000 Hz */
    int16_t *hp2 = (int16_t *)malloc(q_len * sizeof(int16_t));
    int16_t *lp2 = (int16_t *)malloc(q_len * sizeof(int16_t));
    WebRtcVad_SplitFilter(lp_buf, half_len,
                          &fb_state->upper_state[2], &fb_state->lower_state[2],
                          hp2, lp2);
    /* features[3] = 1000-2000 Hz */
    features[3] = WebRtcVad_LogOfEnergy(hp2, q_len, OFFSET_VECTOR[3], &total_energy);

    /* (0-1000 Hz): split at 500 Hz */
    int eighth_len = q_len >> 1;
    int16_t *hp3 = (int16_t *)malloc(eighth_len * sizeof(int16_t));
    int16_t *lp3 = (int16_t *)malloc(eighth_len * sizeof(int16_t));
    WebRtcVad_SplitFilter(lp2, q_len,
                          &fb_state->upper_state[3], &fb_state->lower_state[3],
                          hp3, lp3);
    /* features[2] = 500-1000 Hz */
    features[2] = WebRtcVad_LogOfEnergy(hp3, eighth_len, OFFSET_VECTOR[2], &total_energy);

    /* (0-500 Hz): split at 250 Hz */
    int sixteenth_len = eighth_len >> 1;
    int16_t *hp4 = (int16_t *)malloc(sixteenth_len * sizeof(int16_t));
    int16_t *lp4 = (int16_t *)malloc(sixteenth_len * sizeof(int16_t));
    WebRtcVad_SplitFilter(lp3, eighth_len,
                          &fb_state->upper_state[4], &fb_state->lower_state[4],
                          hp4, lp4);
    /* features[1] = 250-500 Hz */
    features[1] = WebRtcVad_LogOfEnergy(hp4, sixteenth_len, OFFSET_VECTOR[1], &total_energy);

    /* (0-250 Hz): high-pass at 80 Hz → features[0] = 80-250 Hz */
    int16_t *hp_filtered = (int16_t *)malloc(sixteenth_len * sizeof(int16_t));
    WebRtcVad_HighPassFilter(lp4, sixteenth_len, fb_state->hp_filter_state, hp_filtered);
    features[0] = WebRtcVad_LogOfEnergy(hp_filtered, sixteenth_len, OFFSET_VECTOR[0], &total_energy);

    *total_power = total_energy;

    free(hp_buf);
    free(lp_buf);
    free(hp1); free(lp1);
    free(hp2); free(lp2);
    free(hp3); free(lp3);
    free(hp4); free(lp4);
    free(hp_filtered);
}

/* ============================================================================
 *  FindMinimum — adaptive threshold tracking
 * ============================================================================ */

static void FindMinimum_Init(FindMinimumState *fm)
{
    for (int i = 0; i < 16 * NUM_CHANNELS; i++) {
        fm->low_value_vector[i] = 10000;
        fm->index_vector[i] = 0;
    }
    for (int i = 0; i < NUM_CHANNELS; i++)
        fm->mean_value[i] = 1600;
    fm->frame_counter = 0;
}

static int32_t FindMinimum_Process(FindMinimumState *fm, int32_t feature_value, int channel)
{
    int offset = channel * 16;
    int32_t smallest[16];
    int32_t age[16];

    memcpy(smallest, &fm->low_value_vector[offset], 16 * sizeof(int32_t));
    memcpy(age, &fm->index_vector[offset], 16 * sizeof(int32_t));

    /* Age all values; remove those older than 100 */
    for (int i = 0; i < 16; i++) {
        if (age[i] != 100) {
            age[i]++;
        } else {
            /* Shift down */
            memmove(&smallest[i], &smallest[i + 1], (15 - i) * sizeof(int32_t));
            memmove(&age[i], &age[i + 1], (15 - i) * sizeof(int32_t));
            age[15] = 101;
            smallest[15] = 10000;
        }
    }

    /* Find insertion position (binary-search-style decision tree) */
    int position = -1;
    if (feature_value < smallest[7]) {
        if (feature_value < smallest[3]) {
            if (feature_value < smallest[1]) {
                position = (feature_value < smallest[0]) ? 0 : 1;
            } else if (feature_value < smallest[2]) {
                position = 2;
            } else {
                position = 3;
            }
        } else if (feature_value < smallest[5]) {
            position = (feature_value < smallest[4]) ? 4 : 5;
        } else if (feature_value < smallest[6]) {
            position = 6;
        } else {
            position = 7;
        }
    } else if (feature_value < smallest[15]) {
        if (feature_value < smallest[11]) {
            if (feature_value < smallest[9]) {
                position = (feature_value < smallest[8]) ? 8 : 9;
            } else if (feature_value < smallest[10]) {
                position = 10;
            } else {
                position = 11;
            }
        } else if (feature_value < smallest[13]) {
            position = (feature_value < smallest[12]) ? 12 : 13;
        } else if (feature_value < smallest[14]) {
            position = 14;
        } else {
            position = 15;
        }
    }

    /* Insert if a new small value was found */
    if (position > -1) {
        memmove(&smallest[position + 1], &smallest[position], (15 - position) * sizeof(int32_t));
        memmove(&age[position + 1], &age[position], (15 - position) * sizeof(int32_t));
        smallest[position] = feature_value;
        age[position] = 1;
    }

    /* Write back */
    memcpy(&fm->low_value_vector[offset], smallest, 16 * sizeof(int32_t));
    memcpy(&fm->index_vector[offset], age, 16 * sizeof(int32_t));

    /* Get current median */
    int32_t current_median;
    if (fm->frame_counter > 2)
        current_median = smallest[2];
    else if (fm->frame_counter > 0)
        current_median = smallest[0];
    else
        current_median = 1600;

    /* Exponential smoothing */
    int32_t alpha = 0;
    if (fm->frame_counter > 0) {
        alpha = (current_median < fm->mean_value[channel]) ? SMOOTHING_DOWN : SMOOTHING_UP;
    }

    int32_t tmp32 = (alpha + 1) * fm->mean_value[channel];
    tmp32 += (0x7FFF - alpha) * current_median;
    tmp32 += 16384;
    fm->mean_value[channel] = tmp32 >> 15;

    return fm->mean_value[channel];
}

/* ============================================================================
 *  Gaussian Probability (fixed-point)
 * ============================================================================ */

static void WebRtcVad_GaussianProbability(int32_t input_val, int32_t mean,
                                          int32_t std_val, int32_t *prob_out,
                                          int32_t *delta_out)
{
    /* inv_std = 1/std in Q10 */
    int32_t tmp32 = 131072 + (std_val >> 1);
    if (std_val == 0) {
        *prob_out = 0;
        *delta_out = 0;
        return;
    }
    int16_t inv_std = WebRtcSpl_DivW32W16(tmp32, (int16_t)std_val);

    /* inv_std2 = 1/std^2 in Q14 */
    int16_t tmp16 = inv_std >> 2;  /* Q8 */
    int32_t inv_std2 = ((int32_t)tmp16 * tmp16) >> 2;  /* Q14 */

    /* diff = input - mean in Q7 */
    int32_t diff = (input_val << 3) - mean;  /* Q4 -> Q7 */

    /* delta = (x - m) / s^2 in Q11 */
    int32_t delta = (inv_std2 * diff) >> 10;  /* Q11 */

    /* exponent = (x - m)^2 / (2 * s^2) in Q10 */
    int32_t exponent = (delta * diff) >> 9;  /* Q10 */

    int32_t exp_value = 0;
    if (exponent < K_COMP_VAR) {
        int32_t tmp = (K_LOG2_EXP * exponent) >> 12;  /* Q10 */
        tmp = -tmp;
        exp_value = 0x0400 | (tmp & 0x03FF);
        tmp = (~tmp) & 0xFFFF;
        int32_t shift = (tmp >> 10) + 1;
        if (shift > 0)
            exp_value >>= shift;
    }

    *prob_out = (int32_t)inv_std * exp_value;  /* Q20 */
    *delta_out = delta;
}

/* ============================================================================
 *  GMM Probability — core VAD decision + model update
 * ============================================================================ */

static int32_t WebRtcVad_GmmProbability(VadState *vad, const int32_t features[NUM_CHANNELS],
                                        int32_t total_power, int frame_length)
{
    /* Select thresholds based on frame length */
    int idx;
    if (frame_length == 80)       idx = 0;
    else if (frame_length == 160) idx = 1;
    else                          idx = 2;

    int32_t overhead1 = vad->over_hang_max_1[idx];
    int32_t overhead2 = vad->over_hang_max_2[idx];
    int32_t individual_test = vad->individual_thr[idx];
    int32_t total_test = vad->total_thr[idx];

    int32_t vadflag = 0;

    if (total_power > MIN_ENERGY) {
        int32_t delta_n[TABLE_SIZE] = {0};
        int32_t delta_s[TABLE_SIZE] = {0};
        int32_t ngprvec[TABLE_SIZE] = {0};
        int32_t sgprvec[TABLE_SIZE] = {0};
        int32_t noise_prob[2] = {0};
        int32_t speech_prob[2] = {0};
        int32_t sum_llr = 0;

        for (int channel = 0; channel < NUM_CHANNELS; channel++) {
            int32_t h0_test = 0;
            int32_t h1_test = 0;

            for (int k = 0; k < NUM_GAUSSIANS; k++) {
                int gaussian = channel + k * NUM_CHANNELS;
                int32_t prob_n, prob_s;

                /* Noise probability (Q20), delta in Q11 */
                WebRtcVad_GaussianProbability(features[channel],
                                              vad->noise_means[gaussian],
                                              vad->noise_stds[gaussian],
                                              &prob_n, &delta_n[gaussian]);
                noise_prob[k] = NOISE_DATA_WEIGHTS[gaussian] * prob_n;  /* Q27 */
                h0_test += noise_prob[k];

                /* Speech probability (Q20), delta in Q11 */
                WebRtcVad_GaussianProbability(features[channel],
                                              vad->speech_means[gaussian],
                                              vad->speech_stds[gaussian],
                                              &prob_s, &delta_s[gaussian]);
                speech_prob[k] = SPEECH_DATA_WEIGHTS[gaussian] * prob_s;  /* Q27 */
                h1_test += speech_prob[k];
            }

            /* Log-likelihood ratio approximation */
            int32_t shifts_h0 = (h0_test != 0) ? WebRtcSpl_NormW32(h0_test) : 31;
            int32_t shifts_h1 = (h1_test != 0) ? WebRtcSpl_NormW32(h1_test) : 31;
            int32_t log_lr = shifts_h0 - shifts_h1;

            sum_llr += log_lr * SPECTRUM_WEIGHT[channel];

            /* Local decision */
            if ((log_lr << 2) > individual_test)
                vadflag = 1;

            /* Conditional probabilities for model update */
            int32_t h0 = h0_test >> 12;  /* Q15 */
            if (h0 > 0) {
                int32_t tmp = (noise_prob[0] & 0xFFFFF000) << 2;  /* Q29 */
                ngprvec[channel] = WebRtcSpl_DivW32W16(tmp, (int16_t)h0);  /* Q14 */
                ngprvec[channel + NUM_CHANNELS] = 16384 - ngprvec[channel];
            } else {
                ngprvec[channel] = 16384;
            }

            int32_t h1 = h1_test >> 12;  /* Q15 */
            if (h1 > 0) {
                int32_t tmp = (speech_prob[0] & 0xFFFFF000) << 2;  /* Q29 */
                sgprvec[channel] = WebRtcSpl_DivW32W16(tmp, (int16_t)h1);  /* Q14 */
                sgprvec[channel + NUM_CHANNELS] = 16384 - sgprvec[channel];
            }
        }

        /* Global decision */
        if (sum_llr >= total_test)      vadflag = 1;

        /* ── Model update ──────────────────────────────────────────── */
        int32_t maxspe = 12800;
        for (int channel = 0; channel < NUM_CHANNELS; channel++) {
            int32_t feature_min = FindMinimum_Process(&vad->find_min, features[channel], channel);

            /* Noise global mean (Q14) */
            int32_t noise_gm = 0;
            for (int k = 0; k < NUM_GAUSSIANS; k++) {
                int g = channel + k * NUM_CHANNELS;
                noise_gm += vad->noise_means[g] * NOISE_DATA_WEIGHTS[g];
            }
            int32_t tmp1_s16 = noise_gm >> 6;  /* Q8 */

            for (int k = 0; k < NUM_GAUSSIANS; k++) {
                int gaussian = channel + k * NUM_CHANNELS;
                int32_t nmk = vad->noise_means[gaussian];
                int32_t smk = vad->speech_means[gaussian];
                int32_t nsk = vad->noise_stds[gaussian];
                int32_t ssk = vad->speech_stds[gaussian];

                /* ── Noise mean update ── */
                int32_t nmk2 = nmk;
                if (!vadflag) {
                    int32_t delt = (ngprvec[gaussian] * delta_n[gaussian]) >> 11;  /* Q14 */
                    nmk2 = nmk + ((delt * NOISE_UPDATE_CONST) >> 22);
                }

                /* Long-term correction */
                int32_t ndelt = (feature_min << 4) - tmp1_s16;  /* Q8 */
                int32_t nmk3 = nmk2 + ((ndelt * BACK_ETA) >> 9);

                /* Clamp noise mean */
                int32_t lo = (k + 5) << 7;
                int32_t hi = (72 + k - channel) << 7;
                if (nmk3 < lo) nmk3 = lo;
                if (nmk3 > hi) nmk3 = hi;
                vad->noise_means[gaussian] = nmk3;

                /* ── Speech mean / std update ── */
                if (vadflag) {
                    int32_t delt = (sgprvec[gaussian] * delta_s[gaussian]) >> 11;  /* Q14 */
                    int32_t tmp_s16 = (delt * SPEECH_UPDATE_CONST) >> 21;  /* Q8 */
                    int32_t smk2 = smk + ((tmp_s16 + 1) >> 1);
                    int32_t maxmu = maxspe + 640;
                    if (smk2 < MINIMUM_MEAN[k]) smk2 = MINIMUM_MEAN[k];
                    if (smk2 > maxmu) smk2 = maxmu;
                    vad->speech_means[gaussian] = smk2;

                    /* Speech std update */
                    tmp_s16 = (smk + 4) >> 3;  /* Q4 */
                    tmp_s16 = features[channel] - tmp_s16;
                    int32_t tmp1_s32 = (delta_s[gaussian] * tmp_s16) >> 3;  /* Q12 */
                    int32_t tmp2_s32 = tmp1_s32 - 4096;
                    int32_t tmp_s16_2 = sgprvec[gaussian] >> 2;
                    tmp1_s32 = tmp_s16_2 * tmp2_s32;  /* Q24 */
                    tmp2_s32 = tmp1_s32 >> 4;  /* Q20 */

                    if (tmp2_s32 > 0)
                        tmp_s16 = WebRtcSpl_DivW32W16(tmp2_s32, (int16_t)(ssk * 10));
                    else
                        tmp_s16 = -WebRtcSpl_DivW32W16(-tmp2_s32, (int16_t)(ssk * 10));
                    tmp_s16 += 128;
                    ssk += tmp_s16 >> 8;
                    if (ssk < MIN_STD_VAL) ssk = MIN_STD_VAL;
                    vad->speech_stds[gaussian] = ssk;

                } else {
                    /* Noise std update */
                    int32_t tmp_s16 = features[channel] - (nmk >> 3);
                    int32_t tmp1_s32 = (delta_n[gaussian] * tmp_s16) >> 3;  /* Q12 */
                    tmp1_s32 -= 4096;
                    int32_t tmp_s16_2 = (ngprvec[gaussian] + 2) >> 2;
                    int32_t tmp2_s32 = tmp_s16_2 * tmp1_s32;  /* Q24 */
                    tmp1_s32 = tmp2_s32 >> 14;  /* Q20 */

                    if (tmp1_s32 > 0)
                        tmp_s16 = WebRtcSpl_DivW32W16(tmp1_s32, (int16_t)nsk);
                    else
                        tmp_s16 = -WebRtcSpl_DivW32W16(-tmp1_s32, (int16_t)nsk);
                    tmp_s16 += 32;
                    nsk += tmp_s16 >> 6;
                    if (nsk < MIN_STD_VAL) nsk = MIN_STD_VAL;
                    vad->noise_stds[gaussian] = nsk;
                }
            }

            /* ── Separate models if too close ── */
            noise_gm = 0;
            int32_t speech_gm = 0;
            for (int k = 0; k < NUM_GAUSSIANS; k++) {
                int g = channel + k * NUM_CHANNELS;
                noise_gm  += vad->noise_means[g]  * NOISE_DATA_WEIGHTS[g];
                speech_gm += vad->speech_means[g] * SPEECH_DATA_WEIGHTS[g];
            }

            int32_t diff = (speech_gm >> 9) - (noise_gm >> 9);  /* Q5 */
            if (diff < MIN_DIFFERENCE[channel]) {
                int32_t gap = MIN_DIFFERENCE[channel] - diff;
                int32_t offset_speech = (13 * gap) >> 2;  /* ~0.8 * gap */
                int32_t offset_noise   = (3 * gap) >> 2;   /* ~0.2 * gap */
                for (int k = 0; k < NUM_GAUSSIANS; k++) {
                    int g = channel + k * NUM_CHANNELS;
                    vad->speech_means[g] += offset_speech;
                    vad->noise_means[g]  -= offset_noise;
                }

                /* Recompute */
                noise_gm = 0;
                speech_gm = 0;
                for (int k = 0; k < NUM_GAUSSIANS; k++) {
                    int g = channel + k * NUM_CHANNELS;
                    noise_gm  += vad->noise_means[g]  * NOISE_DATA_WEIGHTS[g];
                    speech_gm += vad->speech_means[g] * SPEECH_DATA_WEIGHTS[g];
                }
            }

            /* Drift control */
            maxspe = MAXIMUM_SPEECH[channel];
            int32_t sg = speech_gm >> 7;
            if (sg > maxspe) {
                int32_t overshoot = sg - maxspe;
                for (int k = 0; k < NUM_GAUSSIANS; k++)
                    vad->speech_means[channel + k * NUM_CHANNELS] -= overshoot;
            }

            int32_t ng = noise_gm >> 7;
            if (ng > MAXIMUM_NOISE[channel]) {
                int32_t overshoot = ng - MAXIMUM_NOISE[channel];
                for (int k = 0; k < NUM_GAUSSIANS; k++)
                    vad->noise_means[channel + k * NUM_CHANNELS] -= overshoot;
            }
        }

        vad->frame_counter++;
    }

    /* ── Overhang / hysteresis ─────────────────────────────────────── */
    if (!vadflag) {
        if (vad->over_hang > 0) {
            vadflag = 2 + vad->over_hang;
            vad->over_hang--;
        }
        vad->num_of_speech = 0;
    } else {
        vad->num_of_speech++;
        if (vad->num_of_speech > MAX_SPEECH_FRAMES) {
            vad->num_of_speech = MAX_SPEECH_FRAMES;
            vad->over_hang = overhead2;
        } else {
            vad->over_hang = overhead1;
        }
    }

    return vadflag;
}

/* ============================================================================
 *  Public API
 * ============================================================================ */

int WebRtcVad_Create(VadState *self, int mode)
{
    memset(self, 0, sizeof(VadState));

    /* Initialize GMM parameters */
    memcpy(self->noise_means,  NOISE_DATA_MEANS,  TABLE_SIZE * sizeof(int32_t));
    memcpy(self->speech_means, SPEECH_DATA_MEANS, TABLE_SIZE * sizeof(int32_t));
    memcpy(self->noise_stds,   NOISE_DATA_STDS,   TABLE_SIZE * sizeof(int32_t));
    memcpy(self->speech_stds,  SPEECH_DATA_STDS,  TABLE_SIZE * sizeof(int32_t));

    self->vad = 1;
    FindMinimum_Init(&self->find_min);

    return WebRtcVad_set_mode(self, mode);
}

int WebRtcVad_set_mode(VadState *self, int mode)
{
    if (mode < 0 || mode > 3) return -1;

    const ModeTable *t = &MODE_TABLES[mode];
    memcpy(self->over_hang_max_1, t->over_hang_1, 3 * sizeof(int32_t));
    memcpy(self->over_hang_max_2, t->over_hang_2, 3 * sizeof(int32_t));
    memcpy(self->individual_thr,  t->local_thr,    3 * sizeof(int32_t));
    memcpy(self->total_thr,       t->global_thr,   3 * sizeof(int32_t));
    self->mode = mode;

    return 0;
}

int WebRtcVad_Process(VadState *self, int sample_rate,
                      const int16_t *audio_frame, int frame_length)
{
    /* Validate sample rate */
    int valid_lengths[4][3] = {
        { 80,  160,  240},  /* 8000  Hz */
        {160,  320,  480},  /* 16000 Hz */
        {320,  640,  960},  /* 32000 Hz */
        {480,  960, 1440},  /* 48000 Hz */
    };
    int rate_idx;
    switch (sample_rate) {
        case 8000:  rate_idx = 0; break;
        case 16000: rate_idx = 1; break;
        case 32000: rate_idx = 2; break;
        case 48000: rate_idx = 3; break;
        default: return -1;
    }

    int valid = 0;
    for (int i = 0; i < 3; i++) {
        if (frame_length == valid_lengths[rate_idx][i]) { valid = 1; break; }
    }
    if (!valid) return -1;

    /* Temporary buffer for 8 kHz signal */
    int16_t signal_8k[240];
    int signal_8k_len = 0;

    /* Downsample to 8 kHz */
    if (sample_rate == 48000) {
        /* 48k → 16k (3:1 allpass) then 16k → 8k — simplified: naive 6:1 decimation */
        int out_len = frame_length / 6;
        for (int i = 0; i < out_len; i++)
            signal_8k[i] = audio_frame[i * 6];
        signal_8k_len = out_len;
    } else if (sample_rate == 32000) {
        int32_t buf16k[480];
        WebRtcVad_Downsampling(audio_frame, buf16k, &self->ds_filter_states[2], frame_length);
        int16_t buf16k_16[240];
        for (int i = 0; i < frame_length / 2; i++) {
            int32_t v = buf16k[i];
            buf16k_16[i] = (int16_t)(v > 0x7FFF ? 0x7FFF : (v < -0x8000 ? -0x8000 : v));
        }
        signal_8k_len = frame_length / 4;
        int32_t buf8k[240];
        WebRtcVad_Downsampling(buf16k_16, buf8k,
                               &self->ds_filter_states[0], frame_length / 2);
        for (int i = 0; i < signal_8k_len; i++) {
            int32_t v = buf8k[i];
            signal_8k[i] = (int16_t)(v > 0x7FFF ? 0x7FFF : (v < -0x8000 ? -0x8000 : v));
        }
    } else if (sample_rate == 16000) {
        signal_8k_len = frame_length / 2;
        int32_t buf8k[240];
        WebRtcVad_Downsampling(audio_frame, buf8k,
                               &self->ds_filter_states[0], frame_length);
        for (int i = 0; i < signal_8k_len; i++) {
            int32_t v = buf8k[i];
            signal_8k[i] = (int16_t)(v > 0x7FFF ? 0x7FFF : (v < -0x8000 ? -0x8000 : v));
        }
    } else {  /* 8000 Hz */
        signal_8k_len = frame_length;
        memcpy(signal_8k, audio_frame, frame_length * sizeof(int16_t));
    }

    /* Extract features */
    int32_t total_power;
    int32_t features[NUM_CHANNELS];
    WebRtcVad_CalculateFeatures(&self->filterbank, signal_8k, signal_8k_len,
                                &total_power, features);

    /* GMM decision */
    int32_t vad = WebRtcVad_GmmProbability(self, features, total_power, signal_8k_len);

    self->vad = vad;
    return (vad > 0) ? 1 : 0;
}

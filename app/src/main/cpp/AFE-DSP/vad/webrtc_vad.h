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

#ifndef WEBRTC_VAD_H
#define WEBRTC_VAD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 *  Constants
 * ============================================================================ */

#define NUM_CHANNELS      6
#define NUM_GAUSSIANS     2
#define TABLE_SIZE        (NUM_CHANNELS * NUM_GAUSSIANS)  /* 12 */
#define MIN_ENERGY        10
#define MAX_SPEECH_FRAMES 6

/* Spectrum weighting (higher bands get more weight) */
static const int32_t SPECTRUM_WEIGHT[NUM_CHANNELS] = {6, 8, 10, 12, 14, 16};

/* Allpass coefficients for downsampling (Q13) */
static const int32_t ALLPASS_COEFS_Q13[2] = {5243, 1392};

/* Allpass coefficients for filterbank splitting (Q15) */
static const int32_t ALLPASS_COEFS_Q15[2] = {20972, 5571};

/* High-pass filter coefficients (80 Hz @ 500 Hz, Q14) */
static const int32_t HP_ZERO_COEFS[3] = {6631, -13262, 6631};
static const int32_t HP_POLE_COEFS[3] = {16384, -7756, 5620};

/* Offset vector for log-energy (compensates per-band level) */
static const int32_t OFFSET_VECTOR[NUM_CHANNELS] = {368, 368, 272, 176, 176, 176};

/* GMM initial parameters (Q7) */
static const int32_t NOISE_DATA_WEIGHTS[TABLE_SIZE] = {
    34, 62, 72, 66, 53, 25,
    94, 66, 56, 62, 75, 103
};
static const int32_t SPEECH_DATA_WEIGHTS[TABLE_SIZE] = {
    48, 82, 45, 87, 50, 47,
    80, 46, 83, 41, 78, 81
};
static const int32_t NOISE_DATA_MEANS[TABLE_SIZE] = {
    6738, 4892, 7065, 6715, 6771, 3369,
    7646, 3863, 7820, 7266, 5020, 4362
};
static const int32_t SPEECH_DATA_MEANS[TABLE_SIZE] = {
    8306, 10085, 10078, 11823, 11843, 6309,
    9473, 9571, 10879, 7581, 8180, 7483
};
static const int32_t NOISE_DATA_STDS[TABLE_SIZE] = {
    378, 1064, 493, 582, 688, 593,
    474, 697, 475, 688, 421, 455
};
static const int32_t SPEECH_DATA_STDS[TABLE_SIZE] = {
    555, 505, 567, 524, 585, 1231,
    509, 828, 492, 1540, 1079, 850
};

/* Model constraints */
static const int32_t MINIMUM_MEAN[2] = {640, 768};
static const int32_t MIN_STD_VAL = 384;
static const int32_t MAXIMUM_SPEECH[NUM_CHANNELS] = {
    11392, 11392, 11520, 11520, 11520, 11520
};
static const int32_t MAXIMUM_NOISE[NUM_CHANNELS] = {
    9216, 9088, 8960, 8832, 8704, 8576
};
static const int32_t MIN_DIFFERENCE[NUM_CHANNELS] = {
    544, 544, 576, 576, 576, 576
};

/* Update constants */
static const int32_t NOISE_UPDATE_CONST  = 655;    /* Q15 ≈ 0.02 */
static const int32_t SPEECH_UPDATE_CONST = 6554;   /* Q15 ≈ 0.2  */
static const int32_t BACK_ETA            = 154;    /* Q8  ≈ 0.6  */
static const int32_t K_LOG_CONST         = 24660;  /* 160 * log10(2) in Q9 */
static const int32_t K_LOG_ENERGY_INT    = 14336;  /* 14 in Q10 */

/* FindMinimum smoothing */
static const int32_t SMOOTHING_DOWN = 6553;   /* 0.2  in Q15 */
static const int32_t SMOOTHING_UP   = 32439;  /* 0.99 in Q15 */

/* GMM probability constants */
static const int32_t K_COMP_VAR  = 22005;
static const int32_t K_LOG2_EXP  = 5909;   /* log2(exp(1)) in Q12 */

/* ============================================================================
 *  Data Structures
 * ============================================================================ */

typedef struct {
    int32_t upper_state[5];
    int32_t lower_state[5];
    int32_t hp_filter_state[4];
} FilterbankState;

typedef struct {
    int32_t low_value_vector[16 * NUM_CHANNELS];
    int32_t index_vector[16 * NUM_CHANNELS];
    int32_t mean_value[NUM_CHANNELS];
    int32_t frame_counter;
} FindMinimumState;

typedef struct {
    /* GMM model parameters (Q7) */
    int32_t noise_means[TABLE_SIZE];
    int32_t speech_means[TABLE_SIZE];
    int32_t noise_stds[TABLE_SIZE];
    int32_t speech_stds[TABLE_SIZE];

    /* Overhang / hysteresis */
    int32_t over_hang;
    int32_t num_of_speech;
    int32_t vad;

    /* Frame counter */
    int32_t frame_counter;

    /* Filter states */
    int32_t ds_filter_states[4];

    /* Sub-components */
    FilterbankState filterbank;
    FindMinimumState find_min;

    /* Mode-dependent thresholds (indexed by frame-length: 10ms, 20ms, 30ms) */
    int32_t over_hang_max_1[3];
    int32_t over_hang_max_2[3];
    int32_t individual_thr[3];
    int32_t total_thr[3];

    int32_t mode;
} VadState;

/* ============================================================================
 *  Public API
 * ============================================================================ */

/*
 * Initialize a VAD instance with the given aggressiveness mode.
 * mode: 0=Quality, 1=LowBitrate, 2=Aggressive, 3=VeryAggressive
 * Returns 0 on success, -1 on invalid mode.
 */
int WebRtcVad_Create(VadState *self, int mode);

/*
 * Change the aggressiveness mode of an existing VAD instance.
 * Returns 0 on success, -1 on invalid mode.
 */
int WebRtcVad_set_mode(VadState *self, int mode);

/*
 * Run VAD on a single audio frame.
 *
 * Parameters:
 *   self         - VAD instance
 *   sample_rate  - Sampling rate in Hz (8000, 16000, 32000, 48000)
 *   audio_frame  - Audio samples (int16). Length must be 10/20/30 ms worth.
 *   frame_length - Number of samples in the frame
 *
 * Returns: 0 = noise, 1 = speech, -1 on error.
 */
int WebRtcVad_Process(VadState *self, int sample_rate,
                      const int16_t *audio_frame, int frame_length);

#ifdef __cplusplus
}
#endif

#endif /* WEBRTC_VAD_H */

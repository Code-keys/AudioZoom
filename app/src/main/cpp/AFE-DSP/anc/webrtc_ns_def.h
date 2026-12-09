/*
 *  Copyright (c) 2011 The WebRTC project authors. All Rights Reserved.
 *  Simplified for float-only, 16kHz, PROCESS_FLOW_2 build.
 */

#ifndef NS_DEFINES_H_
#define NS_DEFINES_H_

/* 16kHz only: 10ms = 160 samples */
#define BLOCK_LEN          160
#define ANAL_BLOCK_LEN     256   /* 2 * BLOCK_LEN */
#define HALF_ANAL_BLOCK    129   /* ANAL_BLOCK_LEN/2 + 1 */

/* Quantile noise estimation */
#define QUANTILE           0.25f
#define SIMULT             3
#define END_STARTUP_LONG   200
#define END_STARTUP_SHORT  50
#define FACTOR             40.0f
#define WIDTH              0.01f

/* FFT work array lengths (for WebRtc_rdft compatibility) */
#define IP_LENGTH          (ANAL_BLOCK_LEN >> 1)
#define W_LENGTH           (ANAL_BLOCK_LEN >> 1)

/* PROCESS_FLOW_2 parameters */
#define DD_PR_SNR          0.98f   /* DD update of prior SNR */
#define LRT_TAVG           0.50f   /* tavg parameter for LRT */
#define SPECT_FL_TAVG      0.30f   /* tavg parameter for spectral flatness */
#define SPECT_DIFF_TAVG    0.30f   /* tavg parameter for spectral difference */
#define PRIOR_UPDATE       0.10f   /* update parameter of prior model */
#define NOISE_UPDATE       0.90f   /* update parameter for noise */
#define SPEECH_UPDATE      0.99f   /* update parameter when likely speech */
#define WIDTH_PR_MAP       4.0f    /* width parameter in sigmoid map */
#define LRT_FEATURE_THR    0.5f    /* default threshold for LRT feature */
#define SF_FEATURE_THR     0.5f    /* default threshold for Spectral Flatness */
#define SD_FEATURE_THR     0.5f    /* default threshold for Spectral Difference */
#define PROB_RANGE         0.20f   /* probability threshold for noise state */
#define HIST_PAR_EST       1000    /* histogram size for estimation */
#define GAMMA_PAUSE        0.05f   /* update for conservative noise estimate */
#define B_LIM              0.5f    /* threshold in energy gain factor */

/* int16 limits (replacing WEBRTC_SPL_WORD16_MIN/MAX) */
#define SPL_WORD16_MIN    (-32768)
#define SPL_WORD16_MAX    32767

#endif /* NS_DEFINES_H_ */

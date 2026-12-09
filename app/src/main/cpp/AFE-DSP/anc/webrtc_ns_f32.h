/*
 * WebRTC Noise Suppression — Pure Float32 Implementation
 *
 * All internal processing in float (32-bit) precision.
 * int16/int32 are converted to/from float for processing.
 *
 * Supports:
 *   - Sample rates: 8000, 16000, 32000 Hz
 *   - Frame size:   10ms (80/160 samples)
 *   - Input/output: int16, int32, float
 *   - Modes:        0=Mild, 1=Medium, 2=Aggressive, 3=Very Aggressive
 */

#ifndef WEBRTC_NS_F32_H
#define WEBRTC_NS_F32_H

#include <cstdint>

// ============================================================================
// Constants
// ============================================================================
#define NS_F32_ANAL_BLOCKL_MAX   256
#define NS_F32_HALF_ANAL_BLOCKL  129
#define NS_F32_BLOCKL_MAX        160

#define NS_F32_QUANTILE          0.25f
#define NS_F32_SIMULT            3
#define NS_F32_END_STARTUP_LONG  200
#define NS_F32_END_STARTUP_SHORT 50
#define NS_F32_FACTOR            40.0f
#define NS_F32_WIDTH             0.01f

#define NS_F32_SMOOTH            0.75f
#define NS_F32_DD_PR_SNR         0.98f
#define NS_F32_LRT_TAVG          0.50f
#define NS_F32_SPECT_FL_TAVG     0.30f
#define NS_F32_SPECT_DIFF_TAVG   0.30f
#define NS_F32_PRIOR_UPDATE      0.10f
#define NS_F32_NOISE_UPDATE      0.90f
#define NS_F32_SPEECH_UPDATE     0.99f
#define NS_F32_GAMMA_PAUSE       0.05f
#define NS_F32_PROB_RANGE        0.20f

#define NS_F32_WIDTH_PR_MAP      4.0f
#define NS_F32_B_LIM             0.5f

#define NS_F32_LRT_FEATURE_THR   0.5f
#define NS_F32_SF_FEATURE_THR    0.5f
#define NS_F32_SD_FEATURE_THR    0.5f
#define NS_F32_HIST_PAR_EST      1000
#define NS_F32_K_START_BAND      5


// ============================================================================
// WebRtcNsF32 — Pure float32 implementation
// ============================================================================
class WebRtcNsF32 {
public:
    // sample_rate: 8000, 16000, or 32000
    // mode: 0=Mild(6dB), 1=Medium(10dB), 2=Aggressive(15dB), 3=VeryAggressive
    WebRtcNsF32(int sample_rate = 16000, int mode = 1);
    ~WebRtcNsF32();

    int init();

    // ── int16 API ────────────────────────────────────────────────────────
    void process(const int16_t* frame, int16_t* out);

    // ── int32 API ────────────────────────────────────────────────────────
    void processInt32(const int32_t* frame, int32_t* out);

    // ── float API ────────────────────────────────────────────────────────
    void processFloat(const float* frame, float* out);

    // ── Queries ──────────────────────────────────────────────────────────
    float getPriorSpeechProb() const { return prior_speech_prob; }
    int   getBlockLen()        const { return block_len10ms; }

private:
    // Core algorithm — pure float32
    void processCore(const float* fin, float* fout);

    // Sub-processing functions
    void computeSpectralFlatness(const float* magn);
    void noiseEstimation(const float* magn, float* noise);
    void parametricNoiseEstimation(const float* magn, float* noise,
                                   float* the_filter_tmp,
                                   float sum_log_i, float sum_log_i_square,
                                   float sum_log_magn, float sum_log_i_log_magn);
    void computeSpectralDifference(const float* magn);
    void featureParameterExtraction(int flag);
    void speechNoiseProb(float* prob_speech_final,
                         const float* snr_loc_prior,
                         const float* snr_loc_post);

    // Configuration
    int sample_rate;
    int mode;
    bool initialized;

    // FFT configs (kiss_fftr, float mode)
    void* fft_fwd_cfg;
    void* fft_inv_cfg;

    // Frame sizing
    int block_len;
    int block_len10ms;
    int ana_len;
    int magn_len;
    int wind_shift;

    // Mode parameters
    float overdrive;
    float denoise_bound;
    int   gainmap;

    // Window
    float window[NS_F32_ANAL_BLOCKL_MAX];

    // Analysis & synthesis buffers
    float data_buf[NS_F32_ANAL_BLOCKL_MAX];
    float synt_buf[NS_F32_ANAL_BLOCKL_MAX];
    float out_buf[3 * NS_F32_BLOCKL_MAX];
    int   out_len;

    // Quantile noise estimation state
    float density[NS_F32_SIMULT * NS_F32_HALF_ANAL_BLOCKL];
    float lquantile[NS_F32_SIMULT * NS_F32_HALF_ANAL_BLOCKL];
    float quantile[NS_F32_HALF_ANAL_BLOCKL];
    int   counter[NS_F32_SIMULT];
    int   updates;

    // Wiener filter smoothing
    float smooth[NS_F32_HALF_ANAL_BLOCKL];

    // PROCESS_FLOW_2 state
    int   block_ind;
    int   model_update_pars[4];
    float prior_model_pars[7];

    float noise_prev[NS_F32_HALF_ANAL_BLOCKL];
    float magn_prev[NS_F32_HALF_ANAL_BLOCKL];
    float log_lrt_time_avg[NS_F32_HALF_ANAL_BLOCKL];
    float prior_speech_prob;

    float feature_data[7];

    float magn_avg_pause[NS_F32_HALF_ANAL_BLOCKL];
    float speech_prob_hb[NS_F32_HALF_ANAL_BLOCKL];

    float signal_energy;
    float sum_magn;

    // Startup noise model
    float white_noise_level;
    float init_magn_est[NS_F32_HALF_ANAL_BLOCKL];
    float pink_noise_numerator;
    float pink_noise_exp;

    // Histograms for feature extraction
    int hist_lrt[NS_F32_HIST_PAR_EST];
    int hist_spec_flat[NS_F32_HIST_PAR_EST];
    int hist_spec_diff[NS_F32_HIST_PAR_EST];

    // Feature extraction parameters
    struct FeatParams {
        float binSizeLrt;
        float binSizeSpecFlat;
        float binSizeSpecDiff;
        float rangeAvgHistLrt;
        float factor1ModelPars;
        float factor2ModelPars;
        float thresPosSpecFlat;
        float limitPeakSpacingSpecFlat;
        float limitPeakSpacingSpecDiff;
        float limitPeakWeightsSpecFlat;
        float limitPeakWeightsSpecDiff;
        float thresFluctLrt;
        float maxLrt;
        float minLrt;
        float maxSpecFlat;
        float minSpecFlat;
        float maxSpecDiff;
        float minSpecDiff;
        int   thresWeightSpecFlat;
        int   thresWeightSpecDiff;
    } feat_params;
};

#endif // WEBRTC_NS_F32_H

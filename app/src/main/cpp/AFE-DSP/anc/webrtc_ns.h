/*
 * WebRTC Noise Suppression — C/C++ Implementation
 *
 * Faithful port of WebRTC's ns_core.c (floating-point variant, PROCESS_FLOW_2).
 * Uses kiss_fft for FFT/IFFT.
 *
 * Supports:
 *   - Sample rates: 8000, 16000, 32000 Hz
 *   - Frame size:   10ms (80/160 samples)
 *   - Input/output: int16, int32, float
 *   - Modes:        0=Mild, 1=Medium, 2=Aggressive, 3=Very Aggressive
 *
 * Usage:
 *   WebRtcNs ns(16000, 1);
 *   ns.init();
 *   float frame_in[160], frame_out[160];
 *   // fill frame_in with [-1.0, 1.0] samples
 *   ns.processFloat(frame_in, frame_out);
 */

#ifndef WEBRTC_NS_H
#define WEBRTC_NS_H

#include <cstdint>

// ============================================================================
// Constants (from defines.h)
// ============================================================================
#define WEBRTC_NS_ANAL_BLOCKL_MAX   256
#define WEBRTC_NS_HALF_ANAL_BLOCKL  129
#define WEBRTC_NS_BLOCKL_MAX        160

// Quantile noise estimation
#define WEBRTC_NS_QUANTILE          0.25
#define WEBRTC_NS_SIMULT            3
#define WEBRTC_NS_END_STARTUP_LONG  200
#define WEBRTC_NS_END_STARTUP_SHORT 50
#define WEBRTC_NS_FACTOR            40.0
#define WEBRTC_NS_WIDTH             0.01

// Smoothing / update rates
#define WEBRTC_NS_SMOOTH            0.75
#define WEBRTC_NS_DD_PR_SNR         0.98
#define WEBRTC_NS_LRT_TAVG          0.50
#define WEBRTC_NS_SPECT_FL_TAVG     0.30
#define WEBRTC_NS_SPECT_DIFF_TAVG   0.30
#define WEBRTC_NS_PRIOR_UPDATE      0.10
#define WEBRTC_NS_NOISE_UPDATE      0.90
#define WEBRTC_NS_SPEECH_UPDATE     0.99
#define WEBRTC_NS_GAMMA_PAUSE       0.05
#define WEBRTC_NS_PROB_RANGE        0.20

// Gain / mapping
#define WEBRTC_NS_WIDTH_PR_MAP      4.0
#define WEBRTC_NS_B_LIM             0.5

// Feature extraction
#define WEBRTC_NS_LRT_FEATURE_THR   0.5
#define WEBRTC_NS_SF_FEATURE_THR    0.5
#define WEBRTC_NS_SD_FEATURE_THR    0.5
#define WEBRTC_NS_HIST_PAR_EST      1000

// Start band for parametric noise estimation
#define WEBRTC_NS_K_START_BAND      5

// ============================================================================
// Backward-compatible aliases (without prefix)
// ============================================================================
#ifndef WEBRTC_NS_NO_SHORT_ALIASES
#define ANAL_BLOCKL_MAX   WEBRTC_NS_ANAL_BLOCKL_MAX
#define HALF_ANAL_BLOCKL  WEBRTC_NS_HALF_ANAL_BLOCKL
#define BLOCKL_MAX        WEBRTC_NS_BLOCKL_MAX
#define QUANTILE          WEBRTC_NS_QUANTILE
#define SIMULT            WEBRTC_NS_SIMULT
#define END_STARTUP_LONG  WEBRTC_NS_END_STARTUP_LONG
#define END_STARTUP_SHORT WEBRTC_NS_END_STARTUP_SHORT
#define FACTOR            WEBRTC_NS_FACTOR
#define WIDTH             WEBRTC_NS_WIDTH
#define SMOOTH            WEBRTC_NS_SMOOTH
#define DD_PR_SNR         WEBRTC_NS_DD_PR_SNR
#define LRT_TAVG          WEBRTC_NS_LRT_TAVG
#define SPECT_FL_TAVG     WEBRTC_NS_SPECT_FL_TAVG
#define SPECT_DIFF_TAVG   WEBRTC_NS_SPECT_DIFF_TAVG
#define PRIOR_UPDATE      WEBRTC_NS_PRIOR_UPDATE
#define NOISE_UPDATE      WEBRTC_NS_NOISE_UPDATE
#define SPEECH_UPDATE     WEBRTC_NS_SPEECH_UPDATE
#define GAMMA_PAUSE       WEBRTC_NS_GAMMA_PAUSE
#define PROB_RANGE        WEBRTC_NS_PROB_RANGE
#define WIDTH_PR_MAP      WEBRTC_NS_WIDTH_PR_MAP
#define B_LIM             WEBRTC_NS_B_LIM
#define LRT_FEATURE_THR   WEBRTC_NS_LRT_FEATURE_THR
#define SF_FEATURE_THR    WEBRTC_NS_SF_FEATURE_THR
#define SD_FEATURE_THR    WEBRTC_NS_SD_FEATURE_THR
#define HIST_PAR_EST      WEBRTC_NS_HIST_PAR_EST
#define K_START_BAND      WEBRTC_NS_K_START_BAND
#endif


// ============================================================================
// WebRtcNs class
// ============================================================================
class WebRtcNs {
public:
    // sample_rate: 8000, 16000, or 32000
    // mode: 0=Mild(6dB), 1=Medium(10dB), 2=Aggressive(15dB), 3=VeryAggressive
    WebRtcNs(int sample_rate = 16000, int mode = 3);
    ~WebRtcNs();

    // Initialize (must be called before process*)
    int init();

    // ── int16 API ────────────────────────────────────────────────────────
    // Process a 10ms frame of int16 audio.
    // frame: input array, length = block_len10ms
    // out:   output array, length = block_len10ms
    void process(const int16_t* frame, int16_t* out);

    // ── int32 API ────────────────────────────────────────────────────────
    // Process a 10ms frame of int32 audio.
    // Values are scaled by /32768 to match the int16 internal range.
    void processInt32(const int32_t* frame, int32_t* out);

    // ── float API ────────────────────────────────────────────────────────
    // Process a 10ms frame of float32 audio.
    // Input/output range: [-1.0, 1.0]
    void processFloat(const float* frame, float* out);

    // ── Queries ──────────────────────────────────────────────────────────
    double getPriorSpeechProb() const { return prior_speech_prob; }
    int    getBlockLen()        const { return block_len10ms; }

private:
    // Core algorithm (operates in int16-scale double: [-32768, 32767])
    void processCore(const double* fin, double* fout);

    // Sub-processing functions
    void computeSpectralFlatness(const double* magn);
    void noiseEstimation(const double* magn, double* noise);
    void parametricNoiseEstimation(const double* magn, double* noise,
                                   double* the_filter_tmp,
                                   double sum_log_i, double sum_log_i_square,
                                   double sum_log_magn, double sum_log_i_log_magn);
    void computeSpectralDifference(const double* magn);
    void featureParameterExtraction(int flag);
    void speechNoiseProb(double* prob_speech_final,
                         const double* snr_loc_prior,
                         const double* snr_loc_post);

    // Configuration
    int sample_rate;
    int mode;
    bool initialized;

    // FFT configs (kiss_fftr)
    void* fft_fwd_cfg;
    void* fft_inv_cfg;

    // Frame sizing
    int block_len;       // analysis block length (may be > 10ms for some configs)
    int block_len10ms;   // 10ms frame length: 80 @ 8kHz, 160 @ 16/32kHz
    int ana_len;         // FFT length: 128 @ 8kHz, 256 @ 16/32kHz
    int magn_len;        // ana_len/2 + 1
    int wind_shift;

    // Mode parameters
    double overdrive;
    double denoise_bound;
    int    gainmap;

    // Window
    double window[WEBRTC_NS_ANAL_BLOCKL_MAX];

    // Analysis & synthesis buffers
    double data_buf[WEBRTC_NS_ANAL_BLOCKL_MAX];
    double synt_buf[WEBRTC_NS_ANAL_BLOCKL_MAX];
    double out_buf[3 * WEBRTC_NS_BLOCKL_MAX];
    int    out_len;

    // Quantile noise estimation state
    double density[WEBRTC_NS_SIMULT * WEBRTC_NS_HALF_ANAL_BLOCKL];
    double lquantile[WEBRTC_NS_SIMULT * WEBRTC_NS_HALF_ANAL_BLOCKL];
    double quantile[WEBRTC_NS_HALF_ANAL_BLOCKL];
    int    counter[WEBRTC_NS_SIMULT];
    int    updates;

    // Wiener filter smoothing
    double smooth[WEBRTC_NS_HALF_ANAL_BLOCKL];

    // PROCESS_FLOW_2 state
    int    block_ind;
    int    model_update_pars[4];
    double prior_model_pars[7];

    double noise_prev[WEBRTC_NS_HALF_ANAL_BLOCKL];
    double magn_prev[WEBRTC_NS_HALF_ANAL_BLOCKL];
    double log_lrt_time_avg[WEBRTC_NS_HALF_ANAL_BLOCKL];
    double prior_speech_prob;

    // featureData: [spectralFlatness, unused, unused, avgLRT,
    //               spectralDiff, normalization, avgMagEnergy]
    double feature_data[7];

    double magn_avg_pause[WEBRTC_NS_HALF_ANAL_BLOCKL];
    double speech_prob_hb[WEBRTC_NS_HALF_ANAL_BLOCKL];

    double signal_energy;
    double sum_magn;

    // Startup noise model
    double white_noise_level;
    double init_magn_est[WEBRTC_NS_HALF_ANAL_BLOCKL];
    double pink_noise_numerator;
    double pink_noise_exp;

    // Histograms for feature extraction
    int hist_lrt[WEBRTC_NS_HIST_PAR_EST];
    int hist_spec_flat[WEBRTC_NS_HIST_PAR_EST];
    int hist_spec_diff[WEBRTC_NS_HIST_PAR_EST];

    // Feature extraction parameters
    struct FeatParams {
        double binSizeLrt;
        double binSizeSpecFlat;
        double binSizeSpecDiff;
        double rangeAvgHistLrt;
        double factor1ModelPars;
        double factor2ModelPars;
        double thresPosSpecFlat;
        double limitPeakSpacingSpecFlat;
        double limitPeakSpacingSpecDiff;
        double limitPeakWeightsSpecFlat;
        double limitPeakWeightsSpecDiff;
        double thresFluctLrt;
        double maxLrt;
        double minLrt;
        double maxSpecFlat;
        double minSpecFlat;
        double maxSpecDiff;
        double minSpecDiff;
        int    thresWeightSpecFlat;
        int    thresWeightSpecDiff;
    } feat_params;
};

#endif // WEBRTC_NS_H

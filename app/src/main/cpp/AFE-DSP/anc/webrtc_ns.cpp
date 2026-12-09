/*
 * WebRTC Noise Suppression — C/C++ Implementation
 *
 * Faithful port of WebRTC's ns_core.c (floating-point variant, PROCESS_FLOW_2).
 * Uses kiss_fft for FFT/IFFT operations.
 *
 * Supports int16, int32, and float input/output.
 * Internal processing in double precision.
 */

#include "webrtc_ns.h"

#include <cmath>
#include <cstring>
#include <algorithm>

// kiss_fft: double precision to match internal arithmetic
#define kiss_fft_scalar double
#include "kiss_fft.h"
#include "kiss_fftr.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// ============================================================================
// Window generation (hybrid Hanning + flat, matching WebRTC's tables)
// ============================================================================
static void generateHybridWindow(double* win, int block_len, int ana_len) {
    for (int i = 0; i < ana_len; i++)
        win[i] = 1.0;
    int ramp_len = (ana_len - block_len) / 2;
    for (int i = 0; i < ramp_len; i++)
        win[i] = 0.5 - 0.5 * cos(2.0 * M_PI * (i + 1) / (2 * ramp_len + 1));
    for (int i = 0; i < ramp_len; i++)
        win[ana_len - 1 - i] = win[i];
}


// ============================================================================
// Constructor / Destructor
// ============================================================================
WebRtcNs::WebRtcNs(int sample_rate, int mode)
        : sample_rate(sample_rate)
        , mode(mode)
        , initialized(false)
        , fft_fwd_cfg(nullptr)
        , fft_inv_cfg(nullptr)
{
}

WebRtcNs::~WebRtcNs() {
    if (fft_fwd_cfg) kiss_fftr_free(fft_fwd_cfg);
    if (fft_inv_cfg) kiss_fftr_free(fft_inv_cfg);
}


// ============================================================================
// init — matches WebRtcNs_InitCore
// ============================================================================
int WebRtcNs::init() {
    int fs = sample_rate;

    // Frame sizing
    if (fs == 8000) {
        block_len    = 80;
        block_len10ms = 80;
        ana_len      = 128;
    } else if (fs == 16000) {
        block_len    = 160;
        block_len10ms = 160;
        ana_len      = 256;
    } else if (fs == 32000) {
        block_len    = 160;
        block_len10ms = 160;
        ana_len      = 256;
    } else {
        return -1;
    }
    magn_len = ana_len / 2 + 1;
    wind_shift = 0;

    // Generate window
    generateHybridWindow(window, block_len, ana_len);

    // Allocate FFT configs
    fft_fwd_cfg = kiss_fftr_alloc(ana_len, 0, nullptr, nullptr);
    fft_inv_cfg = kiss_fftr_alloc(ana_len, 1, nullptr, nullptr);
    if (!fft_fwd_cfg || !fft_inv_cfg) return -1;

    // Mode parameters (matches WebRtcNs_set_policy_core)
    switch (mode) {
        case 0: overdrive = 1.0;  denoise_bound = 0.50;  gainmap = 0; break;
        case 1: overdrive = 1.0;  denoise_bound = 0.25;  gainmap = 1; break;
        case 2: overdrive = 1.1;  denoise_bound = 0.125; gainmap = 1; break;
        case 3: overdrive = 1.25; denoise_bound = 0.09;  gainmap = 1; break;
        default: return -1;
    }

    // Clear all buffers
    memset(data_buf, 0, sizeof(data_buf));
    memset(synt_buf, 0, sizeof(synt_buf));
    memset(out_buf,  0, sizeof(out_buf));
    out_len = 0;

    // Quantile noise estimation
    for (int i = 0; i < SIMULT * HALF_ANAL_BLOCKL; i++) {
        density[i]   = 0.3;
        lquantile[i] = 8.0;
    }
    memset(quantile, 0, sizeof(quantile));
    for (int i = 0; i < SIMULT; i++)
        counter[i] = (int)floor(END_STARTUP_LONG * (i + 1.0) / SIMULT);
    updates = 0;

    // Wiener filter smoothing
    for (int i = 0; i < HALF_ANAL_BLOCKL; i++)
        smooth[i] = 1.0;

    // PROCESS_FLOW_2 state
    block_ind = -1;
    model_update_pars[0] = 2;    // update every window
    model_update_pars[1] = 500;  // window size
    model_update_pars[2] = 0;
    model_update_pars[3] = 500;  // countdown

    prior_model_pars[0] = LRT_FEATURE_THR;
    prior_model_pars[1] = 0.5;
    prior_model_pars[2] = 1.0;   // sgn_map for spectral flatness
    prior_model_pars[3] = 0.5;
    prior_model_pars[4] = 1.0;   // weight LRT
    prior_model_pars[5] = 0.0;   // weight spectral flatness
    prior_model_pars[6] = 0.0;   // weight spectral difference

    memset(noise_prev, 0, sizeof(noise_prev));
    memset(magn_prev,  0, sizeof(magn_prev));
    for (int i = 0; i < HALF_ANAL_BLOCKL; i++)
        log_lrt_time_avg[i] = LRT_FEATURE_THR;
    prior_speech_prob = 0.5;

    // featureData initialization
    memset(feature_data, 0, sizeof(feature_data));
    feature_data[0] = SF_FEATURE_THR;  // spectral flatness
    feature_data[3] = LRT_FEATURE_THR; // avg LRT
    feature_data[4] = SF_FEATURE_THR;  // spectral difference

    memset(magn_avg_pause, 0, sizeof(magn_avg_pause));
    memset(speech_prob_hb,  0, sizeof(speech_prob_hb));

    signal_energy = 0.0;
    sum_magn = 0.0;

    // Startup noise model
    white_noise_level    = 0.0;
    memset(init_magn_est, 0, sizeof(init_magn_est));
    pink_noise_numerator = 0.0;
    pink_noise_exp       = 0.0;

    // Histograms
    memset(hist_lrt,       0, sizeof(hist_lrt));
    memset(hist_spec_flat, 0, sizeof(hist_spec_flat));
    memset(hist_spec_diff, 0, sizeof(hist_spec_diff));

    // Feature extraction parameters (matches WebRtcNs_set_feature_extraction_parameters)
    feat_params.binSizeLrt      = 0.1;
    feat_params.binSizeSpecFlat  = 0.05;
    feat_params.binSizeSpecDiff  = 0.1;
    feat_params.rangeAvgHistLrt  = 1.0;
    feat_params.factor1ModelPars = 1.20;
    feat_params.factor2ModelPars = 0.9;
    feat_params.thresPosSpecFlat = 0.6;
    feat_params.limitPeakSpacingSpecFlat = 0.10;
    feat_params.limitPeakSpacingSpecDiff = 0.20;
    feat_params.limitPeakWeightsSpecFlat = 0.5;
    feat_params.limitPeakWeightsSpecDiff = 0.5;
    feat_params.thresFluctLrt = 0.05;
    feat_params.maxLrt      = 1.0;
    feat_params.minLrt      = 0.20;
    feat_params.maxSpecFlat  = 0.95;
    feat_params.minSpecFlat  = 0.10;
    feat_params.maxSpecDiff  = 1.0;
    feat_params.minSpecDiff  = 0.16;
    feat_params.thresWeightSpecFlat = (int)(0.3 * model_update_pars[1]);
    feat_params.thresWeightSpecDiff = (int)(0.3 * model_update_pars[1]);

    initialized = true;
    return 0;
}


// ============================================================================
// process (int16 API)
// ============================================================================
void WebRtcNs::process(const int16_t* frame, int16_t* out) {
    if (!initialized) {
        memset(out, 0, block_len10ms * sizeof(int16_t));
        return;
    }

    // Leftover output from a previous frame?
    if (out_len > 0) {
        for (int i = 0; i < block_len10ms; i++) {
            double v = out_buf[i];
            if (v < -32768.0) v = -32768.0;
            if (v >  32767.0) v =  32767.0;
            out[i] = (int16_t)v;
        }
        int remaining = out_len - block_len10ms;
        for (int i = 0; i < remaining; i++)
            out_buf[i] = out_buf[block_len10ms + i];
        out_len = remaining;
        return;
    }

    // int16 → double (int16-scale)
    double fin[WEBRTC_NS_BLOCKL_MAX];
    for (int i = 0; i < block_len10ms; i++)
        fin[i] = (double)frame[i];

    // Process
    double fout[WEBRTC_NS_ANAL_BLOCKL_MAX];
    processCore(fin, fout);

    // double → int16 with clamping
    for (int i = 0; i < block_len10ms; i++) {
        double v = fout[i];
        if (v < -32768.0) v = -32768.0;
        if (v >  32767.0) v =  32767.0;
        out[i] = (int16_t)v;
    }

    // Save remaining samples for next call
    int remaining = block_len - block_len10ms;
    if (remaining > 0) {
        for (int i = 0; i < remaining; i++)
            out_buf[i] = fout[block_len10ms + i];
        out_len = remaining;
    }
}


// ============================================================================
// processInt32 (int32 API)
// ============================================================================
void WebRtcNs::processInt32(const int32_t* frame, int32_t* out) {
    if (!initialized) {
        memset(out, 0, block_len10ms * sizeof(int32_t));
        return;
    }

    // Leftover output from a previous frame?
    if (out_len > 0) {
        for (int i = 0; i < block_len10ms; i++) {
            double v = out_buf[i];
            if (v < -2147483648.0) v = -2147483648.0;
            if (v >  2147483647.0) v =  2147483647.0;
            out[i] = (int32_t)v;
        }
        int remaining = out_len - block_len10ms;
        for (int i = 0; i < remaining; i++)
            out_buf[i] = out_buf[block_len10ms + i];
        out_len = remaining;
        return;
    }

    // int32 → double (int16-scale): divide by 65536 to map int32 range to int16 range
    // This preserves the same internal scaling as the int16 path
    double fin[WEBRTC_NS_BLOCKL_MAX];
    for (int i = 0; i < block_len10ms; i++)
        fin[i] = (double)frame[i] / 65536.0;

    // Process
    double fout[WEBRTC_NS_ANAL_BLOCKL_MAX];
    processCore(fin, fout);

    // double (int16-scale) → int32: multiply by 65536 to map back
    for (int i = 0; i < block_len10ms; i++) {
        double v = fout[i] * 65536.0;
        if (v < -2147483648.0) v = -2147483648.0;
        if (v >  2147483647.0) v =  2147483647.0;
        out[i] = (int32_t)v;
    }

    // Save remaining samples (in int16-scale) for next call
    int remaining = block_len - block_len10ms;
    if (remaining > 0) {
        for (int i = 0; i < remaining; i++)
            out_buf[i] = fout[block_len10ms + i] * 65536.0;
        out_len = remaining;
    }
}

#include "utils.h"
// ============================================================================
// processFloat (float API)
// ============================================================================
void WebRtcNs::processFloat(const float* frame, float* out) {
    if (!initialized) {
        ALOGD("processFloat   frame %p,   out-%p", frame, out);
        memset(out, 0, block_len10ms * sizeof(float));
        return;
    }

    // Leftover output from a previous frame?
    if (out_len > 0) {
        for (int i = 0; i < block_len10ms; i++) {
            double v = out_buf[i] / 32768.0;
            if (v < -1.0) v = -1.0;
            if (v >  1.0) v =  1.0;
            out[i] = (float)v;
        }
        int remaining = out_len - block_len10ms;
        for (int i = 0; i < remaining; i++)
            out_buf[i] = out_buf[block_len10ms + i];
        out_len = remaining;
        return;
    }

    // float [-1,1] → double (int16-scale)
    double fin[WEBRTC_NS_BLOCKL_MAX];
    for (int i = 0; i < block_len10ms; i++)
        fin[i] = (double)frame[i] * 32768.0;

    // Process
    double fout[WEBRTC_NS_ANAL_BLOCKL_MAX];
    processCore(fin, fout);

    // double (int16-scale) → float [-1,1]
    for (int i = 0; i < block_len10ms; i++) {
        double v = fout[i] / 32768.0;
        if (v < -1.0) v = -1.0;
        if (v >  1.0) v =  1.0;
        out[i] = (float)v;
    }

    // Save remaining samples (in int16-scale) for next call
    int remaining = block_len - block_len10ms;
    if (remaining > 0) {
        for (int i = 0; i < remaining; i++)
            out_buf[i] = fout[block_len10ms + i];
        out_len = remaining;
    }
}


// ============================================================================
// processCore — the main algorithm
// Matches WebRtcNs_ProcessCore in ns_core.c (PROCESS_FLOW_2)
// ============================================================================
void WebRtcNs::processCore(const double* fin, double* fout) {
    // ── 1. Buffering and windowing ───────────────────────────────────────
    for (int i = 0; i < ana_len - block_len10ms; i++)
        data_buf[i] = data_buf[block_len10ms + i];
    for (int i = 0; i < block_len10ms; i++)
        data_buf[ana_len - block_len10ms + i] = fin[i];

    block_ind++;

    double energy1 = 0.0;
    double win_data[WEBRTC_NS_ANAL_BLOCKL_MAX];
    for (int i = 0; i < ana_len; i++) {
        win_data[i] = window[i] * data_buf[i];
        energy1 += win_data[i] * win_data[i];
    }

    // Zero-input short-circuit
    if (energy1 == 0.0) {
        for (int i = wind_shift; i < block_len + wind_shift; i++)
            fout[i - wind_shift] = synt_buf[i];
        for (int i = 0; i < ana_len - block_len; i++)
            synt_buf[i] = synt_buf[block_len + i];
        for (int i = ana_len - block_len; i < ana_len; i++)
            synt_buf[i] = 0.0;
        return;
    }

    // ── 2. Forward FFT ───────────────────────────────────────────────────
    kiss_fft_cpx freq_out[WEBRTC_NS_HALF_ANAL_BLOCKL];
    kiss_fftr((kiss_fftr_cfg)fft_fwd_cfg, win_data, freq_out);

    double real[WEBRTC_NS_ANAL_BLOCKL_MAX];
    double imag[WEBRTC_NS_HALF_ANAL_BLOCKL];
    double magn[WEBRTC_NS_HALF_ANAL_BLOCKL];

    // Extract real/imag/magn from packed FFT output
    real[0] = freq_out[0].r;
    imag[0] = 0.0;
    magn[0] = fabs(real[0]) + 1.0;

    real[magn_len - 1] = freq_out[magn_len - 1].r;
    imag[magn_len - 1] = 0.0;
    magn[magn_len - 1] = fabs(real[magn_len - 1]) + 1.0;

    signal_energy = real[0] * real[0] + real[magn_len - 1] * real[magn_len - 1];
    sum_magn = magn[0] + magn[magn_len - 1];

    // Startup: accumulate initial magnitude estimates
    double sum_log_i         = 0.0;
    double sum_log_i_square  = 0.0;
    double sum_log_magn      = 0.0;
    double sum_log_i_log_magn = 0.0;

    if (block_ind < END_STARTUP_SHORT) {
        init_magn_est[0] += magn[0];
        init_magn_est[magn_len - 1] += magn[magn_len - 1];
        double tmp2 = log((double)(magn_len - 1));
        sum_log_i         = tmp2;
        sum_log_i_square  = tmp2 * tmp2;
        double tmp1 = log(magn[magn_len - 1]);
        sum_log_magn      = tmp1;
        sum_log_i_log_magn = tmp2 * tmp1;
    }

    for (int i = 1; i < magn_len - 1; i++) {
        real[i] = freq_out[i].r;
        imag[i] = freq_out[i].i;
        double ftmp = real[i] * real[i] + imag[i] * imag[i];
        signal_energy += ftmp;
        magn[i] = sqrt(ftmp) + 1.0;
        sum_magn += magn[i];
        if (block_ind < END_STARTUP_SHORT) {
            init_magn_est[i] += magn[i];
            if (i >= K_START_BAND) {
                double tmp2 = log((double)i);
                sum_log_i         += tmp2;
                sum_log_i_square  += tmp2 * tmp2;
                double tmp1 = log(magn[i]);
                sum_log_magn      += tmp1;
                sum_log_i_log_magn += tmp2 * tmp1;
            }
        }
    }
    signal_energy /= magn_len;

    // ── 3. Spectral flatness ─────────────────────────────────────────────
    computeSpectralFlatness(magn);

    // ── 4. Quantile noise estimation ─────────────────────────────────────
    double noise[WEBRTC_NS_HALF_ANAL_BLOCKL];
    noiseEstimation(magn, noise);

    // ── 5. Startup parametric noise model ────────────────────────────────
    double the_filter_tmp[WEBRTC_NS_HALF_ANAL_BLOCKL];
    memset(the_filter_tmp, 0, sizeof(the_filter_tmp));
    if (block_ind < END_STARTUP_SHORT) {
        parametricNoiseEstimation(magn, noise, the_filter_tmp,
                                  sum_log_i, sum_log_i_square,
                                  sum_log_magn, sum_log_i_log_magn);
    }

    // Normalization for spectral difference (during startup)
    if (block_ind < END_STARTUP_LONG) {
        feature_data[5] *= block_ind;
        feature_data[5] += signal_energy;
        feature_data[5] /= (block_ind + 1);
    }

    // ── 6. STEP 1: DD prior SNR ─────────────────────────────────────────
    double snr_loc_post[WEBRTC_NS_HALF_ANAL_BLOCKL]  = {0};
    double snr_loc_prior[WEBRTC_NS_HALF_ANAL_BLOCKL] = {0};
    double previous_estimate_stsa[WEBRTC_NS_HALF_ANAL_BLOCKL] = {0};

    for (int i = 0; i < magn_len; i++) {
        snr_loc_post[i] = 0.0;
        if (magn[i] > noise[i])
            snr_loc_post[i] = magn[i] / (noise[i] + 0.0001) - 1.0;
        previous_estimate_stsa[i] = magn_prev[i] / (noise_prev[i] + 0.0001) * smooth[i];
        snr_loc_prior[i] = DD_PR_SNR * previous_estimate_stsa[i] +
                           (1.0 - DD_PR_SNR) * snr_loc_post[i];
    }

    // ── 7. STEP 2: Speech/noise probability ──────────────────────────────
    computeSpectralDifference(magn);

    // Feature parameter extraction
    int update_pars_flag = model_update_pars[0];
    if (update_pars_flag >= 1) {
        model_update_pars[3]--;
        if (model_update_pars[3] > 0)
            featureParameterExtraction(0);
        if (model_update_pars[3] == 0) {
            featureParameterExtraction(1);
            model_update_pars[3] = model_update_pars[1];
            if (update_pars_flag == 1) {
                model_update_pars[0] = 0;
            } else {
                feature_data[6] /= model_update_pars[1];
                feature_data[5] = 0.5 * (feature_data[6] + feature_data[5]);
                feature_data[6] = 0.0;
            }
        }
    }

    // Speech/noise probability
    double prob_speech_final[WEBRTC_NS_HALF_ANAL_BLOCKL];
    speechNoiseProb(prob_speech_final, snr_loc_prior, snr_loc_post);

    // ── 8. Noise spectrum update ─────────────────────────────────────────
    double gamma_noise_tmp = NOISE_UPDATE;
    for (int i = 0; i < magn_len; i++) {
        double prob_speech     = prob_speech_final[i];
        double prob_non_speech = 1.0 - prob_speech;
        double noise_update_tmp = gamma_noise_tmp * noise_prev[i] +
                                  (1.0 - gamma_noise_tmp) * (prob_non_speech * magn[i] +
                                                             prob_speech * noise_prev[i]);
        double gamma_noise_old = gamma_noise_tmp;
        gamma_noise_tmp = NOISE_UPDATE;
        if (prob_speech > PROB_RANGE)
            gamma_noise_tmp = SPEECH_UPDATE;
        if (prob_speech < PROB_RANGE)
            magn_avg_pause[i] += GAMMA_PAUSE * (magn[i] - magn_avg_pause[i]);
        if (gamma_noise_tmp == gamma_noise_old) {
            noise[i] = noise_update_tmp;
        } else {
            noise[i] = gamma_noise_tmp * noise_prev[i] +
                       (1.0 - gamma_noise_tmp) * (prob_non_speech * magn[i] +
                                                  prob_speech * noise_prev[i]);
            if (noise_update_tmp < noise[i])
                noise[i] = noise_update_tmp;
        }
    }

    // ── 9. STEP 3: Final Wiener gain filter ──────────────────────────────
    double the_filter[WEBRTC_NS_HALF_ANAL_BLOCKL];
    for (int i = 0; i < magn_len; i++) {
        double current_estimate_stsa = 0.0;
        if (magn[i] > noise[i])
            current_estimate_stsa = magn[i] / (noise[i] + 0.0001) - 1.0;
        double snr_prior = DD_PR_SNR * previous_estimate_stsa[i] +
                           (1.0 - DD_PR_SNR) * current_estimate_stsa;
        the_filter[i] = snr_prior / (overdrive + snr_prior);
    }

    // Floor, clamp, blend with startup parametric filter
    for (int i = 0; i < magn_len; i++) {
        if (the_filter[i] < denoise_bound) the_filter[i] = denoise_bound;
        if (the_filter[i] > 1.0)           the_filter[i] = 1.0;
        if (block_ind < END_STARTUP_SHORT) {
            if (the_filter_tmp[i] < denoise_bound) the_filter_tmp[i] = denoise_bound;
            if (the_filter_tmp[i] > 1.0)           the_filter_tmp[i] = 1.0;
            the_filter[i] *= block_ind;
            the_filter_tmp[i] *= (END_STARTUP_SHORT - block_ind);
            the_filter[i] += the_filter_tmp[i];
            the_filter[i] /= END_STARTUP_SHORT;
        }
        smooth[i] = the_filter[i];
        real[i]  *= smooth[i];
        imag[i]  *= smooth[i];
    }

    // Track noise and magn for next frame
    for (int i = 0; i < magn_len; i++) {
        noise_prev[i] = noise[i];
        magn_prev[i]  = magn[i];
    }

    // ── 10. Inverse FFT ──────────────────────────────────────────────────
    kiss_fft_cpx spec_out[WEBRTC_NS_HALF_ANAL_BLOCKL];
    spec_out[0].r = real[0];
    spec_out[0].i = 0.0;
    spec_out[magn_len - 1].r = real[magn_len - 1];
    spec_out[magn_len - 1].i = 0.0;
    for (int i = 1; i < magn_len - 1; i++) {
        spec_out[i].r = real[i];
        spec_out[i].i = imag[i];
    }

    double win_data_out[WEBRTC_NS_ANAL_BLOCKL_MAX];
    kiss_fftri((kiss_fftr_cfg)fft_inv_cfg, spec_out, win_data_out);

    // Scale: kiss_fftri produces unscaled output
    // numpy irfft = kiss_result / N, and we need 2.0 * numpy_result
    double scale = 2.0 / ana_len;
    for (int i = 0; i < ana_len; i++)
        real[i] = scale * win_data_out[i];

    // ── 11. Gain mapping (post-filter energy compensation) ───────────────
    double factor = 1.0;
    if (gainmap == 1 && block_ind > END_STARTUP_LONG) {
        double factor1 = 1.0;
        double factor2 = 1.0;
        double energy2 = 0.0;
        for (int i = 0; i < ana_len; i++)
            energy2 += real[i] * real[i];
        double gain = sqrt(energy2 / (energy1 + 1.0));

        if (gain > B_LIM) {
            factor1 = 1.0 + 1.3 * (gain - B_LIM);
            if (gain * factor1 > 1.0)
                factor1 = 1.0 / gain;
        }
        if (gain < B_LIM) {
            double g = gain;
            if (g <= denoise_bound) g = denoise_bound;
            factor2 = 1.0 - 0.3 * (B_LIM - g);
        }

        factor = prior_speech_prob * factor1 +
                 (1.0 - prior_speech_prob) * factor2;
    }

    // ── 12. Synthesis (overlap-add) ──────────────────────────────────────
    for (int i = 0; i < ana_len; i++)
        synt_buf[i] += factor * window[i] * real[i];

    for (int i = wind_shift; i < block_len + wind_shift; i++)
        fout[i - wind_shift] = synt_buf[i];

    // Update synthesis buffer
    for (int i = 0; i < ana_len - block_len; i++)
        synt_buf[i] = synt_buf[block_len + i];
    for (int i = ana_len - block_len; i < ana_len; i++)
        synt_buf[i] = 0.0;
}


// ============================================================================
// computeSpectralFlatness
// ============================================================================
void WebRtcNs::computeSpectralFlatness(const double* magn) {
    int shift_lp = 1;

    double avg_sf_num = 0.0;
    double avg_sf_den = sum_magn;
    for (int i = 0; i < shift_lp; i++)
        avg_sf_den -= magn[i];

    for (int i = shift_lp; i < magn_len; i++) {
        if (magn[i] > 0.0) {
            avg_sf_num += log(magn[i]);
        } else {
            feature_data[0] -= SPECT_FL_TAVG * feature_data[0];
            return;
        }
    }

    avg_sf_den /= magn_len;
    avg_sf_num /= magn_len;

    double spectral_flatness = exp(avg_sf_num) / avg_sf_den;
    feature_data[0] += SPECT_FL_TAVG * (spectral_flatness - feature_data[0]);
}


// ============================================================================
// noiseEstimation — quantile-based noise estimation
// ============================================================================
void WebRtcNs::noiseEstimation(const double* magn, double* noise) {
    if (updates < END_STARTUP_LONG)
        updates++;

    double lmagn[WEBRTC_NS_HALF_ANAL_BLOCKL];
    for (int i = 0; i < magn_len; i++)
        lmagn[i] = log(magn[i]);

    // Loop over simultaneous estimates
    for (int s = 0; s < SIMULT; s++) {
        int offset = s * magn_len;

        for (int i = 0; i < magn_len; i++) {
            // Delta for density-dependent step size
            double delta;
            if (density[offset + i] > 1.0)
                delta = FACTOR * 1.0 / density[offset + i];
            else
                delta = FACTOR;

            // Update log quantile estimate
            if (lmagn[i] > lquantile[offset + i])
                lquantile[offset + i] += QUANTILE * delta / (counter[s] + 1);
            else
                lquantile[offset + i] -= (1.0 - QUANTILE) * delta / (counter[s] + 1);

            // Update density estimate
            if (fabs(lmagn[i] - lquantile[offset + i]) < WIDTH) {
                density[offset + i] = (counter[s] * density[offset + i] +
                                       1.0 / (2.0 * WIDTH)) / (counter[s] + 1);
            }
        }

        if (counter[s] >= END_STARTUP_LONG) {
            counter[s] = 0;
            if (updates >= END_STARTUP_LONG) {
                for (int i = 0; i < magn_len; i++)
                    quantile[i] = exp(lquantile[offset + i]);
            }
        }

        counter[s]++;
    }

    // During startup, use last estimator
    if (updates < END_STARTUP_LONG) {
        int offset = (SIMULT - 1) * magn_len;
        for (int i = 0; i < magn_len; i++)
            quantile[i] = exp(lquantile[offset + i]);
    }

    for (int i = 0; i < magn_len; i++)
        noise[i] = quantile[i];
}


// ============================================================================
// parametricNoiseEstimation — startup parametric noise model
// ============================================================================
void WebRtcNs::parametricNoiseEstimation(const double* magn, double* noise,
                                         double* the_filter_tmp,
                                         double sum_log_i, double sum_log_i_square,
                                         double sum_log_magn, double sum_log_i_log_magn) {
    // White noise estimate
    white_noise_level += sum_magn / magn_len * overdrive;

    // Pink noise parameters (linear regression in log-log domain)
    int n_pts = magn_len - K_START_BAND;
    double tmp1 = sum_log_i_square * n_pts - sum_log_i * sum_log_i;
    if (fabs(tmp1) > 1e-10) {
        double tmp2 = sum_log_i_square * sum_log_magn - sum_log_i * sum_log_i_log_magn;
        double tmp3 = tmp2 / tmp1;
        if (tmp3 < 0.0) tmp3 = 0.0;
        pink_noise_numerator += tmp3;

        tmp2 = sum_log_i * sum_log_magn - n_pts * sum_log_i_log_magn;
        tmp3 = tmp2 / tmp1;
        if (tmp3 < 0.0) tmp3 = 0.0;
        if (tmp3 > 1.0) tmp3 = 1.0;
        pink_noise_exp += tmp3;
    }

    // Parametric noise estimate
    double parametric_noise;
    double parametric_num = 0.0;
    double parametric_exp = 0.0;
    if (pink_noise_exp == 0.0) {
        parametric_noise = white_noise_level;
    } else {
        parametric_num = exp(pink_noise_numerator / (block_ind + 1));
        parametric_num *= (block_ind + 1);
        parametric_exp = pink_noise_exp / (block_ind + 1);
        parametric_noise = parametric_num / pow((double)K_START_BAND, parametric_exp);
    }

    for (int i = 0; i < magn_len; i++) {
        if (pink_noise_exp > 0.0 && i >= K_START_BAND)
            parametric_noise = parametric_num / pow((double)i, parametric_exp);

        the_filter_tmp[i] = (init_magn_est[i] - overdrive * parametric_noise);
        the_filter_tmp[i] /= (init_magn_est[i] + 0.0001);

        // Weight quantile noise with modeled noise
        noise[i] *= block_ind;
        double tmp2 = parametric_noise * (END_STARTUP_SHORT - block_ind);
        noise[i] += tmp2 / (block_ind + 1);
        noise[i] /= END_STARTUP_SHORT;
    }
}


// ============================================================================
// computeSpectralDifference
// ============================================================================
void WebRtcNs::computeSpectralDifference(const double* magn) {
    double avg_pause = 0.0;
    double avg_magn  = sum_magn;
    for (int i = 0; i < magn_len; i++)
        avg_pause += magn_avg_pause[i];
    avg_pause /= magn_len;
    avg_magn  /= magn_len;

    double cov_magn_pause = 0.0;
    double var_pause = 0.0;
    double var_magn  = 0.0;
    for (int i = 0; i < magn_len; i++) {
        cov_magn_pause += (magn[i] - avg_magn) * (magn_avg_pause[i] - avg_pause);
        var_pause      += (magn_avg_pause[i] - avg_pause) * (magn_avg_pause[i] - avg_pause);
        var_magn       += (magn[i] - avg_magn) * (magn[i] - avg_magn);
    }
    cov_magn_pause /= magn_len;
    var_pause      /= magn_len;
    var_magn       /= magn_len;

    feature_data[6] += signal_energy;

    double avg_diff_norm_magn = var_magn - cov_magn_pause * cov_magn_pause / (var_pause + 0.0001);
    avg_diff_norm_magn /= (feature_data[5] + 0.0001);
    feature_data[4] += SPECT_DIFF_TAVG * (avg_diff_norm_magn - feature_data[4]);
}


// ============================================================================
// featureParameterExtraction — histogram-based threshold estimation
// ============================================================================
void WebRtcNs::featureParameterExtraction(int flag) {
    const FeatParams& fp = feat_params;

    // ── flag == 0: Update histograms ─────────────────────────────────────
    if (flag == 0) {
        if (feature_data[3] < HIST_PAR_EST * fp.binSizeLrt && feature_data[3] >= 0.0) {
            int i = (int)(feature_data[3] / fp.binSizeLrt);
            i = std::max(0, std::min(i, HIST_PAR_EST - 1));
            hist_lrt[i]++;
        }
        if (feature_data[0] < HIST_PAR_EST * fp.binSizeSpecFlat && feature_data[0] >= 0.0) {
            int i = (int)(feature_data[0] / fp.binSizeSpecFlat);
            i = std::max(0, std::min(i, HIST_PAR_EST - 1));
            hist_spec_flat[i]++;
        }
        if (feature_data[4] < HIST_PAR_EST * fp.binSizeSpecDiff && feature_data[4] >= 0.0) {
            int i = (int)(feature_data[4] / fp.binSizeSpecDiff);
            i = std::max(0, std::min(i, HIST_PAR_EST - 1));
            hist_spec_diff[i]++;
        }
    }

    // ── flag == 1: Extract thresholds and weights ────────────────────────
    if (flag == 1) {
        // LRT feature: compute average over rangeAvgHistLrt
        double avg_hist_lrt        = 0.0;
        double avg_hist_lrt_compl  = 0.0;
        double avg_square_hist_lrt = 0.0;
        int    num_hist_lrt        = 0;

        for (int i = 0; i < HIST_PAR_EST; i++) {
            double bin_mid = (i + 0.5) * fp.binSizeLrt;
            if (bin_mid <= fp.rangeAvgHistLrt) {
                avg_hist_lrt += hist_lrt[i] * bin_mid;
                num_hist_lrt += hist_lrt[i];
            }
            avg_square_hist_lrt += hist_lrt[i] * bin_mid * bin_mid;
            avg_hist_lrt_compl  += hist_lrt[i] * bin_mid;
        }

        if (num_hist_lrt > 0)
            avg_hist_lrt /= num_hist_lrt;
        avg_hist_lrt_compl  /= model_update_pars[1];
        avg_square_hist_lrt /= model_update_pars[1];
        double fluct_lrt = avg_square_hist_lrt - avg_hist_lrt * avg_hist_lrt_compl;

        if (fluct_lrt < fp.thresFluctLrt) {
            prior_model_pars[0] = fp.maxLrt;
        } else {
            prior_model_pars[0] = fp.factor1ModelPars * avg_hist_lrt;
            prior_model_pars[0] = std::max(prior_model_pars[0], fp.minLrt);
            prior_model_pars[0] = std::min(prior_model_pars[0], fp.maxLrt);
        }

        // Spectral flatness: find two histogram peaks
        int    max_peak1_sf = 0, max_peak2_sf = 0;
        double pos_peak1_sf = 0.0, pos_peak2_sf = 0.0;
        int    weight_peak1_sf = 0, weight_peak2_sf = 0;

        for (int i = 0; i < HIST_PAR_EST; i++) {
            double bin_mid = (i + 0.5) * fp.binSizeSpecFlat;
            if (hist_spec_flat[i] > max_peak1_sf) {
                max_peak2_sf     = max_peak1_sf;
                weight_peak2_sf  = weight_peak1_sf;
                pos_peak2_sf     = pos_peak1_sf;
                max_peak1_sf     = hist_spec_flat[i];
                weight_peak1_sf  = hist_spec_flat[i];
                pos_peak1_sf     = bin_mid;
            } else if (hist_spec_flat[i] > max_peak2_sf) {
                max_peak2_sf    = hist_spec_flat[i];
                weight_peak2_sf = hist_spec_flat[i];
                pos_peak2_sf    = bin_mid;
            }
        }

        // Merge peaks if close
        int use_sf = 1;
        if (fabs(pos_peak2_sf - pos_peak1_sf) < fp.limitPeakSpacingSpecFlat &&
            weight_peak2_sf > fp.limitPeakWeightsSpecFlat * weight_peak1_sf) {
            weight_peak1_sf += weight_peak2_sf;
            pos_peak1_sf     = 0.5 * (pos_peak1_sf + pos_peak2_sf);
        }
        if (weight_peak1_sf < fp.thresWeightSpecFlat || pos_peak1_sf < fp.thresPosSpecFlat)
            use_sf = 0;

        if (use_sf == 1) {
            prior_model_pars[1] = fp.factor2ModelPars * pos_peak1_sf;
            prior_model_pars[1] = std::max(prior_model_pars[1], fp.minSpecFlat);
            prior_model_pars[1] = std::min(prior_model_pars[1], fp.maxSpecFlat);
        }

        // Spectral difference: find two histogram peaks
        int    max_peak1_sd = 0, max_peak2_sd = 0;
        double pos_peak1_sd = 0.0, pos_peak2_sd = 0.0;
        int    weight_peak1_sd = 0, weight_peak2_sd = 0;

        for (int i = 0; i < HIST_PAR_EST; i++) {
            double bin_mid = (i + 0.5) * fp.binSizeSpecDiff;
            if (hist_spec_diff[i] > max_peak1_sd) {
                max_peak2_sd     = max_peak1_sd;
                weight_peak2_sd  = weight_peak1_sd;
                pos_peak2_sd     = pos_peak1_sd;
                max_peak1_sd     = hist_spec_diff[i];
                weight_peak1_sd  = hist_spec_diff[i];
                pos_peak1_sd     = bin_mid;
            } else if (hist_spec_diff[i] > max_peak2_sd) {
                max_peak2_sd    = hist_spec_diff[i];
                weight_peak2_sd = hist_spec_diff[i];
                pos_peak2_sd    = bin_mid;
            }
        }

        // Merge peaks if close
        int use_sd = 1;
        if (fabs(pos_peak2_sd - pos_peak1_sd) < fp.limitPeakSpacingSpecDiff &&
            weight_peak2_sd > fp.limitPeakWeightsSpecDiff * weight_peak1_sd) {
            weight_peak1_sd += weight_peak2_sd;
            pos_peak1_sd     = 0.5 * (pos_peak1_sd + pos_peak2_sd);
        }

        prior_model_pars[3] = fp.factor1ModelPars * pos_peak1_sd;
        if (weight_peak1_sd < fp.thresWeightSpecDiff)
            use_sd = 0;
        prior_model_pars[3] = std::max(prior_model_pars[3], fp.minSpecDiff);
        prior_model_pars[3] = std::min(prior_model_pars[3], fp.maxSpecDiff);

        // Don't use template feature if LRT fluctuation is very low
        if (fluct_lrt < fp.thresFluctLrt)
            use_sd = 0;

        // Select weights
        double feature_sum = (double)(1 + use_sf + use_sd);
        prior_model_pars[4] = 1.0 / feature_sum;
        prior_model_pars[5] = (double)use_sf / feature_sum;
        prior_model_pars[6] = (double)use_sd / feature_sum;

        // Reset histograms
        if (model_update_pars[0] >= 1) {
            memset(hist_lrt,       0, sizeof(hist_lrt));
            memset(hist_spec_flat, 0, sizeof(hist_spec_flat));
            memset(hist_spec_diff, 0, sizeof(hist_spec_diff));
        }
    }
}


// ============================================================================
// speechNoiseProb — compute speech/noise probability per frequency bin
// ============================================================================
void WebRtcNs::speechNoiseProb(double* prob_speech_final,
                               const double* snr_loc_prior,
                               const double* snr_loc_post) {
    double width_prior0 = WIDTH_PR_MAP;
    double width_prior1 = 2.0 * WIDTH_PR_MAP;
    double width_prior2 = 2.0 * WIDTH_PR_MAP;

    double thresh_prior0 = prior_model_pars[0];
    double thresh_prior1 = prior_model_pars[1];
    double thresh_prior2 = prior_model_pars[3];
    int    sgn_map       = (int)prior_model_pars[2];

    double weight_ind_prior0 = prior_model_pars[4];
    double weight_ind_prior1 = prior_model_pars[5];
    double weight_ind_prior2 = prior_model_pars[6];

    // Compute per-bin log-LRT time average
    double log_lrt_time_avg_ksum = 0.0;
    for (int i = 0; i < magn_len; i++) {
        double tmp1 = 1.0 + 2.0 * snr_loc_prior[i];
        double tmp2 = 2.0 * snr_loc_prior[i] / (tmp1 + 0.0001);
        double bessel_tmp = (snr_loc_post[i] + 1.0) * tmp2;
        log_lrt_time_avg[i] += LRT_TAVG * (bessel_tmp - log(tmp1) - log_lrt_time_avg[i]);
        log_lrt_time_avg_ksum += log_lrt_time_avg[i];
    }
    log_lrt_time_avg_ksum /= magn_len;
    feature_data[3] = log_lrt_time_avg_ksum;

    // Indicator 0: average LRT
    double width_prior = width_prior0;
    if (log_lrt_time_avg_ksum < thresh_prior0)
        width_prior = width_prior1;
    double indicator0 = 0.5 * (tanh(width_prior * (log_lrt_time_avg_ksum - thresh_prior0)) + 1.0);

    // Indicator 1: spectral flatness
    double tmp1 = feature_data[0];
    width_prior = width_prior0;
    if (sgn_map == 1 && tmp1 > thresh_prior1)
        width_prior = width_prior1;
    if (sgn_map == -1 && tmp1 < thresh_prior1)
        width_prior = width_prior1;
    double indicator1 = 0.5 * (tanh(sgn_map * width_prior * (thresh_prior1 - tmp1)) + 1.0);

    // Indicator 2: spectral difference
    tmp1 = feature_data[4];
    width_prior = width_prior0;
    if (tmp1 < thresh_prior2)
        width_prior = width_prior2;
    double indicator2 = 0.5 * (tanh(width_prior * (tmp1 - thresh_prior2)) + 1.0);

    // Combine indicators
    double ind_prior = weight_ind_prior0 * indicator0 +
                       weight_ind_prior1 * indicator1 +
                       weight_ind_prior2 * indicator2;

    // Update prior speech probability
    prior_speech_prob += PRIOR_UPDATE * (ind_prior - prior_speech_prob);
    if (prior_speech_prob > 1.0)  prior_speech_prob = 1.0;
    if (prior_speech_prob < 0.01) prior_speech_prob = 0.01;

    // Final per-bin speech probability
    double gain_prior = (1.0 - prior_speech_prob) / (prior_speech_prob + 0.0001);
    for (int i = 0; i < magn_len; i++) {
        double inv_lrt = exp(-log_lrt_time_avg[i]);
        inv_lrt = gain_prior * inv_lrt;
        prob_speech_final[i] = 1.0 / (1.0 + inv_lrt);
    }
}

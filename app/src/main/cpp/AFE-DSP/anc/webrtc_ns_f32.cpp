/*
 * WebRTC Noise Suppression — Pure Float32 Implementation
 *
 * All internal processing in float (32-bit) precision.
 * Uses kiss_fft in default float mode.
 */

#include "webrtc_ns_f32.h"

#include <cmath>
#include <cstring>
#include <algorithm>

// kiss_fft: use default float mode (no #define kiss_fft_scalar)
#include "kiss_fft.h"
#include "kiss_fftr.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif


// ============================================================================
// Window generation
// ============================================================================
static void generateHybridWindowF32(float* win, int block_len, int ana_len) {
    for (int i = 0; i < ana_len; i++)
        win[i] = 1.0f;
    int ramp_len = (ana_len - block_len) / 2;
    for (int i = 0; i < ramp_len; i++)
        win[i] = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * (i + 1) / (2 * ramp_len + 1));
    for (int i = 0; i < ramp_len; i++)
        win[ana_len - 1 - i] = win[i];
}


// ============================================================================
// Constructor / Destructor
// ============================================================================
WebRtcNsF32::WebRtcNsF32(int sample_rate, int mode)
    : sample_rate(sample_rate)
    , mode(mode)
    , initialized(false)
    , fft_fwd_cfg(nullptr)
    , fft_inv_cfg(nullptr)
{
}

WebRtcNsF32::~WebRtcNsF32() {
    if (fft_fwd_cfg) kiss_fftr_free(fft_fwd_cfg);
    if (fft_inv_cfg) kiss_fftr_free(fft_inv_cfg);
}


// ============================================================================
// init
// ============================================================================
int WebRtcNsF32::init() {
    int fs = sample_rate;

    if (fs == 8000) {
        block_len     = 80;
        block_len10ms = 80;
        ana_len       = 128;
    } else if (fs == 16000) {
        block_len     = 160;
        block_len10ms = 160;
        ana_len       = 256;
    } else if (fs == 32000) {
        block_len     = 160;
        block_len10ms = 160;
        ana_len       = 256;
    } else {
        return -1;
    }
    magn_len  = ana_len / 2 + 1;
    wind_shift = 0;

    generateHybridWindowF32(window, block_len, ana_len);

    // Allocate FFT configs (float mode — no kiss_fft_scalar define)
    fft_fwd_cfg = kiss_fftr_alloc(ana_len, 0, nullptr, nullptr);
    fft_inv_cfg = kiss_fftr_alloc(ana_len, 1, nullptr, nullptr);
    if (!fft_fwd_cfg || !fft_inv_cfg) return -1;

    switch (mode) {
        case 0: overdrive = 1.0f;  denoise_bound = 0.50f;  gainmap = 0; break;
        case 1: overdrive = 1.0f;  denoise_bound = 0.25f;  gainmap = 1; break;
        case 2: overdrive = 1.1f;  denoise_bound = 0.125f; gainmap = 1; break;
        case 3: overdrive = 1.25f; denoise_bound = 0.09f;  gainmap = 1; break;
        default: return -1;
    }

    memset(data_buf, 0, sizeof(data_buf));
    memset(synt_buf, 0, sizeof(synt_buf));
    memset(out_buf,  0, sizeof(out_buf));
    out_len = 0;

    for (int i = 0; i < NS_F32_SIMULT * NS_F32_HALF_ANAL_BLOCKL; i++) {
        density[i]   = 0.3f;
        lquantile[i] = 8.0f;
    }
    memset(quantile, 0, sizeof(quantile));
    for (int i = 0; i < NS_F32_SIMULT; i++)
        counter[i] = (int)floorf(NS_F32_END_STARTUP_LONG * (i + 1.0f) / NS_F32_SIMULT);
    updates = 0;

    for (int i = 0; i < NS_F32_HALF_ANAL_BLOCKL; i++)
        smooth[i] = 1.0f;

    block_ind = -1;
    model_update_pars[0] = 2;
    model_update_pars[1] = 500;
    model_update_pars[2] = 0;
    model_update_pars[3] = 500;

    prior_model_pars[0] = NS_F32_LRT_FEATURE_THR;
    prior_model_pars[1] = 0.5f;
    prior_model_pars[2] = 1.0f;
    prior_model_pars[3] = 0.5f;
    prior_model_pars[4] = 1.0f;
    prior_model_pars[5] = 0.0f;
    prior_model_pars[6] = 0.0f;

    memset(noise_prev, 0, sizeof(noise_prev));
    memset(magn_prev,  0, sizeof(magn_prev));
    for (int i = 0; i < NS_F32_HALF_ANAL_BLOCKL; i++)
        log_lrt_time_avg[i] = NS_F32_LRT_FEATURE_THR;
    prior_speech_prob = 0.5f;

    memset(feature_data, 0, sizeof(feature_data));
    feature_data[0] = NS_F32_SF_FEATURE_THR;
    feature_data[3] = NS_F32_LRT_FEATURE_THR;
    feature_data[4] = NS_F32_SF_FEATURE_THR;

    memset(magn_avg_pause, 0, sizeof(magn_avg_pause));
    memset(speech_prob_hb,  0, sizeof(speech_prob_hb));

    signal_energy = 0.0f;
    sum_magn = 0.0f;

    white_noise_level    = 0.0f;
    memset(init_magn_est, 0, sizeof(init_magn_est));
    pink_noise_numerator = 0.0f;
    pink_noise_exp       = 0.0f;

    memset(hist_lrt,       0, sizeof(hist_lrt));
    memset(hist_spec_flat, 0, sizeof(hist_spec_flat));
    memset(hist_spec_diff, 0, sizeof(hist_spec_diff));

    feat_params.binSizeLrt      = 0.1f;
    feat_params.binSizeSpecFlat  = 0.05f;
    feat_params.binSizeSpecDiff  = 0.1f;
    feat_params.rangeAvgHistLrt  = 1.0f;
    feat_params.factor1ModelPars = 1.20f;
    feat_params.factor2ModelPars = 0.9f;
    feat_params.thresPosSpecFlat = 0.6f;
    feat_params.limitPeakSpacingSpecFlat = 0.10f;
    feat_params.limitPeakSpacingSpecDiff = 0.20f;
    feat_params.limitPeakWeightsSpecFlat = 0.5f;
    feat_params.limitPeakWeightsSpecDiff = 0.5f;
    feat_params.thresFluctLrt = 0.05f;
    feat_params.maxLrt      = 1.0f;
    feat_params.minLrt      = 0.20f;
    feat_params.maxSpecFlat  = 0.95f;
    feat_params.minSpecFlat  = 0.10f;
    feat_params.maxSpecDiff  = 1.0f;
    feat_params.minSpecDiff  = 0.16f;
    feat_params.thresWeightSpecFlat = (int)(0.3f * model_update_pars[1]);
    feat_params.thresWeightSpecDiff = (int)(0.3f * model_update_pars[1]);

    initialized = true;
    return 0;
}


// ============================================================================
// process (int16 API)
// ============================================================================
void WebRtcNsF32::process(const int16_t* frame, int16_t* out) {
    if (!initialized) {
        memset(out, 0, block_len10ms * sizeof(int16_t));
        return;
    }

    if (out_len > 0) {
        for (int i = 0; i < block_len10ms; i++) {
            float v = out_buf[i];
            if (v < -32768.0f) v = -32768.0f;
            if (v >  32767.0f) v =  32767.0f;
            out[i] = (int16_t)v;
        }
        int remaining = out_len - block_len10ms;
        for (int i = 0; i < remaining; i++)
            out_buf[i] = out_buf[block_len10ms + i];
        out_len = remaining;
        return;
    }

    float fin[NS_F32_BLOCKL_MAX];
    for (int i = 0; i < block_len10ms; i++)
        fin[i] = (float)frame[i];

    float fout[NS_F32_ANAL_BLOCKL_MAX];
    processCore(fin, fout);

    for (int i = 0; i < block_len10ms; i++) {
        float v = fout[i];
        if (v < -32768.0f) v = -32768.0f;
        if (v >  32767.0f) v =  32767.0f;
        out[i] = (int16_t)v;
    }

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
void WebRtcNsF32::processInt32(const int32_t* frame, int32_t* out) {
    if (!initialized) {
        memset(out, 0, block_len10ms * sizeof(int32_t));
        return;
    }

    if (out_len > 0) {
        for (int i = 0; i < block_len10ms; i++) {
            float v = out_buf[i];
            if (v < -2147483648.0f) v = -2147483648.0f;
            if (v >  2147483647.0f) v =  2147483647.0f;
            out[i] = (int32_t)v;
        }
        int remaining = out_len - block_len10ms;
        for (int i = 0; i < remaining; i++)
            out_buf[i] = out_buf[block_len10ms + i];
        out_len = remaining;
        return;
    }

    float fin[NS_F32_BLOCKL_MAX];
    for (int i = 0; i < block_len10ms; i++)
        fin[i] = (float)frame[i] / 65536.0f;

    float fout[NS_F32_ANAL_BLOCKL_MAX];
    processCore(fin, fout);

    for (int i = 0; i < block_len10ms; i++) {
        float v = fout[i] * 65536.0f;
        if (v < -2147483648.0f) v = -2147483648.0f;
        if (v >  2147483647.0f) v =  2147483647.0f;
        out[i] = (int32_t)v;
    }

    int remaining = block_len - block_len10ms;
    if (remaining > 0) {
        for (int i = 0; i < remaining; i++)
            out_buf[i] = fout[block_len10ms + i] * 65536.0f;
        out_len = remaining;
    }
}


// ============================================================================
// processFloat (float API)
// ============================================================================
void WebRtcNsF32::processFloat(const float* frame, float* out) {
    if (!initialized) {
        memset(out, 0, block_len10ms * sizeof(float));
        return;
    }

    if (out_len > 0) {
        for (int i = 0; i < block_len10ms; i++) {
            float v = out_buf[i] / 32768.0f;
            if (v < -1.0f) v = -1.0f;
            if (v >  1.0f) v =  1.0f;
            out[i] = v;
        }
        int remaining = out_len - block_len10ms;
        for (int i = 0; i < remaining; i++)
            out_buf[i] = out_buf[block_len10ms + i];
        out_len = remaining;
        return;
    }

    float fin[NS_F32_BLOCKL_MAX];
    for (int i = 0; i < block_len10ms; i++)
        fin[i] = frame[i] * 32768.0f;

    float fout[NS_F32_ANAL_BLOCKL_MAX];
    processCore(fin, fout);

    for (int i = 0; i < block_len10ms; i++) {
        float v = fout[i] / 32768.0f;
        if (v < -1.0f) v = -1.0f;
        if (v >  1.0f) v =  1.0f;
        out[i] = v;
    }

    int remaining = block_len - block_len10ms;
    if (remaining > 0) {
        for (int i = 0; i < remaining; i++)
            out_buf[i] = fout[block_len10ms + i];
        out_len = remaining;
    }
}


// ============================================================================
// processCore — Pure float32 main algorithm
// ============================================================================
void WebRtcNsF32::processCore(const float* fin, float* fout) {
    // ── 1. Buffering and windowing ───────────────────────────────────────
    for (int i = 0; i < ana_len - block_len10ms; i++)
        data_buf[i] = data_buf[block_len10ms + i];
    for (int i = 0; i < block_len10ms; i++)
        data_buf[ana_len - block_len10ms + i] = fin[i];

    block_ind++;

    float energy1 = 0.0f;
    float win_data[NS_F32_ANAL_BLOCKL_MAX];
    for (int i = 0; i < ana_len; i++) {
        win_data[i] = window[i] * data_buf[i];
        energy1 += win_data[i] * win_data[i];
    }

    if (energy1 == 0.0f) {
        for (int i = wind_shift; i < block_len + wind_shift; i++)
            fout[i - wind_shift] = synt_buf[i];
        for (int i = 0; i < ana_len - block_len; i++)
            synt_buf[i] = synt_buf[block_len + i];
        for (int i = ana_len - block_len; i < ana_len; i++)
            synt_buf[i] = 0.0f;
        return;
    }

    // ── 2. Forward FFT (float kiss_fft) ──────────────────────────────────
    kiss_fft_cpx freq_out[NS_F32_HALF_ANAL_BLOCKL];
    kiss_fftr((kiss_fftr_cfg)fft_fwd_cfg, win_data, freq_out);

    float real[NS_F32_ANAL_BLOCKL_MAX];
    float imag[NS_F32_HALF_ANAL_BLOCKL];
    float magn[NS_F32_HALF_ANAL_BLOCKL];

    real[0] = freq_out[0].r;
    imag[0] = 0.0f;
    magn[0] = fabsf(real[0]) + 1.0f;

    real[magn_len - 1] = freq_out[magn_len - 1].r;
    imag[magn_len - 1] = 0.0f;
    magn[magn_len - 1] = fabsf(real[magn_len - 1]) + 1.0f;

    signal_energy = real[0] * real[0] + real[magn_len - 1] * real[magn_len - 1];
    sum_magn = magn[0] + magn[magn_len - 1];

    float sum_log_i          = 0.0f;
    float sum_log_i_square   = 0.0f;
    float sum_log_magn       = 0.0f;
    float sum_log_i_log_magn = 0.0f;

    if (block_ind < NS_F32_END_STARTUP_SHORT) {
        init_magn_est[0] += magn[0];
        init_magn_est[magn_len - 1] += magn[magn_len - 1];
        float tmp2 = logf((float)(magn_len - 1));
        sum_log_i          = tmp2;
        sum_log_i_square   = tmp2 * tmp2;
        float tmp1 = logf(magn[magn_len - 1]);
        sum_log_magn       = tmp1;
        sum_log_i_log_magn = tmp2 * tmp1;
    }

    for (int i = 1; i < magn_len - 1; i++) {
        real[i] = freq_out[i].r;
        imag[i] = freq_out[i].i;
        float ftmp = real[i] * real[i] + imag[i] * imag[i];
        signal_energy += ftmp;
        magn[i] = sqrtf(ftmp) + 1.0f;
        sum_magn += magn[i];
        if (block_ind < NS_F32_END_STARTUP_SHORT) {
            init_magn_est[i] += magn[i];
            if (i >= NS_F32_K_START_BAND) {
                float tmp2 = logf((float)i);
                sum_log_i          += tmp2;
                sum_log_i_square   += tmp2 * tmp2;
                float tmp1 = logf(magn[i]);
                sum_log_magn       += tmp1;
                sum_log_i_log_magn += tmp2 * tmp1;
            }
        }
    }
    signal_energy /= magn_len;

    // ── 3. Spectral flatness ─────────────────────────────────────────────
    computeSpectralFlatness(magn);

    // ── 4. Quantile noise estimation ─────────────────────────────────────
    float noise[NS_F32_HALF_ANAL_BLOCKL];
    noiseEstimation(magn, noise);

    // ── 5. Startup parametric noise model ────────────────────────────────
    float the_filter_tmp[NS_F32_HALF_ANAL_BLOCKL];
    memset(the_filter_tmp, 0, sizeof(the_filter_tmp));
    if (block_ind < NS_F32_END_STARTUP_SHORT) {
        parametricNoiseEstimation(magn, noise, the_filter_tmp,
                                  sum_log_i, sum_log_i_square,
                                  sum_log_magn, sum_log_i_log_magn);
    }

    if (block_ind < NS_F32_END_STARTUP_LONG) {
        feature_data[5] *= block_ind;
        feature_data[5] += signal_energy;
        feature_data[5] /= (block_ind + 1);
    }

    // ── 6. STEP 1: DD prior SNR ─────────────────────────────────────────
    float snr_loc_post[NS_F32_HALF_ANAL_BLOCKL]  = {0};
    float snr_loc_prior[NS_F32_HALF_ANAL_BLOCKL] = {0};
    float previous_estimate_stsa[NS_F32_HALF_ANAL_BLOCKL] = {0};

    for (int i = 0; i < magn_len; i++) {
        snr_loc_post[i] = 0.0f;
        if (magn[i] > noise[i])
            snr_loc_post[i] = magn[i] / (noise[i] + 0.0001f) - 1.0f;
        previous_estimate_stsa[i] = magn_prev[i] / (noise_prev[i] + 0.0001f) * smooth[i];
        snr_loc_prior[i] = NS_F32_DD_PR_SNR * previous_estimate_stsa[i] +
                           (1.0f - NS_F32_DD_PR_SNR) * snr_loc_post[i];
    }

    // ── 7. STEP 2: Speech/noise probability ──────────────────────────────
    computeSpectralDifference(magn);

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
                feature_data[5] = 0.5f * (feature_data[6] + feature_data[5]);
                feature_data[6] = 0.0f;
            }
        }
    }

    float prob_speech_final[NS_F32_HALF_ANAL_BLOCKL];
    speechNoiseProb(prob_speech_final, snr_loc_prior, snr_loc_post);

    // ── 8. Noise spectrum update ─────────────────────────────────────────
    float gamma_noise_tmp = NS_F32_NOISE_UPDATE;
    for (int i = 0; i < magn_len; i++) {
        float prob_speech     = prob_speech_final[i];
        float prob_non_speech = 1.0f - prob_speech;
        float noise_update_tmp = gamma_noise_tmp * noise_prev[i] +
                                 (1.0f - gamma_noise_tmp) * (prob_non_speech * magn[i] +
                                                              prob_speech * noise_prev[i]);
        float gamma_noise_old = gamma_noise_tmp;
        gamma_noise_tmp = NS_F32_NOISE_UPDATE;
        if (prob_speech > NS_F32_PROB_RANGE)
            gamma_noise_tmp = NS_F32_SPEECH_UPDATE;
        if (prob_speech < NS_F32_PROB_RANGE)
            magn_avg_pause[i] += NS_F32_GAMMA_PAUSE * (magn[i] - magn_avg_pause[i]);
        if (gamma_noise_tmp == gamma_noise_old) {
            noise[i] = noise_update_tmp;
        } else {
            noise[i] = gamma_noise_tmp * noise_prev[i] +
                        (1.0f - gamma_noise_tmp) * (prob_non_speech * magn[i] +
                                                     prob_speech * noise_prev[i]);
            if (noise_update_tmp < noise[i])
                noise[i] = noise_update_tmp;
        }
    }

    // ── 9. STEP 3: Final Wiener gain filter ──────────────────────────────
    float the_filter[NS_F32_HALF_ANAL_BLOCKL];
    for (int i = 0; i < magn_len; i++) {
        float current_estimate_stsa = 0.0f;
        if (magn[i] > noise[i])
            current_estimate_stsa = magn[i] / (noise[i] + 0.0001f) - 1.0f;
        float snr_prior = NS_F32_DD_PR_SNR * previous_estimate_stsa[i] +
                          (1.0f - NS_F32_DD_PR_SNR) * current_estimate_stsa;
        the_filter[i] = snr_prior / (overdrive + snr_prior);
    }

    for (int i = 0; i < magn_len; i++) {
        if (the_filter[i] < denoise_bound) the_filter[i] = denoise_bound;
        if (the_filter[i] > 1.0f)          the_filter[i] = 1.0f;
        if (block_ind < NS_F32_END_STARTUP_SHORT) {
            if (the_filter_tmp[i] < denoise_bound) the_filter_tmp[i] = denoise_bound;
            if (the_filter_tmp[i] > 1.0f)          the_filter_tmp[i] = 1.0f;
            the_filter[i] *= block_ind;
            the_filter_tmp[i] *= (NS_F32_END_STARTUP_SHORT - block_ind);
            the_filter[i] += the_filter_tmp[i];
            the_filter[i] /= NS_F32_END_STARTUP_SHORT;
        }
        smooth[i] = the_filter[i];
        real[i]  *= smooth[i];
        imag[i]  *= smooth[i];
    }

    for (int i = 0; i < magn_len; i++) {
        noise_prev[i] = noise[i];
        magn_prev[i]  = magn[i];
    }

    // ── 10. Inverse FFT ──────────────────────────────────────────────────
    kiss_fft_cpx spec_out[NS_F32_HALF_ANAL_BLOCKL];
    spec_out[0].r = real[0];
    spec_out[0].i = 0.0f;
    spec_out[magn_len - 1].r = real[magn_len - 1];
    spec_out[magn_len - 1].i = 0.0f;
    for (int i = 1; i < magn_len - 1; i++) {
        spec_out[i].r = real[i];
        spec_out[i].i = imag[i];
    }

    float win_data_out[NS_F32_ANAL_BLOCKL_MAX];
    kiss_fftri((kiss_fftr_cfg)fft_inv_cfg, spec_out, win_data_out);

    float scale = 2.0f / ana_len;
    for (int i = 0; i < ana_len; i++)
        real[i] = scale * win_data_out[i];

    // ── 11. Gain mapping ─────────────────────────────────────────────────
    float factor = 1.0f;
    if (gainmap == 1 && block_ind > NS_F32_END_STARTUP_LONG) {
        float factor1 = 1.0f;
        float factor2 = 1.0f;
        float energy2 = 0.0f;
        for (int i = 0; i < ana_len; i++)
            energy2 += real[i] * real[i];
        float gain = sqrtf(energy2 / (energy1 + 1.0f));

        if (gain > NS_F32_B_LIM) {
            factor1 = 1.0f + 1.3f * (gain - NS_F32_B_LIM);
            if (gain * factor1 > 1.0f)
                factor1 = 1.0f / gain;
        }
        if (gain < NS_F32_B_LIM) {
            float g = gain;
            if (g <= denoise_bound) g = denoise_bound;
            factor2 = 1.0f - 0.3f * (NS_F32_B_LIM - g);
        }

        factor = prior_speech_prob * factor1 +
                 (1.0f - prior_speech_prob) * factor2;
    }

    // ── 12. Synthesis (overlap-add) ──────────────────────────────────────
    for (int i = 0; i < ana_len; i++)
        synt_buf[i] += factor * window[i] * real[i];

    for (int i = wind_shift; i < block_len + wind_shift; i++)
        fout[i - wind_shift] = synt_buf[i];

    for (int i = 0; i < ana_len - block_len; i++)
        synt_buf[i] = synt_buf[block_len + i];
    for (int i = ana_len - block_len; i < ana_len; i++)
        synt_buf[i] = 0.0f;
}


// ============================================================================
// computeSpectralFlatness
// ============================================================================
void WebRtcNsF32::computeSpectralFlatness(const float* magn) {
    int shift_lp = 1;

    float avg_sf_num = 0.0f;
    float avg_sf_den = sum_magn;
    for (int i = 0; i < shift_lp; i++)
        avg_sf_den -= magn[i];

    for (int i = shift_lp; i < magn_len; i++) {
        if (magn[i] > 0.0f) {
            avg_sf_num += logf(magn[i]);
        } else {
            feature_data[0] -= NS_F32_SPECT_FL_TAVG * feature_data[0];
            return;
        }
    }

    avg_sf_den /= magn_len;
    avg_sf_num /= magn_len;

    float spectral_flatness = expf(avg_sf_num) / avg_sf_den;
    feature_data[0] += NS_F32_SPECT_FL_TAVG * (spectral_flatness - feature_data[0]);
}


// ============================================================================
// noiseEstimation — quantile-based
// ============================================================================
void WebRtcNsF32::noiseEstimation(const float* magn, float* noise) {
    if (updates < NS_F32_END_STARTUP_LONG)
        updates++;

    float lmagn[NS_F32_HALF_ANAL_BLOCKL];
    for (int i = 0; i < magn_len; i++)
        lmagn[i] = logf(magn[i]);

    for (int s = 0; s < NS_F32_SIMULT; s++) {
        int offset = s * magn_len;

        for (int i = 0; i < magn_len; i++) {
            float delta;
            if (density[offset + i] > 1.0f)
                delta = NS_F32_FACTOR * 1.0f / density[offset + i];
            else
                delta = NS_F32_FACTOR;

            if (lmagn[i] > lquantile[offset + i])
                lquantile[offset + i] += NS_F32_QUANTILE * delta / (counter[s] + 1);
            else
                lquantile[offset + i] -= (1.0f - NS_F32_QUANTILE) * delta / (counter[s] + 1);

            if (fabsf(lmagn[i] - lquantile[offset + i]) < NS_F32_WIDTH) {
                density[offset + i] = (counter[s] * density[offset + i] +
                                        1.0f / (2.0f * NS_F32_WIDTH)) / (counter[s] + 1);
            }
        }

        if (counter[s] >= NS_F32_END_STARTUP_LONG) {
            counter[s] = 0;
            if (updates >= NS_F32_END_STARTUP_LONG) {
                for (int i = 0; i < magn_len; i++)
                    quantile[i] = expf(lquantile[offset + i]);
            }
        }

        counter[s]++;
    }

    if (updates < NS_F32_END_STARTUP_LONG) {
        int offset = (NS_F32_SIMULT - 1) * magn_len;
        for (int i = 0; i < magn_len; i++)
            quantile[i] = expf(lquantile[offset + i]);
    }

    for (int i = 0; i < magn_len; i++)
        noise[i] = quantile[i];
}


// ============================================================================
// parametricNoiseEstimation
// ============================================================================
void WebRtcNsF32::parametricNoiseEstimation(const float* magn, float* noise,
                                              float* the_filter_tmp,
                                              float sum_log_i, float sum_log_i_square,
                                              float sum_log_magn, float sum_log_i_log_magn) {
    white_noise_level += sum_magn / magn_len * overdrive;

    int n_pts = magn_len - NS_F32_K_START_BAND;
    float tmp1 = sum_log_i_square * n_pts - sum_log_i * sum_log_i;
    if (fabsf(tmp1) > 1e-10f) {
        float tmp2 = sum_log_i_square * sum_log_magn - sum_log_i * sum_log_i_log_magn;
        float tmp3 = tmp2 / tmp1;
        if (tmp3 < 0.0f) tmp3 = 0.0f;
        pink_noise_numerator += tmp3;

        tmp2 = sum_log_i * sum_log_magn - n_pts * sum_log_i_log_magn;
        tmp3 = tmp2 / tmp1;
        if (tmp3 < 0.0f) tmp3 = 0.0f;
        if (tmp3 > 1.0f) tmp3 = 1.0f;
        pink_noise_exp += tmp3;
    }

    float parametric_noise;
    float parametric_num = 0.0f;
    float parametric_exp = 0.0f;
    if (pink_noise_exp == 0.0f) {
        parametric_noise = white_noise_level;
    } else {
        parametric_num = expf(pink_noise_numerator / (block_ind + 1));
        parametric_num *= (block_ind + 1);
        parametric_exp = pink_noise_exp / (block_ind + 1);
        parametric_noise = parametric_num / powf((float)NS_F32_K_START_BAND, parametric_exp);
    }

    for (int i = 0; i < magn_len; i++) {
        if (pink_noise_exp > 0.0f && i >= NS_F32_K_START_BAND)
            parametric_noise = parametric_num / powf((float)i, parametric_exp);

        the_filter_tmp[i] = (init_magn_est[i] - overdrive * parametric_noise);
        the_filter_tmp[i] /= (init_magn_est[i] + 0.0001f);

        noise[i] *= block_ind;
        float tmp2 = parametric_noise * (NS_F32_END_STARTUP_SHORT - block_ind);
        noise[i] += tmp2 / (block_ind + 1);
        noise[i] /= NS_F32_END_STARTUP_SHORT;
    }
}


// ============================================================================
// computeSpectralDifference
// ============================================================================
void WebRtcNsF32::computeSpectralDifference(const float* magn) {
    float avg_pause = 0.0f;
    float avg_magn  = sum_magn;
    for (int i = 0; i < magn_len; i++)
        avg_pause += magn_avg_pause[i];
    avg_pause /= magn_len;
    avg_magn  /= magn_len;

    float cov_magn_pause = 0.0f;
    float var_pause = 0.0f;
    float var_magn  = 0.0f;
    for (int i = 0; i < magn_len; i++) {
        cov_magn_pause += (magn[i] - avg_magn) * (magn_avg_pause[i] - avg_pause);
        var_pause      += (magn_avg_pause[i] - avg_pause) * (magn_avg_pause[i] - avg_pause);
        var_magn       += (magn[i] - avg_magn) * (magn[i] - avg_magn);
    }
    cov_magn_pause /= magn_len;
    var_pause      /= magn_len;
    var_magn       /= magn_len;

    feature_data[6] += signal_energy;

    float avg_diff_norm_magn = var_magn - cov_magn_pause * cov_magn_pause / (var_pause + 0.0001f);
    avg_diff_norm_magn /= (feature_data[5] + 0.0001f);
    feature_data[4] += NS_F32_SPECT_DIFF_TAVG * (avg_diff_norm_magn - feature_data[4]);
}


// ============================================================================
// featureParameterExtraction
// ============================================================================
void WebRtcNsF32::featureParameterExtraction(int flag) {
    const FeatParams& fp = feat_params;

    if (flag == 0) {
        if (feature_data[3] < NS_F32_HIST_PAR_EST * fp.binSizeLrt && feature_data[3] >= 0.0f) {
            int i = (int)(feature_data[3] / fp.binSizeLrt);
            i = std::max(0, std::min(i, NS_F32_HIST_PAR_EST - 1));
            hist_lrt[i]++;
        }
        if (feature_data[0] < NS_F32_HIST_PAR_EST * fp.binSizeSpecFlat && feature_data[0] >= 0.0f) {
            int i = (int)(feature_data[0] / fp.binSizeSpecFlat);
            i = std::max(0, std::min(i, NS_F32_HIST_PAR_EST - 1));
            hist_spec_flat[i]++;
        }
        if (feature_data[4] < NS_F32_HIST_PAR_EST * fp.binSizeSpecDiff && feature_data[4] >= 0.0f) {
            int i = (int)(feature_data[4] / fp.binSizeSpecDiff);
            i = std::max(0, std::min(i, NS_F32_HIST_PAR_EST - 1));
            hist_spec_diff[i]++;
        }
    }

    if (flag == 1) {
        float avg_hist_lrt        = 0.0f;
        float avg_hist_lrt_compl  = 0.0f;
        float avg_square_hist_lrt = 0.0f;
        int   num_hist_lrt        = 0;

        for (int i = 0; i < NS_F32_HIST_PAR_EST; i++) {
            float bin_mid = (i + 0.5f) * fp.binSizeLrt;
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
        float fluct_lrt = avg_square_hist_lrt - avg_hist_lrt * avg_hist_lrt_compl;

        if (fluct_lrt < fp.thresFluctLrt) {
            prior_model_pars[0] = fp.maxLrt;
        } else {
            prior_model_pars[0] = fp.factor1ModelPars * avg_hist_lrt;
            prior_model_pars[0] = std::max(prior_model_pars[0], fp.minLrt);
            prior_model_pars[0] = std::min(prior_model_pars[0], fp.maxLrt);
        }

        // Spectral flatness peaks
        int   max_peak1_sf = 0, max_peak2_sf = 0;
        float pos_peak1_sf = 0.0f, pos_peak2_sf = 0.0f;
        int   weight_peak1_sf = 0, weight_peak2_sf = 0;

        for (int i = 0; i < NS_F32_HIST_PAR_EST; i++) {
            float bin_mid = (i + 0.5f) * fp.binSizeSpecFlat;
            if (hist_spec_flat[i] > max_peak1_sf) {
                max_peak2_sf    = max_peak1_sf;
                weight_peak2_sf = weight_peak1_sf;
                pos_peak2_sf    = pos_peak1_sf;
                max_peak1_sf    = hist_spec_flat[i];
                weight_peak1_sf = hist_spec_flat[i];
                pos_peak1_sf    = bin_mid;
            } else if (hist_spec_flat[i] > max_peak2_sf) {
                max_peak2_sf    = hist_spec_flat[i];
                weight_peak2_sf = hist_spec_flat[i];
                pos_peak2_sf    = bin_mid;
            }
        }

        int use_sf = 1;
        if (fabsf(pos_peak2_sf - pos_peak1_sf) < fp.limitPeakSpacingSpecFlat &&
            weight_peak2_sf > fp.limitPeakWeightsSpecFlat * weight_peak1_sf) {
            weight_peak1_sf += weight_peak2_sf;
            pos_peak1_sf     = 0.5f * (pos_peak1_sf + pos_peak2_sf);
        }
        if (weight_peak1_sf < fp.thresWeightSpecFlat || pos_peak1_sf < fp.thresPosSpecFlat)
            use_sf = 0;

        if (use_sf == 1) {
            prior_model_pars[1] = fp.factor2ModelPars * pos_peak1_sf;
            prior_model_pars[1] = std::max(prior_model_pars[1], fp.minSpecFlat);
            prior_model_pars[1] = std::min(prior_model_pars[1], fp.maxSpecFlat);
        }

        // Spectral difference peaks
        int   max_peak1_sd = 0, max_peak2_sd = 0;
        float pos_peak1_sd = 0.0f, pos_peak2_sd = 0.0f;
        int   weight_peak1_sd = 0, weight_peak2_sd = 0;

        for (int i = 0; i < NS_F32_HIST_PAR_EST; i++) {
            float bin_mid = (i + 0.5f) * fp.binSizeSpecDiff;
            if (hist_spec_diff[i] > max_peak1_sd) {
                max_peak2_sd    = max_peak1_sd;
                weight_peak2_sd = weight_peak1_sd;
                pos_peak2_sd    = pos_peak1_sd;
                max_peak1_sd    = hist_spec_diff[i];
                weight_peak1_sd = hist_spec_diff[i];
                pos_peak1_sd    = bin_mid;
            } else if (hist_spec_diff[i] > max_peak2_sd) {
                max_peak2_sd    = hist_spec_diff[i];
                weight_peak2_sd = hist_spec_diff[i];
                pos_peak2_sd    = bin_mid;
            }
        }

        int use_sd = 1;
        if (fabsf(pos_peak2_sd - pos_peak1_sd) < fp.limitPeakSpacingSpecDiff &&
            weight_peak2_sd > fp.limitPeakWeightsSpecDiff * weight_peak1_sd) {
            weight_peak1_sd += weight_peak2_sd;
            pos_peak1_sd     = 0.5f * (pos_peak1_sd + pos_peak2_sd);
        }

        prior_model_pars[3] = fp.factor1ModelPars * pos_peak1_sd;
        if (weight_peak1_sd < fp.thresWeightSpecDiff)
            use_sd = 0;
        prior_model_pars[3] = std::max(prior_model_pars[3], fp.minSpecDiff);
        prior_model_pars[3] = std::min(prior_model_pars[3], fp.maxSpecDiff);

        if (fluct_lrt < fp.thresFluctLrt)
            use_sd = 0;

        float feature_sum = (float)(1 + use_sf + use_sd);
        prior_model_pars[4] = 1.0f / feature_sum;
        prior_model_pars[5] = (float)use_sf / feature_sum;
        prior_model_pars[6] = (float)use_sd / feature_sum;

        if (model_update_pars[0] >= 1) {
            memset(hist_lrt,       0, sizeof(hist_lrt));
            memset(hist_spec_flat, 0, sizeof(hist_spec_flat));
            memset(hist_spec_diff, 0, sizeof(hist_spec_diff));
        }
    }
}


// ============================================================================
// speechNoiseProb
// ============================================================================
void WebRtcNsF32::speechNoiseProb(float* prob_speech_final,
                                    const float* snr_loc_prior,
                                    const float* snr_loc_post) {
    float width_prior0 = NS_F32_WIDTH_PR_MAP;
    float width_prior1 = 2.0f * NS_F32_WIDTH_PR_MAP;
    float width_prior2 = 2.0f * NS_F32_WIDTH_PR_MAP;

    float thresh_prior0 = prior_model_pars[0];
    float thresh_prior1 = prior_model_pars[1];
    float thresh_prior2 = prior_model_pars[3];
    int   sgn_map       = (int)prior_model_pars[2];

    float weight_ind_prior0 = prior_model_pars[4];
    float weight_ind_prior1 = prior_model_pars[5];
    float weight_ind_prior2 = prior_model_pars[6];

    float log_lrt_time_avg_ksum = 0.0f;
    for (int i = 0; i < magn_len; i++) {
        float tmp1 = 1.0f + 2.0f * snr_loc_prior[i];
        float tmp2 = 2.0f * snr_loc_prior[i] / (tmp1 + 0.0001f);
        float bessel_tmp = (snr_loc_post[i] + 1.0f) * tmp2;
        log_lrt_time_avg[i] += NS_F32_LRT_TAVG * (bessel_tmp - logf(tmp1) - log_lrt_time_avg[i]);
        log_lrt_time_avg_ksum += log_lrt_time_avg[i];
    }
    log_lrt_time_avg_ksum /= magn_len;
    feature_data[3] = log_lrt_time_avg_ksum;

    float width_prior = width_prior0;
    if (log_lrt_time_avg_ksum < thresh_prior0)
        width_prior = width_prior1;
    float indicator0 = 0.5f * (tanhf(width_prior * (log_lrt_time_avg_ksum - thresh_prior0)) + 1.0f);

    float tmp1 = feature_data[0];
    width_prior = width_prior0;
    if (sgn_map == 1 && tmp1 > thresh_prior1)
        width_prior = width_prior1;
    if (sgn_map == -1 && tmp1 < thresh_prior1)
        width_prior = width_prior1;
    float indicator1 = 0.5f * (tanhf(sgn_map * width_prior * (thresh_prior1 - tmp1)) + 1.0f);

    tmp1 = feature_data[4];
    width_prior = width_prior0;
    if (tmp1 < thresh_prior2)
        width_prior = width_prior2;
    float indicator2 = 0.5f * (tanhf(width_prior * (tmp1 - thresh_prior2)) + 1.0f);

    float ind_prior = weight_ind_prior0 * indicator0 +
                      weight_ind_prior1 * indicator1 +
                      weight_ind_prior2 * indicator2;

    prior_speech_prob += NS_F32_PRIOR_UPDATE * (ind_prior - prior_speech_prob);
    if (prior_speech_prob > 1.0f)  prior_speech_prob = 1.0f;
    if (prior_speech_prob < 0.01f) prior_speech_prob = 0.01f;

    float gain_prior = (1.0f - prior_speech_prob) / (prior_speech_prob + 0.0001f);
    for (int i = 0; i < magn_len; i++) {
        float inv_lrt = expf(-log_lrt_time_avg[i]);
        inv_lrt = gain_prior * inv_lrt;
        prob_speech_final[i] = 1.0f / (1.0f + inv_lrt);
    }
}

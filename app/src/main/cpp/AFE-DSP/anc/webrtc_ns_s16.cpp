/*
 *  Simplified Noise Suppression implementation.
 *  Float-only, 16kHz, PROCESS_FLOW_2, uses kiss_fft.
 *  Ported from WebRTC ns_core.c and noise_suppression.c.
 */

#include "webrtc_ns_s16.h"

#include <math.h>
#include <string.h>
#include <stdlib.h>

/* ----- Static window table (kBlocks160w256) ----- */
static const float kBlocks160w256[256] = {
    0.00000000f, 0.01636173f, 0.03271908f, 0.04906767f, 0.06540313f,
    0.08172107f, 0.09801714f, 0.11428696f, 0.13052619f, 0.14673047f,
    0.16289547f, 0.17901686f, 0.19509032f, 0.21111155f, 0.22707626f,
    0.24298018f, 0.25881905f, 0.27458862f, 0.29028468f, 0.30590302f,
    0.32143947f, 0.33688985f, 0.35225005f, 0.36751594f, 0.38268343f,
    0.39774847f, 0.41270703f, 0.42755509f, 0.44228869f, 0.45690388f,
    0.47139674f, 0.48576339f, 0.50000000f, 0.51410274f, 0.52806785f,
    0.54189158f, 0.55557023f, 0.56910015f, 0.58247770f, 0.59569930f,
    0.60876143f, 0.62166057f, 0.63439328f, 0.64695615f, 0.65934582f,
    0.67155895f, 0.68359230f, 0.69544264f, 0.70710678f, 0.71858162f,
    0.72986407f, 0.74095113f, 0.75183981f, 0.76252720f, 0.77301045f,
    0.78328675f, 0.79335334f, 0.80320753f, 0.81284668f, 0.82226822f,
    0.83146961f, 0.84044840f, 0.84920218f, 0.85772861f, 0.86602540f,
    0.87409034f, 0.88192126f, 0.88951608f, 0.89687274f, 0.90398929f,
    0.91086382f, 0.91749450f, 0.92387953f, 0.93001722f, 0.93590593f,
    0.94154407f, 0.94693013f, 0.95206268f, 0.95694034f, 0.96156180f,
    0.96592583f, 0.97003125f, 0.97387698f, 0.97746197f, 0.98078528f,
    0.98384601f, 0.98664333f, 0.98917651f, 0.99144486f, 0.99344778f,
    0.99518473f, 0.99665524f, 0.99785892f, 0.99879546f, 0.99946459f,
    0.99986614f, 1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f,
    1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f,
    1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f,
    1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f,
    1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f,
    1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f,
    1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f,
    1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f, 1.00000000f,
    1.00000000f, 0.99986614f, 0.99946459f, 0.99879546f, 0.99785892f,
    0.99665524f, 0.99518473f, 0.99344778f, 0.99144486f, 0.98917651f,
    0.98664333f, 0.98384601f, 0.98078528f, 0.97746197f, 0.97387698f,
    0.97003125f, 0.96592583f, 0.96156180f, 0.95694034f, 0.95206268f,
    0.94693013f, 0.94154407f, 0.93590593f, 0.93001722f, 0.92387953f,
    0.91749450f, 0.91086382f, 0.90398929f, 0.89687274f, 0.88951608f,
    0.88192126f, 0.87409034f, 0.86602540f, 0.85772861f, 0.84920218f,
    0.84044840f, 0.83146961f, 0.82226822f, 0.81284668f, 0.80320753f,
    0.79335334f, 0.78328675f, 0.77301045f, 0.76252720f, 0.75183981f,
    0.74095113f, 0.72986407f, 0.71858162f, 0.70710678f, 0.69544264f,
    0.68359230f, 0.67155895f, 0.65934582f, 0.64695615f, 0.63439328f,
    0.62166057f, 0.60876143f, 0.59569930f, 0.58247770f, 0.56910015f,
    0.55557023f, 0.54189158f, 0.52806785f, 0.51410274f, 0.50000000f,
    0.48576339f, 0.47139674f, 0.45690388f, 0.44228869f, 0.42755509f,
    0.41270703f, 0.39774847f, 0.38268343f, 0.36751594f, 0.35225005f,
    0.33688985f, 0.32143947f, 0.30590302f, 0.29028468f, 0.27458862f,
    0.25881905f, 0.24298018f, 0.22707626f, 0.21111155f, 0.19509032f,
    0.17901686f, 0.16289547f, 0.14673047f, 0.13052619f, 0.11428696f,
    0.09801714f, 0.08172107f, 0.06540313f, 0.04906767f, 0.03271908f,
    0.01636173f
};

/* ================================================================
 * Constructor / Destructor
 * ================================================================ */

NoiseSuppressor::NoiseSuppressor()
    : initFlag_(0)
    , blockLen_(BLOCK_LEN)
    , blockLen10ms_(BLOCK_LEN)
    , anaLen_(ANAL_BLOCK_LEN)
    , magnLen_(HALF_ANAL_BLOCK)
    , windShift_(0)
    , outLen_(0)
    , aggrMode_(0)
    , window_(NULL)
    , updates_(0)
    , overdrive_(1.0f)
    , denoiseBound_(0.5f)
    , gainmap_(0)
    , fftFwdCfg_(NULL)
    , fftInvCfg_(NULL)
    , blockInd_(-1)
    , priorSpeechProb_(0.5f)
    , signalEnergy_(0.0f)
    , sumMagn_(0.0f)
    , whiteNoiseLevel_(0.0f)
    , pinkNoiseNumerator_(0.0f)
    , pinkNoiseExp_(0.0f)
{
    memset(dataBuf_, 0, sizeof(dataBuf_));
    memset(syntBuf_, 0, sizeof(syntBuf_));
    memset(outBuf_, 0, sizeof(outBuf_));
    memset(density_, 0, sizeof(density_));
    memset(lquantile_, 0, sizeof(lquantile_));
    memset(quantile_, 0, sizeof(quantile_));
    memset(counter_, 0, sizeof(counter_));
    memset(smooth_, 0, sizeof(smooth_));
    memset(noisePrev_, 0, sizeof(noisePrev_));
    memset(magnPrev_, 0, sizeof(magnPrev_));
    memset(logLrtTimeAvg_, 0, sizeof(logLrtTimeAvg_));
    memset(magnAvgPause_, 0, sizeof(magnAvgPause_));
    memset(initMagnEst_, 0, sizeof(initMagnEst_));
    memset(featureData_, 0, sizeof(featureData_));
    memset(priorModelPars_, 0, sizeof(priorModelPars_));
    memset(modelUpdatePars_, 0, sizeof(modelUpdatePars_));
    memset(histLrt_, 0, sizeof(histLrt_));
    memset(histSpecFlat_, 0, sizeof(histSpecFlat_));
    memset(histSpecDiff_, 0, sizeof(histSpecDiff_));
    memset(&featureExtractionParams_, 0, sizeof(featureExtractionParams_));

    Init();
}

NoiseSuppressor::~NoiseSuppressor() {
    if (fftFwdCfg_) {
        kiss_fftr_free(fftFwdCfg_);
        fftFwdCfg_ = NULL;
    }
    if (fftInvCfg_) {
        kiss_fftr_free(fftInvCfg_);
        fftInvCfg_ = NULL;
    }
}

/* ================================================================
 * Init
 * ================================================================ */

int NoiseSuppressor::Init() {
    int i;

    /* Fixed for 16kHz */
    blockLen_     = BLOCK_LEN;
    blockLen10ms_ = BLOCK_LEN;
    anaLen_       = ANAL_BLOCK_LEN;
    magnLen_      = HALF_ANAL_BLOCK;
    windShift_    = 0;
    outLen_       = 0;
    window_       = kBlocks160w256;

    /* Allocate and initialize kiss_fft (separate forward/inverse configs) */
    if (fftFwdCfg_) {
        kiss_fftr_free(fftFwdCfg_);
        fftFwdCfg_ = NULL;
    }
    if (fftInvCfg_) {
        kiss_fftr_free(fftInvCfg_);
        fftInvCfg_ = NULL;
    }
    fftFwdCfg_ = kiss_fftr_alloc(anaLen_, 0, NULL, NULL);  /* forward */
    fftInvCfg_ = kiss_fftr_alloc(anaLen_, 1, NULL, NULL);  /* inverse */
    if (!fftFwdCfg_ || !fftInvCfg_) {
        return -1;
    }

    memset(dataBuf_, 0, sizeof(float) * ANAL_BLOCK_LEN);
    memset(syntBuf_, 0, sizeof(float) * ANAL_BLOCK_LEN);

    /* Quantile noise estimation */
    memset(quantile_, 0, sizeof(float) * HALF_ANAL_BLOCK);
    for (i = 0; i < SIMULT * HALF_ANAL_BLOCK; i++) {
        lquantile_[i] = 8.0f;
        density_[i]   = 0.3f;
    }
    for (i = 0; i < SIMULT; i++) {
        counter_[i] = (int)floorf(
            (float)(END_STARTUP_LONG * (i + 1)) / (float)SIMULT);
    }
    updates_ = 0;

    /* Wiener filter */
    for (i = 0; i < HALF_ANAL_BLOCK; i++) {
        smooth_[i] = 1.0f;
    }
    aggrMode_ = 0;

    /* PROCESS_FLOW_2 state */
    priorSpeechProb_ = 0.5f;
    for (i = 0; i < HALF_ANAL_BLOCK; i++) {
        magnPrev_[i]      = 0.0f;
        noisePrev_[i]     = 0.0f;
        logLrtTimeAvg_[i] = LRT_FEATURE_THR;
        magnAvgPause_[i]  = 0.0f;
        initMagnEst_[i]   = 0.0f;
    }

    featureData_[0] = SF_FEATURE_THR;
    featureData_[1] = 0.0f;
    featureData_[2] = 0.0f;
    featureData_[3] = LRT_FEATURE_THR;
    featureData_[4] = SF_FEATURE_THR;
    featureData_[5] = 0.0f;
    featureData_[6] = 0.0f;

    for (i = 0; i < HIST_PAR_EST; i++) {
        histLrt_[i]      = 0;
        histSpecFlat_[i]  = 0;
        histSpecDiff_[i]  = 0;
    }

    blockInd_ = -1;
    priorModelPars_[0] = LRT_FEATURE_THR;
    priorModelPars_[1] = 0.5f;
    priorModelPars_[2] = 1.0f;
    priorModelPars_[3] = 0.5f;
    priorModelPars_[4] = 1.0f;
    priorModelPars_[5] = 0.0f;
    priorModelPars_[6] = 0.0f;

    modelUpdatePars_[0] = 2;
    modelUpdatePars_[1] = 500;
    modelUpdatePars_[2] = 0;
    modelUpdatePars_[3] = modelUpdatePars_[1];

    signalEnergy_      = 0.0f;
    sumMagn_           = 0.0f;
    whiteNoiseLevel_   = 0.0f;
    pinkNoiseNumerator_ = 0.0f;
    pinkNoiseExp_      = 0.0f;

    SetFeatureExtractionParams();
    SetPolicy(0);

    memset(outBuf_, 0, sizeof(float) * 3 * BLOCK_LEN);

    initFlag_ = 1;
    return 0;
}

/* ================================================================
 * SetPolicy
 * ================================================================ */

int NoiseSuppressor::SetPolicy(int mode) {
    if (mode < 0 || mode > 3) {
        return -1;
    }
    aggrMode_ = mode;
    if (mode == 0) {
        overdrive_   = 1.0f;
        denoiseBound_ = 0.5f;
        gainmap_     = 0;
    } else if (mode == 1) {
        overdrive_   = 1.0f;
        denoiseBound_ = 0.25f;
        gainmap_     = 1;
    } else if (mode == 2) {
        overdrive_   = 1.1f;
        denoiseBound_ = 0.125f;
        gainmap_     = 1;
    } else if (mode == 3) {
        overdrive_   = 1.25f;
        denoiseBound_ = 0.09f;
        gainmap_     = 1;
    }
    return 0;
}

/* ================================================================
 * GetPriorSpeechProb
 * ================================================================ */

float NoiseSuppressor::GetPriorSpeechProb() const {
    if (initFlag_ == 0) {
        return -1.0f;
    }
    return priorSpeechProb_;
}

/* ================================================================
 * SetFeatureExtractionParameters
 * ================================================================ */

void NoiseSuppressor::SetFeatureExtractionParams() {
    featureExtractionParams_.binSizeLrt      = 0.1f;
    featureExtractionParams_.binSizeSpecFlat  = 0.05f;
    featureExtractionParams_.binSizeSpecDiff  = 0.1f;
    featureExtractionParams_.rangeAvgHistLrt  = 1.0f;
    featureExtractionParams_.factor1ModelPars = 1.20f;
    featureExtractionParams_.factor2ModelPars = 0.9f;
    featureExtractionParams_.thresPosSpecFlat = 0.6f;
    featureExtractionParams_.limitPeakSpacingSpecFlat =
        2 * featureExtractionParams_.binSizeSpecFlat;
    featureExtractionParams_.limitPeakSpacingSpecDiff =
        2 * featureExtractionParams_.binSizeSpecDiff;
    featureExtractionParams_.limitPeakWeightsSpecFlat = 0.5f;
    featureExtractionParams_.limitPeakWeightsSpecDiff = 0.5f;
    featureExtractionParams_.thresFluctLrt = 0.05f;
    featureExtractionParams_.maxLrt       = 1.0f;
    featureExtractionParams_.minLrt       = 0.20f;
    featureExtractionParams_.maxSpecFlat  = 0.95f;
    featureExtractionParams_.minSpecFlat  = 0.10f;
    featureExtractionParams_.maxSpecDiff  = 1.0f;
    featureExtractionParams_.minSpecDiff  = 0.16f;
    featureExtractionParams_.thresWeightSpecFlat =
        (int)(0.3f * modelUpdatePars_[1]);
    featureExtractionParams_.thresWeightSpecDiff =
        (int)(0.3f * modelUpdatePars_[1]);
}

/* ================================================================
 * NoiseEstimation
 * ================================================================ */

void NoiseSuppressor::NoiseEstimation(float* magn, float* noise) {
    int i, s, offset;
    float lmagn[HALF_ANAL_BLOCK], delta;

    if (updates_ < END_STARTUP_LONG) {
        updates_++;
    }

    for (i = 0; i < magnLen_; i++) {
        lmagn[i] = logf(magn[i]);
    }

    for (s = 0; s < SIMULT; s++) {
        offset = s * magnLen_;

        for (i = 0; i < magnLen_; i++) {
            if (density_[offset + i] > 1.0f) {
                delta = FACTOR * 1.0f / density_[offset + i];
            } else {
                delta = FACTOR;
            }

            if (lmagn[i] > lquantile_[offset + i]) {
                lquantile_[offset + i] += QUANTILE * delta
                    / (float)(counter_[s] + 1);
            } else {
                lquantile_[offset + i] -= (1.0f - QUANTILE) * delta
                    / (float)(counter_[s] + 1);
            }

            if (fabsf(lmagn[i] - lquantile_[offset + i]) < WIDTH) {
                density_[offset + i] =
                    ((float)counter_[s] * density_[offset + i]
                     + 1.0f / (2.0f * WIDTH))
                    / (float)(counter_[s] + 1);
            }
        }

        if (counter_[s] >= END_STARTUP_LONG) {
            counter_[s] = 0;
            if (updates_ >= END_STARTUP_LONG) {
                for (i = 0; i < magnLen_; i++) {
                    quantile_[i] = expf(lquantile_[offset + i]);
                }
            }
        }
        counter_[s]++;
    }

    if (updates_ < END_STARTUP_LONG) {
        for (i = 0; i < magnLen_; i++) {
            quantile_[i] = expf(lquantile_[offset + i]);
        }
    }

    for (i = 0; i < magnLen_; i++) {
        noise[i] = quantile_[i];
    }
}

/* ================================================================
 * ComputeSpectralFlatness
 * ================================================================ */

void NoiseSuppressor::ComputeSpectralFlatness(float* magnIn) {
    int i;
    const int shiftLP = 1;
    float avgSpectralFlatnessNum, avgSpectralFlatnessDen, spectralTmp;

    avgSpectralFlatnessNum = 0.0f;
    avgSpectralFlatnessDen = sumMagn_;
    for (i = 0; i < shiftLP; i++) {
        avgSpectralFlatnessDen -= magnIn[i];
    }
    for (i = shiftLP; i < magnLen_; i++) {
        if (magnIn[i] > 0.0f) {
            avgSpectralFlatnessNum += logf(magnIn[i]);
        } else {
            featureData_[0] -= SPECT_FL_TAVG * featureData_[0];
            return;
        }
    }
    avgSpectralFlatnessDen = avgSpectralFlatnessDen / magnLen_;
    avgSpectralFlatnessNum = avgSpectralFlatnessNum / magnLen_;

    spectralTmp = expf(avgSpectralFlatnessNum) / avgSpectralFlatnessDen;
    featureData_[0] += SPECT_FL_TAVG * (spectralTmp - featureData_[0]);
}

/* ================================================================
 * ComputeSpectralDifference
 * ================================================================ */

void NoiseSuppressor::ComputeSpectralDifference(float* magnIn) {
    int i;
    float avgPause, avgMagn, covMagnPause, varPause, varMagn, avgDiffNormMagn;

    avgPause = 0.0f;
    avgMagn = sumMagn_;
    for (i = 0; i < magnLen_; i++) {
        avgPause += magnAvgPause_[i];
    }
    avgPause = avgPause / (float)magnLen_;
    avgMagn  = avgMagn  / (float)magnLen_;

    covMagnPause = 0.0f;
    varPause = 0.0f;
    varMagn  = 0.0f;
    for (i = 0; i < magnLen_; i++) {
        covMagnPause += (magnIn[i] - avgMagn) * (magnAvgPause_[i] - avgPause);
        varPause     += (magnAvgPause_[i] - avgPause) * (magnAvgPause_[i] - avgPause);
        varMagn      += (magnIn[i] - avgMagn) * (magnIn[i] - avgMagn);
    }
    covMagnPause = covMagnPause / (float)magnLen_;
    varPause     = varPause / (float)magnLen_;
    varMagn      = varMagn / (float)magnLen_;

    featureData_[6] += signalEnergy_;

    avgDiffNormMagn = varMagn - (covMagnPause * covMagnPause) / (varPause + 0.0001f);
    avgDiffNormMagn = avgDiffNormMagn / (featureData_[5] + 0.0001f);
    featureData_[4] += SPECT_DIFF_TAVG * (avgDiffNormMagn - featureData_[4]);
}

/* ================================================================
 * FeatureParameterExtraction
 * ================================================================ */

void NoiseSuppressor::FeatureParameterExtraction(int flag) {
    int i, useFeatureSpecFlat, useFeatureSpecDiff, numHistLrt;
    int maxPeak1, maxPeak2;
    int weightPeak1SpecFlat, weightPeak2SpecFlat;
    int weightPeak1SpecDiff, weightPeak2SpecDiff;
    float binMid, featureSum;
    float posPeak1SpecFlat, posPeak2SpecFlat;
    float posPeak1SpecDiff, posPeak2SpecDiff;
    float fluctLrt, avgHistLrt, avgSquareHistLrt, avgHistLrtCompl;

    if (flag == 0) {
        /* LRT */
        if ((featureData_[3] < HIST_PAR_EST * featureExtractionParams_.binSizeLrt)
            && (featureData_[3] >= 0.0f)) {
            i = (int)(featureData_[3] / featureExtractionParams_.binSizeLrt);
            histLrt_[i]++;
        }
        /* Spectral flatness */
        if ((featureData_[0] < HIST_PAR_EST * featureExtractionParams_.binSizeSpecFlat)
            && (featureData_[0] >= 0.0f)) {
            i = (int)(featureData_[0] / featureExtractionParams_.binSizeSpecFlat);
            histSpecFlat_[i]++;
        }
        /* Spectral difference */
        if ((featureData_[4] < HIST_PAR_EST * featureExtractionParams_.binSizeSpecDiff)
            && (featureData_[4] >= 0.0f)) {
            i = (int)(featureData_[4] / featureExtractionParams_.binSizeSpecDiff);
            histSpecDiff_[i]++;
        }
    }

    if (flag == 1) {
        /* LRT feature: compute average over rangeAvgHistLrt */
        avgHistLrt = 0.0f;
        avgHistLrtCompl = 0.0f;
        avgSquareHistLrt = 0.0f;
        numHistLrt = 0;
        for (i = 0; i < HIST_PAR_EST; i++) {
            binMid = ((float)i + 0.5f) * featureExtractionParams_.binSizeLrt;
            if (binMid <= featureExtractionParams_.rangeAvgHistLrt) {
                avgHistLrt += histLrt_[i] * binMid;
                numHistLrt += histLrt_[i];
            }
            avgSquareHistLrt += histLrt_[i] * binMid * binMid;
            avgHistLrtCompl  += histLrt_[i] * binMid;
        }
        if (numHistLrt > 0) {
            avgHistLrt = avgHistLrt / (float)numHistLrt;
        }
        avgHistLrtCompl  = avgHistLrtCompl  / (float)modelUpdatePars_[1];
        avgSquareHistLrt = avgSquareHistLrt / (float)modelUpdatePars_[1];
        fluctLrt = avgSquareHistLrt - avgHistLrt * avgHistLrtCompl;

        if (fluctLrt < featureExtractionParams_.thresFluctLrt) {
            priorModelPars_[0] = featureExtractionParams_.maxLrt;
        } else {
            priorModelPars_[0] = featureExtractionParams_.factor1ModelPars * avgHistLrt;
            if (priorModelPars_[0] < featureExtractionParams_.minLrt)
                priorModelPars_[0] = featureExtractionParams_.minLrt;
            if (priorModelPars_[0] > featureExtractionParams_.maxLrt)
                priorModelPars_[0] = featureExtractionParams_.maxLrt;
        }

        /* Peaks for spectral flatness */
        maxPeak1 = 0; maxPeak2 = 0;
        posPeak1SpecFlat = 0.0f; posPeak2SpecFlat = 0.0f;
        weightPeak1SpecFlat = 0; weightPeak2SpecFlat = 0;
        for (i = 0; i < HIST_PAR_EST; i++) {
            binMid = ((float)i + 0.5f) * featureExtractionParams_.binSizeSpecFlat;
            if (histSpecFlat_[i] > maxPeak1) {
                maxPeak2 = maxPeak1;
                weightPeak2SpecFlat = weightPeak1SpecFlat;
                posPeak2SpecFlat = posPeak1SpecFlat;
                maxPeak1 = histSpecFlat_[i];
                weightPeak1SpecFlat = histSpecFlat_[i];
                posPeak1SpecFlat = binMid;
            } else if (histSpecFlat_[i] > maxPeak2) {
                maxPeak2 = histSpecFlat_[i];
                weightPeak2SpecFlat = histSpecFlat_[i];
                posPeak2SpecFlat = binMid;
            }
        }

        /* Peaks for spectral difference */
        maxPeak1 = 0; maxPeak2 = 0;
        posPeak1SpecDiff = 0.0f; posPeak2SpecDiff = 0.0f;
        weightPeak1SpecDiff = 0; weightPeak2SpecDiff = 0;
        for (i = 0; i < HIST_PAR_EST; i++) {
            binMid = ((float)i + 0.5f) * featureExtractionParams_.binSizeSpecDiff;
            if (histSpecDiff_[i] > maxPeak1) {
                maxPeak2 = maxPeak1;
                weightPeak2SpecDiff = weightPeak1SpecDiff;
                posPeak2SpecDiff = posPeak1SpecDiff;
                maxPeak1 = histSpecDiff_[i];
                weightPeak1SpecDiff = histSpecDiff_[i];
                posPeak1SpecDiff = binMid;
            } else if (histSpecDiff_[i] > maxPeak2) {
                maxPeak2 = histSpecDiff_[i];
                weightPeak2SpecDiff = histSpecDiff_[i];
                posPeak2SpecDiff = binMid;
            }
        }

        /* Spectral flatness feature */
        useFeatureSpecFlat = 1;
        if ((fabsf(posPeak2SpecFlat - posPeak1SpecFlat)
             < featureExtractionParams_.limitPeakSpacingSpecFlat)
            && (weightPeak2SpecFlat
                > featureExtractionParams_.limitPeakWeightsSpecFlat * weightPeak1SpecFlat)) {
            weightPeak1SpecFlat += weightPeak2SpecFlat;
            posPeak1SpecFlat = 0.5f * (posPeak1SpecFlat + posPeak2SpecFlat);
        }
        if (weightPeak1SpecFlat < featureExtractionParams_.thresWeightSpecFlat
            || posPeak1SpecFlat < featureExtractionParams_.thresPosSpecFlat) {
            useFeatureSpecFlat = 0;
        }
        if (useFeatureSpecFlat == 1) {
            priorModelPars_[1] = featureExtractionParams_.factor2ModelPars * posPeak1SpecFlat;
            if (priorModelPars_[1] < featureExtractionParams_.minSpecFlat)
                priorModelPars_[1] = featureExtractionParams_.minSpecFlat;
            if (priorModelPars_[1] > featureExtractionParams_.maxSpecFlat)
                priorModelPars_[1] = featureExtractionParams_.maxSpecFlat;
        }

        /* Spectral difference feature */
        useFeatureSpecDiff = 1;
        if ((fabsf(posPeak2SpecDiff - posPeak1SpecDiff)
             < featureExtractionParams_.limitPeakSpacingSpecDiff)
            && (weightPeak2SpecDiff
                > featureExtractionParams_.limitPeakWeightsSpecDiff * weightPeak1SpecDiff)) {
            weightPeak1SpecDiff += weightPeak2SpecDiff;
            posPeak1SpecDiff = 0.5f * (posPeak1SpecDiff + posPeak2SpecDiff);
        }
        priorModelPars_[3] = featureExtractionParams_.factor1ModelPars * posPeak1SpecDiff;
        if (weightPeak1SpecDiff < featureExtractionParams_.thresWeightSpecDiff) {
            useFeatureSpecDiff = 0;
        }
        if (priorModelPars_[3] < featureExtractionParams_.minSpecDiff)
            priorModelPars_[3] = featureExtractionParams_.minSpecDiff;
        if (priorModelPars_[3] > featureExtractionParams_.maxSpecDiff)
            priorModelPars_[3] = featureExtractionParams_.maxSpecDiff;

        if (fluctLrt < featureExtractionParams_.thresFluctLrt) {
            useFeatureSpecDiff = 0;
        }

        featureSum = (float)(1 + useFeatureSpecFlat + useFeatureSpecDiff);
        priorModelPars_[4] = 1.0f / featureSum;
        priorModelPars_[5] = (float)useFeatureSpecFlat / featureSum;
        priorModelPars_[6] = (float)useFeatureSpecDiff / featureSum;

        if (modelUpdatePars_[0] >= 1) {
            for (i = 0; i < HIST_PAR_EST; i++) {
                histLrt_[i]      = 0;
                histSpecFlat_[i]  = 0;
                histSpecDiff_[i]  = 0;
            }
        }
    }
}

/* ================================================================
 * SpeechNoiseProb
 * ================================================================ */

void NoiseSuppressor::SpeechNoiseProb(float* probSpeechFinal,
                                      float* snrLocPrior,
                                      float* snrLocPost) {
    int i, sgnMap;
    float invLrt, gainPrior, indPrior;
    float logLrtTimeAvgKsum, besselTmp;
    float indicator0, indicator1, indicator2;
    float tmpFloat1, tmpFloat2;
    float weightIndPrior0, weightIndPrior1, weightIndPrior2;
    float threshPrior0, threshPrior1, threshPrior2;
    float widthPrior, widthPrior0, widthPrior1, widthPrior2;

    widthPrior0 = WIDTH_PR_MAP;
    widthPrior1 = 2.0f * WIDTH_PR_MAP;
    widthPrior2 = 2.0f * WIDTH_PR_MAP;

    threshPrior0 = priorModelPars_[0];
    threshPrior1 = priorModelPars_[1];
    threshPrior2 = priorModelPars_[3];

    sgnMap = (int)priorModelPars_[2];

    weightIndPrior0 = priorModelPars_[4];
    weightIndPrior1 = priorModelPars_[5];
    weightIndPrior2 = priorModelPars_[6];

    /* Compute feature based on average LR factor */
    logLrtTimeAvgKsum = 0.0f;
    for (i = 0; i < magnLen_; i++) {
        tmpFloat1 = 1.0f + 2.0f * snrLocPrior[i];
        tmpFloat2 = 2.0f * snrLocPrior[i] / (tmpFloat1 + 0.0001f);
        besselTmp = (snrLocPost[i] + 1.0f) * tmpFloat2;
        logLrtTimeAvg_[i] += LRT_TAVG * (besselTmp - logf(tmpFloat1)
                                          - logLrtTimeAvg_[i]);
        logLrtTimeAvgKsum += logLrtTimeAvg_[i];
    }
    logLrtTimeAvgKsum = logLrtTimeAvgKsum / (float)magnLen_;
    featureData_[3] = logLrtTimeAvgKsum;

    /* Indicator function: average LRT feature */
    widthPrior = widthPrior0;
    if (logLrtTimeAvgKsum < threshPrior0) {
        widthPrior = widthPrior1;
    }
    indicator0 = 0.5f * (tanhf(widthPrior * (logLrtTimeAvgKsum - threshPrior0)) + 1.0f);

    /* Spectral flatness feature */
    tmpFloat1 = featureData_[0];
    widthPrior = widthPrior0;
    if (sgnMap == 1 && (tmpFloat1 > threshPrior1)) {
        widthPrior = widthPrior1;
    }
    if (sgnMap == -1 && (tmpFloat1 < threshPrior1)) {
        widthPrior = widthPrior1;
    }
    indicator1 = 0.5f * (tanhf((float)sgnMap * widthPrior * (threshPrior1 - tmpFloat1)) + 1.0f);

    /* Spectral difference feature */
    tmpFloat1 = featureData_[4];
    widthPrior = widthPrior0;
    if (tmpFloat1 < threshPrior2) {
        widthPrior = widthPrior2;
    }
    indicator2 = 0.5f * (tanhf(widthPrior * (tmpFloat1 - threshPrior2)) + 1.0f);

    /* Combine indicators with weights */
    indPrior = weightIndPrior0 * indicator0 + weightIndPrior1 * indicator1
               + weightIndPrior2 * indicator2;

    /* Update prior probability */
    priorSpeechProb_ += PRIOR_UPDATE * (indPrior - priorSpeechProb_);
    if (priorSpeechProb_ > 1.0f) priorSpeechProb_ = 1.0f;
    if (priorSpeechProb_ < 0.01f) priorSpeechProb_ = 0.01f;

    /* Final speech probability */
    gainPrior = (1.0f - priorSpeechProb_) / (priorSpeechProb_ + 0.0001f);
    for (i = 0; i < magnLen_; i++) {
        invLrt = expf(-logLrtTimeAvg_[i]);
        invLrt = gainPrior * invLrt;
        probSpeechFinal[i] = 1.0f / (1.0f + invLrt);
    }
}

/* ================================================================
 * Process (main entry point)
 * ================================================================

 * This is the core processing function ported from WebRtcNs_ProcessCore.
 *
 * FFT format conversion:
 *   WebRtc_rdft packed format: data[0]=DC, data[1]=Nyquist,
 *     data[2i]=real[i], data[2i+1]=imag[i]
 *   kiss_fftr format: kiss_fft_cpx[nfft/2+1] with .r and .i
 */

int NoiseSuppressor::Process(const short* inFrame, short* outFrame) {
    int i;
    const int kStartBand = 5;
    int updateParsFlag;

    float energy1, energy2, gain, factor, factor1, factor2;
    float signalEnergy, sumMagn;
    float snrPrior, currentEstimateStsa;
    float tmpFloat1, tmpFloat2, tmpFloat3, probSpeech, probNonSpeech;
    float gammaNoiseTmp, gammaNoiseOld;
    float noiseUpdateTmp, fTmp, dTmp;
    float fin[BLOCK_LEN], fout[BLOCK_LEN];
    float winData[ANAL_BLOCK_LEN];
    float magn[HALF_ANAL_BLOCK], noise[HALF_ANAL_BLOCK];
    float theFilter[HALF_ANAL_BLOCK], theFilterTmp[HALF_ANAL_BLOCK];
    float snrLocPost[HALF_ANAL_BLOCK], snrLocPrior[HALF_ANAL_BLOCK];
    float probSpeechFinal[HALF_ANAL_BLOCK];
    float previousEstimateStsa[HALF_ANAL_BLOCK];
    float realPart[ANAL_BLOCK_LEN], imagPart[HALF_ANAL_BLOCK];
    /* kiss_fft frequency-domain buffers */
    kiss_fft_cpx freqOut[HALF_ANAL_BLOCK];
    kiss_fft_cpx freqIn[HALF_ANAL_BLOCK];
    /* Variables during startup */
    float sum_log_i = 0.0f;
    float sum_log_i_square = 0.0f;
    float sum_log_magn = 0.0f;
    float sum_log_i_log_magn = 0.0f;
    float parametric_noise = 0.0f;
    float parametric_exp = 0.0f;
    float parametric_num = 0.0f;

    memset(probSpeechFinal, 0, sizeof(probSpeechFinal));

    /* Check initialization */
    if (initFlag_ != 1) {
        return -1;
    }

    updateParsFlag = modelUpdatePars_[0];

    /* Convert input to float and shift into analysis buffer */
    for (i = 0; i < blockLen10ms_; i++) {
        fin[i] = (float)inFrame[i];
    }
    memcpy(dataBuf_, dataBuf_ + blockLen10ms_,
           sizeof(float) * (anaLen_ - blockLen10ms_));
    memcpy(dataBuf_ + anaLen_ - blockLen10ms_, fin,
           sizeof(float) * blockLen10ms_);

    /* Check if we need to process a new block */
    if (outLen_ == 0) {
        /* Windowing */
        energy1 = 0.0f;
        for (i = 0; i < anaLen_; i++) {
            winData[i] = window_[i] * dataBuf_[i];
            energy1 += winData[i] * winData[i];
        }

        if (energy1 == 0.0f) {
            /* Zero-input: synthesize from buffer without updating stats */
            for (i = windShift_; i < blockLen_ + windShift_; i++) {
                fout[i - windShift_] = syntBuf_[i];
            }
            memcpy(syntBuf_, syntBuf_ + blockLen_,
                   sizeof(float) * (anaLen_ - blockLen_));
            memset(syntBuf_ + anaLen_ - blockLen_, 0,
                   sizeof(float) * blockLen_);

            outLen_ = blockLen_ - blockLen10ms_;
            if (blockLen_ > blockLen10ms_) {
                for (i = 0; i < outLen_; i++) {
                    outBuf_[i] = fout[i + blockLen10ms_];
                }
            }
            for (i = 0; i < blockLen10ms_; i++) {
                dTmp = fout[i];
                if (dTmp < SPL_WORD16_MIN) dTmp = (float)SPL_WORD16_MIN;
                else if (dTmp > SPL_WORD16_MAX) dTmp = (float)SPL_WORD16_MAX;
                outFrame[i] = (short)dTmp;
            }
            return 0;
        }

        blockInd_++;

        /* === Forward FFT using kiss_fftr === */
        kiss_fftr(fftFwdCfg_, winData, freqOut);

        /* Convert kiss_fft_cpx to the packed real/imag format used by the algorithm:
         *   freqOut[0].r = DC, freqOut[magnLen-1].r = Nyquist
         *   freqOut[i].r = real[i], freqOut[i].i = imag[i] for i=1..magnLen-2
         */
        imagPart[0] = 0.0f;
        realPart[0] = freqOut[0].r;
        magn[0] = fabsf(realPart[0]) + 1.0f;
        imagPart[magnLen_ - 1] = 0.0f;
        realPart[magnLen_ - 1] = freqOut[magnLen_ - 1].r;
        magn[magnLen_ - 1] = fabsf(realPart[magnLen_ - 1]) + 1.0f;
        signalEnergy = realPart[0] * realPart[0]
                     + realPart[magnLen_ - 1] * realPart[magnLen_ - 1];
        sumMagn = magn[0] + magn[magnLen_ - 1];

        if (blockInd_ < END_STARTUP_SHORT) {
            initMagnEst_[0] += magn[0];
            initMagnEst_[magnLen_ - 1] += magn[magnLen_ - 1];
            tmpFloat2 = logf((float)(magnLen_ - 1));
            sum_log_i = tmpFloat2;
            sum_log_i_square = tmpFloat2 * tmpFloat2;
            tmpFloat1 = logf(magn[magnLen_ - 1]);
            sum_log_magn = tmpFloat1;
            sum_log_i_log_magn = tmpFloat2 * tmpFloat1;
        }

        for (i = 1; i < magnLen_ - 1; i++) {
            realPart[i] = freqOut[i].r;
            imagPart[i] = freqOut[i].i;
            fTmp = realPart[i] * realPart[i] + imagPart[i] * imagPart[i];
            signalEnergy += fTmp;
            magn[i] = sqrtf(fTmp) + 1.0f;
            sumMagn += magn[i];
            if (blockInd_ < END_STARTUP_SHORT) {
                initMagnEst_[i] += magn[i];
                if (i >= kStartBand) {
                    tmpFloat2 = logf((float)i);
                    sum_log_i += tmpFloat2;
                    sum_log_i_square += tmpFloat2 * tmpFloat2;
                    tmpFloat1 = logf(magn[i]);
                    sum_log_magn += tmpFloat1;
                    sum_log_i_log_magn += tmpFloat2 * tmpFloat1;
                }
            }
        }
        signalEnergy = signalEnergy / (float)magnLen_;
        signalEnergy_ = signalEnergy;
        sumMagn_ = sumMagn;

        /* Spectral flatness */
        ComputeSpectralFlatness(magn);
        /* Quantile noise estimation */
        NoiseEstimation(magn, noise);

        /* Parametric noise model during startup */
        if (blockInd_ < END_STARTUP_SHORT) {
            whiteNoiseLevel_ += sumMagn / (float)magnLen_ * overdrive_;
            tmpFloat1 = sum_log_i_square * (float)(magnLen_ - kStartBand);
            tmpFloat1 -= (sum_log_i * sum_log_i);
            tmpFloat2 = sum_log_i_square * sum_log_magn - sum_log_i * sum_log_i_log_magn;
            tmpFloat3 = tmpFloat2 / tmpFloat1;
            if (tmpFloat3 < 0.0f) tmpFloat3 = 0.0f;
            pinkNoiseNumerator_ += tmpFloat3;
            tmpFloat2 = sum_log_i * sum_log_magn;
            tmpFloat2 -= (float)(magnLen_ - kStartBand) * sum_log_i_log_magn;
            tmpFloat3 = tmpFloat2 / tmpFloat1;
            if (tmpFloat3 < 0.0f) tmpFloat3 = 0.0f;
            if (tmpFloat3 > 1.0f) tmpFloat3 = 1.0f;
            pinkNoiseExp_ += tmpFloat3;

            if (pinkNoiseExp_ == 0.0f) {
                parametric_noise = whiteNoiseLevel_;
            } else {
                parametric_num = expf(pinkNoiseNumerator_ / (float)(blockInd_ + 1));
                parametric_num *= (float)(blockInd_ + 1);
                parametric_exp = pinkNoiseExp_ / (float)(blockInd_ + 1);
                parametric_noise = parametric_num / powf((float)kStartBand, parametric_exp);
            }
            for (i = 0; i < magnLen_; i++) {
                if ((pinkNoiseExp_ > 0.0f) && (i >= kStartBand)) {
                    parametric_noise = parametric_num / powf((float)i, parametric_exp);
                }
                theFilterTmp[i] = (initMagnEst_[i] - overdrive_ * parametric_noise);
                theFilterTmp[i] /= (initMagnEst_[i] + 0.0001f);
                noise[i] *= (float)blockInd_;
                tmpFloat2 = parametric_noise * (float)(END_STARTUP_SHORT - blockInd_);
                noise[i] += tmpFloat2 / (float)(blockInd_ + 1);
                noise[i] /= (float)END_STARTUP_SHORT;
            }
        }

        /* Average signal energy during startup */
        if (blockInd_ < END_STARTUP_LONG) {
            featureData_[5] *= blockInd_;
            featureData_[5] += signalEnergy;
            featureData_[5] /= (float)(blockInd_ + 1);
        }

        /* === STEP 1: DD estimate of prior and post SNR === */
        for (i = 0; i < magnLen_; i++) {
            snrLocPost[i] = 0.0f;
            if (magn[i] > noise[i]) {
                snrLocPost[i] = magn[i] / (noise[i] + 0.0001f) - 1.0f;
            }
            previousEstimateStsa[i] = magnPrev_[i] / (noisePrev_[i] + 0.0001f)
                                      * smooth_[i];
            snrLocPrior[i] = DD_PR_SNR * previousEstimateStsa[i]
                             + (1.0f - DD_PR_SNR) * snrLocPost[i];
        }

        /* === STEP 2: Speech/noise likelihood (PROCESS_FLOW_2) === */
        ComputeSpectralDifference(magn);

        if (updateParsFlag >= 1) {
            modelUpdatePars_[3]--;
            if (modelUpdatePars_[3] > 0) {
                FeatureParameterExtraction(0);
            }
            if (modelUpdatePars_[3] == 0) {
                FeatureParameterExtraction(1);
                modelUpdatePars_[3] = modelUpdatePars_[1];
                if (updateParsFlag == 1) {
                    modelUpdatePars_[0] = 0;
                } else {
                    featureData_[6] = featureData_[6] / (float)modelUpdatePars_[1];
                    featureData_[5] = 0.5f * (featureData_[6] + featureData_[5]);
                    featureData_[6] = 0.0f;
                }
            }
        }

        SpeechNoiseProb(probSpeechFinal, snrLocPrior, snrLocPost);

        /* Noise update */
        gammaNoiseTmp = NOISE_UPDATE;
        for (i = 0; i < magnLen_; i++) {
            probSpeech = probSpeechFinal[i];
            probNonSpeech = 1.0f - probSpeech;
            noiseUpdateTmp = gammaNoiseTmp * noisePrev_[i]
                             + (1.0f - gammaNoiseTmp)
                             * (probNonSpeech * magn[i] + probSpeech * noisePrev_[i]);
            gammaNoiseOld = gammaNoiseTmp;
            gammaNoiseTmp = NOISE_UPDATE;
            if (probSpeech > PROB_RANGE) {
                gammaNoiseTmp = SPEECH_UPDATE;
            }
            if (probSpeech < PROB_RANGE) {
                magnAvgPause_[i] += GAMMA_PAUSE * (magn[i] - magnAvgPause_[i]);
            }
            if (gammaNoiseTmp == gammaNoiseOld) {
                noise[i] = noiseUpdateTmp;
            } else {
                noise[i] = gammaNoiseTmp * noisePrev_[i]
                           + (1.0f - gammaNoiseTmp)
                           * (probNonSpeech * magn[i] + probSpeech * noisePrev_[i]);
                if (noiseUpdateTmp < noise[i]) {
                    noise[i] = noiseUpdateTmp;
                }
            }
        }

        /* === STEP 3: DD update of prior SNR with new noise estimate === */
        for (i = 0; i < magnLen_; i++) {
            currentEstimateStsa = 0.0f;
            if (magn[i] > noise[i]) {
                currentEstimateStsa = magn[i] / (noise[i] + 0.0001f) - 1.0f;
            }
            snrPrior = DD_PR_SNR * previousEstimateStsa[i]
                       + (1.0f - DD_PR_SNR) * currentEstimateStsa;
            tmpFloat1 = overdrive_ + snrPrior;
            tmpFloat2 = snrPrior / tmpFloat1;
            theFilter[i] = tmpFloat2;
        }

        /* Apply flooring and startup blending */
        for (i = 0; i < magnLen_; i++) {
            if (theFilter[i] < denoiseBound_) theFilter[i] = denoiseBound_;
            if (theFilter[i] > 1.0f) theFilter[i] = 1.0f;
            if (blockInd_ < END_STARTUP_SHORT) {
                if (theFilterTmp[i] < denoiseBound_) theFilterTmp[i] = denoiseBound_;
                if (theFilterTmp[i] > 1.0f) theFilterTmp[i] = 1.0f;
                theFilter[i] *= (float)blockInd_;
                theFilterTmp[i] *= (float)(END_STARTUP_SHORT - blockInd_);
                theFilter[i] += theFilterTmp[i];
                theFilter[i] /= (float)END_STARTUP_SHORT;
            }
            smooth_[i] = theFilter[i];
            realPart[i] *= smooth_[i];
            imagPart[i] *= smooth_[i];
        }

        /* Keep track for next frame */
        for (i = 0; i < magnLen_; i++) {
            noisePrev_[i] = noise[i];
            magnPrev_[i] = magn[i];
        }

        /* === Inverse FFT using kiss_fftri === */
        /* Convert real/imag back to kiss_fft_cpx format */
        freqIn[0].r = realPart[0];
        freqIn[0].i = 0.0f;
        freqIn[magnLen_ - 1].r = realPart[magnLen_ - 1];
        freqIn[magnLen_ - 1].i = 0.0f;
        for (i = 1; i < magnLen_ - 1; i++) {
            freqIn[i].r = realPart[i];
            freqIn[i].i = imagPart[i];
        }
        kiss_fftri(fftInvCfg_, freqIn, winData);

        /* kiss_fftri outputs unscaled; multiply by 2/nfft to match WebRtc_rdft scaling */
        for (i = 0; i < anaLen_; i++) {
            realPart[i] = 2.0f * winData[i] / anaLen_;
        }

        /* Gain mapping */
        factor = 1.0f;
        if (gainmap_ == 1 && blockInd_ > END_STARTUP_LONG) {
            factor1 = 1.0f;
            factor2 = 1.0f;
            energy2 = 0.0f;
            for (i = 0; i < anaLen_; i++) {
                energy2 += realPart[i] * realPart[i];
            }
            gain = sqrtf(energy2 / (energy1 + 1.0f));

            if (gain > B_LIM) {
                factor1 = 1.0f + 1.3f * (gain - B_LIM);
                if (gain * factor1 > 1.0f) {
                    factor1 = 1.0f / gain;
                }
            }
            if (gain < B_LIM) {
                if (gain <= denoiseBound_) {
                    gain = denoiseBound_;
                }
                factor2 = 1.0f - 0.3f * (B_LIM - gain);
            }
            factor = priorSpeechProb_ * factor1
                     + (1.0f - priorSpeechProb_) * factor2;
        }

        /* Synthesis: overlap-add */
        for (i = 0; i < anaLen_; i++) {
            syntBuf_[i] += factor * window_[i] * realPart[i];
        }
        for (i = windShift_; i < blockLen_ + windShift_; i++) {
            fout[i - windShift_] = syntBuf_[i];
        }
        memcpy(syntBuf_, syntBuf_ + blockLen_,
               sizeof(float) * (anaLen_ - blockLen_));
        memset(syntBuf_ + anaLen_ - blockLen_, 0,
               sizeof(float) * blockLen_);

        outLen_ = blockLen_ - blockLen10ms_;
        if (blockLen_ > blockLen10ms_) {
            for (i = 0; i < outLen_; i++) {
                outBuf_[i] = fout[i + blockLen10ms_];
            }
        }
    } else {
        /* Read from output buffer */
        for (i = 0; i < blockLen10ms_; i++) {
            fout[i] = outBuf_[i];
        }
        memcpy(outBuf_, outBuf_ + blockLen10ms_,
               sizeof(float) * (outLen_ - blockLen10ms_));
        memset(outBuf_ + outLen_ - blockLen10ms_, 0,
               sizeof(float) * blockLen10ms_);
        outLen_ -= blockLen10ms_;
    }

    /* Convert to short */
    for (i = 0; i < blockLen10ms_; i++) {
        dTmp = fout[i] * 100;
        if (dTmp < SPL_WORD16_MIN) dTmp = (float)SPL_WORD16_MIN;
        else if (dTmp > SPL_WORD16_MAX) dTmp = (float)SPL_WORD16_MAX;
        outFrame[i] = (short)dTmp;
    }

    return 0;
}

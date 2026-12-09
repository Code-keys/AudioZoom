/*
 *  Simplified Noise Suppression class.
 *  Float-only, 16kHz, PROCESS_FLOW_2, uses kiss_fft for FFT.
 *  Ported from WebRTC NS module.
 *
 *  Usage:
 *    NoiseSuppressor ns;
 *    ns.Init();
 *    ns.SetPolicy(2);  // 0=Mild, 1=Medium, 2=Aggressive
 *    short in[160], out[160];
 *    // ... fill in[] with 10ms of 16kHz audio ...
 *    ns.Process(in, out);
 */

#ifndef NS_H_
#define NS_H_

#include "webrtc_ns_def.h"
#include "kiss_fft.h"     /* for kiss_fft_scalar, kiss_fft_cpx */
#include "kiss_fftr.h"    /* for kiss_fftr_cfg */

struct NSParaExtract {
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
};

class NoiseSuppressor {
public:
    NoiseSuppressor();
    ~NoiseSuppressor();

    /* Initialize for 16kHz. Returns 0 on success, -1 on error. */
    int Init();

    /* Set noise suppression aggressiveness.
     *   0: Mild (6 dB)
     *   1: Medium (10 dB)
     *   2: Aggressive (15 dB)
     * Returns 0 on success, -1 on error.
     */
    int SetPolicy(int mode);

    /* Process one 10ms frame (160 samples at 16kHz).
     * inFrame:  input samples (160 shorts)
     * outFrame: output samples (160 shorts)
     * Returns 0 on success, -1 on error.
     */
    int Process(const short* inFrame, short* outFrame);

    /* Returns the prior speech probability of the current frame [0.0, 1.0].
     * Returns -1 if not initialized.
     */
    float GetPriorSpeechProb() const;

private:
    /* Initialization state: 0=uninitialized, 1=ready */
    int initFlag_;

    /* Frame/block parameters (fixed for 16kHz) */
    int blockLen_;       /* 160 */
    int blockLen10ms_;   /* 160 */
    int anaLen_;         /* 256 */
    int magnLen_;        /* 129 */
    int windShift_;      /* 0 */
    int outLen_;         /* 0 */
    int aggrMode_;       /* 0-3 */

    /* Window function pointer */
    const float* window_;

    /* Analysis and synthesis buffers */
    float dataBuf_[ANAL_BLOCK_LEN];
    float syntBuf_[ANAL_BLOCK_LEN];
    float outBuf_[3 * BLOCK_LEN];

    /* Quantile noise estimation */
    float density_[SIMULT * HALF_ANAL_BLOCK];
    float lquantile_[SIMULT * HALF_ANAL_BLOCK];
    float quantile_[HALF_ANAL_BLOCK];
    int   counter_[SIMULT];
    int   updates_;

    /* Wiener filter */
    float smooth_[HALF_ANAL_BLOCK];
    float overdrive_;
    float denoiseBound_;
    int   gainmap_;

    /* kiss_fft states (separate forward/inverse configs required) */
    kiss_fftr_cfg fftFwdCfg_;
    kiss_fftr_cfg fftInvCfg_;

    /* PROCESS_FLOW_2 state */
    int   blockInd_;                            /* frame counter */
    int   modelUpdatePars_[4];
    float priorModelPars_[7];
    float noisePrev_[HALF_ANAL_BLOCK];
    float magnPrev_[HALF_ANAL_BLOCK];
    float logLrtTimeAvg_[HALF_ANAL_BLOCK];
    float priorSpeechProb_;
    float featureData_[7];
    float magnAvgPause_[HALF_ANAL_BLOCK];
    float signalEnergy_;
    float sumMagn_;
    float whiteNoiseLevel_;
    float initMagnEst_[HALF_ANAL_BLOCK];
    float pinkNoiseNumerator_;
    float pinkNoiseExp_;

    /* Feature extraction parameters */
    NSParaExtract featureExtractionParams_;

    /* Histograms for parameter estimation */
    int histLrt_[HIST_PAR_EST];
    int histSpecFlat_[HIST_PAR_EST];
    int histSpecDiff_[HIST_PAR_EST];

    /* Private processing methods */
    void SetFeatureExtractionParams();
    void NoiseEstimation(float* magn, float* noise);
    void ComputeSpectralFlatness(float* magnIn);
    void ComputeSpectralDifference(float* magnIn);
    void FeatureParameterExtraction(int flag);
    void SpeechNoiseProb(float* probSpeechFinal,
                         float* snrLocPrior,
                         float* snrLocPost);
};

#endif /* NS_H_ */

//
// Created by mi on 2026/7/27.
//
#pragma once
#ifndef KWS_SYSTEM_DEEPFILTERNET_H
#define KWS_SYSTEM_DEEPFILTERNET_H
/**
 * DeepFilterNet C++ Inference Engine
 * -----------------------------------
 * Pure C++ implementation of Deploy_Enhance_Onnx.py
 * Dependencies: KissFFT (kiss_fftr), OnnxRuntime C++ API
 * No Python / Torch / libdf dependency.
 *
 * Target: DSP / ARM / JNI deployment
 */

#include <complex>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

extern "C" {
    void* deepfilter_init(const std::string model_dir);
    void  deepfilter_exit(const void *hdr);
    int   deepfilter_infer(const void *hdr, float* audio, int sz1, float* enhanced, int sz2);
}
// ── Parameters ────────────────────────────────────────────────────────

struct DfParams {
    int sr            = 16000;
    int fft_size      = 960;
    int hop_size      = 480;
    int nb_erb        = 32;
    int nb_df         = 96;
    int df_order      = 5;
    int df_lookahead  = 0;
    int conv_lookahead= 0;
    int conv_ch       = 64;
    float norm_tau    = 1.0f;
    int min_nb_erb_freqs = 2;

    int n_freqs()     const { return fft_size / 2 + 1; }
    int lookahead()   const { return std::max(conv_lookahead, df_lookahead); }
    float calc_norm_alpha() const;
};

// ── Encoder output ────────────────────────────────────────────────────

struct EncoderOut {
    std::vector<float> e0;   // [T, 32]
    std::vector<float> e1;   // [T, 16]
    std::vector<float> e2;   // [T, 8]
    std::vector<float> e3;   // [T, 8]
    std::vector<float> emb;  // [T, 512]
    std::vector<float> c0;   // [T, 96*64]  (flattened [64, T, 96])
    std::vector<float> lsnr; // [T, 1]
};

// ── DeepFilterNet enhancement engine ──────────────────────────────────

class DeepFilterEnhance {
public:
    /**
     * @param model_dir  Directory containing enc.onnx, erb_dec.onnx, df_dec.onnx
     * @throws std::runtime_error on load failure
     */
    explicit DeepFilterEnhance(const std::string& model_dir);
    ~DeepFilterEnhance();

    // Non-copyable
    DeepFilterEnhance(const DeepFilterEnhance&) = delete;
    DeepFilterEnhance& operator=(const DeepFilterEnhance&) = delete;

    /**
     * Enhance a mono float32 audio signal.
     * @param audio       Input samples in [-1, 1]
     * @param atten_lim_db  Attenuation limit in dB (nullptr = unlimited)
     * @param post_filter   Enable post-filter
     * @param pf_beta       Post-filter beta (default 0.02)
     * @return Enhanced audio (same length as input)
     */
    std::vector<float> enhance(
            const std::vector<float>& audio,
            const float* atten_lim_db = nullptr,
            bool post_filter = false,
            float pf_beta = 0.02f);

    const DfParams& params() const { return p_; }

private:
    // ── STFT ──
    void stft_analysis(const float* frame, std::complex<float>* out);
    void stft_synthesis(const std::complex<float>* spec, float* out);

    // ── Feature extraction ──
    void compute_erb(const std::complex<float>* specs, int T, float* erb_out);
    void erb_norm_inplace(float* bands, int T, float* state, float alpha);
    void unit_norm_inplace(std::complex<float>* cplx, int T, float* state, float alpha);
    void extract_features(const std::complex<float>* specs, int T,
                          std::vector<float>& feat_erb, std::vector<float>& feat_spec);

    // ── ONNX inference ──
    EncoderOut run_encoder(const std::vector<float>& feat_erb,
                           const std::vector<float>& feat_spec, int T);
    std::vector<float> run_erb_decoder(const EncoderOut& enc, int T);
    std::vector<float> run_df_decoder(const EncoderOut& enc, int T);

    // ── Post-processing ──
    void apply_band_gains(std::complex<float>* spec, const float* gains);
    void post_filter_apply(const std::complex<float>* noisy, std::complex<float>* enh, float beta);

    // ── WAV helpers (public-domain) ──
public:
    static std::vector<float> load_wav(const std::string& path, int& orig_sr);
    static void save_wav(const std::string& path, const std::vector<float>& samples, int sr);
    static std::vector<float> resample(const std::vector<float>& in, int sr_in, int sr_out);

private:
    DfParams p_;
    float norm_alpha_;
    std::vector<int> erb_widths_;

    // KissFFT configs
    struct kiss_fftr_state* fft_fwd_;   // forward  (analysis)
    struct kiss_fftr_state* fft_inv_;   // inverse  (synthesis)

    // Vorbis window + normalization
    std::vector<float> window_;
    float wnorm_;

    // Overlap-add state
    std::vector<float> analysis_mem_;
    std::vector<float> synthesis_mem_;

    // ONNX Runtime
    struct OrtImpl;                       // PIMPL to hide ORT headers
    std::unique_ptr<OrtImpl> ort_;
};

// ── Streaming processor (chunk-based real-time inference) ─────────────

class StreamingDeepFilterNet {
public:
    /**
     * @param model_dir      Directory containing enc.onnx, erb_dec.onnx, df_dec.onnx
     * @param atten_lim_db   Attenuation limit in dB (nullptr = unlimited)
     * @param post_filter    Enable post-filter
     * @param pf_beta        Post-filter beta (default 0.02)
     * @throws std::runtime_error on load failure
     */
    explicit StreamingDeepFilterNet(
            const std::string& model_dir,
            const float* atten_lim_db = nullptr,
            bool post_filter = false,
            float pf_beta = 0.02f);
    ~StreamingDeepFilterNet();

    StreamingDeepFilterNet(const StreamingDeepFilterNet&) = delete;
    StreamingDeepFilterNet& operator=(const StreamingDeepFilterNet&) = delete;

    /**
     * Process one chunk of PCM samples (float32, mono, [-1,1]).
     * @param pcm       Input samples, length must be a multiple of hop_size
     * @param out       Output buffer, same length as pcm
     * @throws std::runtime_error if len is not a multiple of hop_size
     */
    void process_chunk(const float* pcm, float* out, int len);

    /**
     * Convenience: stream-process a full audio buffer in hop-sized steps.
     * @return Enhanced audio (same length as input, zero-padded if needed)
     */
    std::vector<float> process_stream(const std::vector<float>& audio);

    /** Reset all internal states (call when a new utterance begins). */
    void reset();

    const DfParams& params() const { return params_; }

private:
    DfParams params_;
    float norm_alpha_;
    std::vector<int> erb_widths_;

    // Shared ONNX sessions (read-only during inference)
    struct OrtImpl;
    std::unique_ptr<OrtImpl> ort_;

    // KissFFT configs
    struct kiss_fftr_state* fft_fwd_;
    struct kiss_fftr_state* fft_inv_;
    std::vector<float> window_;
    float wnorm_;

    // Persistent STFT state (NOT reset between chunks)
    std::vector<float> analysis_mem_;
    std::vector<float> synthesis_mem_;

    // Persistent norm states
    std::vector<float> erb_state_;
    std::vector<float> unit_state_;

    // DF coefficient ring buffer: stores past df_order frames of [nb_df, df_order*2]
    std::vector<std::vector<float>> coef_history_;

    // Attenuation limit
    float atten_lim_;
    bool post_filter_;
    float pf_beta_;
};


#endif //KWS_SYSTEM_DEEPFILTERNET_H

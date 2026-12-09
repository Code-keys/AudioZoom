/**
 * DeepFilterNet C++ Inference — df_enhance.cpp
 *
 * Faithful port of Deploy_Enhance_Onnx.py
 * Uses KissFFT for STFT, OnnxRuntime for model inference.
 *
 * Normalization parity with NumPy / Python:
 *   analysis:  spec = kiss_fftr(fft_in) * wnorm
 *              where wnorm = 1/(fft_size²/(2*hop)) = 1/fft_size
 *              (kiss_fftr is unnormalized like np.fft.rfft)
 *   synthesis: x = kiss_fftri(spec)
 *              kiss_fftri is unnormalized iDFT, spec was already scaled by wnorm
 *              (Python: x = np.fft.irfft(spec)*N — irfft includes 1/N, ×N cancels it)
 */

#include <chrono>
#include "utils.h"

#include "deepfilternet.h"


#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <numeric>
#include <stdexcept>

// ── KissFFT (real FFT) ────────────────────────────────────────────────
extern "C" {
#include "kiss_fftr.h"
}

// ── OnnxRuntime C++ API ───────────────────────────────────────────────
#include <onnxruntime/onnxruntime_cxx_api.h>

// ── Constants (from libDF/src/transforms.rs) ──────────────────────────

static constexpr float MEAN_NORM_INIT_0  = -60.0f;
static constexpr float MEAN_NORM_INIT_1  = -90.0f;
static constexpr float UNIT_NORM_INIT_0  =   0.001f;
static constexpr float UNIT_NORM_INIT_1  =   0.0001f;
static constexpr float MIN_DB_THRESH     = -15.0f;
static constexpr float MAX_DB_ERB_THRESH =  35.0f;
static constexpr float MAX_DB_DF_THRESH  =  35.0f;

// ── ORT PIMPL ─────────────────────────────────────────────────────────

struct DeepFilterEnhance::OrtImpl {
    Ort::Env             env{ORT_LOGGING_LEVEL_WARNING, "DeepFilterNet"};
    Ort::SessionOptions  opts;
    std::unique_ptr<Ort::Session> enc;
    std::unique_ptr<Ort::Session> erb_dec;
    std::unique_ptr<Ort::Session> df_dec;
    Ort::MemoryInfo      mem{Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault)};
};

// ── DfParams helpers ──────────────────────────────────────────────────

float DfParams::calc_norm_alpha() const {
    float dt     = static_cast<float>(hop_size) / static_cast<float>(sr);
    float alpha  = std::exp(-dt / norm_tau);
    int   prec   = 3;
    float a      = 1.0f;
    while (a >= 1.0f) {
        float factor = std::pow(10.0f, static_cast<float>(prec));
        a = std::round(alpha * factor) / factor;
        ++prec;
    }
    return a;
}

// ── ERB filterbank computation ────────────────────────────────────────

static float freq2erb(float f) {
    return 9.265f * std::log1p(f / (24.7f * 9.265f));
}

static float erb2freq(float n) {
    return 24.7f * 9.265f * (std::exp(n / 9.265f) - 1.0f);
}

static std::vector<int> compute_erb_fb(int sr, int fft_size, int nb_bands, int min_nb_freqs) {
    int   nyq  = sr / 2;
    float fw   = static_cast<float>(sr) / static_cast<float>(fft_size);
    float erb_l = freq2erb(0.0f);
    float erb_h = freq2erb(static_cast<float>(nyq));
    float step  = (erb_h - erb_l) / static_cast<float>(nb_bands);

    std::vector<int> erb(nb_bands, 0);
    int prev_freq = 0;
    int freq_over = 0;

    for (int i = 1; i <= nb_bands; ++i) {
        float f  = erb2freq(erb_l + static_cast<float>(i) * step);
        int   fb = static_cast<int>(std::round(f / fw));
        int   nb = fb - prev_freq - freq_over;
        if (nb < min_nb_freqs) {
            freq_over = min_nb_freqs - nb;
            nb = min_nb_freqs;
        } else {
            freq_over = 0;
        }
        erb[i - 1] = nb;
        prev_freq = fb;
    }
    erb.back() += 1;

    int total  = std::accumulate(erb.begin(), erb.end(), 0);
    int target = fft_size / 2 + 1;
    if (total > target)
        erb.back() -= (total - target);

    return erb;
}

// ── Constructor / Destructor ──────────────────────────────────────────

DeepFilterEnhance::DeepFilterEnhance(const std::string& model_dir)
        : ort_(std::make_unique<OrtImpl>())
{
    // ── Load config.ini ──
    std::string cfg_path = model_dir + "/config.ini";
    {
        FILE* f = std::fopen(cfg_path.c_str(), "r");
        if (!f) throw std::runtime_error("Cannot open " + cfg_path);
        // Minimal INI parser — only reads [df] and [deepfilternet] keys we need
        char line[512];
        std::string section;
        while (std::fgets(line, sizeof(line), f)) {
            std::string s(line);
            // trim
            while (!s.empty() && (s.back()=='\n'||s.back()=='\r'||s.back()==' ')) s.pop_back();
            if (s.empty() || s[0]==';' || s[0]=='#') continue;
            if (s[0]=='[') { section = s.substr(1, s.find(']')-1); continue; }
            auto eq = s.find('=');
            if (eq == std::string::npos) continue;
            std::string key = s.substr(0, eq);
            std::string val = s.substr(eq+1);
            // trim key/val
            while (!key.empty() && key.back()==' ') key.pop_back();
            while (!val.empty() && val[0]==' ') val.erase(0,1);
            auto ri = [&](int& dst) { dst = std::stoi(val); };
            auto rf = [&](float& dst) { dst = std::stof(val); };
            if (section == "df") {
                if (key=="sr")               ri(p_.sr);
                else if (key=="fft_size")     ri(p_.fft_size);
                else if (key=="hop_size")     ri(p_.hop_size);
                else if (key=="nb_erb")       ri(p_.nb_erb);
                else if (key=="nb_df")        ri(p_.nb_df);
                else if (key=="norm_tau")     rf(p_.norm_tau);
                else if (key=="min_nb_erb_freqs") ri(p_.min_nb_erb_freqs);
                else if (key=="df_order")     ri(p_.df_order);
                else if (key=="df_lookahead") ri(p_.df_lookahead);
            } else if (section == "deepfilternet") {
                if (key=="conv_lookahead")    ri(p_.conv_lookahead);
                else if (key=="conv_ch")      ri(p_.conv_ch);
                else if (key=="df_order")     ri(p_.df_order);
                else if (key=="df_lookahead") ri(p_.df_lookahead);
            }
        }
        std::fclose(f);
    }

    norm_alpha_ = p_.calc_norm_alpha();
    erb_widths_ = compute_erb_fb(p_.sr, p_.fft_size, p_.nb_erb, p_.min_nb_erb_freqs);

    // ── KissFFT: two separate configs (forward / inverse) ──
    fft_fwd_ = kiss_fftr_alloc(p_.fft_size, 0, nullptr, nullptr);
    fft_inv_ = kiss_fftr_alloc(p_.fft_size, 1, nullptr, nullptr);
    if (!fft_fwd_ || !fft_inv_)
        throw std::runtime_error("KissFFT alloc failed");

    // ── Vorbis window (matches Python DFState.__init__) ──
    int N = p_.fft_size;
    int half = N / 2;
    window_.resize(N);
    for (int i = 0; i < N; ++i) {
        float idx  = static_cast<float>(i) + 0.5f;
        float sinv = std::sin(0.5f * M_PI * static_cast<float>(idx) / half);
        window_[i] = std::sin(0.5f * M_PI * sinv * sinv);
    }
    wnorm_ = 1.0f / (static_cast<float>(N * N) / (2.0f * static_cast<float>(p_.hop_size)));

    // ── Overlap-add memory ──
    analysis_mem_.resize(N - p_.hop_size, 0.0f);
    synthesis_mem_.resize(N - p_.hop_size, 0.0f);

    // ── ONNX Runtime sessions ──
    ort_->opts.SetIntraOpNumThreads(1);
    ort_->opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);

    auto load = [&](const char* name) -> std::unique_ptr<Ort::Session> {
        std::string path = model_dir + "/" + name;
        return std::make_unique<Ort::Session>(ort_->env, path.c_str(), ort_->opts);
    };
    ort_->enc      = load("enc.onnx");
    ort_->erb_dec  = load("erb_dec.onnx");
    ort_->df_dec   = load("df_dec.onnx");

    ALOGD("[DeepFilterNet C++] Loaded %s  sr=%d fft=%d hop=%d erb=%d df=%d lookahead=%d\n",
                 model_dir.c_str(), p_.sr, p_.fft_size, p_.hop_size, p_.nb_erb, p_.nb_df, p_.lookahead());
}

DeepFilterEnhance::~DeepFilterEnhance() {
    kiss_fft_free(fft_fwd_);
    kiss_fft_free(fft_inv_);
}

// ═══════════════════════════════════════════════════════════════════════
//  STFT  (Vorbis window + overlap-add, matches Python DFState exactly)
// ═══════════════════════════════════════════════════════════════════════

void DeepFilterEnhance::stft_analysis(const float* frame, std::complex<float>* out) {
    const int N   = p_.fft_size;
    const int hop = p_.hop_size;
    const int fl  = N - hop;  // first_len

    // Build FFT input: [analysis_mem | frame] windowed
    std::vector<float> fft_in(N);
    for (int i = 0; i < fl; ++i)
        fft_in[i] = analysis_mem_[i] * window_[i];
    for (int i = 0; i < hop; ++i)
        fft_in[fl + i] = frame[i] * window_[fl + i];

    // Shift analysis_mem left by hop, fill tail with new frame
    std::memmove(analysis_mem_.data(), analysis_mem_.data() + hop, (fl - hop) * sizeof(float));
    std::memcpy(analysis_mem_.data() + (fl - hop), frame, hop * sizeof(float));

    // kiss_fftr → [N/2+1] complex, unnormalized
    std::vector<kiss_fft_cpx> freq(N / 2 + 1);
    kiss_fftr(fft_fwd_, fft_in.data(), freq.data());

    // Normalize: × wnorm  (matches Python: np.fft.rfft(fft_in) * wnorm)
    for (int i = 0; i < N / 2 + 1; ++i)
        out[i] = std::complex<float>(freq[i].r * wnorm_, freq[i].i * wnorm_);
}

void DeepFilterEnhance::stft_synthesis(const std::complex<float>* spec, float* out) {
    const int N   = p_.fft_size;
    const int hop = p_.hop_size;
    const int nf  = N / 2 + 1;

    // Python: x = np.fft.irfft(spec, n=N) * N
    //   np.fft.irfft = unnormalized_iDFT / N   → ×N cancels → unnormalized_iDFT
    // kiss_fftri = unnormalized_iDFT (already unnormalized, no ×N needed)
    std::vector<kiss_fft_cpx> freq(nf);
    for (int i = 0; i < nf; ++i) {
        freq[i].r = spec[i].real();
        freq[i].i = spec[i].imag();
    }
    std::vector<float> x(N);
    kiss_fftri(fft_inv_, freq.data(), x.data());

    // Apply synthesis window
    for (int i = 0; i < N; ++i)
        x[i] *= window_[i];

    // Overlap-add: out = x[:hop] + synthesis_mem[:hop]
    for (int i = 0; i < hop; ++i)
        out[i] = x[i] + synthesis_mem_[i];

    // Update synthesis_mem: shift left by hop, accumulate/replace
    const int sz  = static_cast<int>(synthesis_mem_.size());
    const int rem = sz - hop;
    if (rem > 0) {
        std::memmove(synthesis_mem_.data(), synthesis_mem_.data() + hop, rem * sizeof(float));
        for (int i = 0; i < rem; ++i)
            synthesis_mem_[i] += x[hop + i];
        for (int i = rem; i < sz; ++i)  // should not execute when rem==sz
            synthesis_mem_[i] = x[hop + i];
    } else {
        // sz == hop (e.g. N=960, hop=480 → sz=480, rem=0)
        for (int i = 0; i < sz; ++i)
            synthesis_mem_[i] = x[hop + i];
    }
}

// ═══════════════════════════════════════════════════════════════════════
//  Feature extraction
// ═══════════════════════════════════════════════════════════════════════

void DeepFilterEnhance::compute_erb(const std::complex<float>* specs, int T, float* erb_out) {
    const int nf    = p_.n_freqs();
    const int nb    = p_.nb_erb;
    for (int t = 0; t < T; ++t) {
        const std::complex<float>* row = specs + t * nf;
        int bcsum = 0;
        for (int b = 0; b < nb; ++b) {
            float sum = 0.0f;
            for (int f = 0; f < erb_widths_[b]; ++f) {
                float re = row[bcsum + f].real();
                float im = row[bcsum + f].imag();
                sum += re * re + im * im;
            }
            float mean_e = sum / static_cast<float>(erb_widths_[b]);
            erb_out[t * nb + b] = 10.0f * std::log10(mean_e + 1e-10f);
            bcsum += erb_widths_[b];
        }
    }
}

void DeepFilterEnhance::erb_norm_inplace(float* bands, int T, float* state, float alpha) {
    const int nb = p_.nb_erb;
    for (int t = 0; t < T; ++t) {
        float* row = bands + t * nb;
        for (int b = 0; b < nb; ++b) {
            state[b] = row[b] * (1.0f - alpha) + state[b] * alpha;
            row[b]   = (row[b] - state[b]) / 40.0f;
        }
    }
}

void DeepFilterEnhance::unit_norm_inplace(std::complex<float>* cplx, int T, float* state, float alpha) {
    const int nb = p_.nb_df;
    for (int t = 0; t < T; ++t) {
        std::complex<float>* row = cplx + t * nb;
        for (int f = 0; f < nb; ++f) {
            float x_abs = std::abs(row[f]);
            state[f] = x_abs * (1.0f - alpha) + state[f] * alpha;
            row[f] /= std::sqrt(state[f]);
        }
    }
}

void DeepFilterEnhance::extract_features(const std::complex<float>* specs, int T,
                                         std::vector<float>& feat_erb,
                                         std::vector<float>& feat_spec) {
    const int nb_erb = p_.nb_erb;
    const int nb_df  = p_.nb_df;
    const int nf     = p_.n_freqs();

    // ERB bands → [1, 1, T, nb_erb]
    std::vector<float> erb_bands(T * nb_erb);
    compute_erb(specs, T, erb_bands.data());

    std::vector<float> erb_state(nb_erb);
    for (int b = 0; b < nb_erb; ++b)
        erb_state[b] = MEAN_NORM_INIT_0 + (MEAN_NORM_INIT_1 - MEAN_NORM_INIT_0) *
                                          static_cast<float>(b) / static_cast<float>(nb_erb - 1);
    erb_norm_inplace(erb_bands.data(), T, erb_state.data(), norm_alpha_);

    feat_erb.resize(T * nb_erb);
    std::memcpy(feat_erb.data(), erb_bands.data(), T * nb_erb * sizeof(float));

    // Complex features: [T, nb_df] → [1, 2, T, nb_df] (real/imag channels)
    std::vector<std::complex<float>> cplx(T * nb_df);
    for (int t = 0; t < T; ++t)
        for (int f = 0; f < nb_df; ++f)
            cplx[t * nb_df + f] = specs[t * nf + f];

    std::vector<float> unit_state(nb_df);
    for (int f = 0; f < nb_df; ++f)
        unit_state[f] = UNIT_NORM_INIT_0 + (UNIT_NORM_INIT_1 - UNIT_NORM_INIT_0) *
                                           static_cast<float>(f) / static_cast<float>(nb_df - 1);
    unit_norm_inplace(cplx.data(), T, unit_state.data(), norm_alpha_);

    // Layout: feat_spec[1, 2, T, nb_df]  channel 0=real, channel 1=imag
    feat_spec.resize(2 * T * nb_df);
    for (int t = 0; t < T; ++t) {
        for (int f = 0; f < nb_df; ++f) {
            feat_spec[0 * T * nb_df + t * nb_df + f] = cplx[t * nb_df + f].real();
            feat_spec[1 * T * nb_df + t * nb_df + f] = cplx[t * nb_df + f].imag();
        }
    }
}

// ═══════════════════════════════════════════════════════════════════════
//  ONNX inference
// ═══════════════════════════════════════════════════════════════════════

static std::vector<Ort::Value> make_tensor_4d(Ort::MemoryInfo& mem, float* data,
                                              int64_t d0, int64_t d1, int64_t d2, int64_t d3) {
    std::vector<Ort::Value> v;
    int64_t shape[] = {d0, d1, d2, d3};
    v.push_back(Ort::Value::CreateTensor(mem, data, d0*d1*d2*d3, shape, 4));
    return v;
}

static std::vector<Ort::Value> run_session(Ort::Session& sess,
                                           const std::vector<std::string>& input_names_str,
                                           std::vector<Ort::Value>& inputs,
                                           const std::vector<std::string>& output_names_str) {
    std::vector<const char*> input_names, output_names;
    for (auto& s : input_names_str) input_names.push_back(s.c_str());
    for (auto& s : output_names_str) output_names.push_back(s.c_str());

    Ort::RunOptions ro;
    return sess.Run(ro, input_names.data(), inputs.data(), inputs.size(),
                    output_names.data(), output_names.size());
}

EncoderOut DeepFilterEnhance::run_encoder(const std::vector<float>& feat_erb,
                                          const std::vector<float>& feat_spec, int T) {
    const int nb_erb = p_.nb_erb;
    const int nb_df  = p_.nb_df;

    // feat_erb: [1, 1, T, 32]  feat_spec: [1, 2, T, 96]
    auto erb_t = make_tensor_4d(ort_->mem, const_cast<float*>(feat_erb.data()), 1, 1, T, nb_erb);
    auto spec_t = make_tensor_4d(ort_->mem, const_cast<float*>(feat_spec.data()), 1, 2, T, nb_df);

    std::vector<Ort::Value> inputs;
    inputs.push_back(std::move(erb_t[0]));
    inputs.push_back(std::move(spec_t[0]));

    std::vector<std::string> in_names  = {"feat_erb", "feat_spec"};
    std::vector<std::string> out_names = {"e0", "e1", "e2", "e3", "emb", "c0", "lsnr"};

    auto outputs = run_session(*ort_->enc, in_names, inputs, out_names);

    EncoderOut r;
    // Copy all outputs to contiguous vectors
    auto copy_out = [&](int idx, std::vector<float>& dst) {
        auto info = outputs[idx].GetTensorTypeAndShapeInfo();
        size_t n = info.GetElementCount();
        dst.resize(n);
        std::memcpy(dst.data(), outputs[idx].GetTensorData<float>(), n * sizeof(float));
    };
    copy_out(0, r.e0);
    copy_out(1, r.e1);
    copy_out(2, r.e2);
    copy_out(3, r.e3);
    copy_out(4, r.emb);
    copy_out(5, r.c0);
    copy_out(6, r.lsnr);
    return r;
}

std::vector<float> DeepFilterEnhance::run_erb_decoder(const EncoderOut& enc, int T) {
    const int nb_erb = p_.nb_erb;
    // emb: [1, T, 512], e3: [1, 64, T, 8], e2: [1, 64, T, 8], e1: [1, 64, T, 16], e0: [1, 64, T, 32]
    int64_t s_emb[] = {1, T, 512};
    int64_t s_e3[]  = {1, 64, T, 8};
    int64_t s_e2[]  = {1, 64, T, 8};
    int64_t s_e1[]  = {1, 64, T, 16};
    int64_t s_e0[]  = {1, 64, T, 32};

    std::vector<Ort::Value> inputs;
    inputs.push_back(Ort::Value::CreateTensor(ort_->mem, const_cast<float*>(enc.emb.data()), enc.emb.size(), s_emb, 3));
    inputs.push_back(Ort::Value::CreateTensor(ort_->mem, const_cast<float*>(enc.e3.data()), enc.e3.size(), s_e3, 4));
    inputs.push_back(Ort::Value::CreateTensor(ort_->mem, const_cast<float*>(enc.e2.data()), enc.e2.size(), s_e2, 4));
    inputs.push_back(Ort::Value::CreateTensor(ort_->mem, const_cast<float*>(enc.e1.data()), enc.e1.size(), s_e1, 4));
    inputs.push_back(Ort::Value::CreateTensor(ort_->mem, const_cast<float*>(enc.e0.data()), enc.e0.size(), s_e0, 4));

    std::vector<std::string> in_names  = {"emb", "e3", "e2", "e1", "e0"};
    std::vector<std::string> out_names = {"m"};
    auto outputs = run_session(*ort_->erb_dec, in_names, inputs, out_names);

    size_t n = outputs[0].GetTensorTypeAndShapeInfo().GetElementCount();
    std::vector<float> gains(n);
    std::memcpy(gains.data(), outputs[0].GetTensorData<float>(), n * sizeof(float));
    return gains;  // [T, nb_erb] (flattened)
}

std::vector<float> DeepFilterEnhance::run_df_decoder(const EncoderOut& enc, int T) {
    const int nb_df    = p_.nb_df;
    const int df_order = p_.df_order;

    // emb: [1, T, 512], c0: [1, 64, T, 96]
    int64_t s_emb[] = {1, T, 512};
    int64_t s_c0[]  = {1, 64, T, nb_df};

    std::vector<Ort::Value> inputs;
    inputs.push_back(Ort::Value::CreateTensor(ort_->mem, const_cast<float*>(enc.emb.data()), enc.emb.size(), s_emb, 3));
    inputs.push_back(Ort::Value::CreateTensor(ort_->mem, const_cast<float*>(enc.c0.data()), enc.c0.size(), s_c0, 4));

    std::vector<std::string> in_names  = {"emb", "c0"};
    std::vector<std::string> out_names = {"coefs"};
    auto outputs = run_session(*ort_->df_dec, in_names, inputs, out_names);

    size_t n = outputs[0].GetTensorTypeAndShapeInfo().GetElementCount();
    std::vector<float> coefs(n);
    std::memcpy(coefs.data(), outputs[0].GetTensorData<float>(), n * sizeof(float));
    return coefs;  // [T, nb_df, df_order*2] (flattened)
}

// ═══════════════════════════════════════════════════════════════════════
//  Post-processing
// ═══════════════════════════════════════════════════════════════════════

void DeepFilterEnhance::apply_band_gains(std::complex<float>* spec, const float* gains) {
    int offset = 0;
    for (size_t b = 0; b < erb_widths_.size(); ++b) {
        for (int f = 0; f < erb_widths_[b]; ++f)
            spec[offset + f] *= gains[b];
        offset += erb_widths_[b];
    }
}

void DeepFilterEnhance::post_filter_apply(const std::complex<float>* noisy,
                                          std::complex<float>* enh, float beta) {
    const float beta_p1 = beta + 1.0f;
    const float eps     = 1e-12f;
    const int   nf      = p_.n_freqs();

    for (int f = 0; f < nf; ++f) {
        float n_abs = std::abs(noisy[f]);
        float e_abs = std::abs(enh[f]);
        float g     = e_abs / (n_abs + eps);
        g = std::max(eps, std::min(1.0f, g));
        float g_sin = g * std::sin(static_cast<float>(M_PI) * g / 2.0f);
        g_sin = std::max(g_sin, eps);
        float pf = beta_p1 * g / (1.0f + beta * (g / g_sin) * (g / g_sin));
        pf /= g;
        enh[f] *= pf;
    }
}

// ═══════════════════════════════════════════════════════════════════════
//  Core enhance function  (matches Python enhance() exactly)
// ═══════════════════════════════════════════════════════════════════════

std::vector<float> DeepFilterEnhance::enhance(
        const std::vector<float>& audio,
        const float* atten_lim_db,
        bool post_filter_flag,
        float pf_beta)
{
    const int hop     = p_.hop_size;
    const int N       = p_.fft_size;
    const int n_freqs = p_.n_freqs();
    const int nb_erb  = p_.nb_erb;
    const int nb_df   = p_.nb_df;
    const int df_order = p_.df_order;
    const int lookahead = p_.lookahead();
    const float alpha = norm_alpha_;
    const int orig_len = static_cast<int>(audio.size());

    // Attenuation limit
    float lim_val = atten_lim_db ? std::abs(*atten_lim_db) : 100.0f;
    float atten_lim;
    if (lim_val >= 100.0f)      atten_lim = -1.0f;
    else if (lim_val < 0.01f)   atten_lim =  1.0f;
    else                        atten_lim = std::pow(10.0f, -lim_val / 20.0f);

    // Pad to compensate STFT delay
    std::vector<float> padded = audio;
    padded.resize(orig_len + N, 0.0f);

    // ── Full STFT analysis ──
    int T = static_cast<int>(padded.size()) / hop;
    std::vector<std::complex<float>> specs(T * n_freqs);
    for (int t = 0; t < T; ++t)
        stft_analysis(padded.data() + t * hop, specs.data() + t * n_freqs);

    // Keep a copy of noisy spectra
    std::vector<std::complex<float>> specs_noisy = specs;

    // ── Feature extraction ──
    std::vector<float> feat_erb, feat_spec;
    extract_features(specs.data(), T, feat_erb, feat_spec);

    // ── ONNX inference ──
    EncoderOut enc = run_encoder(feat_erb, feat_spec, T);
    std::vector<float> mask_gains = run_erb_decoder(enc, T);    // [T, nb_erb]
    std::vector<float> df_coefs   = run_df_decoder(enc, T);     // [T, nb_df, df_order*2]

    // ── Apply mask + deep filtering + post-filter (per frame) ──
    std::vector<std::complex<float>> out_specs = specs_noisy;

    for (int t = 0; t < T; ++t) {
        float lsnr_t = enc.lsnr[t];

        // Stage control
        bool apply_gains, apply_gain_zeros, apply_df;
        if (lsnr_t < MIN_DB_THRESH)       { apply_gains=false; apply_gain_zeros=true;  apply_df=false; }
        else if (lsnr_t > MAX_DB_ERB_THRESH) { apply_gains=false; apply_gain_zeros=false; apply_df=false; }
        else if (lsnr_t > MAX_DB_DF_THRESH)  { apply_gains=true;  apply_gain_zeros=false; apply_df=false; }
        else                                  { apply_gains=true;  apply_gain_zeros=false; apply_df=true;  }

        std::complex<float>* cur_spec = out_specs.data() + t * n_freqs;

        if (apply_gains) {
            apply_band_gains(cur_spec, mask_gains.data() + t * nb_erb);
        } else if (apply_gain_zeros) {
            for (int f = 0; f < n_freqs; ++f) cur_spec[f] = 0.0f;
        }

        if (apply_df) {
            // Zero out low frequencies, then apply deep filter
            for (int f = 0; f < nb_df; ++f) cur_spec[f] = 0.0f;
            for (int i = 0; i < df_order; ++i) {
                int src_idx = t - df_order + 1 + i;
                if (src_idx < 0) continue;
                const std::complex<float>* src = specs_noisy.data() + src_idx * n_freqs;
                for (int f = 0; f < nb_df; ++f) {
                    // coefs layout: [T, nb_df, df_order*2] → coef[f] = (coefs[f*2], coefs[f*2+1])
                    const float* c = df_coefs.data() + t * (nb_df * df_order * 2) + f * (df_order * 2) + i * 2;
                    cur_spec[f] += src[f] * std::complex<float>(c[0], c[1]);
                }
            }
        }

        // Noisy reference for attenuation limit & post-filter
        int noisy_idx = std::max(0, t - lookahead);
        const std::complex<float>* spec_noisy = specs_noisy.data() + noisy_idx * n_freqs;

        if (apply_gains && post_filter_flag)
            post_filter_apply(spec_noisy, cur_spec, pf_beta);

        if (atten_lim > 0.0f && atten_lim < 1.0f) {
            float one_minus = 1.0f - atten_lim;
            for (int f = 0; f < n_freqs; ++f)
                cur_spec[f] = cur_spec[f] * one_minus + spec_noisy[f] * atten_lim;
        }
    }

    // ── Reset synthesis state & full ISTFT ──
    std::fill(synthesis_mem_.begin(), synthesis_mem_.end(), 0.0f);

    std::vector<float> output(T * hop);
    for (int t = 0; t < T; ++t)
        stft_synthesis(out_specs.data() + t * n_freqs, output.data() + t * hop);

    // Remove delay compensation
    int d = N - hop;
    if (d < static_cast<int>(output.size())) {
        std::vector<float> trimmed(output.begin() + d, output.begin() + d + orig_len);
        return trimmed;
    }
    output.resize(orig_len);
    return output;
}

std::vector<float> DeepFilterEnhance::resample(const std::vector<float>& in, int sr_in, int sr_out) {
    if (sr_in == sr_out) return in;
    float ratio   = static_cast<float>(sr_out) / static_cast<float>(sr_in);
    int   out_len = static_cast<int>(static_cast<float>(in.size()) * ratio);
    std::vector<float> out(out_len);
    for (int i = 0; i < out_len; ++i) {
        float pos   = static_cast<float>(i) / ratio;
        int   idx_i = std::min(static_cast<int>(pos), static_cast<int>(in.size()) - 2);
        float idx_f = pos - static_cast<float>(idx_i);
        out[i] = in[idx_i] * (1.0f - idx_f) + in[idx_i + 1] * idx_f;
    }
    return out;
}

// ═══════════════════════════════════════════════════════════════════════
//  WAV I/O  (16-bit / 32-bit PCM, mono/stereo → mono)
// ═══════════════════════════════════════════════════════════════════════

std::vector<float> DeepFilterEnhance::load_wav(const std::string& path, int& orig_sr) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) throw std::runtime_error("Cannot open WAV: " + path);

    // RIFF header
    char hdr[44];
    if (std::fread(hdr, 1, 44, f) != 44)
        throw std::runtime_error("Invalid WAV header");

    int nch      = *reinterpret_cast<uint16_t*>(hdr + 22);
    orig_sr      = *reinterpret_cast<int32_t*>(hdr + 24);
    int bits     = *reinterpret_cast<uint16_t*>(hdr + 34);
    int data_sz  = *reinterpret_cast<int32_t*>(hdr + 40);
    int n_frames = data_sz / (nch * bits / 8);

    std::vector<float> pcm(n_frames * nch);
    if (bits == 16) {
        std::vector<int16_t> buf(n_frames * nch);
        if (std::fread(buf.data(), sizeof(int16_t), n_frames * nch, f) != static_cast<size_t>(n_frames * nch)) {
            std::fclose(f); throw std::runtime_error("Short read on WAV data");
        }
        for (size_t i = 0; i < buf.size(); ++i)
            pcm[i] = static_cast<float>(buf[i]) / 32768.0f;
    } else if (bits == 32) {
        std::vector<int32_t> buf(n_frames * nch);
        if (std::fread(buf.data(), sizeof(int32_t), n_frames * nch, f) != static_cast<size_t>(n_frames * nch)) {
            std::fclose(f); throw std::runtime_error("Short read on WAV data");
        }
        for (size_t i = 0; i < buf.size(); ++i)
            pcm[i] = static_cast<float>(buf[i]) / 2147483648.0f;
    } else {
        std::fclose(f);
        throw std::runtime_error("Unsupported bit depth: " + std::to_string(bits));
    }
    std::fclose(f);

    // Stereo → mono
    if (nch > 1) {
        std::vector<float> mono(n_frames);
        for (int i = 0; i < n_frames; ++i) {
            float sum = 0.0f;
            for (int c = 0; c < nch; ++c) sum += pcm[i * nch + c];
            mono[i] = sum / static_cast<float>(nch);
        }
        return mono;
    }
    return pcm;
}

void DeepFilterEnhance::save_wav(const std::string& path, const std::vector<float>& samples, int sr) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) throw std::runtime_error("Cannot create WAV: " + path);

    int16_t* pcm16 = new int16_t[samples.size()];
    for (size_t i = 0; i < samples.size(); ++i) {
        float v = std::max(-1.0f, std::min(1.0f, samples[i]));
        pcm16[i] = static_cast<int16_t>(v * 32767.0f);
    }

    int data_sz = static_cast<int>(samples.size()) * 2;
    // RIFF header
    std::fputs("RIFF", f);
    int32_t sz = 36 + data_sz; std::fwrite(&sz, 4, 1, f);
    std::fputs("WAVE", f);
    std::fputs("fmt ", f);
    int32_t fmt_sz = 16; std::fwrite(&fmt_sz, 4, 1, f);
    int16_t fmt = 1; std::fwrite(&fmt, 2, 1, f);  // PCM
    int16_t ch  = 1; std::fwrite(&ch, 2, 1, f);
    int32_t sr4 = sr; std::fwrite(&sr4, 4, 1, f);
    int32_t br  = sr * 2; std::fwrite(&br, 4, 1, f);
    int16_t ba  = 2; std::fwrite(&ba, 2, 1, f);
    int16_t bps = 16; std::fwrite(&bps, 2, 1, f);
    std::fputs("data", f);
    std::fwrite(&data_sz, 4, 1, f);
    std::fwrite(pcm16, 2, samples.size(), f);

    delete[] pcm16;
    std::fclose(f);
}

// ── Init model ──
static std::unique_ptr<DeepFilterEnhance> model;
void* deepfilter_init(const std::string model_dir)
{
    try {
        model = std::make_unique<DeepFilterEnhance>(model_dir);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Init failed: %s\n", e.what());
        return nullptr;
    }
    return &model;
};
void  deepfilter_exit(const void *hdr){};
int   deepfilter_infer(const void *hdr,
                       float* noisy, int sz1,
                       float* output, int sz2)
{
    int    orig_sr     = 48000;
    bool   post_filter = false;
    bool   add_suffix  = true;
    float  atten_lim   = -1.0f;
    bool   has_atten   = false;

    std::vector<float> audio{noisy, noisy+sz1};
    const auto& p = model->params();
    // Resample to model sr if needed
    if (orig_sr != p.sr)
        audio = DeepFilterEnhance::resample(audio, orig_sr, p.sr);

    // Enhance
    auto t0 = std::chrono::high_resolution_clock::now();
    std::vector<float> enhanced;
    try {
        const float* al = has_atten ? &atten_lim : nullptr;
        enhanced = model->enhance(audio, al, post_filter);
    } catch (const std::exception& e) {
        ALOGD("Error enhancing %s: %s\n",  e.what());
        return -1;
    }
    auto t1 = std::chrono::high_resolution_clock::now();

    double elapsed_s = std::chrono::duration<double>(t1 - t0).count();
    double audio_s   = static_cast<double>(enhanced.size()) / p.sr;
    double rtf       = elapsed_s / audio_s;

    if (orig_sr != p.sr)
        enhanced = DeepFilterEnhance::resample(enhanced, p.sr, orig_sr);

    memcpy(output, enhanced.data(), sz2 * 4);
    return rtf * 100;
};
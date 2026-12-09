"""DeepFilterNet ONNX inference — no libdf/torch dependency for inference.

Replaces libdf (Rust) with pure Python: STFT, erb, erb_norm, unit_norm.
Replaces torch model inference with onnxruntime.

Dependencies: numpy, onnxruntime, loguru
"""

import argparse
import configparser
import glob
import math
import os
import time
import wave
from typing import List, Optional, Tuple, Union

import numpy as np
import onnxruntime as ort
from loguru import logger

PRETRAINED_MODELS = ("DeepFilterNet", "DeepFilterNet2", "DeepFilterNet3")
DEFAULT_MODEL = "DeepFilterNet3"

# ── Constants from libDF/src/transforms.rs ────────────────────────────

MEAN_NORM_INIT = (-60.0, -90.0)
UNIT_NORM_INIT = (0.001, 0.0001)


# ── DfParams (replaces ModelParams + DF config) ──────────────────────

class DfParams:
    sr: int = 48000
    fft_size: int = 960
    hop_size: int = 480
    nb_erb: int = 32
    nb_df: int = 96
    df_order: int = 5
    df_lookahead: int = 0
    conv_lookahead: int = 0
    conv_ch: int = 64
    norm_tau: float = 1.0
    min_nb_erb_freqs: int = 2

    def n_freqs(self) -> int:
        return self.fft_size // 2 + 1

    def lookahead(self) -> int:
        return max(self.conv_lookahead, self.df_lookahead)

    def calc_norm_alpha(self) -> float:
        dt = self.hop_size / self.sr
        alpha = math.exp(-dt / self.norm_tau)
        precision = 3
        a = 1.0
        while a >= 1.0:
            factor = 10.0 ** precision
            a = round(alpha * factor) / factor
            precision += 1
        return a


def load_config(config_path: str, p: DfParams):
    """Parse config.ini to fill DfParams (replaces df.config + ModelParams)."""
    cfg = configparser.ConfigParser()
    cfg.read(config_path)
    if cfg.has_section("df"):
        sec = cfg["df"]
        if "sr" in sec: p.sr = int(sec["sr"])
        if "fft_size" in sec: p.fft_size = int(sec["fft_size"])
        if "hop_size" in sec: p.hop_size = int(sec["hop_size"])
        if "nb_erb" in sec: p.nb_erb = int(sec["nb_erb"])
        if "nb_df" in sec: p.nb_df = int(sec["nb_df"])
        if "norm_tau" in sec: p.norm_tau = float(sec["norm_tau"])
        if "min_nb_erb_freqs" in sec: p.min_nb_erb_freqs = int(sec["min_nb_erb_freqs"])
        if "df_order" in sec: p.df_order = int(sec["df_order"])
        if "df_lookahead" in sec: p.df_lookahead = int(sec["df_lookahead"])
    if cfg.has_section("deepfilternet"):
        sec = cfg["deepfilternet"]
        if "conv_lookahead" in sec: p.conv_lookahead = int(sec["conv_lookahead"])
        if "conv_ch" in sec: p.conv_ch = int(sec["conv_ch"])
        if "df_order" in sec: p.df_order = int(sec["df_order"])
        if "df_lookahead" in sec: p.df_lookahead = int(sec["df_lookahead"])


# ── WAV I/O (replaces df.io load_audio / save_audio) ─────────────────

def load_audio(path: str, target_sr: int) -> Tuple[np.ndarray, int, int]:
    """Load WAV, resample to target_sr, return (mono_f32, original_sr, target_sr)."""
    with wave.open(path, "rb") as wf:
        orig_sr = wf.getframerate()
        nch = wf.getnchannels()
        sw = wf.getsampwidth()
        nf = wf.getnframes()
        raw = wf.readframes(nf)
    if sw == 2:
        pcm = np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0
    elif sw == 4:
        try:
            pcm = np.frombuffer(raw, dtype=np.float32).copy()
        except Exception:
            pcm = np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0
    else:
        raise ValueError(f"Unsupported sample width: {sw}")
    if nch > 1:
        pcm = pcm.reshape(-1, nch).mean(axis=1)
    if orig_sr != target_sr:
        pcm = resample_np(pcm, orig_sr, target_sr)
    return pcm, orig_sr, target_sr


def save_audio(path: str, samples: np.ndarray, sr: int):
    """Save mono float32 as 16-bit WAV."""
    pcm = np.clip(samples, -1.0, 1.0)
    pcm = (pcm * 32767).astype(np.int16)
    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(pcm.tobytes())


def resample_np(pcm: np.ndarray, sr_in: int, sr_out: int) -> np.ndarray:
    """Simple linear interpolation resample."""
    ratio = sr_out / sr_in
    out_len = int(len(pcm) * ratio)
    idx = np.arange(out_len) / ratio
    idx_i = np.clip(idx.astype(int), 0, len(pcm) - 2)
    idx_f = idx - idx_i
    return (pcm[idx_i] * (1 - idx_f) + pcm[idx_i + 1] * idx_f).astype(np.float32)


# ── ERB filterbank (replaces libDF/src/lib.rs erb_fb) ────────────────

def freq2erb(f: float) -> float:
    return 9.265 * math.log1p(f / (24.7 * 9.265))

def erb2freq(n: float) -> float:
    return 24.7 * 9.265 * (math.exp(n / 9.265) - 1.0)

def compute_erb_fb(sr: int, fft_size: int, nb_bands: int, min_nb_freqs: int) -> list:
    nyq = sr // 2
    fw = sr / fft_size
    erb_low = freq2erb(0.0)
    erb_high = freq2erb(float(nyq))
    step = (erb_high - erb_low) / nb_bands
    erb = [0] * nb_bands
    prev_freq = 0
    freq_over = 0
    for i in range(1, nb_bands + 1):
        f = erb2freq(erb_low + i * step)
        fb = round(f / fw)
        nb = fb - prev_freq - freq_over
        if nb < min_nb_freqs:
            freq_over = min_nb_freqs - nb
            nb = min_nb_freqs
        else:
            freq_over = 0
        erb[i - 1] = nb
        prev_freq = fb
    erb[-1] += 1
    total = sum(erb)
    target = fft_size // 2 + 1
    if total > target:
        erb[-1] -= total - target
    return erb


# ── STFT (replaces libDF DFState analysis/synthesis) ─────────────────

class DFState:
    """Replicates libDF/src/lib.rs DFState with Vorbis window + overlap-add."""

    def __init__(self, p: DfParams):
        self.hop = p.hop_size
        self.fft_size = p.fft_size
        self.n_freqs = p.n_freqs()
        self.erb_widths = compute_erb_fb(p.sr, p.fft_size, p.nb_erb, p.min_nb_erb_freqs)

        half = self.fft_size // 2
        idx = np.arange(self.fft_size, dtype=np.float64) + 0.5
        sin_val = np.sin(0.5 * np.pi * idx / half)
        self.window = np.sin(0.5 * np.pi * sin_val * sin_val).astype(np.float32)
        self.wnorm = 1.0 / (self.fft_size ** 2 / (2 * self.hop))

        self.analysis_mem = np.zeros(self.fft_size - self.hop, dtype=np.float32)
        self.synthesis_mem = np.zeros(self.fft_size - self.hop, dtype=np.float32)

    def reset(self):
        self.analysis_mem[:] = 0
        self.synthesis_mem[:] = 0

    def analysis(self, frame: np.ndarray) -> np.ndarray:
        first_len = self.fft_size - self.hop
        fft_in = np.empty(self.fft_size, dtype=np.float32)
        fft_in[:first_len] = self.analysis_mem * self.window[:first_len]
        fft_in[first_len:] = frame * self.window[first_len:]

        self.analysis_mem = np.roll(self.analysis_mem, -self.hop)
        self.analysis_mem[-self.hop:] = frame

        return (np.fft.rfft(fft_in) * self.wnorm).astype(np.complex64)

    def synthesis(self, spec: np.ndarray) -> np.ndarray:
        # kiss_fftri has no 1/N normalization; np.fft.irfft does. Multiply by N to match.
        x = (np.fft.irfft(spec, n=self.fft_size) * self.fft_size).astype(np.float32)
        x *= self.window
        out = x[:self.hop] + self.synthesis_mem[:self.hop]
        # Update synthesis_mem: shift left by hop, accumulate overlap, replace tail
        self.synthesis_mem = np.roll(self.synthesis_mem, -self.hop)
        split = len(self.synthesis_mem) - self.hop
        if split > 0:
            self.synthesis_mem[:split] += x[self.hop : self.hop + split]
        self.synthesis_mem[split:] = x[self.hop + split :]
        return out

    def analysis_full(self, audio: np.ndarray) -> np.ndarray:
        T = len(audio) // self.hop
        specs = np.zeros((T, self.n_freqs), dtype=np.complex64)
        for t in range(T):
            specs[t] = self.analysis(audio[t * self.hop : (t + 1) * self.hop])
        return specs

    def synthesis_full(self, specs: np.ndarray) -> np.ndarray:
        T = specs.shape[0]
        out = np.zeros(T * self.hop, dtype=np.float32)
        for t in range(T):
            out[t * self.hop : (t + 1) * self.hop] = self.synthesis(specs[t])
        return out


# ── Feature extraction (replaces libdf.erb / erb_norm / unit_norm) ───

def erb(specs: np.ndarray, erb_widths: list) -> np.ndarray:
    """ERB band energies: [T, F] complex → [T, nb_erb]. Rust: compute_band_corr + dB."""
    power = (specs.real ** 2 + specs.imag ** 2).astype(np.float32)
    T = specs.shape[0]
    nb_erb = len(erb_widths)
    energy = np.zeros((T, nb_erb), dtype=np.float32)
    bcsum = 0
    for b in range(nb_erb):
        w = erb_widths[b]
        energy[:, b] = power[:, bcsum:bcsum + w].mean(axis=1)
        bcsum += w
    np.log10(energy + 1e-10, out=energy)
    energy *= 10.0
    return energy


def erb_norm(input: np.ndarray, state: np.ndarray, alpha: float):
    """Rust band_mean_norm_erb: state = x*(1-a)+state*a; x = (x-state)/40. In-place."""
    for t in range(input.shape[0]):
        state[:] = input[t] * (1.0 - alpha) + state * alpha
        input[t] = (input[t] - state) / 40.0


def unit_norm(input: np.ndarray, state: np.ndarray, alpha: float):
    """Rust band_unit_norm: state = |x|*(1-a)+state*a; x /= sqrt(state). In-place."""
    for t in range(input.shape[0]):
        x_abs = np.abs(input[t])
        state[:] = x_abs * (1.0 - alpha) + state * alpha
        input[t] /= np.sqrt(state)


def df_features(specs: np.ndarray, erb_widths: list, nb_df: int,
                alpha: float, nb_erb: int) -> Tuple[np.ndarray, np.ndarray]:
    """Extract ERB + complex features matching df/enhance.py df_features().

    Returns:
        feat_erb: [1, 1, T, nb_erb]
        feat_spec: [1, 2, T, nb_df]
    """
    T = specs.shape[0]
    erb_bands = erb(specs, erb_widths)
    erb_state = np.linspace(MEAN_NORM_INIT[0], MEAN_NORM_INIT[1], nb_erb).astype(np.float32)
    erb_norm(erb_bands, erb_state, alpha)
    feat_erb = erb_bands.reshape(1, 1, T, nb_erb)

    cplx = specs[:, :nb_df].copy()
    unit_state = np.linspace(UNIT_NORM_INIT[0], UNIT_NORM_INIT[1], nb_df).astype(np.float32)
    unit_norm(cplx, unit_state, alpha)
    feat_spec = np.stack([cplx.real, cplx.imag], axis=-1).astype(np.float32)
    feat_spec = feat_spec.transpose(2, 0, 1).reshape(1, 2, T, nb_df)

    return feat_erb, feat_spec


# ── ONNX model wrapper (replaces torch nn.Module) ────────────────────

class DfNetwork:
    def __init__(self, model_dir: str):
        opts = ort.SessionOptions()
        opts.intra_op_num_threads = 1
        opts.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL
        self.enc = ort.InferenceSession(f"{model_dir}/enc.onnx", opts,
                                        providers=["CPUExecutionProvider"])
        self.erb_dec = ort.InferenceSession(f"{model_dir}/erb_dec.onnx", opts,
                                            providers=["CPUExecutionProvider"])
        self.df_dec = ort.InferenceSession(f"{model_dir}/df_dec.onnx", opts,
                                           providers=["CPUExecutionProvider"])

    def run_encoder(self, feat_erb, feat_spec):
        return self.enc.run(None, {"feat_erb": feat_erb, "feat_spec": feat_spec})

    def run_erb_decoder(self, emb, e3, e2, e1, e0):
        return self.erb_dec.run(None, {"emb": emb, "e3": e3, "e2": e2, "e1": e1, "e0": e0})[0]

    def run_df_decoder(self, emb, c0):
        return self.df_dec.run(None, {"emb": emb, "c0": c0})[0]


# ── Stage control (tract.rs:658-672) ──────────────────────────────────

MIN_DB_THRESH = -15.0
MAX_DB_ERB_THRESH = 35.0
MAX_DB_DF_THRESH = 35.0


def apply_stages(lsnr: float) -> Tuple[bool, bool, bool]:
    if lsnr < MIN_DB_THRESH:
        return False, True, False
    elif lsnr > MAX_DB_ERB_THRESH:
        return False, False, False
    elif lsnr > MAX_DB_DF_THRESH:
        return True, False, False
    else:
        return True, False, True


# ── Apply gains / post-filter ─────────────────────────────────────────

def apply_band_gains(spec: np.ndarray, gains: np.ndarray, erb_widths: list):
    bcsum = 0
    for b, w in enumerate(erb_widths):
        spec[bcsum:bcsum + w] *= gains[b]
        bcsum += w


def post_filter(noisy: np.ndarray, enh: np.ndarray, beta: float):
    beta_p1 = beta + 1.0
    eps = 1e-12
    g = np.abs(enh) / (np.abs(noisy) + eps)
    g = np.clip(g, eps, 1.0)
    g_sin = g * np.sin(np.pi * g / 2.0)
    g_sin = np.maximum(g_sin, eps)
    pf = beta_p1 * g / (1.0 + beta * (g / g_sin) ** 2)
    pf /= g
    enh *= pf


# ── Core enhance function ─────────────────────────────────────────────

def enhance(
    df_state: DFState,
    network: DfNetwork,
    audio: np.ndarray,
    p: DfParams,
    atten_lim_db: Optional[float] = None,
    post_filter_flag: bool = False,
    pf_beta: float = 0.02,
) -> np.ndarray:
    """Enhance audio using ONNX models. Replaces torch-based enhance()."""
    alpha = p.calc_norm_alpha()
    n_freqs = p.n_freqs()
    hop = p.hop_size
    nb_erb = p.nb_erb
    nb_df = p.nb_df
    df_order = p.df_order
    conv_lookahead = p.conv_lookahead
    lookahead = p.lookahead()

    # Attenuation limit
    lim = abs(atten_lim_db) if atten_lim_db is not None else 100.0
    if lim >= 100.0:
        atten_lim = -1.0
    elif lim < 0.01:
        atten_lim = 1.0
    else:
        atten_lim = 10.0 ** (-lim / 20.0)

    # Pad to compensate STFT delay
    orig_len = len(audio)
    audio = np.pad(audio, (0, p.fft_size))

    # STFT
    specs = df_state.analysis_full(audio)  # [T, F] complex
    T = specs.shape[0]
    specs_noisy = specs.copy()

    # Features
    feat_erb, feat_spec = df_features(specs, df_state.erb_widths, nb_df, alpha, nb_erb)

    # ONNX inference (batch all frames)
    enc_out = network.run_encoder(feat_erb, feat_spec)
    e0, e1, e2, e3, emb, c0, lsnr_out = enc_out
    lsnr = lsnr_out.reshape(-1)

    m = network.run_erb_decoder(emb, e3, e2, e1, e0)
    mask_gains = m.reshape(T, nb_erb)

    coefs = network.run_df_decoder(emb, c0)
    df_coefs = coefs.reshape(T, nb_df, df_order * 2)

    # Apply mask + deep filtering + post-filter (per frame)
    out_specs = specs_noisy.copy()

    for t in range(T):
        apply_gains, apply_gain_zeros, apply_df = apply_stages(lsnr[t])

        if apply_gains:
            apply_band_gains(out_specs[t], mask_gains[t], df_state.erb_widths)
        elif apply_gain_zeros:
            out_specs[t] = 0

        if apply_df:
            out_specs[t, :nb_df] = 0
            for i in range(df_order):
                src_idx = t - df_order + 1 + i
                if src_idx < 0:
                    continue
                for f in range(nb_df):
                    c = complex(df_coefs[t, f, i * 2], df_coefs[t, f, i * 2 + 1])
                    out_specs[t, f] += specs_noisy[src_idx, f] * c

        noisy_idx = max(0, t - lookahead)
        spec_noisy = specs_noisy[noisy_idx]

        if apply_gains and post_filter_flag:
            post_filter(spec_noisy, out_specs[t], pf_beta)

        if 0.0 < atten_lim < 1.0:
            out_specs[t] = out_specs[t] * (1 - atten_lim) + spec_noisy * atten_lim

    # ISTFT
    df_state.reset()
    output = df_state.synthesis_full(out_specs)

    # Remove delay compensation
    d = p.fft_size - hop
    output = output[d : orig_len + d]

    return output


# ── init_df (replaces torch/libdf based init) ─────────────────────────

def init_df(
    model_base_dir: str,
    post_filter: bool = False,
) -> Tuple[DfParams, DFState, DfNetwork, str]:
    """Initialize ONNX inference. Returns (params, df_state, network, suffix)."""
    config_path = os.path.join(model_base_dir, "config.ini")
    if not os.path.isfile(config_path):
        raise FileNotFoundError(f"config.ini not found in {model_base_dir}")

    p = DfParams()
    load_config(config_path, p)

    df_state = DFState(p)
    network = DfNetwork(model_base_dir)

    suffix = os.path.basename(os.path.abspath(model_base_dir))
    if post_filter:
        suffix += "_pf"

    logger.info(f"Loaded ONNX models from {model_base_dir}")
    logger.info(f"  sr={p.sr} fft_size={p.fft_size} hop_size={p.hop_size} "
                f"nb_erb={p.nb_erb} nb_df={p.nb_df} conv_ch={p.conv_ch}")
    return p, df_state, network, suffix


# ── CLI ───────────────────────────────────────────────────────────────

def main(args):
    p, df_state, network, suffix = init_df(
        args.model_base_dir,
        post_filter=args.pf,
    )

    suffix = suffix if args.suffix else None
    if args.output_dir is None:
        args.output_dir = "."
    elif not os.path.isdir(args.output_dir):
        os.mkdir(args.output_dir)

    if args.noisy_dir is not None:
        if len(args.noisy_audio_files) > 0:
            logger.error("Only one of `noisy_audio_files` or `noisy_dir` arguments are supported.")
            exit(1)
        input_files = glob.glob(args.noisy_dir + "/*")
    else:
        assert len(args.noisy_audio_files) > 0, "No audio files provided"
        input_files = args.noisy_audio_files

    n_samples = len(input_files)
    for i, file in enumerate(input_files):
        if not os.path.isfile(file):
            logger.warning(f"File not found: {file}. Skipping...")
            continue

        progress = (i + 1) / n_samples * 100
        fn = os.path.basename(file)
        p_str = f"{progress:2.0f}% | " if n_samples > 1 else ""

        # Load audio
        audio, orig_sr, model_sr = load_audio(file, p.sr)

        # Enhance
        t0 = time.time()
        enhanced = enhance(
            df_state, network, audio, p,
            atten_lim_db=args.atten_lim,
            post_filter_flag=args.pf,
        )
        t1 = time.time()
        t_audio = len(enhanced) / p.sr
        rtf = (t1 - t0) / t_audio
        logger.info(f"{p_str}Enhanced '{fn}' in {t1-t0:.3f}s / {t_audio:.2f}s (RTF={rtf:.3f})")

        # Save (resample back to original sr)
        if orig_sr != model_sr:
            enhanced = resample_np(enhanced, model_sr, orig_sr)
        out_path = os.path.join(args.output_dir, fn)
        if suffix:
            name, ext = os.path.splitext(fn)
            out_path = os.path.join(args.output_dir, f"{name}_{suffix}{ext}")
        save_audio(out_path, enhanced, orig_sr)
        logger.info(f"  Saved: {out_path}")


# ── Streaming processor (chunk-based real-time inference) ─────────────

class StreamingDeepFilterNet:
    """Stateful chunk-by-chunk processor for real-time / streaming audio.

    Maintains STFT overlap state and normalization history across calls.
    Each call to `process_chunk()` consumes exactly `chunk_samples` raw PCM
    samples and returns the same number of enhanced samples (with initial
    latency equal to `fft_size` samples).

    Typical usage::

        sr = 48000
        chunk_ms = 20  # 20 ms chunks
        chunk_samples = int(sr * chunk_ms / 1000)  # 960 @ 48 kHz
        sp = StreamingDeepFilterNet(model_dir, atten_lim_db=40.0)
        while True:
            buf = read_from_mic(chunk_samples)          # float32 mono
            out = sp.process_chunk(buf)
            play(out)
    """

    def __init__(
        self,
        model_base_dir: str,
        atten_lim_db: Optional[float] = None,
        post_filter_flag: bool = False,
        pf_beta: float = 0.02,
    ):
        self.p, self.df_state, self.network, _ = init_df(model_base_dir)
        self.atten_lim_db = atten_lim_db
        self.post_filter_flag = post_filter_flag
        self.pf_beta = pf_beta

        p = self.p
        self.alpha = p.calc_norm_alpha()
        self.nb_erb = p.nb_erb
        self.nb_df = p.nb_df
        self.df_order = p.df_order
        self.lookahead = p.lookahead()
        self.hop = p.hop_size

        # Persistent norm states (init once, updated per frame)
        self.erb_state = np.linspace(
            MEAN_NORM_INIT[0], MEAN_NORM_INIT[1], self.nb_erb
        ).astype(np.float32)
        self.unit_state = np.linspace(
            UNIT_NORM_INIT[0], UNIT_NORM_INIT[1], self.nb_df
        ).astype(np.float32)

        # Ring buffer for DF coefs: stores past df_order frames of complex coefs
        self._coef_history: list = [np.zeros((self.nb_df, self.df_order * 2),
                                             dtype=np.float32)
                                    for _ in range(self.df_order)]

        # Attenuation limit
        lim = abs(atten_lim_db) if atten_lim_db is not None else 100.0
        if lim >= 100.0:
            self.atten_lim = -1.0
        elif lim < 0.01:
            self.atten_lim = 1.0
        else:
            self.atten_lim = 10.0 ** (-lim / 20.0)

        logger.info(f"StreamingDeepFilterNet ready  "
                     f"(hop={self.hop}, chunk must be multiple of {self.hop})")

    # ------------------------------------------------------------------
    def reset(self):
        """Reset all internal states (call when a new utterance begins)."""
        self.df_state.reset()
        self.erb_state[:] = np.linspace(
            MEAN_NORM_INIT[0], MEAN_NORM_INIT[1], self.nb_erb
        ).astype(np.float32)
        self.unit_state[:] = np.linspace(
            UNIT_NORM_INIT[0], UNIT_NORM_INIT[1], self.nb_df
        ).astype(np.float32)
        self._coef_history = [np.zeros((self.nb_df, self.df_order * 2),
                                       dtype=np.float32)
                              for _ in range(self.df_order)]

    # ------------------------------------------------------------------
    def process_chunk(self, pcm: np.ndarray) -> np.ndarray:
        """Process one chunk of PCM samples (float32, mono, 0–1 range).

        Args:
            pcm: 1-D float32 array whose length is a multiple of hop_size.

        Returns:
            Enhanced audio of the same length as *pcm*.
        """
        hop = self.hop
        assert len(pcm) % hop == 0, \
            f"chunk length {len(pcm)} is not a multiple of hop_size {hop}"
        T = len(pcm) // hop

        # ── analysis (STFT) ──
        specs = np.zeros((T, self.df_state.n_freqs), dtype=np.complex64)
        for t in range(T):
            specs[t] = self.df_state.analysis(pcm[t * hop: (t + 1) * hop])

        specs_noisy = specs.copy()

        # ── features ──
        feat_erb, feat_spec = df_features(
            specs, self.df_state.erb_widths, self.nb_df, self.alpha, self.nb_erb)

        # ── encoder ──
        enc_out = self.network.run_encoder(feat_erb, feat_spec)
        e0, e1, e2, e3, emb, c0, lsnr_out = enc_out
        lsnr = lsnr_out.reshape(-1)

        # ── decoders ──
        m = self.network.run_erb_decoder(emb, e3, e2, e1, e0)
        mask_gains = m.reshape(T, self.nb_erb)

        coefs = self.network.run_df_decoder(emb, c0)
        df_coefs = coefs.reshape(T, self.nb_df, self.df_order * 2)

        # ── per-frame enhance + synthesis ──
        out = np.zeros(T * hop, dtype=np.float32)

        for t in range(T):
            # Push new coefs into ring buffer (oldest is at index 0)
            self._coef_history.pop(0)
            self._coef_history.append(df_coefs[t].copy())

            apply_gains, apply_gain_zeros, apply_df = apply_stages(lsnr[t])

            spec_out = specs_noisy[t].copy()

            if apply_gains:
                apply_band_gains(spec_out, mask_gains[t], self.df_state.erb_widths)
            elif apply_gain_zeros:
                spec_out[:] = 0

            if apply_df:
                spec_out[:self.nb_df] = 0
                for i in range(self.df_order):
                    hist_idx = self.df_order - 1 - i  # most recent at [-1]
                    src_idx = t - i
                    if src_idx < 0:
                        continue
                    cplx_coefs = (self._coef_history[hist_idx][:, 0]
                                  + 1j * self._coef_history[hist_idx][:, 1])
                    spec_out[:self.nb_df] += specs_noisy[src_idx, :self.nb_df] * cplx_coefs

            if apply_gains and self.post_filter_flag:
                noisy_idx = max(0, t - self.lookahead)
                post_filter(specs_noisy[noisy_idx], spec_out, self.pf_beta)

            if 0.0 < self.atten_lim < 1.0:
                noisy_idx = max(0, t - self.lookahead)
                spec_out = spec_out * (1 - self.atten_lim) + specs_noisy[noisy_idx] * self.atten_lim

            out[t * hop: (t + 1) * hop] = self.df_state.synthesis(spec_out)

        return out

    # ------------------------------------------------------------------
    def process_file(self, audio_path: str, output_path: Optional[str] = None) -> str:
        """Convenience: stream-process a full WAV file in chunk-sized steps.

        Returns the path of the saved output file.
        """
        audio, orig_sr, _ = load_audio(audio_path, self.p.sr)
        hop = self.hop
        # Pad so that last chunk is complete
        pad_len = (hop - len(audio) % hop) % hop
        if pad_len:
            audio = np.pad(audio, (0, pad_len))

        self.reset()
        enhanced = np.empty_like(audio)
        n_chunks = len(audio) // hop
        for i in range(n_chunks):
            enhanced[i * hop: (i + 1) * hop] = self.process_chunk(
                audio[i * hop: (i + 1) * hop])

        # Trim padding
        enhanced = enhanced[:len(audio) - pad_len] if pad_len else enhanced

        if output_path is None:
            base, ext = os.path.splitext(audio_path)
            output_path = f"{base}_streamed{ext}"
        if orig_sr != self.p.sr:
            enhanced = resample_np(enhanced, self.p.sr, orig_sr)
        save_audio(output_path, enhanced, orig_sr)
        logger.info(f"Saved streamed output: {output_path}")
        return output_path


# ── Streaming demo ─────────────────────────────────────────────────────

def demo_streaming(model_dir: str, audio_path: Optional[str] = None,
                   chunk_ms: int = 20, atten_lim_db: float = 40.0):
    """Demo: process audio in fixed-size chunks, simulating real-time capture.

    When *audio_path* is given, streams the file chunk-by-chunk (simulating
    mic input).  Otherwise generates a 3-second synthetic tone for testing.

    Args:
        model_dir:    Path to ONNX model directory.
        audio_path:   WAV file to stream (None → synthetic test tone).
        chunk_ms:     Chunk duration in milliseconds (default 20 ms).
        atten_lim_db: Attenuation limit in dB.
    """
    p_init, _, _, _ = init_df(model_dir)
    sr = p_init.sr
    chunk_samples = int(sr * chunk_ms / 1000)
    hop = p_init.hop_size
    assert chunk_samples % hop == 0, \
        f"chunk_ms={chunk_ms} → {chunk_samples} samples, not a multiple of hop={hop}"

    sp = StreamingDeepFilterNet(model_dir, atten_lim_db=atten_lim_db)

    if audio_path and os.path.isfile(audio_path):
        audio, orig_sr, _ = load_audio(audio_path, sr)
        source_desc = audio_path
    else:
        # Synthetic: 440 Hz sine + white noise
        duration_s = 3.0
        t = np.linspace(0, duration_s, int(sr * duration_s), dtype=np.float32)
        audio = 0.3 * np.sin(2 * np.pi * 440 * t) + 0.2 * np.random.randn(len(t)).astype(np.float32)
        source_desc = "synthetic 440 Hz tone + noise"

    # Pad to chunk boundary
    pad_len = (chunk_samples - len(audio) % chunk_samples) % chunk_samples
    if pad_len:
        audio = np.pad(audio, (0, pad_len))

    logger.info(f"=== Streaming demo ===")
    logger.info(f"  Source   : {source_desc}")
    logger.info(f"  SR       : {sr}")
    logger.info(f"  Chunk    : {chunk_ms} ms = {chunk_samples} samples")
    logger.info(f"  Duration : {len(audio) / sr:.2f}s  "
                f"({len(audio) // chunk_samples} chunks)")

    sp.reset()
    out_chunks = []
    t_total_start = time.time()
    rt_latency_sum = 0.0

    for idx in range(len(audio) // chunk_samples):
        chunk = audio[idx * chunk_samples: (idx + 1) * chunk_samples]
        t0 = time.time()
        enhanced_chunk = sp.process_chunk(chunk)
        t1 = time.time()

        out_chunks.append(enhanced_chunk)
        chunk_dur = chunk_samples / sr
        proc_time = t1 - t0
        rt_latency_sum += proc_time

        if idx % 50 == 0:
            rtf = proc_time / chunk_dur
            logger.info(f"  [{idx:5d}] chunk {chunk_ms}ms | "
                         f"proc {proc_time*1000:6.2f}ms | RTF {rtf:.3f}")

    enhanced = np.concatenate(out_chunks)[:len(audio) - pad_len] if pad_len else np.concatenate(out_chunks)
    t_total = time.time() - t_total_start

    logger.info(f"  ── Done ──")
    logger.info(f"  Total chunks  : {len(audio) // chunk_samples}")
    logger.info(f"  Total proc    : {t_total:.3f}s")
    logger.info(f"  Avg chunk     : {rt_latency_sum / (len(audio) // chunk_samples) * 1000:.2f} ms")
    logger.info(f"  Overall RTF   : {t_total / (len(audio) / sr):.3f}")

    out_path = os.path.join(".", "streaming_demo_output.wav")
    save_audio(out_path, enhanced, sr)
    logger.info(f"  Output saved  : {out_path}")


def run():
    # If first arg is "stream", use streaming mode; otherwise batch mode.
    import sys
    if len(sys.argv) > 1 and sys.argv[1] == "stream":
        parser = argparse.ArgumentParser(
            description="DeepFilterNet streaming demo")
        parser.add_argument("command", choices=["stream"])
        parser.add_argument(
            "--model-base-dir", "-m", type=str, required=True,
            help="Model directory containing ONNX models and config.ini")
        parser.add_argument("--audio", "-i", type=str, default=None,
                            help="Input WAV (omit for synthetic test tone)")
        parser.add_argument("--chunk-ms", type=int, default=20,
                            help="Chunk size in ms (default 20, must be multiple of hop)")
        parser.add_argument("--atten-lim", "-a", type=float, default=40.0)
        args = parser.parse_args()
        demo_streaming(
            args.model_base_dir,
            audio_path=args.audio,
            chunk_ms=args.chunk_ms,
            atten_lim_db=args.atten_lim,
        )
    else:
        # Batch mode (backward-compatible with original CLI)
        parser = argparse.ArgumentParser(
            description="DeepFilterNet ONNX enhancement (no libdf/torch dependency)")
        parser.add_argument(
            "--model-base-dir", "-m", type=str, required=True,
            help="Model directory containing ONNX models (enc.onnx, erb_dec.onnx, df_dec.onnx) and config.ini")
        parser.add_argument("--pf", help="Enable post-filter", action="store_true")
        parser.add_argument("--output-dir", "-o", type=str, default=None,
                            help="Output directory for enhanced audio files")
        parser.add_argument("--atten-lim", "-a", type=float, default=None,
                            help="Attenuation limit in dB")
        parser.add_argument("noisy_audio_files", type=str, nargs="*",
                            help="Noisy audio files to enhance")
        parser.add_argument("--noisy-dir", "-i", type=str, default=None,
                            help="Input directory containing noisy audio files")
        parser.add_argument("--no-suffix", action="store_false", dest="suffix",
                            help="Don't add the model suffix to enhanced audio files")
        args = parser.parse_args()
        main(args)


if __name__ == "__main__":
    run()

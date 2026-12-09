"""
AEC (Acoustic Echo Cancellation) 处理脚本
==========================================
文件: TASK_TUNIING-MIC-2-with_voip.pcm_01.wav
- 第 1 通道 (ch0): MIC 录制 (近端 + 回声)
- 第 2 通道 (ch1): Speaker 喇叭信号 (远端参考)
- 录制环境: 隔音室

支持的 AEC 方法:
  lms        - Least Mean Squares (需极小步长, 仅作基线对比)
  nlms       - Normalized LMS (默认)
  apa        - Affine Projection Algorithm (多阶投影, 收敛快)
  rls        - Recursive Least Squares
  kalman     - Kalman 滤波器
  kalman2    - Kalman 变体 (P/Q 放大, 收敛更快)
  kalman_res - Kalman + 频域残留回声抑制 (RES)

设置 AEC_METHOD 选择方法, AEC_METHOD="all" 运行全部对比
计算 EC 抑制比 (Echo Cancellation Suppression Ratio)
"""
import os
import sys
import numpy as np
import wave
import struct
import matplotlib
from numba import njit

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from pathlib import Path

# 设置中文字体
# plt.rcParams['font.sans-serif'] = ['SimHei', 'Microsoft YaHei', 'DejaVu Sans']
# plt.rcParams['axes.unicode_minus'] = False

# ──────────────────── 参数 ────────────────────
# 优先在脚本目录查找, 否则在工作目录查找
_SCRIPT_DIR = Path(__file__).parent
_CWD = Path.cwd()

_CANDIDATE = _SCRIPT_DIR / "TASK_TUNIING-MIC-2-with_voip.pcm_01.wav"
WAV_PATH = _CANDIDATE if _CANDIDATE.exists() else _CWD / "TASK_TUNIING-MIC-2-with_voip.pcm_01.wav"
WAV_PATH = sys.argv[1] if sys.argv.__len__() > 1 else WAV_PATH
OUTPUT_WAV = Path(__file__).parent / "aec_output.wav"
FIG_PATH = Path(__file__).parent / "aec_result.png"

print( WAV_PATH )

FILTER_LEN_MS = 16  # 自适应滤波器长度 (ms)

# AEC 方法选择: "all"  nlms, apa, rls, kalman, kalman2, kalman_res
AEC_METHOD = "kalman"
DELAY_SAMPLES = 78  # 手动补偿扬声器→麦克风传播延迟 (samples)
AUTO_DELAY_ESTIMATE = True  # True: 基于 DOA/互相关自动估计延迟; False: 使用 DELAY_SAMPLES


# 各方法最优默认参数 (mu, eps)
# LMS 无归一化, mu 需远小于 NLMS; APA/RLS/Kalman 有自己的自适应机制
_METHOD_PARAMS = {
    "lms":        {"arg1": 2e-7,  "arg2": 0.0}, # arg1 = mu, arg2 = eps
    "nlms":       {"arg1": 0.40,  "arg2": 1e-8}, # arg1 = mu, arg2 = eps
    "apa":        {"arg1": 0.99,  "arg2": 14}, # arg1 = mu, arg2 = P_order
    "rls":        {"arg1": 0.999,   "arg2": 0.01}, # arg1 = lmbd, arg2 = delta
    "kalman":     {"arg1": 1e-4 * 1e4,   "arg2": 0.0}, # arg1 = sgm2v, arg2 unused
    "kalman2":    {"arg1": 1e-4 * 1e4,   "arg2": 0.0}, # arg1 = sgm2v, arg2 unused
    "kalman_res": {"arg1":        1e4,   "arg2": 0.0}, # arg1 = sgm2v, arg2 unused
}

# ──────────────────── 读取 WAV ────────────────────
def load_wav(path: Path):
    with wave.open(str(path), "rb") as wf:
        sr = wf.getframerate()
        n_ch = wf.getnchannels()
        raw = wf.readframes(wf.getnframes())
    samples = np.frombuffer(raw, dtype=np.int16).reshape(-1, n_ch)
    mic = samples[:, 0].astype(np.float64)  # MIC 信号
    ref = samples[:, 1].astype(np.float64)  # Speaker 参考
    return mic, ref, sr


def save_wav(path: Path, data: np.ndarray, sr: int):
    """将 float64 信号保存为 16-bit WAV"""
    data = np.clip(data, -32768, 32767).astype(np.int16)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(data.tobytes())


def load_wts(path: Path) -> dict:
    """从bin文件读取算法权重"""
    return np.load(path, allow_pickle=True).item()

def save_wts(path: Path, data_map):
    """将 data_map 算法权重保存到bin文件"""
    with open(path, "wb") as f:
        np.save(f, data_map)

# ──────────────────── DOA 延迟估计 (基于互相关) ────────────────────
def estimate_delay_doa(mic: np.ndarray, ref: np.ndarray, sr: int,
                       max_delay_ms: float = 100.0, windows: int = 1024) -> int:
    """
    基于广义互相关 (GCC-PHAT) 估计扬声器→麦克风传播延迟
    原理: 计算 mic 与 ref 的互相关, 峰值位置即为延迟样本数

    参数:
      mic       : 麦克风信号
      ref       : 扬声器参考信号
      sr        : 采样率
      max_delay_ms: 最大搜索延迟 (ms), 限制在合理物理范围内

    返回:
      delay_samples: 估计的延迟 (samples), 非负
    """
    max_delay = int(max_delay_ms / 1000.0 * sr)

    # 确保长度一致
    n = min(len(mic), len(ref))
    mic_seg = mic[:n]
    ref_seg = ref[:n]

    # FFT 长度 (补零提高分辨率)
    n_fft = 2 ** int(np.ceil(np.log2(2 * n)))

    # 互相关: R_mic_ref[k] = IFFT( FFT(mic) * conj(FFT(ref)) )
    MIC = np.fft.rfft(mic_seg[: windows], n=n_fft)
    REF = np.fft.rfft(ref_seg[: windows], n=n_fft)

    # 广义互相关 PHAT 加权 (增强峰值锐度)
    cross_spectrum = MIC * np.conj(REF)
    magnitude = np.abs(cross_spectrum) + 1e-12
    cross_phat = cross_spectrum / magnitude  # PHAT 权重

    # 逆变换得到互相关函数
    corr = np.fft.irfft(cross_phat, n=n_fft)

    # 只搜索 [0, max_delay] 范围 (扬声器→麦克风延迟为正)
    corr_search = corr[:max_delay + 1]
    delay_samples = int(np.argmax(corr_search))

    # 绘制 cross_spectrum 互相关矩阵
    print( corr_search.shape, corr_search.max(), corr_search[:80] * 100)

    # 打印诊断信息
    peak_val = corr_search[delay_samples]
    print(f"[DOA] 互相关峰值: {peak_val:.4f}, 估计延迟: {delay_samples} samples "
          f"({delay_samples / sr * 1000:.2f} ms)")

    return delay_samples


# ──────────────────── NLMS 自适应滤波器 ────────────────────
def nlms_aec(mic: np.ndarray, ref: np.ndarray, filter_len: int,
    mu: float, eps: float, ws:dict=None) -> tuple:
    """
    NLMS 回声消除
    返回:
      out  : AEC 输出 (误差信号, 即消除回声后的近端)
      echo_est : 估计的回声分量
      w    : 最终滤波器系数
    """
    n = len(mic)
    print(ws)
    w = np.zeros(filter_len) if ws is None else ws[0]
    out = np.zeros(n)
    echo_est = np.zeros(n)

    for i in range(filter_len, n):
        x = ref[i - filter_len:i][::-1]  # 参考信号段
        echo_est[i] = np.dot(w, x)
        out[i] = mic[i] - echo_est[i]
        norm = np.dot(x, x) + eps
        if not ws:
            w += mu * out[i] * x / norm

    return out, echo_est, (w, )


# ──────────────────── LMS 自适应滤波器 ────────────────────
def lms_aec(mic: np.ndarray, ref: np.ndarray, filter_len: int,
            mu: float = 0.1, eps: float = 0.0, ws: dict = None) -> tuple:
    """
    LMS 回声消除
    """
    n = min(len(mic), len(ref))
    u = np.zeros(filter_len) if ws is None else ws[0]
    w = np.zeros(filter_len) if ws is None else ws[1]
    out = np.zeros(n)
    echo_est = np.zeros(n)

    for i in range(filter_len, n):
        u[1:] = u[:-1]
        u[0] = ref[i]
        echo_est[i] = np.dot(u, w)
        out[i] = mic[i] - echo_est[i]
        if not ws:
            w = w + mu * out[i] * u

    # 补齐长度
    if n < len(mic):
        pad = len(mic) - n
        out = np.concatenate([out, np.zeros(pad)])
        echo_est = np.concatenate([echo_est, np.zeros(pad)])

    return out, echo_est, (w, u)


# ──────────────────── APA 自适应滤波器 ────────────────────
@njit(cache=True)
def _apa_core(mic, ref, M, P_order, mu, wts=None):
    """APA 内核 (Numba JIT 编译) — Affine Projection Algorithm"""
    n = min(len(mic), len(ref))

    # wts 仅作热启动初始化 (copy, 避免原地修改调用方数组), 之后正常自适应。
    # 注意: 不能每拍向快照收缩 —— mu=0.99 时 w_snap 会成为递推的吸引子,
    # 滤波器失去积分能力, ERLE 从 ~53dB 崩塌到 ~12dB (实测)。
    if wts is not None:
        w = wts[0].copy()
        u = wts[1].copy()
    else:
        w = np.zeros(M)
        u = np.zeros(M)

    # A: M×P 参考信号矩阵, D: P×1 期望信号向量
    A = np.zeros((M, P_order))
    D = np.zeros(P_order)
    out = np.zeros(n)
    echo_est = np.zeros(n)
    alpha = np.eye(P_order) * 1e-2  # 正则化矩阵, 防止奇异

    for i in range(M, n):
        # 更新参考信号向量 (shift register)
        for j in range(M - 1, 0, -1):
            u[j] = u[j - 1]
        u[0] = ref[i]

        # 更新 APA 矩阵: 将新列推入 A, 新样本推入 D
        for j in range(P_order - 1, 0, -1):
            for k in range(M):
                A[k, j] = A[k, j - 1]
            D[j] = D[j - 1]
        for k in range(M):
            A[k, 0] = u[k]
        D[0] = mic[i]

        # 误差向量: e = D - A^T @ w
        e_vec = np.empty(P_order)
        for j in range(P_order):
            s = 0.0
            for k in range(M):
                s += A[k, j] * w[k]
            e_vec[j] = D[j] - s

        # delta = (A^T @ A + alpha)^{-1} @ e_vec
        # 先算 AtA = A^T @ A + alpha
        AtA = np.zeros((P_order, P_order))
        for j in range(P_order):
            for k in range(P_order):
                s = 0.0
                for m_idx in range(M):
                    s += A[m_idx, j] * A[m_idx, k]
                AtA[j, k] = s
            AtA[j, j] += alpha[j, j]

        # 解 AtA @ delta = e_vec  (Gauss elimination)
        # 拷贝增广矩阵
        aug = np.zeros((P_order, P_order + 1))
        for j in range(P_order):
            for k in range(P_order):
                aug[j, k] = AtA[j, k]
            aug[j, P_order] = e_vec[j]

        # 前向消元
        for col in range(P_order):
            # 选主元
            max_val = abs(aug[col, col])
            max_row = col
            for row in range(col + 1, P_order):
                if abs(aug[row, col]) > max_val:
                    max_val = abs(aug[row, col])
                    max_row = row
            # 交换行
            if max_row != col:
                for k in range(P_order + 1):
                    tmp = aug[col, k]
                    aug[col, k] = aug[max_row, k]
                    aug[max_row, k] = tmp
            pivot = aug[col, col]
            if abs(pivot) < 1e-12:
                pivot = 1e-12  # 避免除零
            # 消元
            for row in range(col + 1, P_order):
                factor = aug[row, col] / pivot
                for k in range(col, P_order + 1):
                    aug[row, k] -= factor * aug[col, k]

        # 回代
        delta = np.zeros(P_order)
        for j in range(P_order - 1, -1, -1):
            s = aug[j, P_order]
            for k in range(j + 1, P_order):
                s -= aug[j, k] * delta[k]
            pivot = aug[j, j]
            if abs(pivot) < 1e-12:
                pivot = 1e-12
            delta[j] = s / pivot

        # w += mu * A @ delta  (正常自适应; 双讲时靠 mu 与 AtA 正则化约束发散)
        for j in range(M):
            s = 0.0
            for k in range(P_order):
                s += A[j, k] * delta[k]
            w[j] += mu * s

        echo_est[i] = 0.0
        for j in range(M):
            echo_est[i] += w[j] * u[j]
        out[i] = mic[i] - echo_est[i]

    return out, echo_est, (w, u)


def apa_aec(mic: np.ndarray, ref: np.ndarray, filter_len: int,
            mu: float = 0.3, P: int = 4, ws=None) -> tuple:
    """
    APA (Affine Projection Algorithm) 回声消除 (Numba 加速)
    P: 投影阶数 (affine projection order), 默认 4
    """
    mic_f = np.ascontiguousarray(mic, dtype=np.float64)
    ref_f = np.ascontiguousarray(ref, dtype=np.float64)
    out, echo_est, ws = _apa_core(mic_f, ref_f, filter_len, P, mu, ws)
    if len(mic) > len(out):
        pad = len(mic) - len(out)
        out = np.concatenate([out, np.zeros(pad)])
        echo_est = np.concatenate([echo_est, np.zeros(pad)])
    return out, echo_est, ws


# ──────────────────── RLS 自适应滤波器 ────────────────────
@njit(cache=True)
def _rls_core(mic, ref, M, lmbd, delta, wts=None):
    """RLS 内核 (Numba JIT 编译, O(M²)/sample)"""
    n = min(len(mic), len(ref))
    lmbd_inv = 1.0 / lmbd
    u = np.zeros(M)
    # wts 仅作热启动初始化 (copy), 之后正常自适应 (与 APA 一致)
    if wts is not None:
        w = wts[0].copy()
    else:
        w = np.zeros(M)
    P = np.eye(M) * delta
    out = np.zeros(n)
    echo_est = np.zeros(n)

    for i in range(M, n):
        for j in range(M - 1, 0, -1):
            u[j] = u[j - 1]
        u[0] = ref[i]
        s = 0.0
        for j in range(M):
            s += w[j] * u[j]
        echo_est[i] = s
        out[i] = mic[i] - s
        # r = P @ u
        r = np.dot(P, u)
        # g = r / (lmbd + u·r)
        g = r / (lmbd + np.dot(u, r))
        # w += out[i] * g
        for j in range(M):
            w[j] += out[i] * g[j]
        # P = lmbd_inv * (P - g ⊗ (u·P))
        uP = np.dot(u, P)
        for j in range(M):
            for k in range(M):
                P[j, k] = lmbd_inv * (P[j, k] - g[j] * uP[k])

    return out, echo_est, w


def rls_aec(mic: np.ndarray, ref: np.ndarray,
            filter_len: int, lmbd: float = 0.999, delta: float = 0.01,
            ws=None) -> tuple:
    """RLS 回声消除 (Numba 加速)"""
    mic_f = np.ascontiguousarray(mic, dtype=np.float64)
    ref_f = np.ascontiguousarray(ref, dtype=np.float64)
    out, echo_est, w = _rls_core(mic_f, ref_f, filter_len, lmbd, delta, ws)
    if len(mic) > len(out):
        pad = len(mic) - len(out)
        out = np.concatenate([out, np.zeros(pad)])
        echo_est = np.concatenate([echo_est, np.zeros(pad)])
    return out, echo_est, (w,)


# ──────────────────── Kalman 自适应滤波器 ────────────────────
@njit(cache=True)
def _kalman_core(mic, ref, M, sgm2v, wts=None):
    """Kalman 内核 (Numba JIT 编译, O(M²)/sample)"""
    n = min(len(mic), len(ref))
    u = np.zeros(M)
    # wts 仅作热启动初始化 (copy), 之后正常自适应 (与 APA 一致)
    if wts is not None:
        w = wts[0].copy()
    else:
        w = np.zeros(M)
    Q = np.eye(M) * sgm2v
    P = np.eye(M) * sgm2v
    I_mat = np.eye(M)
    out = np.zeros(n)
    echo_est = np.zeros(n)

    for i in range(M, n):
        for j in range(M - 1, 0, -1):
            u[j] = u[j - 1]
        u[0] = ref[i]
        s = 0.0
        for j in range(M):
            s += w[j] * u[j]
        echo_est[i] = s
        out[i] = mic[i] - s
        R = out[i] * out[i]
        if R < 1e-3:
            R = 1e-3
        # Pn = P + Q
        Pn = P + Q
        r = np.dot(Pn, u)
        K = r / (np.dot(u, r) + R + 1e-10)
        for j in range(M):
            w[j] += K[j] * out[i]
        # P = (I - K⊗u) @ Pn
        for j in range(M):
            for k in range(M):
                I_mat[j, k] = -K[j] * u[k]
            I_mat[j, j] += 1.0
        P = np.dot(I_mat, Pn)
        # 重置 I_mat
        for j in range(M):
            for k in range(M):
                I_mat[j, k] = 0.0
            I_mat[j, j] = 1.0

    return out, echo_est, w


def kalman_aec(mic: np.ndarray, ref: np.ndarray,
               filter_len: int, mu: float = 0.0, eps: float = 0.0,
               sgm2v: float = 1e-4 * 1e4, ws=None) -> tuple:
    """Kalman 回声消除 (Numba 加速)"""
    mic_f = np.ascontiguousarray(mic, dtype=np.float64)
    ref_f = np.ascontiguousarray(ref, dtype=np.float64)
    out, echo_est, w = _kalman_core(mic_f, ref_f, filter_len, sgm2v, ws)
    if len(mic) > len(out):
        pad = len(mic) - len(out)
        out = np.concatenate([out, np.zeros(pad)])
        echo_est = np.concatenate([echo_est, np.zeros(pad)])
    return out, echo_est, (w,)


# ──────────────────── Kalman2 自适应滤波器 ────────────────────
def kalman2_aec(mic: np.ndarray, ref: np.ndarray,
                filter_len: int, mu: float = 0.0, eps: float = 0.0,
                sgm2v: float = 1e-4, ws=None) -> tuple:
    """
    Kalman2 变体: P/Q 放大, 收敛更快
    """
    n = min(len(mic), len(ref))
    u = np.zeros(filter_len)
    # wts 仅作热启动初始化 (copy), 之后正常自适应 (与 APA 一致)
    w = np.zeros(filter_len) if ws is None else ws[0].copy()
    P = np.eye(filter_len) * 0.1
    Q = np.eye(filter_len) * 1e-2
    I = np.eye(filter_len)
    out = np.zeros(n)
    echo_est = np.zeros(n)

    for i in range(filter_len, n):
        u[1:] = u[:-1]
        u[0] = ref[i]
        echo_est[i] = np.dot(u, w)
        out[i] = mic[i] - echo_est[i]
        R = max(out[i] ** 2, 1e-3)
        Pn = P + Q
        r = np.dot(Pn, u)
        K = r / (np.dot(u, r) + R + 1e-10)
        w = w + np.dot(K, out[i])
        P = np.dot(I - np.outer(K, u), Pn)

    if n < len(mic):
        pad = len(mic) - n
        out = np.concatenate([out, np.zeros(pad)])
        echo_est = np.concatenate([echo_est, np.zeros(pad)])

    return out, echo_est, (w,)


# ──────────────────── 残留回声抑制 (RES) ────────────────────
def residual_echo_suppression(x_spectrum: np.ndarray, e_spectrum: np.ndarray,
                              beta: float = 0.1) -> np.ndarray:
    """
    频域残留回声抑制
    x_spectrum: 远端参考频域
    e_spectrum: 线性EC输出频域 (含残留回声)
    beta: 抑制强度, 越小压得越狠 (0.05~0.2)
    """
    P_x = np.abs(x_spectrum) ** 2
    P_e = np.abs(e_spectrum) ** 2 + 1e-6
    gain = 1.0 - beta * P_x / P_e
    gain = np.clip(gain, 0.01, 1.0)
    return e_spectrum * gain


# ──────────────────── Kalman + RES ────────────────────
def kalman_res_aec(mic: np.ndarray, ref: np.ndarray,
                   filter_len: int, mu: float = 0.0, eps: float = 0.0,
                   ws=None) -> tuple:
    """
    Kalman 线性EC + 频域残留回声抑制 (RES)
    """
    # Step 1: 线性 Kalman 回声消除
    e_linear, _, wts_k = kalman_aec(mic, ref, filter_len, sgm2v=1e-4, ws=ws)
    w = wts_k[0]

    # Step 2: 分帧 + 频域 RES
    frame_len = min(filter_len, 256)
    if frame_len < 64:
        frame_len = 64
    hop = frame_len // 2
    n = len(e_linear)
    n_frames = (n - frame_len) // hop + 1

    out = np.zeros(n, dtype=np.complex128)
    window = np.hanning(frame_len)

    for i in range(n_frames):
        idx = i * hop
        x_frm = ref[idx:idx + frame_len] * window
        e_frm = e_linear[idx:idx + frame_len] * window
        X = np.fft.rfft(x_frm)
        E = np.fft.rfft(e_frm)
        E_suppressed = residual_echo_suppression(X, E)
        restored = np.fft.irfft(E_suppressed, n=frame_len)
        out[idx:idx + frame_len] += np.real(restored) * window

    out = np.real(out)
    echo_est = mic - out

    return out, echo_est, (w,)


# ──────────────────── 方法注册表 ────────────────────
AEC_METHODS = {
    "lms": lms_aec,
    "nlms": nlms_aec,
    "apa": apa_aec,
    "rls": rls_aec,
    "kalman": kalman_aec,
    "kalman2": kalman2_aec,
    "kalman_res": kalman_res_aec,
}

# ──────────────────── EC 抑制比计算 ────────────────────
def calc_erle(mic: np.ndarray, aec_out: np.ndarray,
              frame_ms: int = 20, sr: int = 16000) -> tuple:
    """
    逐帧 ERLE (Echo Return Loss Enhancement)
    ERLE(k) = 10*log10( E{mic²} / E{aec_out²} )
    返回: erle_frames (dB), erle_mean (dB)
    """
    frame_len = int(sr * frame_ms / 1000)
    n_frames = len(mic) // frame_len
    erle_frames = np.zeros(n_frames)

    for k in range(n_frames):
        s = k * frame_len
        e = s + frame_len
        mic_eng = np.mean(mic[s:e] ** 2)
        out_eng = np.mean(aec_out[s:e] ** 2)
        if out_eng > 1e-12:
            erle_frames[k] = 10 * np.log10(mic_eng / out_eng + 1e-12)
        else:
            erle_frames[k] = 0.0

    return erle_frames, np.mean(erle_frames)


def calc_ec_suppression(mic: np.ndarray, aec_out: np.ndarray,
                        echo_est: np.ndarray) -> dict:
    """
    计算整体 EC 抑制比指标:
      - 全局 ERLE (dB)
      - 回声抑制比 (dB) = 10*log10( mic_power / residual_echo_power )
    """
    mic_power = np.mean(mic ** 2)
    aec_power = np.mean(aec_out ** 2)
    echo_power_before = np.mean(mic ** 2)  # MIC 含回声
    echo_power_after = np.mean(echo_est ** 2)  # 估计回声残余

    global_erle = 10 * np.log10(mic_power / (aec_power + 1e-12))
    ec_suppression = 10 * np.log10(mic_power / (np.mean((mic - echo_est) ** 2) + 1e-12))

    return {
        "global_erle_db": global_erle,
        "ec_suppression_db": ec_suppression,
        "mic_power": mic_power,
        "aec_output_power": aec_power,
        "echo_est_power": echo_power_after,
    }


# ──────────────────── 可视化 ────────────────────
def plot_results(mic, ref, aec_out, echo_est, erle_frames, sr, fig_path):
    t = np.arange(len(mic)) / sr
    erle_t = np.arange(len(erle_frames)) * 0.02  # 20ms 帧

    fig, axes = plt.subplots(4, 1, figsize=(14, 16), constrained_layout=True)

    # 1) 时域波形对比
    ax = axes[0]
    ax.plot(t, mic, alpha=0.6, label="MIC (ch0: 近端+回声)", linewidth=0.4)
    ax.plot(t, aec_out, alpha=0.8, label="AEC Output (回声消除后)", linewidth=0.4)
    ax.set_xlabel("Time (s)")
    ax.set_ylabel("Amplitude")
    ax.set_title("MIC vs AEC Output - Time Domain")
    ax.legend(loc="upper right")
    ax.grid(True, alpha=0.3)

    # 2) 参考信号与估计回声
    ax = axes[1]
    ax.plot(t, ref, alpha=0.6, label="Speaker (ch1: 远端参考)", linewidth=0.4)
    ax.plot(t, echo_est, alpha=0.8, label="Estimated Echo", linewidth=0.4)
    ax.set_xlabel("Time (s)")
    ax.set_ylabel("Amplitude")
    ax.set_title("Reference Signal vs Estimated Echo")
    ax.legend(loc="upper right")
    ax.grid(True, alpha=0.3)

    # 3) ERLE 逐帧曲线
    ax = axes[2]
    ax.plot(erle_t, erle_frames, linewidth=0.8, color="tab:green")
    ax.axhline(np.mean(erle_frames), color="red", linestyle="--",
               label=f"Mean ERLE = {np.mean(erle_frames):.1f} dB")
    ax.set_xlabel("Time (s)")
    ax.set_ylabel("ERLE (dB)")
    ax.set_title("Echo Return Loss Enhancement (ERLE) per Frame")
    ax.legend(loc="upper right")
    ax.grid(True, alpha=0.3)

    # 4) 频谱对比 (MIC vs AEC)
    ax = axes[3]
    n_fft = 2048
    freqs = np.fft.rfftfreq(n_fft, 1.0 / sr)
    mic_spec = 20 * np.log10(np.abs(np.fft.rfft(mic[:n_fft])) + 1e-12)
    aec_spec = 20 * np.log10(np.abs(np.fft.rfft(aec_out[:n_fft])) + 1e-12)
    ax.plot(freqs, mic_spec, alpha=0.7, label="MIC Spectrum", linewidth=0.6)
    ax.plot(freqs, aec_spec, alpha=0.8, label="AEC Output Spectrum", linewidth=0.6)
    ax.set_xlabel("Frequency (Hz)")
    ax.set_ylabel("Magnitude (dB)")
    ax.set_title("Spectrum Comparison (first frame)")
    ax.legend(loc="upper right")
    ax.grid(True, alpha=0.3)

    fig.suptitle("AEC Echo Cancellation Result", fontsize=14, fontweight="bold")
    fig.savefig(fig_path, dpi=150)
    print(f"[OK] 图表已保存: {fig_path}")


# ──────────────────── 对比可视化 ────────────────────
def plot_comparison(results: dict, sr: int, fig_path: Path):
    """
    对比所有 AEC 方法的 ERLE 曲线和波形
    results: {method_name: (aec_out, echo_est, w, erle_frames, erle_mean, metrics)}
    """
    n_methods = len(results)
    fig, axes = plt.subplots(3, 1, figsize=(14, 14), constrained_layout=True)

    colors = plt.cm.tab10(np.linspace(0, 1, max(n_methods, 10)))

    # 1) ERLE 对比
    ax = axes[0]
    for idx, (name, (_, _, _, erle_frames, erle_mean, _)) in enumerate(results.items()):
        erle_t = np.arange(len(erle_frames)) * 0.02
        ax.plot(erle_t, erle_frames, linewidth=0.8, color=colors[idx],
                label=f"{name} (mean={erle_mean:.1f}dB)")
    ax.set_xlabel("Time (s)")
    ax.set_ylabel("ERLE (dB)")
    ax.set_title("ERLE Comparison Across AEC Methods")
    ax.legend(loc="upper right", fontsize=8)
    ax.grid(True, alpha=0.3)

    # 2) 收敛后 ERLE 柱状图
    ax = axes[1]
    names = list(results.keys())
    erle_means = [results[n][4] for n in names]
    converged = []
    for n in names:
        ef = results[n][3]
        converged.append(np.mean(ef[len(ef) // 3:]))
    x_pos = np.arange(len(names))
    bars1 = ax.bar(x_pos - 0.2, erle_means, 0.35, label="Mean ERLE", color="steelblue")
    bars2 = ax.bar(x_pos + 0.2, converged, 0.35, label="Converged ERLE", color="coral")
    ax.set_xticks(x_pos)
    ax.set_xticklabels(names, rotation=30, ha="right")
    ax.set_ylabel("ERLE (dB)")
    ax.set_title("ERLE Summary (Mean vs Converged)")
    ax.legend()
    ax.grid(True, alpha=0.3, axis="y")
    # 在柱上显示数值
    for bar in bars1:
        ax.text(bar.get_x() + bar.get_width() / 2, bar.get_height() + 0.3,
                f"{bar.get_height():.1f}", ha="center", va="bottom", fontsize=7)
    for bar in bars2:
        ax.text(bar.get_x() + bar.get_width() / 2, bar.get_height() + 0.3,
                f"{bar.get_height():.1f}", ha="center", va="bottom", fontsize=7)

    # 3) 全局 EC 抑制比柱状图
    ax = axes[2]
    ec_supps = [results[n][5]["ec_suppression_db"] for n in names]
    bars3 = ax.bar(x_pos, ec_supps, 0.5, color="seagreen")
    ax.set_xticks(x_pos)
    ax.set_xticklabels(names, rotation=30, ha="right")
    ax.set_ylabel("EC Suppression (dB)")
    ax.set_title("Echo Cancellation Suppression Ratio")
    ax.grid(True, alpha=0.3, axis="y")
    for bar in bars3:
        ax.text(bar.get_x() + bar.get_width() / 2, bar.get_height() + 0.3,
                f"{bar.get_height():.1f}", ha="center", va="bottom", fontsize=7)

    fig.suptitle("AEC Methods Comparison", fontsize=14, fontweight="bold")
    fig.savefig(fig_path, dpi=150)
    print(f"[OK] 对比图表已保存: {fig_path}")


# ──────────────────── 运行单个 AEC 方法 ────────────────────
def run_aec_method(method_name: str, mic: np.ndarray, ref: np.ndarray,
                   filter_len: int, sr: int) -> tuple:
    """
    运行指定 AEC 方法, 返回 (aec_out, echo_est, w, erle_frames, erle_mean, metrics)
    """
    if method_name not in AEC_METHODS:
        raise ValueError(f"未知 AEC 方法: {method_name}, 可选: {list(AEC_METHODS.keys())}")

    func = AEC_METHODS[method_name]
    params = _METHOD_PARAMS.get(method_name, {})

    wts = load_wts(f"wts_{method_name}_{filter_len}_weights.npy") \
        if os.path.exists(f"wts_{method_name}_{filter_len}_weights.npy") else None
    aec_out, echo_est, wts = func(mic, ref, filter_len, params["arg1"], params["arg2"], ws=wts["wts"] if wts else None)

    save_wts(f"wts_{method_name}_{filter_len}_weights.npy", {"wts": wts})

    # 防止溢出: 将 Inf/NaN 替换为 0
    aec_out = np.nan_to_num(aec_out, nan=0.0, posinf=0.0, neginf=0.0)
    echo_est = np.nan_to_num(echo_est, nan=0.0, posinf=0.0, neginf=0.0)

    erle_frames, erle_mean = calc_erle(mic, aec_out, frame_ms=20, sr=sr)
    metrics = calc_ec_suppression(mic, aec_out, echo_est)

    return aec_out, echo_est, wts[0], erle_frames, erle_mean, metrics


# ──────────────────── 打印结果 ────────────────────
def print_result(method_name: str, erle_frames, erle_mean, metrics):
    converge_start = len(erle_frames) // 3
    erle_converged = np.mean(erle_frames[converge_start:])

    print(f"\n{'=' * 60}")
    print(f"  [{method_name.upper()}] AEC Echo Cancellation 结果")
    print(f"{'=' * 60}")
    print(f"  全局 ERLE (dB)           : {metrics['global_erle_db']:.2f} dB")
    print(f"  平均 ERLE (dB)           : {erle_mean:.2f} dB")
    print(f"  收敛后平均 ERLE (dB)     : {erle_converged:.2f} dB")
    print(f"  EC 抑制比 (dB)           : {metrics['ec_suppression_db']:.2f} dB")
    print(f"  MIC 功率                 : {metrics['mic_power']:.2f}")
    print(f"  AEC 输出功率             : {metrics['aec_output_power']:.2f}")
    print(f"  估计回声功率             : {metrics['echo_est_power']:.2f}")
    print(f"{'=' * 60}")


# ──────────────────── 主流程 ────────────────────
def main():
    # 1. 读取
    mic, ref, sr = load_wav(WAV_PATH)
    print(f"[INFO] 读取完毕: {len(mic)} samples, {sr} Hz, {len(mic)/sr:.2f} s")

    # 2. 预处理 — 延迟补偿
    if AUTO_DELAY_ESTIMATE:
        # 基于 DOA/互相关自动估计延迟
        delay = estimate_delay_doa(mic, ref, sr, max_delay_ms=100.0)
        if delay > 0:
            ref = np.concatenate([np.zeros(delay), ref])[:len(ref)]
            print(f"[INFO] DOA 延迟补偿: {delay} samples ({delay/sr*1000:.2f} ms)")
        else:
            print(f"[INFO] DOA 估计延迟为 0, 无需补偿")
    elif DELAY_SAMPLES > 0:
        # 手动指定延迟
        ref = np.concatenate([np.zeros(DELAY_SAMPLES), ref])[:len(ref)]
        print(f"[INFO] 手动延迟补偿: {DELAY_SAMPLES} samples ({DELAY_SAMPLES/sr*1000:.1f} ms)")

    filter_len = int(sr * FILTER_LEN_MS / 1000)

    if AEC_METHOD == "all":
        # ── 对比模式: 运行所有方法 ──
        print(f"[INFO] 对比模式: 运行所有 AEC 方法, filter_len={filter_len} taps")
        print(f"[INFO] 方法列表: {', '.join(AEC_METHODS.keys())}")

        results = {}
        for method_name in AEC_METHODS:
            print(f"\n>>> 运行 {method_name} ...")
            try:
                result = run_aec_method(method_name, mic, ref, filter_len, sr)
                results[method_name] = result
                print_result(method_name, result[3], result[4], result[5])

                # 保存各方法输出
                method_wav = Path(__file__).parent / f"aec_output_{method_name}.wav"
                save_wav(method_wav, result[0], sr)
                print(f"[OK] {method_name} 输出已保存: {method_wav}")
            except Exception as ex:
                print(f"[WARN] {method_name} 失败: {ex}")

        # 打印汇总表
        print(f"\n{'=' * 70}")
        print(f"{'方法':<14} {'全局ERLE':>10} {'平均ERLE':>10} {'收敛ERLE':>10} {'EC抑制比':>10}")
        print(f"{'-' * 70}")
        for name, (_, _, _, erle_frames, erle_mean, metrics) in results.items():
            converged = np.mean(erle_frames[len(erle_frames) // 3:])
            print(f"{name:<14} {metrics['global_erle_db']:>9.2f}  {erle_mean:>9.2f}  "
                  f"{converged:>9.2f}  {metrics['ec_suppression_db']:>9.2f}")
        print(f"{'=' * 70}")

        # 对比图
        comp_fig_path = Path(__file__).parent / "aec_comparison.png"
        plot_comparison(results, sr, comp_fig_path)

        # 用选定方法保存主输出
        if AEC_METHOD in results:
            save_wav(OUTPUT_WAV, results[AEC_METHOD][0], sr)
            print(f"\n[OK] 主输出 ({AEC_METHOD}) 已保存: {OUTPUT_WAV}")

    else:
        # ── 单方法模式 ──
        _p = _METHOD_PARAMS.get(AEC_METHOD, {})
        print(f"[INFO] AEC 方法: {AEC_METHOD}, filter_len={filter_len} taps, " f"p={ _p }")
        aec_out, echo_est, w, erle_frames, erle_mean, metrics = \
            run_aec_method(AEC_METHOD, mic, ref, filter_len, sr)

        print_result(AEC_METHOD, erle_frames, erle_mean, metrics)

        # 保存 AEC 输出
        save_wav(OUTPUT_WAV, aec_out, sr)
        print(f"\n[OK] AEC 输出已保存: {OUTPUT_WAV}")

        # 可视化
        fig_path = Path(__file__).parent / f"aec_result_{AEC_METHOD}.png"
        plot_results(mic, ref, aec_out, echo_est, erle_frames, sr, fig_path)

        # 自适应滤波器系数图
        fig2, ax2 = plt.subplots(figsize=(10, 4))
        ax2.plot(w, linewidth=0.8)
        ax2.set_xlabel("Tap Index")
        ax2.set_ylabel("Coefficient Value")
        ax2.set_title(f"[{AEC_METHOD.upper()}] Adaptive Filter Coefficients")
        ax2.grid(True, alpha=0.3)
        fig2.tight_layout()
        fig2_path = Path(__file__).parent / f"aec_filter_coeff_{AEC_METHOD}.png"
        fig2.savefig(fig2_path, dpi=150)
        print(f"[OK] 滤波器系数图已保存: {fig2_path}")


if __name__ == "__main__":
    main()

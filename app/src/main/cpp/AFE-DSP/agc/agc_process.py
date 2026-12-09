''' 代码关键逻辑说明
    电平检测：使用RMS平滑计算信号幅度，避免瞬态波动导致的增益抖动。
    Soft Knee处理：在阈值附近（±knee_width/2）平滑过渡增益曲线，减少听觉上的突变感。
    时间常数控制：Attack/Release系数通过指数平滑实现，快速抑制喷麦，缓慢恢复增益。
    输出限幅：最终输出限制在[-1, 1]范围内，防止削波失真。
    实际部署时，建议通过自动化测试框架（如注入不同幅度/频率的测试信号）验证参数鲁棒性。
'''

import numpy as np
import matplotlib.pyplot as plt
from scipy.io import wavfile

class DRC:
    def __init__(self, threshold=-24.0, ratio=2.0, attack=0.01, release=0.1,
                 knee_width=6.0, makeup_gain=6.0, rms_alpha=0.05, sample_rate=16000,
                 gate_threshold=-50.0, gate_ratio=1.0):
        """
        ┌─────────────┬──────────┬──────────────────────────────────────────────────────────────────────────────┐
        │    参数      │  默认值   │                                     含义                                     │
        ├─────────────┼──────────┼──────────────────────────────────────────────────────────────────────────────┤
        │ threshold   │ -24.0 dB │ 压缩阈值。信号超过此电平才开始压缩。值越低，压缩越早介入                              │
        ├─────────────┼──────────┼──────────────────────────────────────────────────────────────────────────────┤
        │ ratio       │ 2.0      │ 压缩比。N:1表示超过阈值的部分每N dB只输出1 dB。如2:1，超阈值10dB→输出只超5dB         │
        ├─────────────┼──────────┼──────────────────────────────────────────────────────────────────────────────┤
        │ attack      │ 0.01s    │ 启动时间。信号超阈值后，增益衰减到目标值的速度。越小反应越快（抑制瞬态越好）              │
        ├─────────────┼──────────┼──────────────────────────────────────────────────────────────────────────────┤
        │ release     │ 0.1s     │ 释放时间。信号回落后，增益恢复到1.0的速度。越大恢复越平滑（避免"呼吸效应"）               │
        ├─────────────┼──────────┼──────────────────────────────────────────────────────────────────────────────┤
        │ knee_width  │ 6.0 dB   │ 拐点宽度。 阈值附近±knee/2范围内平滑过渡，避免硬拐点的突变感                            │
        ├─────────────┼──────────┼──────────────────────────────────────────────────────────────────────────────┤
        │ makeup_gain │ 6.0 dB   │ 补偿增益。压缩后整体电平下降，此参数把输出拉回来                                       │
        ├─────────────┼──────────┼──────────────────────────────────────────────────────────────────────────────┤
        │ rms_alpha   │ 0.05     │ RMS平滑系数。控制电平检测的平滑程度，越大越灵敏但越抖                                │
        ├─────────────┼──────────┼──────────────────────────────────────────────────────────────────────────────┤
        │ gate_threshold │ -50.0 dB │ 噪声门限。低于此电平的信号视为底噪，不参与压缩                                   │
        ├─────────────┼──────────┼──────────────────────────────────────────────────────────────────────────────┤
        │ gate_ratio  │ 1.0      │ 向下扩展比。1=门关闭(直通)；越大底噪衰减越狠，如4:1 低于门限10dB→压到7.5dB             │
        └─────────────┴──────────┴──────────────────────────────────────────────────────────────────────────────┘
        """
        # 参数转换
        self.gain = 1.0  # 当前增益

        self.threshold = 10 ** (threshold / 20.0)  # 转换为线性幅值
        self.ratio = ratio
        self.attack_coeff = np.exp(-1.0 / (attack * sample_rate))
        self.release_coeff = np.exp(-1.0 / (release * sample_rate))
        self.knee_width = knee_width  # 保持dB单位，用于dB域比较 (Fix: 不转linear)
        self.makeup_gain = 10 ** (makeup_gain / 20.0)
        self.makeup_db = makeup_gain  # 留dB值，噪声门要反向抵消它
        self.rms_alpha = rms_alpha  # RMS平滑系数

        # 噪声门 / 向下扩展器
        self.gate_threshold = 10 ** (gate_threshold / 20.0)  # 线性幅值
        self.gate_ratio = gate_ratio  # 1.0 = 门关闭，直通

    def process(self, signal):
        # 初始化
        rms = 0.0
        output = np.zeros_like(signal)

        for i in range(len(signal)):
            # 1. 计算瞬时幅度（RMS平滑）
            x = signal[i]
            rms = (1 - self.rms_alpha) * rms + self.rms_alpha * x**2
            amplitude = np.sqrt(rms)

            # 2. 计算目标增益
            #    底噪区(gate)：向下扩展，噪声只减不增 —— 这是"不GC底噪"的关键
            #    信号区(knee+压缩)：正常压缩
            gate_over_db = 20 * np.log10(amplitude / self.gate_threshold + 1e-10)

            if gate_over_db < 0 and self.gate_ratio > 1.0:
                # 低于噪声门限：向下扩展。比门限低N dB → 再衰减 N*(1-1/ratio) dB
                # 减去 makeup_db：否则后面乘上 makeup_gain 又把噪声抬回去了，门等于白开
                target_gain = gate_over_db * (1 - 1/self.gate_ratio) - self.makeup_db
            else:
                over_db = 20 * np.log10(amplitude / self.threshold + 1e-10)
                if over_db < -self.knee_width / 2:
                    # 门限以下、噪声门以上：直通，既不压也不抬
                    target_gain = 0.0
                elif over_db > self.knee_width / 2:
                    # Fix: 负号 — 信号超阈值时，增益应为负(dB)表示衰减/压缩
                    target_gain = -(over_db * (1 - 1/self.ratio))
                else:
                    # Soft knee区域：平滑过渡
                    target_gain = -(over_db * (1 - 1/self.ratio)) * (over_db + self.knee_width/2) / self.knee_width

            target_gain_linear = 10 ** (target_gain / 20.0)

            # 3. 应用Attack/Release时间
            if target_gain_linear < self.gain:
                self.gain = self.attack_coeff * self.gain + (1 - self.attack_coeff) * target_gain_linear
            else:
                self.gain = self.release_coeff * self.gain + (1 - self.release_coeff) * target_gain_linear

            # 4. 叠加Makeup Gain并限幅
            output[i] = x * self.gain * self.makeup_gain
            output[i] = np.clip(output[i], -1.0, 1.0)  # 防止削波

        return output

import wave
from pathlib import Path
def load_wav(path: Path):
    with wave.open(str(path), "rb") as wf:
        sr = wf.getframerate()
        n_ch = wf.getnchannels()
        raw = wf.readframes(wf.getnframes())
    samples = np.frombuffer(raw, dtype=np.int16).reshape(-1, n_ch)
    # Fix: 归一化到 [-1, 1]，DRC的threshold/clip都基于此范围
    mic = samples[:, 0].astype(np.float64) / 32768.0
    ref = samples[:, 1].astype(np.float64) / 32768.0
    return mic, ref, sr

# 加个可视化，看压缩前后的包络对比
import matplotlib.pyplot as plt

def plot_drc(mic, output, sr):
    t = np.arange(len(mic)) / sr
    fig, axes = plt.subplots(2, 1, figsize=(12, 6))

    # 时域波形
    axes[0].plot(t, mic, alpha=0.5, label='Input')
    axes[0].plot(t, output, alpha=0.5, label='Output')
    axes[0].legend()
    axes[0].set_title('Waveform')

    # RMS包络
    win = int(0.02 * sr)  # 20ms窗口
    rms_in = np.sqrt(np.convolve(mic**2, np.ones(win)/win, mode='same'))
    rms_out = np.sqrt(np.convolve(output**2, np.ones(win)/win, mode='same'))
    axes[1].plot(t, 20*np.log10(rms_in+1e-10), label='Input RMS')
    axes[1].plot(t, 20*np.log10(rms_out+1e-10), label='Output RMS')
    axes[1].axhline(y=-3, color='r', linestyle='--', label='Threshold')
    axes[1].legend()
    axes[1].set_ylim(-60, 0)
    axes[1].set_title('RMS Envelope (dBFS)')

    plt.tight_layout()
    plt.savefig('drc_debug.png', dpi=500)
    plt.show()

# ===== WAV文件处理与可视化 =====
if __name__ == "__main__":
    import sys
    import os

    print(f"[INFO] 处理文件: { sys.argv[1] }")

    # 读取WAV文件
    mic, ref, sr = load_wav(sys.argv[1])
    print(f"[INFO] 读取完毕: {len(mic)} samples, {sr} Hz, {len(mic)/sr:.2f} s")
    print(f"[INFO] 采样率: {sr}, 样本数: {len(mic)}, 时长: {len(mic)/sr:.2f}s")

    # 处理信号
    # AGC配置：threshold=-35dBFS起压缩，makeup=35dB补偿整体电平
    # gate_threshold=-45dBFS以下视为底噪：向下扩展且抵消makeup，噪声不被抬升
    drc = DRC(threshold=-15, ratio=20, attack=0.002, release=0.05, knee_width=3, makeup_gain=10,
              sample_rate=sr, gate_threshold=-45.0, gate_ratio=4.0)
    output = drc.process(mic)

    # 保存输出WAV文件
    output_int16 = np.clip(output * 32768, -32768, 32767).astype(np.int16)
    wave.Wave_write = wave.open("output_drc.wav", "wb")
    wave.Wave_write.setnchannels(1)
    wave.Wave_write.setsampwidth(2)
    wave.Wave_write.setframerate(sr)
    wave.Wave_write.writeframes(output_int16.tobytes())
    wave.Wave_write.close()

    plot_drc(mic, output, sr)

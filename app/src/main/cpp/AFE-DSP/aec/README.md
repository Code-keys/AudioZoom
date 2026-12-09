# WebRTC AEC Python Implementation

基于 WebRTC AEC 算法（stable r5300）的 Python 实现，用于声学回声消除（Acoustic Echo Cancellation）。

## 文件结构

```
python_aec/
├── webrtc_aec.py          # AEC 核心实现
├── run_aec.py             # 处理脚本
├── compare_results.py     # 性能分析脚本
└── README.md              # 本文档
```

## 算法概述

本实现忠实还原了 WebRTC AEC 的核心算法：

### 1. 频域自适应滤波器 (FDAF)
- **分区块频域自适应滤波器 (PBFDAF)**
- 128 点 FFT（PART_LEN2 = 128）
- 12 个分区（普通模式）或 32 个分区（扩展模式）
- 帧长：80 样本（10ms @ 8kHz，5ms @ 16kHz）

### 2. 非线性处理 (NLP)
- 基于相干性的残余回声抑制
- 三种模式：保守 (0)、适中 (1)、激进 (2)
- 子带加权和过驱动控制

### 3. 舒适噪声生成
- 基于噪声功率估计的舒适噪声
- 避免"死寂"效应

### 4. 功率谱平滑
- 远端功率估计 (xPow)
- 近端功率估计 (dPow)
- 噪声功率估计

## 处理流程

```
输入: 立体声 WAV (ch0=麦克风, ch1=参考信号)
  ↓
[1] 分离声道
  ↓
[2] 初始化 AEC
  ↓
[3] 逐帧处理:
    - 缓冲远端信号 (buffer_farend)
    - 处理近端信号 (process)
    - FDAF 自适应滤波
    - NLP 残余回声抑制
    - 舒适噪声添加
  ↓
[4] 输出: 单声道 WAV (回声消除后的信号)
```

## 使用方法

### 基本用法

```bash
cd /home/mi/ALGOS/webrtc/python_aec

# 处理 WAV 文件
python3 run_aec.py

# 或直接使用模块
python3 webrtc_aec.py input.wav output.wav
```

### 命令行参数

```bash
python3 webrtc_aec.py input.wav output.wav \
    --nlp-mode 1 \           # NLP 模式: 0=保守, 1=适中, 2=激进
    --extended-filter \      # 启用扩展滤波器
    --ms-delay 50            # 系统延迟 (毫秒)
```

### Python API

```python
from webrtc_aec import WebRtcAec, read_wav, write_wav

# 读取音频
audio, sr, ch = read_wav("input.wav")
mic = audio[:, 0]  # 麦克风信号
ref = audio[:, 1]  # 参考信号

# 创建 AEC
aec = WebRtcAec(samp_freq=sr)
aec.set_config(nlp_mode=1)

# 处理
output = []
for i in range(0, len(mic), 80):
    aec.buffer_farend(ref[i:i+80])
    out = aec.process(mic[i:i+80], ms_in_snd_card_buf=50)
    output.extend(out)

# 保存
write_wav("output.wav", np.array(output), sr)
```

## 处理结果

### 测试文件
- **输入**: `TASK_TUNIING-MIC-2-with_voip.pcm_01.wav`
- **输出**: `TASK_TUNIING-MIC-2-with_voip.pcm_01_aec.wav`
- **采样率**: 16000 Hz
- **时长**: 28.26 秒

### 性能指标

| 指标 | 值 |
|------|-----|
| **ERLE** | 37.39 dB |
| **处理速度** | 1.6x 实时 |
| **回声帧抑制** | 86.8% |
| **近端语音保留** | 5.8% |

### 频域抑制

| 频段 | 抑制量 |
|------|--------|
| 低频 (0-500 Hz) | 32.43 dB |
| 中频 (500-2000 Hz) | 36.23 dB |
| 高频 (2-4 kHz) | 32.29 dB |
| 超高频 (4-8 kHz) | 38.45 dB |

### 信号统计

| 信号 | RMS | Peak |
|------|-----|------|
| 麦克风 (输入) | 127.25 (-48.22 dBFS) | 987 (-30.42 dBFS) |
| 参考 (远端) | 375.49 (-38.82 dBFS) | 2171 (-23.58 dBFS) |
| AEC 输出 | 1.72 (-85.61 dBFS) | 15 (-66.79 dBFS) |

## 算法细节

### 自适应滤波器更新

```python
# 频域梯度计算
grad = conj(xf) * ef

# 时域约束
time_grad = IFFT(grad)
time_grad[PART_LEN:] = 0  # 零填充后半部分
grad = FFT(time_grad)

# 滤波器更新
wf += mu * grad
```

### NLP 相干性计算

```python
# 子带相干性
cohde = |sde|^2 / (sd * se)  # 近端-误差相干性
cohxd = |sxd|^2 / (sx * sd)  # 远端-近端相干性

# NLP 增益
hNl = min(cohde, 1 - cohxd)
```

## 依赖

- Python 3.6+
- NumPy

## 参考

- WebRTC 源码: `modules/audio_processing/aec/`
- 版本: stable r5300
- 算法论文: "Frequency Domain Adaptive Filtering" (Haykin, 2002)

## 许可

BSD License (与 WebRTC 一致)

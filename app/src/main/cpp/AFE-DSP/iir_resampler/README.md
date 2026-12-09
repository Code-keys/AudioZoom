# IIR-Sampler

48 kHz → 16 kHz resampler（3:1 抽取）：**Butterworth IIR 低通抗混叠 + 抽取**。

- C 内核，无第三方依赖（仅 `libm`），可直接移植到 DSP / 嵌入式
- 流式分块（任意块长，状态跨调用保持）与离线整段处理共用同一条路径
- Python 脚本用 scipy 做交叉验证（频响 / 时域 / 抗混叠 / 流式一致性）
- 单声道；多声道为每个声道实例化一个 resampler

## 目录

```
include/iir_resampler.h     公共 API
src/iir_resampler.c         滤波器设计 + DF2T 级联滤波 + 抽取
tests/test_resampler.c      C 冒烟测试
verify/verify_resampler.py  scipy 交叉验证
Makefile
```

## 构建与验证

```bash
make            # 静态库 + 动态库 + C 测试程序
make run-test   # 跑 C 冒烟测试
make verify     # 跑 scipy 交叉验证（需 python3 + numpy + scipy）
```

## 用法

### 离线（一次性处理整段）

```c
#include "iir_resampler.h"

float in[48000];                       /* 1 s @ 48 kHz */
float out[16000];                      /* ceil(n_in / 3) */
int n = iir_resampler_process_offline(in, 48000,
                                      48000.0f, 16000.0f,   /* fs_in, fs_out */
                                      3500.0f,              /* cutoff Hz */
                                      8,                    /* order */
                                      out);                 /* -> 16000 */
```

### 流式（实时分块）

```c
IirResampler *r = iir_resampler_create(48000.0f, 16000.0f, 3500.0f, 8);

float chunk_in[256];
float chunk_out[86];                   /* ceil(256/3) */
while (has_data) {
    int n_in = read_chunk(chunk_in, 256);
    int n_out = iir_resampler_process(r, chunk_in, n_in, chunk_out);
    write_chunk(chunk_out, n_out);
}
iir_resampler_destroy(r);
```

块长可以任意（含 1 个采样点）；跨块结果与离线一次性处理**逐位一致**
（见验证）。

### 16-bit PCM 直入直出

无需手动转 float —— 直接喂 `int16_t`：

```c
/* 离线 */
int16_t pcm_in[48000];                 /* 1 s @ 48 kHz, 16-bit */
int16_t pcm_out[16000];
int n = iir_resampler_process_offline_s16(pcm_in, 48000,
                                          48000.0f, 16000.0f,
                                          3500.0f, 8, pcm_out);

/* 流式 */
IirResampler *r = iir_resampler_create(48000.0f, 16000.0f, 3500.0f, 8);
int16_t chunk_in[256], chunk_out[86];
int n_out = iir_resampler_process_s16(r, chunk_in, n_in, chunk_out);
iir_resampler_destroy(r);
```

转换约定：

| 方向 | 公式 |
|---|---|
| `int16_t → float` | `x = (float)v / 32768.0f` → [-1, +0.99997] |
| `float → int16_t` | 四舍五入（half-away-from-zero），clamp 到 [-32768, 32767] |

### Q31 / Q23 定点 I/O

同样支持 Q31（32 位定点）和 Q23（24 位定点，存放在 `int32_t` 中）：

```c
/* Q31: int32_t, 满幅 [-2147483648, 2147483647] ↔ [-1.0, +1.0) */
int32_t q31_in[48000], q31_out[16000];
int n = iir_resampler_process_offline_q31(q31_in, 48000,
                                          48000.0f, 16000.0f,
                                          3500.0f, 8, q31_out);

/* Q23: int24 存放在 int32_t 中, 满幅 [-8388608, 8388607] ↔ [-1.0, +1.0) */
int32_t q23_in[48000], q23_out[16000];
int n = iir_resampler_process_offline_q23(q23_in, 48000,
                                          48000.0f, 16000.0f,
                                          3500.0f, 8, q23_out);
```

转换约定：

| 格式 | in → float | float → out | 精度说明 |
|---|---|---|---|
| **Q31** | `x = (double)v / 2^31` | 四舍五入 + clamp 到 `[-2^31, 2^31-1]` | float32 尾数 24 位，Q31 低 8 位在入口被量化；滤波器本身即 float32 |
| **Q23** | `x = (float)v / 2^23` | 四舍五入 + clamp 到 `[-2^23, 2^23-1]` | 2^23 < 2^24，转换无损（仅输出端有舍入） |

滤波器状态与 float API 共享同一个 `IirResampler` 句柄，但不可并发使用。
所有定点输出均经 clamp 保护：IIR 过冲超出满幅时削顶而非回绕。

### API 摘要

| 函数 | 说明 |
|---|---|
| `iir_resampler_init(r, fs_in, fs_out, cutoff, order)` | 设计滤波器并清零状态（栈上结构体） |
| `iir_resampler_create / destroy` | 同上，堆分配版本 |
| `iir_resampler_reset(r)` | 只清状态，保留系数（换一路信号时用） |
| `iir_resampler_max_out(r, n_in)` | 输出缓冲安全长度 `ceil(n_in/3)` |
| `iir_resampler_out_count(r, n_in)` | 本次调用实际会产出的输出个数 |
| `iir_resampler_process(r, in, n_in, out)` | 流式：滤波 + 抽取，`float` I/O |
| `iir_resampler_process_s16(r, in, n_in, out)` | 流式：`int16_t` I/O |
| `iir_resampler_process_q31(r, in, n_in, out)` | 流式：Q31（`int32_t`）I/O |
| `iir_resampler_process_q23(r, in, n_in, out)` | 流式：Q23（24 位存 `int32_t`）I/O |
| `iir_resampler_process_offline(...)` | 离线：`float` I/O |
| `iir_resampler_process_offline_s16(...)` | 离线：`int16_t` I/O |
| `iir_resampler_process_offline_q31(...)` | 离线：Q31 I/O |
| `iir_resampler_process_offline_q23(...)` | 离线：Q23 I/O |
| `iir_resampler_get_sos(r, buf)` | 导出 SOS 系数（`num_sections × {b0,b1,b2,a1,a2}`），供验证/调试 |

约束：

- `fs_out` 必须整除 `fs_in`（48000/16000 → decim=3；同样适用于 48k→8k 等）
- `cutoff_hz < fs_out/2`（否则通带本身会混叠）
- `order` 为 1..16；`in` 与 `out` 不允许重叠
- IIR 非线性相位，群延迟随频率变化；输出第 k 点对应输入时刻 3k

## 默认规格

默认 `order=8, fc=3500 Hz`（电话带宽取向）。实测（与 scipy 设计一致）：

| 指标 | 值 |
|---|---|
| -1 dB 带宽 | 3224 Hz |
| -3 dB 截止 | 3498 Hz |
| 8 kHz（输出 Nyquist）衰减 | **63 dB** |
| 10 kHz 音（会折叠到 6 kHz）残留 | -83 dB |
| 14 kHz 音（会折叠到 2 kHz）残留 | -120 dB |
| 通带纹波 | 0 dB（Butterworth 最大平坦） |

### order / cutoff 取舍表

Butterworth 滚降缓，**过渡带窄则需要很高阶**。下表为 8 kHz 处衰减（dB）
与 -1 dB 带宽（Hz），`n` = biquad 个数：

| order | fc=3.0k | fc=3.5k | fc=4.0k | fc=4.5k | fc=5.0k | fc=6.0k | fc=7.0k |
|---|---|---|---|---|---|---|---|
| 4  (n=2) | 37 / 2543 | 32 / 2971 | 27 / 3400 | 22 / 3832 | 19 / 4266 | 12 / 5142 | 7 / 6029 |
| 6  (n=3) | 56 / 2687 | 47 / 3138 | 40 / 3590 | 34 / 4044 | 28 / 4499 | 17 / 5416 | 9 / 6341 |
| 8  (n=4) | 74 / 2762 | **63 / 3225** | 53 / 3688 | 45 / 4154 | 37 / 4620 | 23 / 5557 | 11 / 6501 |
| 12 (n=6) | 111 / 2840 | 95 / 3314 | 80 / 3790 | 67 / 4266 | 55 / 4744 | 35 / 5702 | 17 / 6664 |
| 16 (n=8) | 148 / 2878 | 126 / 3360 | 107 / 3842 | 89 / 4323 | 74 / 4807 | 46 / 5775 | 22 / 6747 |

典型选择：

- **电话/窄带（≤3.4 kHz 有效）**：`order=8, fc=3500`（默认），8 kHz 处 63 dB
- **稍宽带（≤4.2 kHz 有效）**：`order=12, fc=4500`，8 kHz 处 67 dB
- **全带（0–7 kHz）**：Butterworth 做不到 —— 16 阶 fc=7k 在 8 kHz 也只有
  22 dB。此时应改用椭圆（Cauer）滤波器（同阶过渡带陡得多），或换多相
  FIR。本项目按需求选择了 Butterworth，此限制需知晓。

## 实现说明

滤波器设计完全在 C 内完成（双线性变换）：

1. 预畸变 `w = tan(π·fc/fs)`
2. 模拟 Butterworth 原型极点 `s_k = w·exp(jπ(2k+N-1)/(2N))`，k=1..N
   （共轭成对；N 为奇数时有一个实极点）
3. 双线性变换 `z = (1+s)/(1-s)`，无穷远零点映射为 z=-1 的 N 个零点
   → 每对共轭极点构成分子为 `(1+z⁻¹)²` 的 biquad
4. 分子整体缩放使级联 DC 增益 = 1，增益均分到各节（利于 float32 动态范围）

每个 biquad 用 **Direct Form II Transposed**（音频 DSP 数值最稳的常规结构）：

```
y  = b0*x + z1
z1 = b1*x - a1*y + z2
z2 = b2*x - a2*y
```

滤波在输入采样率上逐点运行（IIR 无法跳过输入），然后每 3 个点取 1 个。
算法ic 延迟为 0（第 3k 个输入采样点立即产出第 k 个输出），但滤波器本身有
随频率变化的群延迟。

## 验证结果

`make verify` 实测：

```
freq-response vs scipy.butter: max |dB err| = 2.146e-06
-1 dB bandwidth :  3224.1 Hz
-3 dB bandwidth :  3498.0 Hz
attenuation at   8.0 kHz :   63.0 dB
time-domain max |C - scipy| = 8.099e-07   (scipy sosfilt(x)[::3])
1.0 kHz  -> gain 1.000000                     [passband]
2.0 kHz  -> gain 0.999946                     [passband]
10.0 kHz -> would land at 6.0 kHz, -82.8 dB   [stopband]
14.0 kHz -> would land at 2.0 kHz, -119.5 dB  [stopband]
20.0 kHz -> would land at 4.0 kHz, -174.2 dB  [stopband]
streaming (1019 random chunks) bit-identical to offline
streaming (48000 x 1-sample chunks) bit-identical to offline
RESULT: PASS
```

float32 系数相对 float64 设计的频响偏差 < 1e-5 dB；时域与
`scipy.signal.sosfilt(...)[::3]` 最大偏差 8e-7（信号峰值 ≈1.0）。

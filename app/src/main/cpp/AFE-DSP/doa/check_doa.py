#!/usr/bin/env python3
"""校验C版DOA与numpy参考实现逐帧一致。

用法:
    make && ./doa_c ../TASK_TUNIING-MIC-2-with_aaa.pcm_01.wav -m analyze --csv /tmp/doa_c.csv --quiet
    python3 check_doa.py ../TASK_TUNIING-MIC-2-with_aaa.pcm_01.wav /tmp/doa_c.csv

注意: numpy参考使用修正后的lag换算 (lag = peak - max_delay),
      即C版默认行为; --legacy-python-lag 可复现原Python输出。
"""
import sys
import wave

import numpy as np

MIC_SPACING = 0.166
SR = 16000
C_SOUND = 343.0
FRAME_DUR = 0.16
ENERGY_THRESH = 1e-6


def read_wav(path):
    w = wave.open(path, "rb")
    raw = w.readframes(w.getnframes())
    ch = w.getnchannels()
    sr = w.getframerate()
    x = np.frombuffer(raw, dtype="<i2").astype(np.float64) / 32768.0
    return x.reshape(-1, ch)[:, 0], x.reshape(-1, ch)[:, 1], sr


def gcc_phat(s1, s2, legacy=False):
    n = len(s1)
    n_fft = 2 ** int(np.ceil(np.log2(n))) * 4
    max_delay = int(MIC_SPACING * SR / C_SOUND)

    X1 = np.fft.rfft(s1, n=n_fft)
    X2 = np.fft.rfft(s2, n=n_fft)
    cc = np.fft.irfft(np.conj(X1) * X2 / (np.abs(np.conj(X1) * X2) + 1e-10))

    win = cc[np.mod(np.arange(-max_delay, max_delay + 1), n_fft)]
    peak = int(np.argmax(np.abs(win)))

    if legacy:
        pk = peak
        if pk > max_delay:
            pk -= 2 * max_delay + 1
        lag = pk
        if 0 < pk < len(win) - 1:
            y0, yc, y1 = np.abs(win[pk - 1]), np.abs(win[pk]), np.abs(win[pk + 1])
            den = y0 + y1 - 2 * yc
            if den != 0:
                lag += 0.5 * (y0 - y1) / den
    else:
        lag = peak - max_delay
        if 0 < peak < len(win) - 1:
            y0, yc, y1 = np.abs(win[peak - 1]), np.abs(win[peak]), np.abs(win[peak + 1])
            den = y0 + y1 - 2 * yc
            if den != 0:
                lag += 0.5 * (y0 - y1) / den

    tau = lag / SR
    sv = tau * C_SOUND / MIC_SPACING
    return np.degrees(np.arcsin(sv)) if abs(sv) <= 1.0 else 0.0


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(2)

    wav_path, csv_path = sys.argv[1], sys.argv[2]
    s1, s2, sr = read_wav(wav_path)
    assert sr == SR, f"参考实现按16kHz写死, 实际{sr}"

    frame = int(SR * FRAME_DUR)
    ref = []
    for start in range(0, len(s1) - frame, frame):
        seg1, seg2 = s1[start:start + frame], s2[start:start + frame]
        if np.mean(seg1 ** 2) > ENERGY_THRESH:
            ref.append(gcc_phat(seg1, seg2))
        else:
            ref.append(np.nan)
    ref = np.array(ref)

    rows = [l.split(",") for l in open(csv_path).read().splitlines()[1:]]
    c_doa = np.array([np.nan if r[2] == "nan" else float(r[2]) for r in rows])

    print(f"C输出帧数: {len(c_doa)}   参考帧数: {len(ref)}")
    if len(c_doa) != len(ref):
        print("帧数不一致")
        sys.exit(1)

    both_valid = ~np.isnan(c_doa) & ~np.isnan(ref)
    nan_match = np.sum(np.isnan(c_doa) == np.isnan(ref))
    diff = np.abs(c_doa[both_valid] - ref[both_valid])
    print(f"静音帧标记一致: {nan_match}/{len(ref)}")
    if len(diff):
        print(f"角度最大误差: {diff.max():.3e}°   平均误差: {diff.mean():.3e}°")
        ok = diff.max() < 1e-6 and nan_match == len(ref)
    else:
        ok = nan_match == len(ref)
    print("结果:", "一致 ✓" if ok else "不一致 ✗")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()

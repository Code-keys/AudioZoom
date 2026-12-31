#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
AudioQualityDet_strict.py — 样本级杂音"严格模式"预筛(低误报 版本)
============================================================
检测语义严格对齐 ../AudioQualityDet.py(原版), 仅做向量化提速:

  - POP 离群:      5σ (原版 sigma3 实为 5σ)
  - dy 必须离群:    原版 `if not sigma3Idy: continue` (dy 一票必需)
  - 稳态门限:       |mean(dy)| > |mean(y)|/10 则跳过(原版稳态门限)
  - 离群票数:      y/dy/ddy 至少 2 项
  - CutOFF:        连续相同样本 >= 5, 幅度 > maxx/10, 入口跳变 > 3e-3
  - 零填充:        仅 M1/M2(3 连零 + 邻端大样本), 不加 M1s/M2s/M0
  - L1/L2 断流:    只计数不上报事件(与原版一致)
  - 无 P0 单票毛刺

    调整 PARAMS 参数：-> 高 recall 模式, 高精度 模式

    与高 recall 版(AudioQualityDet_fast.py)共用同一套向量化实现, 差别仅在参数与上述两个附加门限。

    用法:
        python3 AudioQualityDet_strict.py <WAV目录> [-o 报告.csv] [--workers N]

============================================================
"""

import argparse
import csv
import os
import time
from collections import Counter
from concurrent.futures import ProcessPoolExecutor, as_completed

import numpy as np
import soundfile as sf

LABELS = ["CutOFF", "M1", "M2", "P1"]
SCORE_W = {"P1": 1.0, "M1": 3.0, "M2": 3.0, "CutOFF": 2.0}

PARAMS = dict(
    sigma_k=5.0,        # 原版: > mean ± 5*std
    cutoff_len=5,       # 原版: cutoff_length > 4
    win_ms=1.0,         # 1ms 滑窗
    pop_aware=3e-3,     # 原版 pop_aware = 3e-3 (-50dBFS)
    steady_gate=True,   # 原版: |mean(dy)| > |mean(y)|/10 -> 跳过
    dy_required=True,   # 原版: not sigmaIdy -> 跳过
    conf_db_step=3.0,   # 跳变类置信度: dB 余量 -> 等效 N 的步长(每 +3dB 等效 +1σ)
)


def conf_weibull(N):
# ---------- 置信度 估计1 ----------
    """Weibull 校准曲线: conf = 1 - exp(-((N-1)/3.9767)^0.53327), N<=1 -> 0"""
    N = np.asarray(N, dtype=float)
    x = np.maximum(N - 1.0, 0.0) / 3.9767
    return 1.0 - np.exp(-x ** 0.53327)
# def _sigmoid(N, k, N0):
# # ---------- 置信度 估计2 ----------
#     return 1.0 / (1.0 + np.exp(-k * (N - N0)))



def win_mean_std(x, w):
    """中心 ±w 窗口的 mean/std, cumsum O(N), 含边界退化窗
    (int32 索引 + s/s2 原地复用为 mean/std, 浮点运算顺序与标量版一致, 结果 bit 级不变)"""
    n = len(x)
    cs = np.zeros(n + 1, dtype=np.float64)
    cs2 = np.zeros(n + 1, dtype=np.float64)
    np.cumsum(x, dtype=np.float64, out=cs[1:])
    np.cumsum(x * x, dtype=np.float64, out=cs2[1:])

    itype = np.int32 if n < 2 ** 31 - 1 else np.int64   # 48k 下支持 12.4 小时, 超长自动回退
    idx = np.arange(n, dtype=itype)
    lo = np.clip(idx - w, 0, n)
    hi = np.clip(idx + w + 1, 0, n)

    cnt = (hi - lo).astype(np.float64)
    s = cs[hi] - cs[lo]
    s2 = cs2[hi] - cs2[lo]
    s /= cnt                                    # mean 原地写入 s
    s2 /= cnt
    s2 -= s * s                                 # var, 仅 1 个临时数组
    np.maximum(s2, 0.0, out=s2)
    np.sqrt(s2, out=s2)                         # std 原地写入 s2
    return s, s2


def merge_events(idx, half, n):
    """相邻触发点合并为 [start, end) 区间事件; idx 需已排序"""
    if len(idx) == 0:
        return []
    spans = []
    s = e = int(idx[0])
    for i in idx[1:]:
        i = int(i)
        if i - e <= 2 * half:
            e = i
        else:
            spans.append((max(s - half, 0), min(e + half + 1, n)))
            s = e = i
    spans.append((max(s - half, 0), min(e + half + 1, n)))
    return spans


def detect_channel(audio, sr, P=dict(PARAMS)):
    """单通道严格检测, 返回 [(label, start_sample, end_sample, conf)]

    conf = conf_weibull(N_eff) ∈ [0,1], 事件级置信度:
      - P1:       N_eff = 事件窗内 y/dy/ddy 的最大 σ 倍数
      - CutOFF / M1 / M2: N_eff = 1 + max(0, 跳变 dB 余量)/conf_db_step,
                  跳变 dB 余量 = 20log10(跳变幅度) - 20log10(对应检测门限),
                  门限处 conf=0, 每 +conf_db_step dB 等效 +1σ
    """
    n = len(audio)
    events = []
    if n < 16:
        return events

    x = audio.astype(np.float64, copy=False)
    absx = np.abs(x)
    maxx = float(absx.max())
    if maxx < 1e-3:                       # 静音文件, 直接跳过(原版同)
        return events

    minmin = min(maxx / 1000.0, 1e-5)     # 原版零门限
    maxmax = max(maxx / 100.0, 4e-5)      # 原版大样本门限
    zero = absx < minmin
    loud = absx > maxmax
    pop_aware = P["pop_aware"]
    step_db = P.get("conf_db_step", 3.0)

    dy = np.zeros(n)
    dy[1:] = np.diff(x)
    ddy = np.zeros(n)
    ddy[1:-1] = x[2:] - 2 * x[1:-1] + x[:-2]

    # ---------------- CutOFF: 连续相同样本游程 (>= cutoff_len) ----------------
    same = (x[1:] == x[:-1])
    run_bnd = np.flatnonzero(~same)
    starts = np.concatenate(([0], run_bnd + 1))
    ends = np.concatenate((run_bnd + 1, [n]))
    lens = ends - starts
    vals = x[starts]
    prev = np.where(starts > 0, x[np.maximum(starts - 1, 0)], vals)
    entry = np.abs(vals - prev)
    ok = (lens >= P["cutoff_len"]) & (np.abs(vals) > maxx / 10) & (entry > pop_aware)

    if starts[0] == 0 and lens[0] >= P["cutoff_len"]:
        ok[0] = abs(vals[0]) > maxx / 10
    nxt = np.where(ends < n, x[np.minimum(ends, n - 1)], vals)
    jump = np.maximum(entry, np.abs(vals - nxt))      # 入口/出口跳变取大
    gate_db = 20.0 * np.log10(pop_aware)
    for j in np.flatnonzero(ok):
        margin_db = 20.0 * np.log10(max(float(jump[j]), 1e-12)) - gate_db
        conf = float(conf_weibull(1.0 + max(margin_db, 0.0) / step_db))
        events.append(("CutOFF", int(starts[j]), int(ends[j]), conf))

    # ---------------- 零填充 M1/M2 (仅 3 连零) ----------------
    # 低能量剔除: 窗口(±2, 同原版 idx-2:idx+3)内最大值 < pop_aware 的候选不处理
    wmax = absx.copy()
    for k in (1, 2, 3):
        wmax[k:] = np.maximum(wmax[k:], absx[:-k])
        wmax[:-k] = np.maximum(wmax[:-k], absx[k:])
    energy_ok = wmax >= pop_aware

    m1 = np.zeros(n, bool)
    m2 = np.zeros(n, bool)
    if n > 3:
        m1[1:n - 2] = (zero[1:n - 2] & zero[2:n - 1] & zero[3:n] & loud[0:n - 3] & energy_ok[1:n - 2])
        m2[2:n - 1] = (zero[2:n - 1] & zero[1:n - 2] & zero[0:n - 3] & loud[3:n] & energy_ok[2:n - 1])
    gate_db_m = 20.0 * np.log10(maxmax)
    for mask, label in ((m1, "M1"), (m2, "M2")):
        for s0, e0 in merge_events(np.flatnonzero(mask), 2, n):
            jump_amp = float(absx[s0:e0].max()) if e0 > s0 else 0.0
            margin_db = 20.0 * np.log10(max(jump_amp, 1e-12)) - gate_db_m
            conf = float(conf_weibull(1.0 + max(margin_db, 0.0) / step_db))
            events.append((label, s0, e0, conf))

    # ---------------- P1: 滑窗 5σ 离群 + dy 必需 + 稳态门限 ----------------
    w = max(4, int(sr * P["win_ms"] / 1000.0))
    mu_y, sd_y = win_mean_std(x, w)
    mu_dy, sd_dy = win_mean_std(dy, w)
    mu_ddy, sd_ddy = win_mean_std(ddy, w)

    k = P["sigma_k"]
    oy = np.abs(x - mu_y) > k * (sd_y + 1e-12)
    ody = np.abs(dy - mu_dy) > k * (sd_dy + 1e-12)
    oddy = np.abs(ddy - mu_ddy) > k * (sd_ddy + 1e-12)

    bigjump = np.zeros(n, bool)
    bigjump[1:] |= np.abs(dy[1:]) >= maxmax
    bigjump[:-1] |= np.abs(dy[1:]) >= maxmax

    votes = oy.astype(np.int8) + ody.astype(np.int8) + oddy.astype(np.int8)

    cand = bigjump.copy()
    cand[:3] = False
    cand[-3:] = False
    if P.get("dy_required", True):  cand &= ody
    if P.get("steady_gate", True):  # 原版: if abs(meany) > abs(mean)/10: continue
        stable = np.abs(mu_dy) <= np.abs(mu_y) / 10.0
        cand &= stable
    hit = cand & (votes >= 2)
    for s0, e0 in merge_events(np.flatnonzero(hit), max(w // 2, 2), n):
        z = max(
            float(np.max(np.abs(x[s0:e0] - mu_y[s0:e0]) / (sd_y[s0:e0] + 1e-12))),
            float(np.max(np.abs(dy[s0:e0] - mu_dy[s0:e0]) / (sd_dy[s0:e0] + 1e-12))),
            float(np.max(np.abs(ddy[s0:e0] - mu_ddy[s0:e0]) / (sd_ddy[s0:e0] + 1e-12))),
        )
        events.append(("P1", s0, e0, float(conf_weibull(z))))

    return events




if __name__ == "__main__":

    def detect_file(path, P, max_events=20000):
        try:
            a, sr = sf.read(path, dtype="float32", always_2d=True)
        except Exception as e:                                   # noqa: BLE001
            return {"file": os.path.basename(path), "error": str(e)[:120], "events": []}

        events = []
        if a.shape[0] >= 16:
            for ch in range(min(a.shape[1], 16)):
                ev = detect_channel(a[:, ch], sr, P)
                for label, s, e, conf in ev:
                    events.append((label, s / sr, e / sr, ch, conf))
        events.sort(key=lambda t: (t[1], t[0]))
        merged = []
        for label, t0, t1, ch, conf in events:
            if merged and merged[-1][0] == label and t0 - merged[-1][2] < 0.005:
                prev_ = merged[-1]
                merged[-1] = (label, prev_[1], max(t1, prev_[2]), max(conf, prev_[3]))
            else:
                merged.append((label, t0, t1, conf))
        return {"file": os.path.basename(path), "sr": sr, "dur": a.shape[0] / sr,
                "ch": a.shape[1], "error": "", "events": merged[:max_events]}


    def worker(args):
        path, P, max_events = args
        r = detect_file(path, P, max_events)
        counts = {k: 0 for k in LABELS}
        for ev in r["events"]:
            if ev[0] in counts:
                counts[ev[0]] += 1
        r["counts"] = counts
        r["score"] = sum(SCORE_W.get(ev[0], 1.0) for ev in r["events"])
        r["conf_max"] = max((ev[3] for ev in r["events"]), default=0.0)
        r["score_conf"] = sum(SCORE_W.get(ev[0], 1.0) * ev[3] for ev in r["events"])
        return r


    def main():
        ap = argparse.ArgumentParser(description="样本级杂音严格模式预筛(低误报)")
        ap.add_argument("wav_dir", help="WAV 目录(如 ALL_WAVS, 递归扫描)")
        ap.add_argument("-o", "--out", default=None,
                        help="汇总CSV路径(默认 <wav_dir>/_anomaly_report_strict.csv)")
        ap.add_argument("--workers", type=int, default=min(os.cpu_count() or 4, 20))
        ap.add_argument("--max-events-file", type=int, default=20000)
        args = ap.parse_args()

        P = dict(PARAMS)
        wav_dir = os.path.abspath(args.wav_dir)
        out = args.out or os.path.join(wav_dir, "_anomaly_report_strict.csv")
        files = sorted(os.path.join(dp, f) for dp, _, fns in os.walk(wav_dir)
                    for f in fns if f.lower().endswith(".wav"))
        print(f"待筛文件: {len(files)}   workers={args.workers}   "
            f"sigma={P['sigma_k']} cutoff_len={P['cutoff_len']} (严格模式)")

        t0 = time.perf_counter()
        results, done = [], 0
        with ProcessPoolExecutor(max_workers=args.workers) as pool:
            futs = [pool.submit(worker, (f, P, args.max_events_file)) for f in files]
            for fu in as_completed(futs):
                results.append(fu.result())
                done += 1
                if done % 100 == 0 or done == len(files):
                    el = time.perf_counter() - t0
                    print(f"  {done}/{len(files)}  {el:.0f}s  {done/el:.1f} files/s")
        results.sort(key=lambda r: r["file"])
        el = time.perf_counter() - t0

        with open(out, "w", newline="", encoding="utf-8-sig") as f:
            w = csv.writer(f)
            w.writerow(["file", "score", "score_conf", "conf_max", "n_events", "dur_s", "ch"]
                    + LABELS + ["first_events", "error"])
            for r in results:
                first = ";".join(f"{l}@{t:.2f}({c:.2f})"
                                for l, t, _, c in r["events"][:5])
                w.writerow([r["file"], round(r["score"], 1),
                            round(r.get("score_conf", 0.0), 1),
                            round(r.get("conf_max", 0.0), 3),
                            len(r["events"]), round(r.get("dur", 0), 2), r.get("ch", 0)]
                        + [r["counts"][k] for k in LABELS] + [first, r.get("error", "")])

        ev_path = out.replace(".csv", "") + ".events.csv"
        with open(ev_path, "w", newline="", encoding="utf-8-sig") as f:
            w = csv.writer(f)
            w.writerow(["file", "label", "t_start", "t_end", "score"])
            for r in results:
                for label, t0_, t1_, conf in r["events"]:
                    w.writerow([r["file"], label, round(t0_, 4), round(t1_, 4),
                                round(conf, 4)])

        n_hit = sum(1 for r in results if r["events"])
        tot_ev = sum(len(r["events"]) for r in results)
        errs = [r for r in results if r.get("error")]
        print(f"\n===== 完成 {el:.1f}s =====")
        print(f"命中文件: {n_hit}/{len(results)}   事件总数: {tot_ev}   读取失败: {len(errs)}")
        c = Counter(ev[0] for r in results for ev in r["events"])
        print("事件分布:", dict(c))
        print(f"汇总: {out}\n明细: {ev_path}")
        for r in sorted(results, key=lambda r: -r["score"])[:10]:
            print(f"  {r['score']:8.1f}  {r['file'][:70]}")


    main()


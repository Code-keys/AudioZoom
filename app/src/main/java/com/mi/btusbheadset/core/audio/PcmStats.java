package com.mi.btusbheadset.core.audio;

import com.mi.btusbheadset.NativeApi;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * 16bit PCM 的电平统计：RMS / 峰值 dBFS，以及按时间分段的 RMS 曲线。
 *
 * <p>杂音检测主要看三个量：
 * <ul>
 *   <li><b>RMS dBFS</b> —— 整体响度；</li>
 *   <li><b>峰值 dBFS</b> —— 贴近 0 dBFS 说明削波/爆音；</li>
 *   <li><b>分段 RMS</b> —— 曲线上的突刺是杂音，凹陷是断音。</li>
 * </ul>
 */
public final class PcmStats {

    /** dBFS 下限，静音归一到这里而不是 -Infinity。 */
    public static final double SILENCE_DB = -120.0;

    /** 满刻度（16bit 正峰）。 */
    private static final double FULL_SCALE = 32768.0;

    /** 杂音检测的标签名，下标即 {@code DetectAudioPOP} 返回的 label 值。 */
    private static final String[] POP_NAMES = {"CutOFF", "M1", "M2", "P1"};

    private final int mSegmentMs;

    private long mSamples;          // 所有声道的采样总数
    private long mFrames;           // 帧数（= 每声道采样数）
    private double mSumSquares;
    private int mPeak;
    private final List<double[]> mSegments = new ArrayList<>();   // [sumSquares, count]

    // NativeApi.DetectAudioPOP 的累计事件，时刻已折算到整段音频的时间轴（秒）
    private final List<Integer> mPopLabel = new ArrayList<>();
    private final List<Float> mPopStart = new ArrayList<>();
    private final List<Float> mPopEnd = new ArrayList<>();
    private final List<Float> mPopConf = new ArrayList<>();

    public PcmStats() {
        this(1000);
    }

    /** @param segmentMs 分段时长，毫秒 */
    public PcmStats(int segmentMs) {
        mSegmentMs = segmentMs <= 0 ? 1000 : segmentMs;
    }

    /** 喂入 16bit little-endian PCM。 */
    public void add(byte[] pcm, int offset, int length, int sampleRate, int channels) {
        int ch = Math.max(1, channels);
        int frameBytes = ch * 2;
        long segmentFrames = Math.max(1, ((long) Math.max(1, sampleRate) * mSegmentMs) / 1000L);

        // 杂音检测：返回的时刻相对本缓冲起点，加上已累计帧数折算成整段音频的时刻。
        // mFrames 必须在下面的累加循环之前取，否则偏移会算多。
        addPopEvents(NativeApi.DetectAudioPOP(pcm, offset, length, sampleRate, channels, 2),
                mFrames / (double) Math.max(1, sampleRate));

        for (int i = offset; i + frameBytes <= offset + length; i += frameBytes) {
            double frameSq = 0;
            for (int c = 0; c < ch; c++) {
                int idx = i + c * 2;

                int sample = (short) (((pcm[idx + 1] & 0xFF) << 8) | (pcm[idx] & 0xFF));

                int abs = sample < 0 ? -sample : sample;
                if (abs > mPeak) {
                    mPeak = abs;
                }
                frameSq += (double) sample * sample;
            }
            mSumSquares += frameSq;
            mSamples += ch;

            int segIdx = (int) (mFrames / segmentFrames);
            while (mSegments.size() <= segIdx) {
                mSegments.add(new double[]{0, 0});
            }
            double[] seg = mSegments.get(segIdx); seg[0] += frameSq; seg[1] += ch;
            mFrames++;
        }
    }

    /** 把一次 DetectAudioPOP 的结果并进来，{@code baseSec} 为该缓冲起点在整段音频里的秒数。 */
    private void addPopEvents(Map<String, ArrayList<Float>> pop, double baseSec) {
        if (pop == null) {
            return;
        }
        ArrayList<Float> label = pop.get("label");
        ArrayList<Float> start = pop.get("start");
        ArrayList<Float> end = pop.get("end");
        ArrayList<Float> conf = pop.get("conf");
        if (label == null || start == null || end == null || conf == null) {
            return;
        }
        int n = Math.min(label.size(), Math.min(start.size(), Math.min(end.size(), conf.size())));
        for (int i = 0; i < n; i++) {
            addPopEvent(label.get(i).intValue(),
                    (float) (start.get(i) + baseSec), (float) (end.get(i) + baseSec), conf.get(i));
        }
    }

    /** 直接登记一次杂音事件，时刻为整段音频时间轴（秒）。测试注入用。 */
    public void addPopEvent(int label, float startSec, float endSec, float conf) {
        mPopLabel.add(label);
        mPopStart.add(startSec);
        mPopEnd.add(endSec);
        mPopConf.add(conf);
    }

    /** 杂音标签名，下标即 {@code DetectAudioPOP} 返回的 label 值。 */
    public static String popName(int label) {
        return (label >= 0 && label < POP_NAMES.length) ? POP_NAMES[label] : "?" + label;
    }

    /** 杂音事件总数（跨所有 {@link #add} 累计）。 */
    public int popCount() {
        return mPopLabel.size();
    }

    /** 杂音事件明细，按时间排序：{@code [label, startSec, endSec, conf]}。 */
    public List<float[]> popEvents() {
        List<float[]> out = new ArrayList<>();
        for (int i = 0; i < mPopLabel.size(); i++) {
            out.add(new float[]{mPopLabel.get(i), mPopStart.get(i), mPopEnd.get(i),
                    mPopConf.get(i)});
        }
        return out;
    }

    /** 杂音检测（{@link NativeApi#DetectAudioPOP}）的多行摘要，给界面看。 */
    public String popSummary() {
        if (mPopLabel.isEmpty()) {
            return "杂音检测  无事件\n";
        }
        int[] counts = new int[POP_NAMES.length];
        for (int label : mPopLabel) {
            if (label >= 0 && label < counts.length) {
                counts[label]++;
            }
        }
        StringBuilder sb = new StringBuilder();
        sb.append(String.format(Locale.US,
                "杂音检测  CutOFF %d  M1 %d  M2 %d  P1 %d   (共 %d 处)\n",
                counts[0], counts[1], counts[2], counts[3], mPopLabel.size()));

        final int max = 12;
        sb.append("杂音明细  ");
        for (int i = 0; i < mPopLabel.size() && i < max; i++) {
            if (i > 0) {
                sb.append(" | ");
            }
            int label = mPopLabel.get(i);
            sb.append(String.format(Locale.US, "%.4fs~%.4fs %s(%.2f)",
                    mPopStart.get(i), mPopEnd.get(i),
                    popName(label),
                    mPopConf.get(i)));
        }
        if (mPopLabel.size() > max) {
            sb.append(" | …");
        }
        sb.append('\n');
        return sb.toString();
    }

    /** 帧数（每声道采样数）。 */
    public long frames() {
        return mFrames;
    }

    /** 整体 RMS，dBFS。静音返回 {@link #SILENCE_DB}。 */
    public double rmsDbfs() {
        return toDb(Math.sqrt(mSumSquares / Math.max(1, mSamples)) / FULL_SCALE);
    }

    /** 峰值，dBFS。 */
    public double peakDbfs() {
        return toDb(mPeak / FULL_SCALE);
    }

    /** 每段的 RMS dBFS。 */
    public List<Double> segmentRmsDbfs() {
        List<Double> out = new ArrayList<>();
        for (double[] seg : mSegments) {
            if (seg[1] <= 0) {
                continue;
            }
            out.add(toDb(Math.sqrt(seg[0] / seg[1]) / FULL_SCALE));
        }
        return out;
    }

    /** 分段统计：min / p50 / max，单位 dBFS。 */
    public double[] segmentRange() {
        List<Double> seg = segmentRmsDbfs();
        if (seg.isEmpty()) {
            return new double[]{SILENCE_DB, SILENCE_DB, SILENCE_DB};
        }
        List<Double> sorted = new ArrayList<>(seg);
        Collections.sort(sorted);
        return new double[]{sorted.get(0), sorted.get(sorted.size() / 2),
                sorted.get(sorted.size() - 1)};
    }

    /** 最响的段（索引 + dBFS），用来定位爆音/杂音时刻。 */
    public double[] loudestSegment() {
        List<Double> seg = segmentRmsDbfs();
        double best = SILENCE_DB;
        int bestIdx = -1;
        for (int i = 0; i < seg.size(); i++) {
            if (seg.get(i) > best) {
                best = seg.get(i);
                bestIdx = i;
            }
        }
        return new double[]{bestIdx, best};
    }

    private static double toDb(double linear) {
        if (linear <= 1e-12) {
            return SILENCE_DB;
        }
        return 20.0 * Math.log10(linear);
    }

    /** 给界面看的多行摘要。 */
    public String summary() {
        double[] range = segmentRange();
        double[] loudest = loudestSegment();
        StringBuilder sb = new StringBuilder();
        sb.append(String.format(Locale.US, "PCM 电平  RMS %.1f dBFS   峰值 %.1f dBFS\n",
                rmsDbfs(), peakDbfs()));
        sb.append(String.format(Locale.US, "分段 RMS  %.1f / %.1f / %.1f dBFS (min/p50/max)\n",
                range[0], range[1], range[2]));
        if (loudest[0] >= 0) {
            sb.append(String.format(Locale.US, "最响段    第 %.0f 段 @ %.1f dBFS\n",
                    loudest[0], loudest[1]));
        }
        sb.append(segmentBar());
        return sb.toString();
    }

    /** 分段 RMS 的字符曲线，便于肉眼看突刺/凹陷。 */
    public String segmentBar() {
        List<Double> seg = segmentRmsDbfs();
        if (seg.isEmpty()) {
            return "";
        }
        final char[] ramp = "▁▂▃▄▅▆▇█".toCharArray();
        StringBuilder sb = new StringBuilder("RMS 曲线  ");
        for (Double d : seg) {
            double norm = (d - SILENCE_DB) / (0 - SILENCE_DB);   // -120dB→0, 0dB→1
            if (norm < 0) {
                norm = 0;
            }
            if (norm > 1) {
                norm = 1;
            }
            sb.append(ramp[(int) (norm * (ramp.length - 1) + 0.5)]);
        }
        sb.append(String.format(Locale.US, "  (%d 段 x %d ms)\n", seg.size(), mSegmentMs));
        return sb.toString();
    }
}

package com.mi.btusbheadset.core.audio;

/**
 * 样本级杂音「严格模式」检测 —— C++ 实现的 JNI 桥接。
 *
 * <p>算法移植自 {@code AudioQualityDet_strict.py} 的 {@code detect_channel()}：
 * CutOFF（连续相同样本游程）、M1/M2（3 连零填充）、P1（滑窗 5σ 离群 + dy 必需 + 稳态门限）。
 *
 * <p>返回扁平 {@code double[]}，每 4 个元素为一条事件：
 * <pre>
 *   [label, startSample, endSample, conf] × Nevents
 * </pre>
 * 区间为样本下标 {@code [start, end)}；{@code conf ∈ [0,1]} 为 Weibull 校准置信度。
 *
 * <p>多声道时逐声道调用即可（本方法只处理单声道）。
 */
public final class AudioQualityDetector {

    static {
        System.loadLibrary("btusbheadset");
    }

    /** 事件标签，与 native 侧 {@code Label} 枚举一致。 */
    public static final int LABEL_CUTOFF = 0;
    public static final int LABEL_M1 = 1;
    public static final int LABEL_M2 = 2;
    public static final int LABEL_P1 = 3;

    private AudioQualityDetector() {
    }

    /** 标签常量表，下标即 label 值。 */
    public static final String[] LABEL_NAMES = {"CutOFF", "M1", "M2", "P1"};

    /**
     * 检测单声道归一化浮点音频。
     *
     * @param audio      归一化到 [-1,1] 的单声道样本
     * @param sampleRate 采样率（Hz），决定 P1 滑窗宽度
     * @return 扁平事件数组 {@code [label, startSample, endSample, conf] × N}，无事件时长度为 0
     */
    public static native double[] detectChannel(float[] audio, int sampleRate);

    /**
     * 检测单声道 16bit PCM 音频（内部按 /32768 归一化）。
     *
     * @param audio      16bit 单声道样本
     * @param sampleRate 采样率（Hz）
     * @return 扁平事件数组 {@code [label, startSample, endSample, conf] × N}，无事件时长度为 0
     */
    public static native double[] detectChannelPcm16(short[] audio, int sampleRate);
}

package com.mi.btusbheadset.core.snoop;

import android.content.Context;
import android.content.SharedPreferences;

import com.mi.btusbheadset.core.audio.AacWavDecoder;
import com.mi.btusbheadset.core.audio.PcmStats;

import java.io.File;
import java.io.FileOutputStream;
import java.util.List;
import java.util.Locale;

/**
 * BT 空包抓取 / 解析的共享管线：界面按钮和对外广播（{@code ActionReceiver}）都走这里，
 * 抓取状态互通——广播抓的包界面也能解析，反之亦然。
 *
 * <p>抓取状态（快照文件 / 窗口起点 / 抓取中）持久化到 SharedPreferences：
 * 对外广播每次可能落在新进程，进程被杀后状态也不能丢。
 *
 * <p>四类杂音（{@code DetectAudioPOP} 的 label）：CutOFF / M1 / M2 / P1。
 * {@link AnalyzeResult#noiseInfo()} 输出四类杂音的 info 字符串，无杂音输出 {@code 200}。
 */
public final class SnoopActions {

    /** 无杂音时 {@link AnalyzeResult#noiseInfo()} 的输出。 */
    public static final String NO_NOISE = "200";

    private static final String PREFS = "snoop_actions";

    private static boolean sLoaded;        // 本进程是否已从 prefs 载入
    private static File sFile;             // 最近一次抓取落盘的快照
    private static long sStartOffset = -1; // 抓取窗口起点（开启抓取时记下）
    private static boolean sCapturing;     // 抓取窗口是否打开
    private static boolean sBusy;          // 抓取/解析进行中（仅进程内）

    private SnoopActions() {
    }

    private static synchronized void load(Context context) {
        if (sLoaded) {
            return;
        }
        SharedPreferences p = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        String path = p.getString("file", null);
        sFile = path == null ? null : new File(path);
        sStartOffset = p.getLong("offset", -1);
        sCapturing = p.getBoolean("capturing", false);
        sLoaded = true;
    }

    private static synchronized void save(Context context) {
        // commit() 同步落盘：广播链路里进程随时可能被杀，apply() 的异步写会丢状态
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
                .putString("file", sFile == null ? null : sFile.getAbsolutePath())
                .putLong("offset", sStartOffset)
                .putBoolean("capturing", sCapturing)
                .commit();
    }

    /** 抓取窗口是否打开（按钮是否应显示「关闭 空包抓取」）。 */
    public static synchronized boolean isCapturing(Context context) {
        load(context);
        return sCapturing;
    }

    /** 最近一次抓取的快照文件，没有则 null。 */
    public static synchronized File currentFile(Context context) {
        load(context);
        return sFile;
    }

    /** 抓取/解析是否进行中。 */
    public static synchronized boolean isBusy() {
        return sBusy;
    }

    /** 占用管线；已在忙则返回 false。用完必须 {@link #endWork()}。 */
    public static synchronized boolean beginWork() {
        if (sBusy) {
            return false;
        }
        sBusy = true;
        return true;
    }

    public static synchronized void endWork() {
        sBusy = false;
    }

    /**
     * 开关式抓取，等价于点击「抓取 BT 空包」按钮：
     * 开启 = 清空缓冲区（旧快照 + 旧结果）并记下起点，打开 full 抓包；
     * 关闭 = 关 full 抓包，把起点之后的包落成快照。
     */
    public static synchronized CaptureResult toggleCapture(Context context) {
        load(context);
        return sCapturing ? stopCapture(context) : startCapture(context);
    }

    /** 开启抓取：清空缓冲区、记起点、开 full 抓包。纯内存操作，不抛异常。 */
    public static synchronized CaptureResult startCapture(Context context) {
        load(context);
        BtsnoopCapture.clearSnapshots(
                new File(context.getFilesDir(), "btsnoop"),
                new File(context.getFilesDir(), "a2dp"));
        sFile = null;
        sStartOffset = BtsnoopCapture.currentLogLength();
        sCapturing = true;
        BtsnoopCapture.enableFullMode();

        String mode = BtsnoopCapture.isFullMode() ? "full 完整" : "截断 disabled";
        save(context);
        String text = sStartOffset < 0
                ? "⚠ 读不到 " + BtsnoopCapture.LOG_DIR + "，抓取窗口起点未知\n"
                  + "复现完杂音后关闭 空包抓取"
                : "已清空缓冲区，起点 offset = " + sStartOffset + "\n"
                  + "抓包模式 = " + mode + "（抓空包不用重启蓝牙）\n"
                  + "现在复现杂音，完成后关闭 空包抓取";
        return new CaptureResult(true, null, text);
    }

    /** 关闭抓取：关 full 抓包并落盘快照。IO 失败时 {@code file} 为 null，{@code text} 说明原因。 */
    public static synchronized CaptureResult stopCapture(Context context) {
        load(context);
        BtsnoopCapture.disableFullMode();
        try {
            File dir = new File(context.getFilesDir(), "btsnoop");
            BtsnoopCapture.Snapshot snap = BtsnoopCapture.capture(dir, sStartOffset);
            sFile = snap.file;
            sCapturing = false;
            save(context);
            String text = snap.summary() + "抓包模式 = "
                    + BtsnoopCapture.currentMode() + "（已关闭 full，省存储）\n";
            return new CaptureResult(false, snap.file, text);
        } catch (Throwable t) {
            sCapturing = false;
            save(context);
            return new CaptureResult(false, null, "抓取失败: " + t);
        }
    }

    /**
     * 解析空包：出杂音指标 + 对端原始音频帧，并解码成 WAV。同步执行，调用方自己放线程。
     * 不抛异常，失败原因放 {@link AnalyzeResult#failReason}。
     */
    public static synchronized AnalyzeResult analyze(Context context) {
        load(context);
        AnalyzeResult out = new AnalyzeResult();
        File src = sFile;
        if (src == null || !src.exists()) {
            out.failReason = "先抓取 BT 空包";
            out.text = "先点「抓取 BT 空包」";
            return out;
        }
        StringBuilder sb = new StringBuilder();
        try {
            // 只分析抓取窗口内的包（开启抓取时记下的起点）
            A2dpStreamAnalyzer.Result r = A2dpStreamAnalyzer.analyze(src, sStartOffset);
            out.stream = r;
            sb.append(r.summary());

            if (r.rawFrames.length > 0 && r.adts.length > 0) {
                File dir = new File(context.getFilesDir(), "a2dp");
                if (!dir.exists()) {
                    dir.mkdirs();
                }
                File raw = new File(dir, "a2dp_raw." + r.codec);
                File wav = new File(dir, "a2dp_raw.wav");
                writeFile(raw, r.rawFrames);
                PcmStats stats = AacWavDecoder.decode(r.adts, wav, null);
                out.raw = raw;
                out.wav = wav;
                out.stats = stats;
                long samples = stats.frames();
                sb.append("已保存   ").append(raw.getName()).append("  ")
                        .append(formatBytes(raw.length())).append('\n');
                if (samples > 0) {
                    float seconds = samples / 48000f;
                    out.seconds = seconds;
                    sb.append("解码     ").append(wav.getName()).append("  ")
                            .append(samples).append(" 采样 ≈ ")
                            .append(String.format(Locale.US, "%.1f", seconds))
                            .append(" s\n");
                    sb.append(stats.summary());
                    sb.append(stats.popSummary());
                } else {
                    sb.append("解码失败\n");
                    out.failReason = "解码失败";
                }
            } else if (r.packets == 0) {
                sb.append("\n没有解析出媒体流——日志里可能没有播放期间的空包\n");
                out.failReason = "没有解析出媒体流";
            } else {
                sb.append("\n已解析出 ").append(r.packets)
                        .append(" 个 RTP 包，但没能提取压缩帧（编码 ")
                        .append(r.codec).append("）\n");
                out.failReason = "没能提取压缩帧";
            }
        } catch (Throwable t) {
            sb.append("解析失败: ").append(t).append('\n');
            out.failReason = "解析失败: " + t;
        }
        out.text = sb.toString();
        return out;
    }

    public static String formatBytes(long bytes) {
        if (bytes < 1024) {
            return bytes + " B";
        }
        if (bytes < 1024 * 1024) {
            return String.format(Locale.US, "%.0f KB", bytes / 1024f);
        }
        return String.format(Locale.US, "%.1f MB", bytes / (1024f * 1024f));
    }

    private static void writeFile(File f, byte[] data) throws java.io.IOException {
        FileOutputStream out = new FileOutputStream(f);
        try {
            out.write(data);
        } finally {
            out.close();
        }
    }

    /** 一次抓取（开启 / 关闭）的结果。 */
    public static final class CaptureResult {
        /** true = 这次是开启抓取；false = 关闭抓取（或抓取失败）。 */
        public final boolean started;
        /** 关闭抓取时落盘的快照，开启或失败为 null。 */
        public final File file;
        /** 界面/广播可直接展示的说明文字。 */
        public final String text;

        CaptureResult(boolean started, File file, String text) {
            this.started = started;
            this.file = file;
            this.text = text;
        }
    }

    /** 一次「解析空包 / 分析音频」的结果。 */
    public static final class AnalyzeResult {
        /** 给界面看的大段文字（流指标 + 电平 + 杂音明细）。 */
        public String text = "";
        /** 解析/解码失败原因，成功为 null。 */
        public String failReason;
        public File raw;
        public File wav;
        public A2dpStreamAnalyzer.Result stream;
        public PcmStats stats;
        /** 解码出的音频时长（秒），未解码出为 0。 */
        public float seconds;

        /**
         * 对外广播输出：四类杂音（CutOFF/M1/M2/P1）的 info；
         * 无杂音输出 {@link #NO_NOISE}（{@code 200}）；解析/解码失败输出 {@code ERROR: 原因}。
         */
        public String noiseInfo() {
            if (failReason != null || stats == null) {
                return "ERROR: " + (failReason != null ? failReason : "解码失败");
            }
            List<float[]> events = stats.popEvents();
            if (events.isEmpty()) {
                return NO_NOISE;
            }
            int[] counts = new int[4];
            StringBuilder sb = new StringBuilder();
            for (float[] e : events) {
                int label = (int) e[0];
                if (label >= 0 && label < counts.length) {
                    counts[label]++;
                }
            }
            sb.append(String.format(Locale.US, "CutOFF:%d M1:%d M2:%d P1:%d",
                    counts[0], counts[1], counts[2], counts[3]));
            for (float[] e : events) {
                sb.append(String.format(Locale.US, " | %.4fs~%.4fs %s(%.2f)",
                        e[1], e[2], PcmStats.popName((int) e[0]), e[3]));
            }
            return sb.toString();
        }
    }
}

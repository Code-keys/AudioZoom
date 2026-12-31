package com.mi.btusbheadset.core.snoop;

import android.content.Context;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Comparator;
import java.util.Date;
import java.util.Locale;
import com.mi.btusbheadset.core.util.SysProp;

/**
 * 抓取蓝牙空包（HCI snoop 日志）。
 *
 * <p>日志在 {@code /data/misc/bluetooth/logs/}，目录和文件都是 0666，App 可直接读。
 * {@code persist.bluetooth.btsnooplogmode} 只在蓝牙栈启动时读取，改完要重启蓝牙才生效
 * （{@code cmd bluetooth_manager disable && enable}）。模式不是 {@code full} 时写出来的是
 * {@code btsnooz_*} 截断日志，载荷会被截到十几字节，解析不出媒体流。
 */
public final class BtsnoopCapture {

    private static final String TAG = "BtUsbHeadset";

    /** 蓝牙栈写 snoop 日志的目录。 */
    public static final String LOG_DIR = "/data/misc/bluetooth/logs";
    private static final String PROP_MODE = "persist.bluetooth.btsnooplogmode";

    public static final class Snapshot {
        public File file;
        public long bytes;
        public boolean fullMode;
        /** 抓取窗口起点（在源日志里的偏移），解析时只看这之后的记录。 */
        public long startOffset;
        /** 窗口内新增的字节数。 */
        public long windowBytes;
        public String note = "";

        public String summary() {
            if (file == null) {
                return "没有抓到空包文件" + (note.isEmpty() ? "" : ("\n" + note));
            }
            StringBuilder sb = new StringBuilder();
            sb.append("文件   ").append(file.getName()).append('\n');
            sb.append("大小   ").append(bytes / 1024).append(" KB");
            sb.append("  (窗口新增 ").append(windowBytes / 1024).append(" KB)\n");
            sb.append("模式   ").append(fullMode ? "full 完整" : "截断 filtered").append('\n');
            if (!note.isEmpty()) {
                sb.append(note).append('\n');
            }
            return sb.toString();
        }
    }

    private BtsnoopCapture() {
    }

    /** 当前抓包模式属性值（full / disabled / 空）。 */
    public static String currentMode() {
        return SysProp.get(PROP_MODE, "disabled").trim();
    }

    /** 当前是否已经开了 full 抓包模式。 */
    public static boolean isFullMode() {
        return "full".equals(currentMode());
    }

    /**
     * 打开 full 抓包模式。
     *
     * @return true 属性写成功；还需要重启蓝牙才真正生效
     */
    public static boolean enableFullMode() {
        return SysProp.set(PROP_MODE, "full");
    }

    /**
     * 关闭 full 抓包模式，回到截断日志（省存储）。
     *
     * @return true 属性写成功
     */
    public static boolean disableFullMode() {
        return SysProp.set(PROP_MODE, "disabled");
    }

    /** 最新的空包日志文件，没有返回 null。 */
    public static File newestLog() {
        File[] files = new File(LOG_DIR).listFiles();
        if (files == null) {
            return null;
        }
        Arrays.sort(files, new Comparator<File>() {
            @Override
            public int compare(File a, File b) {
                return Long.compare(b.lastModified(), a.lastModified());
            }
        });
        for (File f : files) {
            if (f.isFile() && f.getName().startsWith("btsnoop")) {
                return f;
            }
        }
        return null;
    }

    /**
     * 当前日志长度，用作抓取窗口的起点。
     *
     * <p>full 模式是追加写的，记下这个偏移就等价于"清空抓包缓冲区"。
     *
     * @return 日志当前字节数；读不到返回 -1
     */
    public static long currentLogLength() {
        File f = newestLog();
        return f == null ? -1 : f.length();
    }

    /** 清掉之前的抓取快照和分析产物。 */
    public static void clearSnapshots(File... dirs) {
        for (File dir : dirs) {
            File[] files = dir == null ? null : dir.listFiles();
            if (files == null) {
                continue;
            }
            for (File f : files) {
                if (f.isFile()) {
                    f.delete();
                }
            }
        }
    }

    /**
     * 把 {@link #LOG_DIR} 里最新的空包日志拷到 App 私有目录。
     *
     * @param outDir      目标目录
     * @param startOffset 抓取窗口起点（{@link #currentLogLength()} 的返回值），0 表示全量
     */
    public static Snapshot capture(File outDir, long startOffset) throws IOException {
        Snapshot snap = new Snapshot();
        snap.startOffset = startOffset < 0 ? 0 : startOffset;
        File newest = newestLog();
        if (newest == null) {
            snap.note = LOG_DIR + " 里没有 btsnoop* 文件（读不到或为空，需要 uid.system / root）";
            return snap;
        }

        if (!outDir.exists() && !outDir.mkdirs()) {
            throw new IOException("创建目录失败: " + outDir);
        }
        String stamp = new SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(new Date());
        File dest = new File(outDir, "btsnoop_" + stamp + ".log");
        copy(newest, dest);
        snap.file = dest;
        snap.bytes = dest.length();
        snap.windowBytes = Math.max(0, dest.length() - snap.startOffset);
        snap.fullMode = !newest.getName().startsWith("btsnooz");
        if (!snap.fullMode) {
            snap.note = "⚠ 这是 btsnooz 截断日志：先「开启 full 抓包」并重启蓝牙再抓";
        } else if (snap.windowBytes < 64) {
            snap.note = "⚠ 窗口内几乎没有新数据：先点「抓取 BT 空包」再复现问题，然后关闭";
        } else if (!isFullMode()) {
            snap.note = "提示: 当前属性仍是 " + SysProp.get(PROP_MODE, "disabled")
                    + "，下次重启蓝牙会回到截断模式";
        }
        return snap;
    }

    private static void copy(File src, File dest) throws IOException {
        InputStream in = new FileInputStream(src);
        try {
            OutputStream out = new FileOutputStream(dest);
            try {
                byte[] buf = new byte[64 * 1024];
                int n;
                while ((n = in.read(buf)) > 0) {
                    out.write(buf, 0, n);
                }
            } finally {
                out.close();
            }
        } finally {
            try {
                in.close();
            } catch (IOException ignored) {
                // ignore
            }
        }
        Log.d(TAG, "空包已保存: " + dest.getAbsolutePath() + " (" + dest.length() + " B)");
    }
}

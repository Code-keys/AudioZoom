package com.mi.btusbheadset;

import android.Manifest;
import android.app.Activity;
import android.bluetooth.BluetoothAdapter;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import com.mi.btusbheadset.core.snoop.A2dpStreamAnalyzer;
import com.mi.btusbheadset.core.audio.AacWavDecoder;
import com.mi.btusbheadset.core.audio.PcmStats;
import com.mi.btusbheadset.core.snoop.BtsnoopCapture;
import com.mi.btusbheadset.core.bluetooth.HeadsetController;
import com.mi.btusbheadset.ui.DiscView;

import java.io.File;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

public class MainActivity extends Activity
        implements HeadsetController.Listener {
    private static final int REQUEST_PERMISSIONS = 1;
    private static final String[] RUNTIME_PERMISSIONS = {
            Manifest.permission.BLUETOOTH_CONNECT,
            Manifest.permission.BLUETOOTH_SCAN,
            Manifest.permission.POST_NOTIFICATIONS,
    };

    private static final int[] INFO_LABELS = {
            R.string.info_bt,
            R.string.info_name,
            R.string.info_address,
            R.string.info_discoverable,
            R.string.info_sink,
            R.string.info_connected,
            R.string.info_bonded,
            R.string.info_output,
            R.string.info_codec,
            R.string.info_volume,
            R.string.info_privilege,
    };

    private HeadsetController mController;
    private TextView mStatusPill;
    private TextView mHeroDevice;
    private TextView mHeroAddress;
    private TextView mHeroState;
    private TextView mMetricConnected;
    private TextView mMetricPlaying;
    private TextView mMetricVolume;
    private TextView mLogView;
    private ScrollView mLogScroll;
    private DiscView mDisc;
    private LinearLayout mInfoContainer;
    private final List<TextView> mInfoValues = new ArrayList<>();

    private TextView mSnoopState;
    private TextView mSnoopPackets;
    private TextView mSnoopLost;
    private TextView mSnoopJitter;
    private TextView mSnoopDuration;
    private TextView mSnoopSize;
    private TextView mSnoopLevel;
    private TextView mSnoopResult;
    private TextView mSnoopOutput;
    private File mSnoopFile;
    private volatile boolean mSnoopBusy;
    private String mSnoopDurationText = "—";
    private String mSnoopSizeText = "—";
    private String mSnoopLevelText = "—";
    private boolean mSnoopCapturing;
    private long mSnoopStartOffset;
    private Button mSnoopCaptureButton;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_main);

        requestRuntimePermissions();

        mController = HeadsetController.get(this);
        mStatusPill = findViewById(R.id.status_pill);
        mHeroDevice = findViewById(R.id.hero_device);
        mHeroAddress = findViewById(R.id.hero_address);
        mHeroState = findViewById(R.id.hero_state);
        mMetricConnected = findViewById(R.id.metric_connected);
        mMetricPlaying = findViewById(R.id.metric_playing);
        mMetricVolume = findViewById(R.id.metric_volume);
        mLogView = findViewById(R.id.log_text);
        mLogScroll = (ScrollView) mLogView.getParent();
        mDisc = findViewById(R.id.disc);
        mInfoContainer = findViewById(R.id.info_container);
        mSnoopState = findViewById(R.id.snoop_state);
        mSnoopPackets = findViewById(R.id.snoop_packets);
        mSnoopLost = findViewById(R.id.snoop_lost);
        mSnoopJitter = findViewById(R.id.snoop_jitter);
        mSnoopDuration = findViewById(R.id.snoop_duration);
        mSnoopSize = findViewById(R.id.snoop_size);
        mSnoopLevel = findViewById(R.id.snoop_level);
        mSnoopResult = findViewById(R.id.snoop_result);
        mSnoopOutput = findViewById(R.id.snoop_output);
        mSnoopCaptureButton = findViewById(R.id.button_snoop_capture);
        buildInfoRows();

        findViewById(R.id.button_advertise).setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                mController.advertiseAsHeadset();
                refreshUi();
            }
        });
        findViewById(R.id.button_enable_role).setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                mController.enableSinkRoleAndRestartBluetooth();
                refreshUi();
            }
        });
        findViewById(R.id.button_stop_discoverable).setOnClickListener(
                new View.OnClickListener() {
                    @Override
                    public void onClick(View v) {
                        mController.stopDiscoverable();
                        refreshUi();
                    }
                });
        findViewById(R.id.button_refresh).setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                mController.refresh();
                refreshUi();
            }
        });
        findViewById(R.id.button_clear_log).setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                mController.clearLog();
                refreshUi();
            }
        });
        mSnoopCaptureButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                toggleSnoopCapture();
            }
        });
        findViewById(R.id.button_snoop_analyze).setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                analyzeSnoop();
            }
        });

        try {
            startForegroundService(new Intent(this, HeadsetService.class));
        } catch (Throwable t) {
            mController.refresh();
        }
    }

    @Override
    protected void onStart() {
        super.onStart();
        mController.addListener(this);
        mController.start();
        refreshUi();
    }

    @Override
    protected void onStop() {
        super.onStop();
        mController.removeListener(this);
    }

    @Override
    public void onStateChanged() {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                refreshUi();
            }
        });
    }

    @Override
    public void onLog(String line) {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                refreshUi();
            }
        });
    }

    private static String formatBytes(long bytes) {
        if (bytes < 1024) {
            return bytes + " B";
        }
        if (bytes < 1024 * 1024) {
            return String.format(Locale.US, "%.0f KB", bytes / 1024f);
        }
        return String.format(Locale.US, "%.1f MB", bytes / (1024f * 1024f));
    }

    // ------------------------------------------------------------------
    // BT 空包：抓取 -> 解析 / 分析音频
    // ------------------------------------------------------------------

    /**
     * 开关式抓取：
     * 开启 = 清空缓冲区（旧快照 + 旧结果）并记下起点，按钮翻成「关闭 空包抓取」；
     * 关闭 = 把起点之后的包落成快照，按钮翻回「抓取 BT 空包」。
     */
    private void toggleSnoopCapture() {
        if (mSnoopBusy) {
            return;
        }
        if (mSnoopCapturing) {
            stopSnoopCapture();
        } else {
            startSnoopCapture();
        }
    }

    private void startSnoopCapture() {
        // 清空 BUFF：旧快照、旧分析产物、旧结果都不要
        BtsnoopCapture.clearSnapshots(
                new File(getFilesDir(), "btsnoop"),
                new File(getFilesDir(), "a2dp"));
        mSnoopFile = null;
        mSnoopStartOffset = BtsnoopCapture.currentLogLength();
        mSnoopCapturing = true;
        // 抓取 = 开 full 抓包（完整空包日志），关闭时再关掉省存储
        BtsnoopCapture.enableFullMode();

        mSnoopCaptureButton.setText(R.string.snoop_button_capture_stop);
        mSnoopCaptureButton.setBackgroundResource(R.drawable.bg_btn_primary);
        mSnoopCaptureButton.setTextColor(getColor(R.color.white));
        setSnoopState(R.string.snoop_capturing, R.color.brand_red);
        mSnoopPackets.setText("—");
        mSnoopLost.setText("—");
        mSnoopJitter.setText("—");
        mSnoopDurationText = "—";
        mSnoopSizeText = "—";
        mSnoopLevelText = "—";
        mSnoopDuration.setText("—");
        mSnoopSize.setText("—");
        mSnoopLevel.setText("—");
        mSnoopOutput.setText("");
        String mode = BtsnoopCapture.isFullMode() ? "full 完整" : "截断 disabled";
        setSnoopResult(mSnoopStartOffset < 0
                ? "⚠ 读不到 " + BtsnoopCapture.LOG_DIR + "，抓取窗口起点未知\n"
                  + "复现完杂音后点「关闭 空包抓取」"
                : "已清空缓冲区，起点 offset = " + mSnoopStartOffset + "\n"
                  + "抓包模式 = " + mode + "（抓空包不用重启蓝牙）\n"
                  + "现在复现杂音，完成后点「关闭 空包抓取」");
    }

    private void stopSnoopCapture() {
        mSnoopBusy = true;
        final long startOffset = mSnoopStartOffset;
        setSnoopState(R.string.snoop_capturing, R.color.brand_red);
        setSnoopResult("正在落盘 " + BtsnoopCapture.LOG_DIR + " …");
        new Thread(new Runnable() {
            @Override
            public void run() {
                // 关闭 = 关 full 抓包，回到截断日志省存储
                BtsnoopCapture.disableFullMode();
                String msg;
                try {
                    File dir = new File(getFilesDir(), "btsnoop");
                    final BtsnoopCapture.Snapshot snap = BtsnoopCapture.capture(dir, startOffset);
                    mSnoopFile = snap.file;
                    msg = snap.summary() + "抓包模式 = "
                            + BtsnoopCapture.currentMode() + "（已关闭 full，省存储）\n";
                    runOnUiThread(new Runnable() {
                        @Override
                        public void run() {
                            mSnoopOutput.setText(snap.file == null ? "" : snap.file.getAbsolutePath());
                        }
                    });
                } catch (Throwable t) {
                    msg = "抓取失败: " + t;
                }
                final String out = msg;
                runOnUiThread(new Runnable() {
                    @Override
                    public void run() {
                        mSnoopBusy = false;
                        mSnoopCapturing = false;
                        mSnoopCaptureButton.setText(R.string.snoop_button_capture);
                        mSnoopCaptureButton.setBackgroundResource(R.drawable.bg_btn_secondary);
                        mSnoopCaptureButton.setTextColor(getColor(R.color.brand_red));
                        boolean ok = mSnoopFile != null;
                        setSnoopState(ok ? R.string.snoop_captured : R.string.snoop_error,
                                ok ? R.color.success : R.color.warning);
                        setSnoopResult(out);
                    }
                });
            }
        }, "SnoopCapture").start();
    }

    /** 解析空包：出杂音指标 + 对端原始音频帧，并解码成 WAV。 */
    private void analyzeSnoop() {
        if (mSnoopBusy) {
            return;
        }
        final File src = mSnoopFile;
        if (src == null || !src.exists()) {
            setSnoopResult("先点「抓取 BT 空包」");
            return;
        }
        mSnoopBusy = true;
        setSnoopState(R.string.snoop_parsing, R.color.brand_red);
        setSnoopResult("正在解析 " + src.getName() + " …");
        new Thread(new Runnable() {
            @Override
            public void run() {
                StringBuilder sb = new StringBuilder();
                String out = null;
                boolean parsedOk = false;
                final A2dpStreamAnalyzer.Result[] holder = new A2dpStreamAnalyzer.Result[1];
                try {
                    // 只分析抓取窗口内的包（开启抓取时记下的起点）
                    A2dpStreamAnalyzer.Result r =
                            A2dpStreamAnalyzer.analyze(src, mSnoopStartOffset);
                    holder[0] = r;
                    parsedOk = r.packets > 0;
                    sb.append(r.summary());

                    if (r.rawFrames.length > 0 && r.adts.length > 0) {
                        File dir = new File(getFilesDir(), "a2dp");
                        if (!dir.exists()) {
                            dir.mkdirs();
                        }
                        File raw = new File(dir, "a2dp_raw." + r.codec);
                        File wav = new File(dir, "a2dp_raw.wav");
                        writeFile(raw, r.rawFrames);
                        PcmStats stats = AacWavDecoder.decode(r.adts, wav, null);
                        long samples = stats.frames();
                        sb.append("已保存   ").append(raw.getName()).append("  ")
                                .append(formatBytes(raw.length())).append('\n');
                        if (samples > 0) {
                            float seconds = samples / 48000f;
                            sb.append("解码     ").append(wav.getName()).append("  ")
                                    .append(samples).append(" 采样 ≈ ")
                                    .append(String.format(Locale.US, "%.1f", seconds))
                                    .append(" s\n");
                            sb.append(stats.summary());
                            sb.append(stats.popSummary());
                            mSnoopDurationText = String.format(Locale.US, "%.1f s", seconds);
                            mSnoopSizeText = formatBytes(raw.length());
                            mSnoopLevelText = String.format(Locale.US, "%.1f dB",
                                    stats.rmsDbfs());
                            out = wav.getAbsolutePath();
                        } else {
                            sb.append("解码失败\n");
                        }
                    } else if (r.packets == 0) {
                        sb.append("\n没有解析出媒体流——日志里可能没有播放期间的空包\n");
                    } else {
                        sb.append("\n已解析出 ").append(r.packets)
                                .append(" 个 RTP 包，但没能提取压缩帧（编码 ")
                                .append(r.codec).append("）\n");
                    }
                } catch (Throwable t) {
                    sb.append("解析失败: ").append(t).append('\n');
                }
                final String text = sb.toString();
                final String path = out;
                final boolean ok = parsedOk;
                runOnUiThread(new Runnable() {
                    @Override
                    public void run() {
                        mSnoopBusy = false;
                        setSnoopState(ok ? R.string.snoop_done : R.string.snoop_error,
                                ok ? R.color.success : R.color.warning);
                        setSnoopResult(text);
                        if (path != null) {
                            mSnoopOutput.setText(path);
                        }
                        A2dpStreamAnalyzer.Result r = holder[0];
                        if (r != null) {
                            mSnoopPackets.setText(String.valueOf(r.packets));
                            mSnoopLost.setText(String.valueOf(r.lost));
                            mSnoopJitter.setText(r.gapP50Us + " us");
                            mSnoopDuration.setText(mSnoopDurationText);
                            mSnoopSize.setText(mSnoopSizeText);
                            mSnoopLevel.setText(mSnoopLevelText);
                        }
                    }
                });
            }
        }, "SnoopAnalyze").start();
    }

    private void setSnoopResult(String text) {
        if (mSnoopResult != null) {
            mSnoopResult.setText(text);
        }
    }

    private void setSnoopState(int label, int color) {
        if (mSnoopState == null) {
            return;
        }
        mSnoopState.setText(label);
        mSnoopState.setTextColor(getColor(color));
        mSnoopState.setBackgroundResource(
                label == R.string.snoop_idle ? R.drawable.bg_btn_ghost : R.drawable.bg_pill_soft);
    }

    private static void writeFile(File f, byte[] data) throws java.io.IOException {
        java.io.FileOutputStream out = new java.io.FileOutputStream(f);
        try {
            out.write(data);
        } finally {
            out.close();
        }
    }

    // ------------------------------------------------------------------
    // UI
    // ------------------------------------------------------------------

    private void buildInfoRows() {
        LayoutInflater inflater = LayoutInflater.from(this);
        for (int i = 0; i < INFO_LABELS.length; i++) {
            View row = inflater.inflate(R.layout.item_info_row, mInfoContainer, false);
            TextView label = row.findViewById(R.id.info_label);
            TextView value = row.findViewById(R.id.info_value);
            label.setText(INFO_LABELS[i]);
            mInfoValues.add(value);
            mInfoContainer.addView(row);
            if (i < INFO_LABELS.length - 1) {
                View divider = new View(this);
                divider.setBackgroundColor(getColor(R.color.divider));
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                        LinearLayout.LayoutParams.MATCH_PARENT, dp(1));
                divider.setLayoutParams(lp);
                mInfoContainer.addView(divider);
            }
        }
    }

    private void refreshUi() {
        HeadsetController.Snapshot s = mController.snapshot();
        boolean btOn = s.btState == BluetoothAdapter.STATE_ON;
        boolean ready = btOn && s.sinkReady;

        // 顶部状态标签
        if (s.playing) {
            mStatusPill.setText(getString(R.string.state_playing));
        } else if (ready) {
            mStatusPill.setText(getString(R.string.state_ready));
        } else {
            mStatusPill.setText(getString(R.string.state_idle));
        }
        mStatusPill.setTextColor(getColor(ready ? R.color.brand_red : R.color.text_secondary));
        mStatusPill.setBackgroundResource(
                ready ? R.drawable.bg_pill_soft : R.drawable.bg_btn_ghost);

        // Hero
        String peerName = null;
        String peerAddress = "";
        if (s.connectedCount > 0 && s.connected != null) {
            int bracket = s.connected.indexOf('[');
            if (bracket > 0 && s.connected.endsWith("]")) {
                peerName = s.connected.substring(0, bracket);
                peerAddress = s.connected.substring(bracket + 1, s.connected.length() - 1);
            } else {
                peerName = s.connected;
            }
        }
        mHeroDevice.setText(peerName == null ? getString(R.string.hero_device_idle) : peerName);
        mHeroAddress.setText(peerAddress);
        mHeroState.setText(heroStateText(s, btOn, ready));
        mMetricConnected.setText(String.valueOf(s.connectedCount));
        mMetricPlaying.setText(getString(
                s.playing ? R.string.state_playing : R.string.state_not_playing));
        mMetricVolume.setText(s.volume);
        mDisc.setPlaying(s.playing);

        // 信息行
        setInfo(0, HeadsetController.btStateName(s.btState));
        setInfo(1, s.name);
        setInfo(2, s.address);
        setInfo(3, HeadsetController.scanModeName(s.scanMode));
        setInfo(4, s.sinkReady ? "已就绪" : "未就绪"
                + (s.sinkRolePropEnabled ? "" : " · 属性未开启"));
        setInfo(5, s.connected);
        setInfo(6, s.bonded);
        setInfo(7, s.outputs);
        setInfo(8, getString(R.string.codec_hint));
        setInfo(9, s.volume);
        setInfo(10, s.privileged ? "uid.system / 已授权" : "普通应用（部分操作需系统权限）");

        // 日志
        mLogView.setText(mController.logText());
        mLogScroll.post(new Runnable() {
            @Override
            public void run() {
                mLogScroll.fullScroll(View.FOCUS_DOWN);
            }
        });
    }

    private String heroStateText(HeadsetController.Snapshot s, boolean btOn, boolean ready) {
        if (!btOn) {
            return "蓝牙未开启，请先打开蓝牙";
        }
        if (!ready) {
            return "Sink 未就绪，先点「启用 A2DP Sink 角色」";
        }
        if (s.playing) {
            return "正在播放对端音频 · 系统蓝牙栈解码";
        }
        if (s.connectedCount > 0) {
            return "已连接，等待对端开始播放";
        }
        return getString(R.string.hero_state_idle);
    }

    private void setInfo(int index, String value) {
        if (index < mInfoValues.size()) {
            mInfoValues.get(index).setText(value == null || value.isEmpty() ? "—" : value);
        }
    }

    private int dp(int value) {
        return (int) (value * getResources().getDisplayMetrics().density);
    }

    private void requestRuntimePermissions() {
        List<String> missing = new ArrayList<>();
        for (String permission : RUNTIME_PERMISSIONS) {
            if (checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
                missing.add(permission);
            }
        }
        if (!missing.isEmpty()) {
            requestPermissions(missing.toArray(new String[0]), REQUEST_PERMISSIONS);
        }
    }
}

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

import com.mi.btusbheadset.core.snoop.BtsnoopCapture;
import com.mi.btusbheadset.core.snoop.SnoopActions;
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
        return SnoopActions.formatBytes(bytes);
    }

    // ------------------------------------------------------------------
    // BT 空包：抓取 -> 解析 / 分析音频
    // （管线在 SnoopActions，与对外广播 ActionReceiver 共享，状态互通）
    // ------------------------------------------------------------------

    /**
     * 开关式抓取：
     * 开启 = 清空缓冲区（旧快照 + 旧结果）并记下起点，按钮翻成「关闭 空包抓取」；
     * 关闭 = 把起点之后的包落成快照，按钮翻回「抓取 BT 空包」。
     */
    private void toggleSnoopCapture() {
        if (!SnoopActions.beginWork()) {
            return;
        }
        if (SnoopActions.isCapturing(this)) {
            stopSnoopCapture();
        } else {
            SnoopActions.CaptureResult r = SnoopActions.startCapture(this);
            SnoopActions.endWork();

            mSnoopCaptureButton.setText(R.string.snoop_button_capture_stop);
            mSnoopCaptureButton.setBackgroundResource(R.drawable.bg_btn_primary);
            mSnoopCaptureButton.setTextColor(getColor(R.color.white));
            setSnoopState(R.string.snoop_capturing, R.color.brand_red);
            mSnoopPackets.setText("—");
            mSnoopLost.setText("—");
            mSnoopJitter.setText("—");
            mSnoopDuration.setText("—");
            mSnoopSize.setText("—");
            mSnoopLevel.setText("—");
            mSnoopOutput.setText("");
            setSnoopResult(r.text);
        }
    }

    private void stopSnoopCapture() {
        setSnoopState(R.string.snoop_capturing, R.color.brand_red);
        setSnoopResult("正在落盘 " + BtsnoopCapture.LOG_DIR + " …");
        new Thread(new Runnable() {
            @Override
            public void run() {
                final SnoopActions.CaptureResult r = SnoopActions.stopCapture(MainActivity.this);
                runOnUiThread(new Runnable() {
                    @Override
                    public void run() {
                        SnoopActions.endWork();
                        mSnoopCaptureButton.setText(R.string.snoop_button_capture);
                        mSnoopCaptureButton.setBackgroundResource(R.drawable.bg_btn_secondary);
                        mSnoopCaptureButton.setTextColor(getColor(R.color.brand_red));
                        boolean ok = r.file != null;
                        setSnoopState(ok ? R.string.snoop_captured : R.string.snoop_error,
                                ok ? R.color.success : R.color.warning);
                        setSnoopResult(r.text);
                        mSnoopOutput.setText(r.file == null ? "" : r.file.getAbsolutePath());
                    }
                });
            }
        }, "SnoopCapture").start();
    }

    /** 解析空包：出杂音指标 + 对端原始音频帧，并解码成 WAV。 */
    private void analyzeSnoop() {
        if (!SnoopActions.beginWork()) {
            return;
        }
        final File src = SnoopActions.currentFile(this);
        if (src == null || !src.exists()) {
            SnoopActions.endWork();
            setSnoopResult("先点「抓取 BT 空包」");
            return;
        }
        setSnoopState(R.string.snoop_parsing, R.color.brand_red);
        setSnoopResult("正在解析 " + src.getName() + " …");
        new Thread(new Runnable() {
            @Override
            public void run() {
                final SnoopActions.AnalyzeResult r = SnoopActions.analyze(MainActivity.this);
                runOnUiThread(new Runnable() {
                    @Override
                    public void run() {
                        SnoopActions.endWork();
                        boolean ok = r.stream != null && r.stream.packets > 0;
                        setSnoopState(ok ? R.string.snoop_done : R.string.snoop_error,
                                ok ? R.color.success : R.color.warning);
                        setSnoopResult(r.text);
                        if (r.stream != null) {
                            mSnoopPackets.setText(String.valueOf(r.stream.packets));
                            mSnoopLost.setText(String.valueOf(r.stream.lost));
                            mSnoopJitter.setText(r.stream.gapP50Us + " us");
                        }
                        if (r.seconds > 0) {
                            mSnoopOutput.setText(r.wav.getAbsolutePath());
                            mSnoopDuration.setText(String.format(Locale.US, "%.1f s", r.seconds));
                            mSnoopSize.setText(formatBytes(r.raw.length()));
                            mSnoopLevel.setText(String.format(Locale.US, "%.1f dB",
                                    r.stats.rmsDbfs()));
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

        // 抓取按钮与 SnoopActions 状态对齐（对外广播也能开关抓取）
        boolean capturing = SnoopActions.isCapturing(this);
        mSnoopCaptureButton.setText(capturing
                ? R.string.snoop_button_capture_stop : R.string.snoop_button_capture);
        mSnoopCaptureButton.setBackgroundResource(capturing
                ? R.drawable.bg_btn_primary : R.drawable.bg_btn_secondary);
        mSnoopCaptureButton.setTextColor(getColor(capturing ? R.color.white : R.color.brand_red));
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

package com.mi.btusbheadset.core.bluetooth;

import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.media.AudioManager;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;

import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import com.mi.btusbheadset.core.audio.AudioRoute;
import com.mi.btusbheadset.core.util.SysProp;

/**
 * Drives the phone in Bluetooth A2DP Sink (headset) mode.
 *
 * <p>Flow:
 * <ol>
 *   <li>enable the platform A2DP Sink profile through its system property and
 *       restart Bluetooth;</li>
 *   <li>advertise as a Bluetooth headset (Class of Device + discoverable +
 *       connectable) so the iPhone can pair and connect;</li>
 *   <li>watch the A2DP Sink profile and report connection / playback state.
 *       The platform Bluetooth stack decodes the incoming SBC/AAC stream and
 *       renders it as media audio - this app only has to keep it audible.</li>
 * </ol>
 */
public final class HeadsetController {

    private static final String TAG = "BtUsbHeadset";

    /** Interval of the playback state poll, ms. */
    private static final long POLL_INTERVAL_MS = 2000;

    /** Minimum delay between two A2DP Sink proxy requests, ms. */
    private static final long PROXY_RETRY_INTERVAL_MS = 10000;

    public interface Listener {
        void onStateChanged();

        void onLog(String line);
    }

    private static HeadsetController sInstance;

    public static synchronized HeadsetController get(Context context) {
        if (sInstance == null) {
            sInstance = new HeadsetController(context.getApplicationContext());
        }
        return sInstance;
    }

    private final Context mContext;
    private final BluetoothManager mBluetoothManager;
    private final BluetoothAdapter mAdapter;
    private final AudioManager mAudioManager;
    private final Handler mMainHandler = new Handler(Looper.getMainLooper());
    private final ExecutorService mExecutor = Executors.newSingleThreadExecutor();
    private final A2dpSinkProfile mSink = new A2dpSinkProfile();
    private final List<Listener> mListeners = new CopyOnWriteArrayList<>();
    private final StringBuilder mLog = new StringBuilder();
    private final SimpleDateFormat mTimeFormat =
            new SimpleDateFormat("HH:mm:ss.SSS", Locale.US);

    private boolean mStarted;
    private boolean mReceiverRegistered;
    private boolean mProxyRequested;
    private boolean mRestartPending;
    private long mNextProxyRetryTimeMs;
    private int mPlayingState = A2dpSinkProfile.STATE_NOT_PLAYING;

    private final BluetoothProfile.ServiceListener mServiceListener =
            new BluetoothProfile.ServiceListener() {
                @Override
                public void onServiceConnected(int profile, BluetoothProfile proxy) {
                    if (profile != A2dpSinkProfile.PROFILE_ID) {
                        return;
                    }
                    mSink.attach(proxy);
                    log("A2DP Sink 服务已就绪");
                    onSinkConnected();
                    notifyStateChanged();
                }

                @Override
                public void onServiceDisconnected(int profile) {
                    if (profile != A2dpSinkProfile.PROFILE_ID) {
                        return;
                    }
                    mSink.detach();
                    mPlayingState = A2dpSinkProfile.STATE_NOT_PLAYING;
                    log("A2DP Sink 服务已断开");
                    notifyStateChanged();
                }
            };

    private final BroadcastReceiver mReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            String action = intent.getAction();
            if (action == null) {
                return;
            }
            if (BluetoothAdapter.ACTION_STATE_CHANGED.equals(action)) {
                int state = intent.getIntExtra(BluetoothAdapter.EXTRA_STATE,
                        BluetoothAdapter.ERROR);
                log("蓝牙状态: " + btStateName(state));
                if (state == BluetoothAdapter.STATE_OFF) {
                    mSink.detach();
                    if (mRestartPending) {
                        mRestartPending = false;
                        mMainHandler.postDelayed(new Runnable() {
                            @Override
                            public void run() {
                                log("重新打开蓝牙以加载 A2DP Sink 角色");
                                BtHidden.setEnabled(mAdapter, true);
                            }
                        }, 800);
                    }
                } else if (state == BluetoothAdapter.STATE_ON) {
                    if (mStarted) {
                        advertiseAsHeadset();
                    }
                }
            } else if (BluetoothAdapter.ACTION_SCAN_MODE_CHANGED.equals(action)) {
                int mode = intent.getIntExtra(BluetoothAdapter.EXTRA_SCAN_MODE, -1);
                log("扫描模式: " + scanModeName(mode));
            } else if (A2dpSinkProfile.ACTION_CONNECTION_STATE_CHANGED.equals(action)) {
                BluetoothDevice device =
                        intent.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE,
                                BluetoothDevice.class);
                int state = intent.getIntExtra(BluetoothProfile.EXTRA_STATE,
                        BluetoothProfile.STATE_DISCONNECTED);
                int previous = intent.getIntExtra(BluetoothProfile.EXTRA_PREVIOUS_STATE,
                        BluetoothProfile.STATE_DISCONNECTED);
                log("A2DP Sink 连接: " + deviceName(device) + " "
                        + connStateName(previous) + " -> " + connStateName(state));
                if (state == BluetoothProfile.STATE_CONNECTED) {
                    onSinkConnected();
                    mSink.allowConnection(device);
                } else if (state == BluetoothProfile.STATE_DISCONNECTED) {
                    onSinkDisconnected(device);
                }
            } else if (A2dpSinkProfile.ACTION_PLAYING_STATE_CHANGED.equals(action)
                    || A2dpSinkProfile.ACTION_PLAYING_STATE_CHANGED_COMPAT.equals(action)) {
                int state = intent.getIntExtra(BluetoothProfile.EXTRA_STATE, -1);
                if (state == A2dpSinkProfile.STATE_PLAYING
                        || state == A2dpSinkProfile.STATE_NOT_PLAYING) {
                    updatePlayingState(state);
                }
            } else if (BluetoothDevice.ACTION_BOND_STATE_CHANGED.equals(action)) {
                BluetoothDevice device =
                        intent.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE,
                                BluetoothDevice.class);
                int state = intent.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE,
                        BluetoothDevice.BOND_NONE);
                log("配对状态: " + deviceName(device) + " " + bondStateName(state));
                if (state == BluetoothDevice.BOND_BONDED) {
                    mSink.allowConnection(device);
                }
            } else if (BluetoothDevice.ACTION_PAIRING_REQUEST.equals(action)) {
                BluetoothDevice device =
                        intent.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE,
                                BluetoothDevice.class);
                int variant = intent.getIntExtra(BluetoothDevice.EXTRA_PAIRING_VARIANT, -1);
                int pairingKey = intent.getIntExtra(BluetoothDevice.EXTRA_PAIRING_KEY, -1);
                log("配对请求: " + deviceName(device) + " variant=" + variant
                        + (pairingKey >= 0 ? (" key=" + pairingKey) : ""));
                // 只有拿到 BLUETOOTH_PRIVILEGED 才自动确认。没有特权时调用
                // setPairingConfirmation() 会被系统当成"已由应用处理"，
                // 反而把系统配对弹窗顶掉，导致对端一直等到超时。
                if (device != null && hasBluetoothPrivileged()) {
                    boolean confirmed = BtHidden.setPairingConfirmation(device, true);
                    log(confirmed ? "已自动确认配对" : "自动确认配对失败");
                } else {
                    log("请在手机屏幕上确认配对弹窗");
                }
            }
            notifyStateChanged();
        }
    };

    private final Runnable mPollTask = new Runnable() {
        @Override
        public void run() {
            if (!mStarted) {
                return;
            }
            pollPlaybackState();
            mMainHandler.postDelayed(this, POLL_INTERVAL_MS);
        }
    };

    private HeadsetController(Context context) {
        mContext = context;
        mBluetoothManager =
                (BluetoothManager) context.getSystemService(Context.BLUETOOTH_SERVICE);
        mAdapter = mBluetoothManager == null ? null : mBluetoothManager.getAdapter();
        mAudioManager = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
    }

    // ---------------------------------------------------------------------
    // Public API
    // ---------------------------------------------------------------------

    public synchronized void start() {
        if (mStarted) {
            return;
        }
        mStarted = true;
        registerReceiver();
        if (mAdapter == null) {
            log("设备没有蓝牙适配器");
        } else if (mAdapter.isEnabled()) {
            advertiseAsHeadset();
        } else {
            log("蓝牙未开启，请先打开蓝牙");
        }
        mMainHandler.removeCallbacks(mPollTask);
        mMainHandler.postDelayed(mPollTask, POLL_INTERVAL_MS);
        notifyStateChanged();
    }

    public synchronized void stop() {
        if (!mStarted) {
            return;
        }
        mStarted = false;
        mMainHandler.removeCallbacks(mPollTask);
        unregisterReceiver();
        A2dpSinkProfile sink = mSink;
        if (mAdapter != null && sink.isReady()) {
            try {
                mAdapter.closeProfileProxy(A2dpSinkProfile.PROFILE_ID, sink.raw());
            } catch (Throwable t) {
                Log.w(TAG, "closeProfileProxy failed", t);
            }
        }
        sink.detach();
        mProxyRequested = false;
        log("已停止耳机广播");
        notifyStateChanged();
    }

    /**
     * Makes the phone look like a Bluetooth headset to the iPhone:
     * name, audio class of device, connectable + discoverable.
     */
    public void advertiseAsHeadset() {
        if (mAdapter == null) {
            log("设备没有蓝牙适配器");
            return;
        }
        if (!mAdapter.isEnabled()) {
            log("蓝牙未开启，无法开始耳机广播");
            return;
        }
        // 本机名称完全交给系统（设置 -> 蓝牙 -> 设备名称），App 不再改名
        String systemName = mAdapter.getName();
        log("本机名称(系统) -> " + (systemName == null ? "" : systemName));

        boolean codSet = BtHidden.setClassOfDevice(mAdapter, Cod.COD_HEADSET);
        log("Class of Device -> " + Cod.describe(Cod.COD_HEADSET)
                + (codSet ? "" : " (设置失败)"));

        BtHidden.setDiscoverableNeverTimeout(mAdapter);
        boolean discoverable = BtHidden.setScanMode(mAdapter,
                BluetoothAdapter.SCAN_MODE_CONNECTABLE_DISCOVERABLE);
        if (discoverable) {
            log("可发现广播 -> 已开启");
        } else {
            log("可发现广播 -> setScanMode 被拒（需要 BLUETOOTH_PRIVILEGED）");
            requestDiscoverableThroughSystemUi();
        }

        requestSinkProxy();
        notifyStateChanged();
    }

    /**
     * Fallback for a non privileged install: ask the system for a discoverable
     * window. The user has to confirm the dialog once.
     */
    private void requestDiscoverableThroughSystemUi() {
        try {
            Intent intent = new Intent(BluetoothAdapter.ACTION_REQUEST_DISCOVERABLE);
            intent.putExtra(BluetoothAdapter.EXTRA_DISCOVERABLE_DURATION, 3600);
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            mContext.startActivity(intent);
            log("已弹出系统「允许被检测到」对话框，请在手机屏幕上确认（1 小时有效）");
        } catch (Throwable t) {
            log("请求系统可发现失败: " + t);
        }
    }

    /** Only connectable, stops being discoverable (already paired iPhone can reconnect). */
    public void stopDiscoverable() {
        if (mAdapter == null) {
            return;
        }
        boolean ok = BtHidden.setScanMode(mAdapter, BluetoothAdapter.SCAN_MODE_CONNECTABLE);
        log("关闭可发现 -> " + (ok ? "已关闭" : "失败"));
        notifyStateChanged();
    }

    /**
     * Writes {@code bluetooth.profile.a2dp.sink.enabled=true} and restarts
     * Bluetooth so the platform loads the A2DP Sink profile.
     */
    public void enableSinkRoleAndRestartBluetooth() {
        if (mAdapter == null) {
            log("设备没有蓝牙适配器");
            return;
        }
        log("准备启用 A2DP Sink 角色...");
        mExecutor.execute(new Runnable() {
            @Override
            public void run() {
                boolean sink = SysProp.set(SinkRoleEnabler.PROP_A2DP_SINK, "true");
                boolean avrcp = SysProp.set(SinkRoleEnabler.PROP_AVRCP_TARGET, "true");
                log("写入 " + SinkRoleEnabler.PROP_A2DP_SINK + "="
                        + SysProp.get(SinkRoleEnabler.PROP_A2DP_SINK, "?")
                        + (sink ? " (成功)" : " (失败)"));
                log("写入 " + SinkRoleEnabler.PROP_AVRCP_TARGET + "="
                        + SysProp.get(SinkRoleEnabler.PROP_AVRCP_TARGET, "?")
                        + (avrcp ? " (成功)" : " (失败)"));
                if (!sink) {
                    log("属性写入失败：需要 uid.system / platform 签名，"
                            + "或 adb shell setprop "
                            + SinkRoleEnabler.PROP_A2DP_SINK + " true");
                    notifyStateChanged();
                    return;
                }
                mMainHandler.post(new Runnable() {
                    @Override
                    public void run() {
                        restartBluetooth();
                    }
                });
            }
        });
    }

    public void refresh() {
        pollPlaybackState();
        notifyStateChanged();
    }

    public void clearLog() {
        synchronized (mLog) {
            mLog.setLength(0);
        }
        notifyStateChanged();
    }

    public void addListener(Listener listener) {
        if (listener != null && !mListeners.contains(listener)) {
            mListeners.add(listener);
        }
    }

    public void removeListener(Listener listener) {
        mListeners.remove(listener);
    }

    // ---------------------------------------------------------------------
    // Status
    // ---------------------------------------------------------------------

    public String statusText() {
        StringBuilder sb = new StringBuilder();
        if (mAdapter == null) {
            sb.append("蓝牙适配器: 不存在\n");
            return sb.toString();
        }
        sb.append("蓝牙: ").append(btStateName(mAdapter.getState())).append('\n');
        sb.append("运行身份: ").append(privilegeText()).append('\n');
        sb.append("本机名称: ").append(nullToEmpty(mAdapter.getName())).append('\n');
        sb.append("本机地址: ").append(safeAddress()).append('\n');
        sb.append("可发现: ").append(scanModeName(mAdapter.getScanMode())).append('\n');
        sb.append("Sink 属性 ").append(SinkRoleEnabler.PROP_A2DP_SINK).append(": ")
                .append(SinkRoleEnabler.isSinkRoleEnabled()).append('\n');
        sb.append("A2DP Sink 服务: ").append(mSink.isReady() ? "已就绪" : "未就绪").append('\n');
        sb.append("已连接设备: ").append(connectedDevicesText()).append('\n');
        sb.append("播放状态: ").append(playingStateName()).append('\n');
        sb.append("配对设备: ").append(bondedDevicesText()).append('\n');
        sb.append("音频输出: ").append(AudioRoute.describeOutputs(mAudioManager)).append('\n');
        sb.append("媒体音量: ").append(mediaVolumeText()).append('\n');
        return sb.toString();
    }

    /** Immutable view state for the UI. */
    public static final class Snapshot {
        public final boolean adapterPresent;
        public final int btState;
        public final String name;
        public final String address;
        public final int scanMode;
        public final boolean sinkReady;
        public final boolean sinkRolePropEnabled;
        public final String connected;
        public final int connectedCount;
        public final boolean playing;
        public final String bonded;
        public final String outputs;
        public final String volume;
        public final boolean privileged;

        Snapshot(boolean adapterPresent, int btState, String name, String address, int scanMode,
                boolean sinkReady, boolean sinkRolePropEnabled, String connected,
                int connectedCount, boolean playing, String bonded, String outputs,
                String volume, boolean privileged) {
            this.adapterPresent = adapterPresent;
            this.btState = btState;
            this.name = name;
            this.address = address;
            this.scanMode = scanMode;
            this.sinkReady = sinkReady;
            this.sinkRolePropEnabled = sinkRolePropEnabled;
            this.connected = connected;
            this.connectedCount = connectedCount;
            this.playing = playing;
            this.bonded = bonded;
            this.outputs = outputs;
            this.volume = volume;
            this.privileged = privileged;
        }
    }

    public Snapshot snapshot() {
        if (mAdapter == null) {
            return new Snapshot(false, BluetoothAdapter.STATE_OFF, "", "", -1, false, false,
                    "无", 0, false, "无", "unknown", "-", false);
        }
        List<BluetoothDevice> connected = mSink.getConnectedDevices();
        return new Snapshot(true,
                mAdapter.getState(),
                nullToEmpty(mAdapter.getName()),
                safeAddress(),
                mAdapter.getScanMode(),
                mSink.isReady(),
                SinkRoleEnabler.isSinkRoleEnabled(),
                connectedDevicesText(),
                connected.size(),
                mPlayingState == A2dpSinkProfile.STATE_PLAYING,
                bondedDevicesText(),
                AudioRoute.describeOutputs(mAudioManager),
                mediaVolumeText(),
                hasBluetoothPrivileged());
    }

    public String logText() {
        synchronized (mLog) {
            return mLog.toString();
        }
    }

    // ---------------------------------------------------------------------
    // Internals
    // ---------------------------------------------------------------------

    private void registerReceiver() {
        if (mReceiverRegistered) {
            return;
        }
        IntentFilter filter = new IntentFilter();
        filter.addAction(BluetoothAdapter.ACTION_STATE_CHANGED);
        filter.addAction(BluetoothAdapter.ACTION_SCAN_MODE_CHANGED);
        filter.addAction(A2dpSinkProfile.ACTION_CONNECTION_STATE_CHANGED);
        filter.addAction(A2dpSinkProfile.ACTION_PLAYING_STATE_CHANGED);
        filter.addAction(A2dpSinkProfile.ACTION_PLAYING_STATE_CHANGED_COMPAT);
        filter.addAction(BluetoothDevice.ACTION_BOND_STATE_CHANGED);
        filter.addAction(BluetoothDevice.ACTION_PAIRING_REQUEST);
        // 故意不加高优先级：让系统（Settings 的配对弹窗）先处理配对请求。
        try {
            mContext.registerReceiver(mReceiver, filter, Context.RECEIVER_EXPORTED);
            mReceiverRegistered = true;
        } catch (Throwable t) {
            log("注册广播失败: " + t);
        }
    }

    private void unregisterReceiver() {
        if (!mReceiverRegistered) {
            return;
        }
        try {
            mContext.unregisterReceiver(mReceiver);
        } catch (Throwable t) {
            Log.w(TAG, "unregisterReceiver failed", t);
        }
        mReceiverRegistered = false;
    }

    private void requestSinkProxy() {
        if (mAdapter == null || !mAdapter.isEnabled() || mSink.isReady()) {
            return;
        }
        mProxyRequested = false;
        try {
            mProxyRequested = mAdapter.getProfileProxy(mContext, mServiceListener,
                    A2dpSinkProfile.PROFILE_ID);
        } catch (Throwable t) {
            log("获取 A2DP Sink 代理异常: " + t);
        }
        if (!mProxyRequested) {
            long now = SystemClock.uptimeMillis();
            if (now >= mNextProxyRetryTimeMs) {
                mNextProxyRetryTimeMs = now + PROXY_RETRY_INTERVAL_MS;
                log("A2DP Sink 角色未启用，请先点击「启用 A2DP Sink 角色」");
            }
        }
    }

    private void onSinkConnected() {
        List<BluetoothDevice> devices = mSink.getConnectedDevices();
        for (BluetoothDevice device : devices) {
            mSink.allowConnection(device);
            log("A2DP Sink 已连接: " + deviceName(device)
                    + "（编码由对端决定，对端开发者选项可选 AAC/SBC）");
        }
        if (!devices.isEmpty()) {
            AudioRoute.ensureAudible(mAudioManager);
        }
    }

    /**
     * 断开后重建 sink 代理并重新拉起可连接/可发现，避免第二次连接拿到的是失效代理
     * （logcat 里常见的 "BluetoothA2dpSink: Proxy not attached to service"）。
     */
    private void onSinkDisconnected(BluetoothDevice device) {
        log("A2DP Sink 已断开: " + deviceName(device) + "，重建代理并重新进入可连接状态");
        refreshSinkProxy();
        mMainHandler.postDelayed(new Runnable() {
            @Override
            public void run() {
                reassertScanMode();
            }
        }, 500);
    }

    /** Drops the cached profile proxy and asks for a fresh one. */
    private void refreshSinkProxy() {
        if (mAdapter != null && mSink.isReady()) {
            try {
                mAdapter.closeProfileProxy(A2dpSinkProfile.PROFILE_ID, mSink.raw());
            } catch (Throwable t) {
                Log.w(TAG, "closeProfileProxy failed", t);
            }
        }
        mSink.detach();
        mProxyRequested = false;
        mNextProxyRetryTimeMs = 0;
        requestSinkProxy();
    }

    /** Best effort: keep the adapter connectable after a session ends. */
    private void reassertScanMode() {
        if (mAdapter == null || !mAdapter.isEnabled()) {
            return;
        }
        boolean ok = BtHidden.setScanMode(mAdapter,
                BluetoothAdapter.SCAN_MODE_CONNECTABLE_DISCOVERABLE);
        log("断开后重新广播 -> " + (ok ? "已开启" : "需要系统权限，请确认手机是否仍可被发现"));
        notifyStateChanged();
    }

    /** Polls {@code isAudioPlaying} so playback is reported even without a broadcast. */
    private void pollPlaybackState() {
        if (!mSink.isReady()) {
            // A previous getProfileProxy may have failed while Bluetooth was off.
            if (mAdapter != null && mAdapter.isEnabled()
                    && SystemClock.uptimeMillis() >= mNextProxyRetryTimeMs) {
                requestSinkProxy();
            }
            return;
        }
        List<BluetoothDevice> connected = mSink.getConnectedDevices();
        if (connected.isEmpty()) {
            updatePlayingState(A2dpSinkProfile.STATE_NOT_PLAYING);
            return;
        }
        boolean playing = mSink.isAudioPlaying(connected.get(0));
        updatePlayingState(playing
                ? A2dpSinkProfile.STATE_PLAYING : A2dpSinkProfile.STATE_NOT_PLAYING);
    }

    private void updatePlayingState(int state) {
        if (mPlayingState == state) {
            return;
        }
        mPlayingState = state;
        boolean playing = state == A2dpSinkProfile.STATE_PLAYING;
        log("播放状态 -> " + playingStateName());
        if (playing) {
            int volume = AudioRoute.ensureAudible(mAudioManager);
            log("媒体音量 -> " + volume);
        }
        notifyStateChanged();
    }

    private void restartBluetooth() {
        if (mAdapter == null) {
            return;
        }
        if (mAdapter.getState() == BluetoothAdapter.STATE_ON) {
            mRestartPending = true;
            log("正在重启蓝牙以加载 A2DP Sink 角色...");
            BtHidden.setEnabled(mAdapter, false);
        } else {
            BtHidden.setEnabled(mAdapter, true);
        }
    }

    private String connectedDevicesText() {
        List<BluetoothDevice> devices = mSink.getConnectedDevices();
        if (devices.isEmpty()) {
            return "无";
        }
        StringBuilder sb = new StringBuilder();
        for (BluetoothDevice device : devices) {
            if (sb.length() > 0) {
                sb.append(", ");
            }
            sb.append(deviceName(device)).append('[').append(safeAddress(device)).append(']');
        }
        return sb.toString();
    }

    private String bondedDevicesText() {
        Set<BluetoothDevice> bonded;
        try {
            bonded = mAdapter.getBondedDevices();
        } catch (Throwable t) {
            return "不可用";
        }
        if (bonded == null || bonded.isEmpty()) {
            return "无";
        }
        StringBuilder sb = new StringBuilder();
        for (BluetoothDevice device : bonded) {
            if (sb.length() > 0) {
                sb.append(", ");
            }
            sb.append(deviceName(device)).append('[').append(safeAddress(device)).append(']');
        }
        return sb.toString();
    }

    private String playingStateName() {
        return mPlayingState == A2dpSinkProfile.STATE_PLAYING ? "播放中" : "未播放";
    }

    /** True only when the app really holds BLUETOOTH_PRIVILEGED (system / priv-app). */
    private boolean hasBluetoothPrivileged() {
        try {
            return mContext.checkSelfPermission("android.permission.BLUETOOTH_PRIVILEGED")
                    == android.content.pm.PackageManager.PERMISSION_GRANTED;
        } catch (Throwable t) {
            return false;
        }
    }

    /** Reports uid / privileged state, which decides what the app is allowed to do. */
    private String privilegeText() {
        boolean systemUid;
        try {
            systemUid = android.os.Process.myUid() == android.os.Process.SYSTEM_UID;
        } catch (Throwable t) {
            systemUid = false;
        }
        boolean privileged;
        try {
            privileged = mContext.checkSelfPermission(
                    "android.permission.BLUETOOTH_PRIVILEGED")
                    == android.content.pm.PackageManager.PERMISSION_GRANTED;
        } catch (Throwable t) {
            privileged = false;
        }
        return (systemUid ? "uid.system" : "uid=" + android.os.Process.myUid())
                + ", BLUETOOTH_PRIVILEGED=" + (privileged ? "已授予" : "未授予");
    }

    private String mediaVolumeText() {
        if (mAudioManager == null) {
            return "unknown";
        }
        try {
            return mAudioManager.getStreamVolume(AudioManager.STREAM_MUSIC) + "/"
                    + mAudioManager.getStreamMaxVolume(AudioManager.STREAM_MUSIC);
        } catch (Throwable t) {
            return "unknown";
        }
    }

    private String safeAddress() {
        try {
            return nullToEmpty(mAdapter.getAddress());
        } catch (Throwable t) {
            return "unknown";
        }
    }

    private static String safeAddress(BluetoothDevice device) {
        if (device == null) {
            return "unknown";
        }
        try {
            return nullToEmpty(device.getAddress());
        } catch (Throwable t) {
            return "unknown";
        }
    }

    private static String deviceName(BluetoothDevice device) {
        if (device == null) {
            return "<null>";
        }
        try {
            String name = device.getName();
            String address = device.getAddress();
            return (name == null || name.isEmpty()) ? address : name;
        } catch (Throwable t) {
            return "<unknown>";
        }
    }

    private static String nullToEmpty(String s) {
        return s == null ? "" : s;
    }

    // ---------------------------------------------------------------------
    // State name mapping
    // ---------------------------------------------------------------------

    public static String btStateName(int state) {
        switch (state) {
            case BluetoothAdapter.STATE_OFF:
                return "关闭";
            case BluetoothAdapter.STATE_TURNING_ON:
                return "正在开启";
            case BluetoothAdapter.STATE_ON:
                return "已开启";
            case BluetoothAdapter.STATE_TURNING_OFF:
                return "正在关闭";
            default:
                return "未知(" + state + ")";
        }
    }

    public static String scanModeName(int mode) {
        switch (mode) {
            case BluetoothAdapter.SCAN_MODE_NONE:
                return "不可连接/不可发现";
            case BluetoothAdapter.SCAN_MODE_CONNECTABLE:
                return "可连接";
            case BluetoothAdapter.SCAN_MODE_CONNECTABLE_DISCOVERABLE:
                return "可连接+可发现";
            default:
                return "未知(" + mode + ")";
        }
    }

    public static String connStateName(int state) {
        switch (state) {
            case BluetoothProfile.STATE_DISCONNECTED:
                return "已断开";
            case BluetoothProfile.STATE_CONNECTING:
                return "连接中";
            case BluetoothProfile.STATE_CONNECTED:
                return "已连接";
            case BluetoothProfile.STATE_DISCONNECTING:
                return "断开中";
            default:
                return String.valueOf(state);
        }
    }

    public static String bondStateName(int state) {
        switch (state) {
            case BluetoothDevice.BOND_NONE:
                return "未配对";
            case BluetoothDevice.BOND_BONDING:
                return "配对中";
            case BluetoothDevice.BOND_BONDED:
                return "已配对";
            default:
                return String.valueOf(state);
        }
    }

    // ---------------------------------------------------------------------
    // Log / listener plumbing
    // ---------------------------------------------------------------------

    private void log(String message) {
        String line = mTimeFormat.format(new Date()) + "  " + message;
        Log.d(TAG, message);
        synchronized (mLog) {
            mLog.append(line).append('\n');
            if (mLog.length() > 32 * 1024) {
                mLog.delete(0, mLog.length() - 32 * 1024);
            }
        }
        for (Listener listener : mListeners) {
            listener.onLog(line);
        }
    }

    private void notifyStateChanged() {
        for (Listener listener : mListeners) {
            listener.onStateChanged();
        }
    }
}

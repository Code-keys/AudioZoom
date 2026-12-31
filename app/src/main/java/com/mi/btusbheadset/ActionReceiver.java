package com.mi.btusbheadset;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.util.Log;

import com.mi.btusbheadset.core.bluetooth.HeadsetController;
import com.mi.btusbheadset.core.snoop.SnoopActions;

/**
 * 对外广播入口：每个 action 对应界面一个按钮的点击操作，方便自动化 / 外部工具驱动本应用。
 *
 * <p>用法（adb，指定组件最稳）：
 * <pre>
 * adb shell am broadcast -n com.mi.btusbheadset/.ActionReceiver \
 *     -a com.mi.btusbheadset.action.SNOOP_ANALYZE
 * </pre>
 *
 * <p>结果字符串通过 {@code setResultData} 回传（有序广播的发送方可直接取到），
 * 同时打到 logcat（tag {@link #TAG}）。{@link #ACTION_SNOOP_ANALYZE} 输出四类杂音
 * （CutOFF / M1 / M2 / P1）的 info，无杂音输出 {@code 200}。
 */
public class ActionReceiver extends BroadcastReceiver {

    public static final String TAG = "BtUsbHeadsetAction";

    private static final String PREFIX = "com.mi.btusbheadset.action.";

    /** 开启耳机广播（界面「开启耳机广播」）。 */
    public static final String ACTION_ADVERTISE = PREFIX + "ADVERTISE";
    /** 启用 A2DP Sink 角色并重启蓝牙（界面「启用 A2DP Sink 角色」）。 */
    public static final String ACTION_ENABLE_SINK_ROLE = PREFIX + "ENABLE_SINK_ROLE";
    /** 停止可发现（界面「停止可发现」）。 */
    public static final String ACTION_STOP_DISCOVERABLE = PREFIX + "STOP_DISCOVERABLE";
    /** 刷新状态（界面「刷新状态」）。 */
    public static final String ACTION_REFRESH = PREFIX + "REFRESH";
    /** 清空日志（界面「清空」）。 */
    public static final String ACTION_CLEAR_LOG = PREFIX + "CLEAR_LOG";
    /**
     * 抓取 BT 空包（界面「抓取 BT 空包 / 关闭 空包抓取」，默认开关式）。
     * 带布尔 extra {@link #EXTRA_ENABLED} 时按指定开关执行：true=只开启，false=只关闭。
     */
    public static final String ACTION_SNOOP_CAPTURE = PREFIX + "SNOOP_CAPTURE";
    /** 解析空包 / 分析音频（界面「解析空包 / 分析音频」），输出四类杂音 info，无杂音输出 200。 */
    public static final String ACTION_SNOOP_ANALYZE = PREFIX + "SNOOP_ANALYZE";

    /** {@link #ACTION_SNOOP_CAPTURE} 的可选布尔 extra。 */
    public static final String EXTRA_ENABLED = PREFIX + "ENABLED";

    /** 成功 / 无杂音的结果码。 */
    public static final String RESULT_OK = "200";
    private static final String RESULT_ERROR = "ERROR: ";

    @Override
    public void onReceive(Context context, Intent intent) {
        if (intent == null) {
            return;
        }
        String action = intent.getAction();
        if (action == null) {
            return;
        }
        switch (action) {
            case ACTION_ADVERTISE:
                HeadsetController.get(context).advertiseAsHeadset();
                reply(this, RESULT_OK);
                break;
            case ACTION_ENABLE_SINK_ROLE:
                HeadsetController.get(context).enableSinkRoleAndRestartBluetooth();
                reply(this, RESULT_OK);
                break;
            case ACTION_STOP_DISCOVERABLE:
                HeadsetController.get(context).stopDiscoverable();
                reply(this, RESULT_OK);
                break;
            case ACTION_REFRESH:
                HeadsetController.get(context).refresh();
                reply(this, RESULT_OK);
                break;
            case ACTION_CLEAR_LOG:
                HeadsetController.get(context).clearLog();
                reply(this, RESULT_OK);
                break;
            case ACTION_SNOOP_CAPTURE:
                handleCapture(context, intent);
                break;
            case ACTION_SNOOP_ANALYZE:
                handleAnalyze(context);
                break;
            default:
                break;
        }
    }

    /** 抓取开关：与按钮一致的开关式，或按 {@link #EXTRA_ENABLED} 指定开 / 关。 */
    private void handleCapture(final Context context, Intent intent) {
        if (intent.hasExtra(EXTRA_ENABLED)
                && intent.getBooleanExtra(EXTRA_ENABLED, true) == SnoopActions.isCapturing(context)) {
            // 已是目标状态，无需翻转
            reply(this, RESULT_OK);
            return;
        }
        if (!SnoopActions.beginWork()) {
            reply(this, RESULT_ERROR + "正在抓取/解析中");
            return;
        }
        if (SnoopActions.isCapturing(context)) {
            // 关闭抓取要落盘，放线程，用 goAsync 保住进程并回传结果
            final PendingResult result = goAsync();
            new Thread(new Runnable() {
                @Override
                public void run() {
                    String out;
                    try {
                        SnoopActions.CaptureResult r = SnoopActions.stopCapture(context);
                        out = r.file != null ? RESULT_OK : RESULT_ERROR + r.text;
                    } catch (Throwable t) {
                        out = RESULT_ERROR + t;
                    } finally {
                        SnoopActions.endWork();
                    }
                    reply(result, out);
                }
            }, "ActionSnoopCapture").start();
        } else {
            try {
                SnoopActions.startCapture(context);
                reply(this, RESULT_OK);
            } catch (Throwable t) {
                reply(this, RESULT_ERROR + t);
            } finally {
                SnoopActions.endWork();
            }
        }
    }

    /** 解析空包 / 分析音频：结果输出四类杂音 info，无杂音输出 {@code 200}。 */
    private void handleAnalyze(final Context context) {
        if (!SnoopActions.beginWork()) {
            reply(this, RESULT_ERROR + "正在抓取/解析中");
            return;
        }
        final PendingResult result = goAsync();
        new Thread(new Runnable() {
            @Override
            public void run() {
                String out;
                try {
                    out = SnoopActions.analyze(context).noiseInfo();
                } catch (Throwable t) {
                    out = RESULT_ERROR + t;
                } finally {
                    SnoopActions.endWork();
                }
                reply(result, out);
            }
        }, "ActionSnoopAnalyze").start();
    }

    private static void reply(BroadcastReceiver receiver, String out) {
        Log.i(TAG, out);
        receiver.setResultData(out);
    }

    private static void reply(PendingResult result, String out) {
        Log.i(TAG, out);
        result.setResultData(out);
        result.finish();
    }
}

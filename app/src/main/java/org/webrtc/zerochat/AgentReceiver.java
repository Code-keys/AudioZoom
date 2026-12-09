package org.webrtc.zerochat;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.util.Log;

import java.util.Objects;

/*
* am broadcast 支持多种参数类型，常用的选项如下
* -e/--es	String	字符串参数（最常用）
* --ei	int	整数参数
* --el	long	长整数参数
* --ez	boolean	布尔值参数
* --ef	float	浮点参数
*
* adb shell am broadcast -a org.webrtc.zerochat.Agent.SseMcpService.ACTION_STATE_CHANGED \
  -n com.example.myapp/.MyBroadcastReceiver \  # 接收器组件名（包名+类名）
  -e orderId "123456" \                        # 附加参数：订单ID
  --ei count 10                                 # 附加参数：数量（整数）
* */

public class AgentReceiver extends BroadcastReceiver
{
    public static boolean ENABLE = true;

    private static String TAG = "XCX AgentReceiver ";

    static final int AUDIO_MCP_RET_PASS = 200, AUDIO_MCP_RET_ERR = -1;

    static public final String AUDIO_MODES_EXE = "org.webrtc.zerochat.AUDIO_MODES_EXE";
    /*
adb shell am broadcast -a org.webrtc.zerochat.AUDIO_MODES_EXE -n org.webrtc.zerochat/.AgentReceiver -e mode "Switch" -e turn "on"
    * */
    static public final String AUDIO_SETTINGS_SET = "org.webrtc.zerochat.AUDIO_SETTINGS_SET";

    @Override
    public void onReceive(Context context, Intent intent)
    {
        String action = intent.getAction();
        setResultCode( AUDIO_MCP_RET_ERR ); // 自定义结果码
        if (action == null) return;

        String key = "", value = "";

        switch (Objects.requireNonNull(action))
        {
            case AUDIO_MODES_EXE: {
                key = intent.getStringExtra("mode" );
                value  = intent.getStringExtra("turn" );
                if (key == null || value == null){
                    Log.e(TAG, "[REMOTE] AUDIO_MODES_EXE: got bad args");
                    return;
                }
                AudioZeroActivity.AgentAction(key, value);
                Log.i(TAG, "[REMOTE] AUDIO_MODES_EXE:  " + key + " = " + value);
            };break;

            case AUDIO_SETTINGS_SET:
            default: break;
        }

        // 2. 将结果写入日志（TAG自定义）
        String ret_info = "onReceive: " + action + ", " + key + "=" + value;
        // 3. 可选：设置结果码/结果数据（仅对有序广播有效）
        setResultCode( AUDIO_MCP_RET_PASS ); // 自定义结果码
        setResultData( ret_info ); // 自定义结果数据
        Log.i(TAG, ret_info);
    }
}
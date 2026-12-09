package com.mi.kws_system.algoes;

import android.media.audiofx.AudioEffect;
//import android.media.AudioDeviceAttributes;
import android.util.Log;

import java.lang.reflect.Constructor;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.UUID;

/**
 * 反射调用 @UnsupportedAppUsage 的 AudioEffect(UUID, UUID, int, int) 构造器，
 * 创建第三方 effect 并挂到 AudioTrack 的 audio session 上。
 * 需要平台签名（platform key），否则 hidden API 反射可能被拦。
 *
 * VENDOR-AOSP Code:  https://gerrit.pt.mioffice.cn/c/platform/hardware/qcom/audio-ar/+/10984842
 */
public class HiddenAudioEffect
{
    // VENDOR-AOSP Code:  https://gerrit.pt.mioffice.cn/c/platform/hardware/qcom/audio-ar/+/10984842
    // VENDOR-AOSP Code:  https://gerrit.pt.mioffice.cn/c/platform/hardware/qcom/audio-ar/+/10984842
    // VENDOR-AOSP Code:  https://gerrit.pt.mioffice.cn/c/platform/hardware/qcom/audio-ar/+/10984842

    private static final String  TAG = "CX_AudioEffect";

    // AudioEffect.EFFECT_TYPE_NULL 是 @TestApi，SDK 编译不可见，硬编码其值
    private static final UUID EFFECT_UUID_INITIALIZER =
            UUID.fromString("ec7178ec-e5e1-4432-a3f4-4657e6795210");

    // 第三方 effect 的 UUID（必须已注册在 /vendor/etc/audio_effects.xml）
    private static final UUID VENDOR_FX_UUID =
        UUID.fromString("19970602-abcd-abcd-8888-19970602abcd");

    private AudioEffect mEffect;
    private Method mSetParamInt;    // setParameter(int, int)
    private Method mGetParamInt;    // getParameter(int, int[])
    private Method mCommand;        // command(int, byte[], byte[])

    /** 供 native_process 初始化失败时区分：effect 库未加载 / UUID 不存在 */
    public static class EffectCreateException extends Exception {
        EffectCreateException(String msg, Throwable cause) { super(msg, cause); }
    }

    /**
     * @param sessionId AudioTrack.getAudioSessionId()，或 0 表示全局输出 mix
     * @param priority  控制权优先级，高者获得控制权（hasControl()）
     */
    public void attach(int sessionId, int priority) {
        if (mEffect != null) return;
        ListEffects();

        Log.d(TAG, "attach sessionId=" + sessionId + " to AOSP Effect");

        try {
            // 1. 反射 4 参构造器（@UnsupportedAppUsage, 灰名单）
            Constructor<AudioEffect> ctor = AudioEffect.class.getDeclaredConstructor(
                    UUID.class, UUID.class, int.class, int.class);
            ctor.setAccessible(true);

            // type 传 EFFECT_TYPE_NULL：三方 effect 一般只按 uuid 匹配
            // 若 xml 里声明了标准 type（如 EFFECT_TYPE_EQUALIZER）可传对应常量
            mEffect = ctor.newInstance(EFFECT_UUID_INITIALIZER, VENDOR_FX_UUID, priority, sessionId);
            // 2. 反射 setParameter/getParameter/command（也是 @hide）
            mSetParamInt = AudioEffect.class.getMethod("setParameter", int.class, int.class);
            mGetParamInt = AudioEffect.class.getMethod("getParameter", int.class,
                    int[].class);
            mCommand = AudioEffect.class.getMethod("command",
                    int.class, byte[].class, byte[].class);

            mEffect.setEnabled(true);

        } catch (NoSuchMethodException | IllegalAccessException e) {
            Log.e(TAG, "reflect AudioEffect failed", e);
        } catch (InvocationTargetException e) {
            // 构造器内部抛的异常被包装，拆出来看真实原因：
            //  IllegalArgumentException   -> "Effect type not supported" (UUID 未注册)
            //  UnsupportedOperationException -> "Effect library not loaded"
            Throwable cause = e.getCause() != null ? e.getCause() : e;
            Log.e(TAG, "create effect failed: " + cause, cause);
        } catch (InstantiationException e) {
            Log.e(TAG, "InstantiationException failed: " + e);
        }
    }

    /** 设置 int 型参数（三方 effect 的私有参数 id 问供应商要） */
    public int setParam(int paramId, int value) {
        Log.d(TAG, "setParam : " + paramId + " " + value);
        try {
            return (int) mSetParamInt.invoke(mEffect, paramId, value);
        } catch (Exception e) {
            throw new RuntimeException(e);
        }
    }

    /** 读 int 型参数 */
    public int getParam(int paramId) {
        Log.d(TAG, "getParam : " + paramId + " " );
        try {
            int[] out = new int[1];
            mGetParamInt.invoke(mEffect, paramId, out);
            return out[0];
        } catch (Exception e) {
            throw new RuntimeException(e);
        }
    }
    /** 发原始 effect_param_t 命令（多参数/byte[] 参数走这个） */
    public int command(int cmdCode, byte[] cmd, byte[] reply) {
        Log.d(TAG, "command : " + cmdCode + " " );
        try {
            return (int) mCommand.invoke(mEffect, cmdCode, cmd, reply);
        } catch (Exception e) {
            throw new RuntimeException(e);
        }
    }

    public void detach() {
        if (mEffect != null) {
            mEffect.setEnabled(false);
            mEffect.release();
            mEffect = null;
        }
    }

    public AudioEffect get() { return mEffect; }
    public boolean hasControl() { return mEffect != null && mEffect.hasControl(); }


    public void ListEffects(){
        for (AudioEffect.Descriptor d : AudioEffect.queryEffects()) {
            Log.d(TAG,d.name + "(" + d.toString()  + ")  type=" + d.type + " uuid=" + d.uuid);
        }
    }
}

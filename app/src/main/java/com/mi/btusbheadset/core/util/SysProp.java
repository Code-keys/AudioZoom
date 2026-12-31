package com.mi.btusbheadset.core.util;

import android.util.Log;

import java.lang.reflect.Method;
import java.util.concurrent.TimeUnit;

/**
 * Thin wrapper around the hidden {@code android.os.SystemProperties} class.
 *
 * <p>The A2DP Sink role of the platform Bluetooth stack is gated by system
 * properties such as {@code bluetooth.profile.a2dp.sink.enabled}. They have to
 * be written as {@code uid.system}, which is what this app runs as.
 */
public final class SysProp {

    private static final String TAG = "BtUsbHeadset";

    private static Method sGet;
    private static Method sSet;

    static {
        try {
            Class<?> c = Class.forName("android.os.SystemProperties");
            sGet = c.getMethod("get", String.class);
            sSet = c.getMethod("set", String.class, String.class);
        } catch (Throwable t) {
            Log.w(TAG, "SystemProperties unavailable", t);
        }
    }

    private SysProp() {
    }

    public static String get(String key, String defValue) {
        if (sGet == null) {
            return defValue;
        }
        try {
            Object value = sGet.invoke(null, key);
            return value == null ? defValue : String.valueOf(value);
        } catch (Throwable t) {
            Log.w(TAG, "SystemProperties.get(" + key + ") failed", t);
            return defValue;
        }
    }

    public static boolean getBoolean(String key, boolean defValue) {
        String value = get(key, null);
        if (value == null) {
            return defValue;
        }
        return "1".equals(value) || "true".equalsIgnoreCase(value.trim())
                || "y".equalsIgnoreCase(value.trim());
    }

    /**
     * Writes a system property and verifies the new value can be read back.
     *
     * @return true when the property holds {@code value} afterwards.
     */
    public static boolean set(String key, String value) {
        if (sSet != null) {
            try {
                sSet.invoke(null, key, value);
            } catch (Throwable t) {
                Log.w(TAG, "SystemProperties.set(" + key + ") failed: " + t);
            }
        }
        if (equalsValue(key, value)) {
            return true;
        }
        // Fallback: /system/bin/setprop, then "su -c setprop" for userdebug builds.
        runCommand(new String[]{"setprop", key, value});
        if (equalsValue(key, value)) {
            return true;
        }
        runCommand(new String[]{"su", "-c", "setprop " + key + " " + value});
        return equalsValue(key, value);
    }

    private static boolean equalsValue(String key, String value) {
        String back = get(key, null);
        return value.equals(back);
    }

    private static boolean runCommand(String[] cmd) {
        Process process = null;
        try {
            process = new ProcessBuilder(cmd).redirectErrorStream(true).start();
            process.getOutputStream().close();
            boolean finished = process.waitFor(5, TimeUnit.SECONDS);
            return finished && process.exitValue() == 0;
        } catch (Throwable t) {
            Log.w(TAG, "command failed: " + java.util.Arrays.toString(cmd), t);
            return false;
        } finally {
            if (process != null) {
                process.destroy();
            }
        }
    }
}

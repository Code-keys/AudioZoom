package com.mi.btusbheadset.core.audio;

import android.media.AudioDeviceInfo;
import android.media.AudioManager;

/**
 * Read-only view of the phone audio outputs plus a small helper that makes sure
 * the media stream is audible when the A2DP Sink starts playing.
 *
 * <p>The decoded A2DP audio is rendered by the platform Bluetooth stack as
 * {@code USAGE_MEDIA}, so it follows the normal media route (speaker, USB
 * headset, USB Bluetooth dongle, ...). The phone keeps being able to connect
 * its own USB / Bluetooth peripherals.
 */
public final class AudioRoute {

    private AudioRoute() {
    }

    public static String describeOutputs(AudioManager audioManager) {
        if (audioManager == null) {
            return "unknown";
        }
        AudioDeviceInfo[] devices;
        try {
            devices = audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS);
        } catch (Throwable t) {
            return "unavailable";
        }
        if (devices == null || devices.length == 0) {
            return "none";
        }
        StringBuilder sb = new StringBuilder();
        for (AudioDeviceInfo device : devices) {
            if (sb.length() > 0) {
                sb.append(", ");
            }
            sb.append(typeName(device.getType()));
            CharSequence productName = device.getProductName();
            if (productName != null && productName.length() > 0) {
                sb.append('[').append(productName).append(']');
            }
        }
        return sb.toString();
    }

    /** Raises the media volume when it is too low for the sink to be heard. */
    public static int ensureAudible(AudioManager audioManager) {
        if (audioManager == null) {
            return -1;
        }
        try {
            int max = audioManager.getStreamMaxVolume(AudioManager.STREAM_MUSIC);
            int current = audioManager.getStreamVolume(AudioManager.STREAM_MUSIC);
            int target = (max * 3) / 4;
            if (current < target) {
                audioManager.setStreamVolume(AudioManager.STREAM_MUSIC, target, 0);
                return target;
            }
            return current;
        } catch (Throwable t) {
            return -1;
        }
    }

    public static String typeName(int type) {
        switch (type) {
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER:
                return "内置扬声器";
            case AudioDeviceInfo.TYPE_BUILTIN_EARPIECE:
                return "听筒";
            case AudioDeviceInfo.TYPE_WIRED_HEADSET:
                return "有线耳机(带麦)";
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES:
                return "有线耳机";
            case AudioDeviceInfo.TYPE_BLUETOOTH_A2DP:
                return "蓝牙A2DP";
            case AudioDeviceInfo.TYPE_BLUETOOTH_SCO:
                return "蓝牙SCO";
            case AudioDeviceInfo.TYPE_USB_DEVICE:
                return "USB音频设备";
            case AudioDeviceInfo.TYPE_USB_HEADSET:
                return "USB耳机";
            case AudioDeviceInfo.TYPE_USB_ACCESSORY:
                return "USB配件";
            case AudioDeviceInfo.TYPE_HDMI:
                return "HDMI";
            case AudioDeviceInfo.TYPE_TELEPHONY:
                return "电话";
            case AudioDeviceInfo.TYPE_LINE_ANALOG:
                return "模拟线路";
            case AudioDeviceInfo.TYPE_LINE_DIGITAL:
                return "数字线路";
            default:
                return "type=" + type;
        }
    }
}

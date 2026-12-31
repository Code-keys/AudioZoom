package com.mi.btusbheadset.core.bluetooth;

import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.util.Log;

import java.lang.reflect.Constructor;
import java.lang.reflect.Method;
import java.time.Duration;
import com.mi.btusbheadset.core.util.SysProp;

/**
 * Reflection based access to the hidden / system Bluetooth APIs the app needs.
 *
 * <p>The app is platform signed and runs as {@code android.uid.system}, so the
 * hidden APIs are callable; they are still invoked through reflection because
 * {@code android.jar} only exposes the public SDK surface.
 */
public final class BtHidden {

    private static final String TAG = "BtUsbHeadset";

    private BtHidden() {
    }

    /**
     * {@code BluetoothAdapter.setScanMode(int)}. Discoverable + connectable is
     * what makes the phone show up in the iPhone Bluetooth list.
     *
     * @return true when the adapter accepted the request.
     */
    public static boolean setScanMode(BluetoothAdapter adapter, int mode) {
        if (adapter == null) {
            return false;
        }
        try {
            Method m = BluetoothAdapter.class.getMethod("setScanMode", int.class);
            Object result = m.invoke(adapter, mode);
            if (result instanceof Boolean) {
                return (Boolean) result;
            }
            if (result instanceof Integer) {
                // BluetoothStatusCodes.SUCCESS == 0
                return ((Integer) result) == 0;
            }
            return true;
        } catch (Throwable t) {
            Log.w(TAG, "setScanMode failed", t);
            return false;
        }
    }

    /** Keeps the adapter discoverable until {@link #setScanMode} is called again. */
    public static boolean setDiscoverableNeverTimeout(BluetoothAdapter adapter) {
        if (adapter == null) {
            return false;
        }
        try {
            Method m = BluetoothAdapter.class.getMethod("setDiscoverableTimeout", Duration.class);
            m.invoke(adapter, Duration.ZERO);
            return true;
        } catch (Throwable ignored) {
            // fall through to the Android 12 int variant
        }
        try {
            Method m = BluetoothAdapter.class.getMethod("setDiscoverableTimeout", int.class);
            m.invoke(adapter, 0);
            return true;
        } catch (Throwable t) {
            Log.w(TAG, "setDiscoverableTimeout failed", t);
            return false;
        }
    }

    /**
     * Overrides the adapter Class of Device.
     *
     * <p>Tries every entry point that exists across Android releases:
     * {@code BluetoothProperties.setBluetoothClassOfDevice(int)} (Android 13+),
     * {@code BluetoothAdapter.setBluetoothClass(BluetoothClass)} (older) and
     * the {@code bluetooth.device.class_of_device} system property.
     */
    public static boolean setClassOfDevice(BluetoothAdapter adapter, int cod) {
        boolean ok = false;
        ok |= setCodThroughProperties(cod);
        ok |= setCodThroughAdapter(adapter, cod);
        ok |= SysProp.set("bluetooth.device.class_of_device",
                "0x" + Integer.toHexString(cod));
        return ok;
    }

    private static boolean setCodThroughProperties(int cod) {
        try {
            Class<?> c = Class.forName("android.bluetooth.BluetoothProperties");
            Method m = c.getMethod("setBluetoothClassOfDevice", int.class);
            m.invoke(null, cod);
            return true;
        } catch (Throwable t) {
            Log.d(TAG, "BluetoothProperties.setBluetoothClassOfDevice unavailable: " + t);
            return false;
        }
    }

    private static boolean setCodThroughAdapter(BluetoothAdapter adapter, int cod) {
        if (adapter == null) {
            return false;
        }
        try {
            Class<?> bc = Class.forName("android.bluetooth.BluetoothClass");
            // The int constructor is @hide, so it is not in the public SDK stubs.
            Constructor<?> ctor = bc.getDeclaredConstructor(int.class);
            ctor.setAccessible(true);
            Object bluetoothClass = ctor.newInstance(cod);
            Method m = BluetoothAdapter.class.getMethod("setBluetoothClass", bc);
            Object result = m.invoke(adapter, bluetoothClass);
            return !(result instanceof Boolean) || (Boolean) result;
        } catch (Throwable t) {
            Log.d(TAG, "BluetoothAdapter.setBluetoothClass unavailable: " + t);
            return false;
        }
    }

    /** {@code BluetoothAdapter.enable()} / {@code disable()}. */
    public static boolean setEnabled(BluetoothAdapter adapter, boolean enable) {
        if (adapter == null) {
            return false;
        }
        try {
            Method m = BluetoothAdapter.class.getMethod(enable ? "enable" : "disable");
            Object result = m.invoke(adapter);
            return !(result instanceof Boolean) || (Boolean) result;
        } catch (Throwable t) {
            Log.w(TAG, "setEnabled(" + enable + ") failed", t);
            return false;
        }
    }

    /** {@code BluetoothDevice.setPairingConfirmation(boolean)}. */
    public static boolean setPairingConfirmation(BluetoothDevice device, boolean confirm) {
        if (device == null) {
            return false;
        }
        try {
            Method m = BluetoothDevice.class.getMethod("setPairingConfirmation", boolean.class);
            Object result = m.invoke(device, confirm);
            return !(result instanceof Boolean) || (Boolean) result;
        } catch (Throwable t) {
            Log.w(TAG, "setPairingConfirmation failed", t);
            return false;
        }
    }

    /** {@code BluetoothA2dpSink.connect(BluetoothDevice)} on a profile proxy. */
    public static boolean connectProfile(Object proxy, BluetoothDevice device) {
        return invokeDeviceMethod(proxy, "connect", device);
    }

    /** {@code BluetoothA2dpSink.disconnect(BluetoothDevice)} on a profile proxy. */
    public static boolean disconnectProfile(Object proxy, BluetoothDevice device) {
        return invokeDeviceMethod(proxy, "disconnect", device);
    }

    /** {@code BluetoothA2dpSink.setConnectionPolicy(BluetoothDevice, int)}. */
    public static boolean setConnectionPolicy(Object proxy, BluetoothDevice device, int policy) {
        return invokeDeviceMethod(proxy, "setConnectionPolicy", device, int.class, policy);
    }

    /** {@code BluetoothA2dpSink.isAudioPlaying(BluetoothDevice)}. */
    public static boolean isAudioPlaying(Object proxy, BluetoothDevice device) {
        if (proxy == null || device == null) {
            return false;
        }
        try {
            Method m = proxy.getClass().getMethod("isAudioPlaying", BluetoothDevice.class);
            Object result = m.invoke(proxy, device);
            return result instanceof Boolean && (Boolean) result;
        } catch (Throwable t) {
            Log.d(TAG, "isAudioPlaying unavailable: " + t);
            return false;
        }
    }

    /** {@code BluetoothA2dpSink.getAudioConfig(BluetoothDevice)} -> "48000Hz/2ch/pcm". */
    public static String audioConfig(Object proxy, BluetoothDevice device) {
        if (proxy == null || device == null) {
            return "unknown";
        }
        try {
            Method m = proxy.getClass().getMethod("getAudioConfig", BluetoothDevice.class);
            Object config = m.invoke(proxy, device);
            if (config == null) {
                return "unknown";
            }
            int sampleRate = readInt(config, "getSampleRate");
            int channelConfig = readInt(config, "getChannelConfig");
            int audioFormat = readInt(config, "getAudioFormat");
            return sampleRate + "Hz/channels=0x" + Integer.toHexString(channelConfig)
                    + "/fmt=" + audioFormat;
        } catch (Throwable t) {
            Log.d(TAG, "getAudioConfig unavailable: " + t);
            return "unknown";
        }
    }

    private static int readInt(Object target, String getter) {
        try {
            Method m = target.getClass().getMethod(getter);
            Object value = m.invoke(target);
            return value instanceof Integer ? (Integer) value : 0;
        } catch (Throwable t) {
            return 0;
        }
    }

    private static boolean invokeDeviceMethod(Object proxy, String name,
            BluetoothDevice device, Object... extra) {
        if (proxy == null || device == null) {
            return false;
        }
        try {
            Class<?>[] signature;
            Object[] args;
            if (extra.length == 0) {
                signature = new Class<?>[]{BluetoothDevice.class};
                args = new Object[]{device};
            } else {
                signature = new Class<?>[]{BluetoothDevice.class, (Class<?>) extra[0]};
                args = new Object[]{device, extra[1]};
            }
            Method m = proxy.getClass().getMethod(name, signature);
            Object result = m.invoke(proxy, args);
            return !(result instanceof Boolean) || (Boolean) result;
        } catch (Throwable t) {
            Log.w(TAG, "profile." + name + " failed: " + t);
            return false;
        }
    }
}

package com.mi.btusbheadset.core.bluetooth;

import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothProfile;

import java.util.Collections;
import java.util.List;

/**
 * Wrapper around the platform {@code android.bluetooth.BluetoothA2dpSink} proxy.
 *
 * <p>{@code BluetoothA2dpSink} is a {@code @SystemApi}/{@code @hide} class, so a
 * profile proxy is obtained with the raw profile id (11) and the sink specific
 * calls are dispatched through reflection.
 */
public final class A2dpSinkProfile {

    /** {@code BluetoothProfile.A2DP_SINK} */
    public static final int PROFILE_ID = 11;

    /** {@code BluetoothA2dpSink.ACTION_CONNECTION_STATE_CHANGED} */
    public static final String ACTION_CONNECTION_STATE_CHANGED =
            "android.bluetooth.a2dp-sink.profile.action.CONNECTION_STATE_CHANGED";

    /** Sink variant of the A2DP playing state broadcast. */
    public static final String ACTION_PLAYING_STATE_CHANGED =
            "android.bluetooth.a2dp-sink.profile.action.PLAYING_STATE_CHANGED";

    /** Some platform builds reuse the source action for the sink playing state. */
    public static final String ACTION_PLAYING_STATE_CHANGED_COMPAT =
            "android.bluetooth.a2dp.profile.action.PLAYING_STATE_CHANGED";

    /** {@code BluetoothA2dp.STATE_PLAYING} */
    public static final int STATE_PLAYING = 10;
    /** {@code BluetoothA2dp.STATE_NOT_PLAYING} */
    public static final int STATE_NOT_PLAYING = 11;

    /** {@code BluetoothProfile.CONNECTION_POLICY_ALLOWED} */
    public static final int CONNECTION_POLICY_ALLOWED = 100;

    private volatile BluetoothProfile mProxy;

    public void attach(BluetoothProfile proxy) {
        mProxy = proxy;
    }

    public void detach() {
        mProxy = null;
    }

    public boolean isReady() {
        return mProxy != null;
    }

    public BluetoothProfile raw() {
        return mProxy;
    }

    public List<BluetoothDevice> getConnectedDevices() {
        BluetoothProfile proxy = mProxy;
        if (proxy == null) {
            return Collections.emptyList();
        }
        try {
            List<BluetoothDevice> devices = proxy.getConnectedDevices();
            return devices == null ? Collections.<BluetoothDevice>emptyList() : devices;
        } catch (Throwable t) {
            return Collections.emptyList();
        }
    }

    public int getConnectionState(BluetoothDevice device) {
        BluetoothProfile proxy = mProxy;
        if (proxy == null || device == null) {
            return BluetoothProfile.STATE_DISCONNECTED;
        }
        try {
            return proxy.getConnectionState(device);
        } catch (Throwable t) {
            return BluetoothProfile.STATE_DISCONNECTED;
        }
    }

    public boolean connect(BluetoothDevice device) {
        return BtHidden.connectProfile(mProxy, device);
    }

    public boolean disconnect(BluetoothDevice device) {
        return BtHidden.disconnectProfile(mProxy, device);
    }

    public boolean allowConnection(BluetoothDevice device) {
        return BtHidden.setConnectionPolicy(mProxy, device, CONNECTION_POLICY_ALLOWED);
    }

    public boolean isAudioPlaying(BluetoothDevice device) {
        return BtHidden.isAudioPlaying(mProxy, device);
    }

    public String audioConfig(BluetoothDevice device) {
        return BtHidden.audioConfig(mProxy, device);
    }
}

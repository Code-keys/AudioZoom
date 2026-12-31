package com.mi.btusbheadset.core.bluetooth;
import com.mi.btusbheadset.core.util.SysProp;

/**
 * System properties that gate the platform Bluetooth profiles.
 *
 * <p>They are read once when {@code AdapterService} starts, so a Bluetooth
 * restart is required after changing them.
 */
public final class SinkRoleEnabler {

    /** A2DP Sink (phone acts as a Bluetooth speaker/headset). */
    public static final String PROP_A2DP_SINK = "bluetooth.profile.a2dp.sink.enabled";
    /** AVRCP Target is required for the remote to control playback. */
    public static final String PROP_AVRCP_TARGET = "bluetooth.profile.avrcp.target.enabled";

    private SinkRoleEnabler() {
    }

    public static boolean isSinkRoleEnabled() {
        return SysProp.getBoolean(PROP_A2DP_SINK, false);
    }

    public static boolean isAvrcpTargetEnabled() {
        return SysProp.getBoolean(PROP_AVRCP_TARGET, false);
    }

    /** Writes the props needed to start the A2DP Sink profile. */
    public static boolean enableSinkRole() {
        boolean sink = SysProp.set(PROP_A2DP_SINK, "true");
        boolean avrcpTarget = SysProp.set(PROP_AVRCP_TARGET, "true");
        return sink && avrcpTarget;
    }
}

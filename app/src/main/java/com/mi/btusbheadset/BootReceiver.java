package com.mi.btusbheadset;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/**
 * Restarts the headset advertisement after a reboot.
 */
public class BootReceiver extends BroadcastReceiver {

    @Override
    public void onReceive(Context context, Intent intent) {
        if (intent == null || !Intent.ACTION_BOOT_COMPLETED.equals(intent.getAction())) {
            return;
        }
        try {
            context.startForegroundService(new Intent(context, HeadsetService.class));
        } catch (Throwable ignored) {
            // Ignored: the user can still start the advertisement manually.
        }
    }
}

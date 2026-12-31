package com.mi.btusbheadset;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.os.IBinder;

import com.mi.btusbheadset.core.bluetooth.HeadsetController;

/**
 * Foreground service that keeps the A2DP Sink advertisement alive while the
 * activity is not in the foreground.
 */
public class HeadsetService extends Service {

    private static final String CHANNEL_ID = "headset";
    private static final int NOTIFICATION_ID = 1;

    @Override
    public void onCreate() {
        super.onCreate();
        createChannel();
        try {
            startForeground(NOTIFICATION_ID, buildNotification());
        } catch (Throwable ignored) {
            // Starting a foreground service can be refused when the app is in
            // the background; the activity continues to work without it.
        }
        HeadsetController.get(this).start();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        HeadsetController.get(this).start();
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        HeadsetController.get(this).stop();
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    private void createChannel() {
        NotificationManager manager = getSystemService(NotificationManager.class);
        if (manager == null) {
            return;
        }
        NotificationChannel channel = new NotificationChannel(CHANNEL_ID,
                getString(R.string.channel_name), NotificationManager.IMPORTANCE_LOW);
        channel.setDescription(getString(R.string.channel_description));
        manager.createNotificationChannel(channel);
    }

    private Notification buildNotification() {
        Intent intent = new Intent(this, MainActivity.class);
        PendingIntent contentIntent = PendingIntent.getActivity(this, 0, intent,
                PendingIntent.FLAG_IMMUTABLE);
        return new Notification.Builder(this, CHANNEL_ID)
                .setSmallIcon(R.drawable.ic_notification)
                .setContentTitle(getString(R.string.app_name))
                .setContentText(getString(R.string.notification_text))
                .setContentIntent(contentIntent)
                .setOngoing(true)
                .build();
    }
}

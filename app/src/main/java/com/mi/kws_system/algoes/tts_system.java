package com.mi.kws_system.algoes;

import android.media.AudioTrack;
import android.util.Log;

import com.mi.kws_system.Utils;
import com.mi.kws_system.ui.home.AudioTracker;

import java.io.FileOutputStream;
import java.util.concurrent.BlockingDeque;
import java.util.concurrent.LinkedBlockingDeque;

public class tts_system extends Thread {
    public static String TAG = "XCX tts_system: ";
    public static boolean tts_inited = false;
    public static boolean isRunning = true;
    public static int[] audio_info = new int[]{0,0,0};

    private static AudioTrack track;
    private static BlockingDeque<float[]> Q2 = new LinkedBlockingDeque<>(128);

    public static int tts_system_init(String root)
    {
        if (tts_init(root) == 0){
            track = AudioTracker.buildAudioTrack( "TTS_XCX", 24000, 4/*MONO*/, 4/*Float*/);
            track.play();
            Log.d(TAG, "tts_system_init thread start TTS_XCX");
            new tts_system().start();
            return 0;
        }
        return -1;
    }

    public static void enqueue(String data_in)
    {
//        if (!tts_inited) return;;
        try{
            Log.d(TAG, "enqueue:  " + data_in);
            float[] audio = tts_infer(data_in, audio_info);
            if (audio != null) Q2.putLast( audio );

            Log.d(TAG, "tts_infer: " + audio + ", " + audio_info.toString());
        }catch (Exception e){
            Log.e(TAG, "tts_system_init::enqueue: " + data_in);
        }
    }

    @Override
    public void run() {
        while (!isInterrupted() && isRunning){
            try {
                Log.e(TAG, "takeFirst elem sz Q2：" + Q2.size() +","+ audio_info[0] +","+ audio_info[1] + "," + audio_info[2]);
                float[] result = Q2.takeFirst();
                track.write(result, 0, audio_info[0], AudioTrack.WRITE_BLOCKING);
            } catch (InterruptedException e) {
                throw new RuntimeException(e);
            }
        }
        super.run();
    }

    public static native int tts_init(String root);
    public static native float[] tts_infer(String text, int[] fmts);
}

package com.mi.kws_system.algoes;

import android.util.Log;

import com.mi.kws_system.ui.dashboard.DashboardFragment;

import java.util.concurrent.BlockingDeque;
import java.util.concurrent.LinkedBlockingDeque;

public class stt_system extends Thread {
    public static String TAG = "XCX stt_system: ";
    public static boolean stt_inited = false;
    public static boolean isRunning = true;
    public static int cfgSR = 16000;
    public static BlockingDeque<float[]> Q = new LinkedBlockingDeque<>(128);
    public stt_system(){
        Log.d(TAG, "stt_system thread start");
    }
    public static void feed(float[] data_in, int n, int sr) {
        try{
            Q.putLast(data_in.clone());
        }catch (Exception e){
            Log.e(TAG, "put elem failed, " + n);
        }
    }
    @Override
    public void run() {
        while (!isInterrupted() && isRunning){
            try {
                float[] data = Q.takeFirst();
                Log.e(TAG, "takeFirst elem sz " + data.length);
                String result = stt_infer(data, data.length, cfgSR);
                if (result.length() > 0)
                    DashboardFragment.updateView("mtTextview", result+"\n");
            } catch (InterruptedException e) {
                throw new RuntimeException(e);
            }
        }
        super.run();
    }
    public static native int stt_init(String m, String t);
    public static native String stt_infer(float[] data, int length, int sr);

}

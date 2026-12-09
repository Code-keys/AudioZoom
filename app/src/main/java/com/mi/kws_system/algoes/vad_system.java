package com.mi.kws_system.algoes;

import android.util.Log;

import com.mi.kws_system.ui.dashboard.DashboardFragment;

import java.util.Arrays;
import java.util.concurrent.BlockingDeque;
import java.util.concurrent.LinkedBlockingDeque;

public class vad_system extends Thread {
    private final static String TAG = "XCX vad_system ";
    public static boolean vad_inited = false;
    public static int cfg_sr = 16000;
    public static boolean isrunning = true;
    public static int tail, head, total = 1024 * 100, once = 1024;
    public static final float[] ringBuffer = new float[1024 * 100];

    public vad_system() {
        cfg_sr = 16000;
        isrunning = true;
        Log.d(TAG, "vad_system thread start");
    }
    public static native long vad_init(String model);
    public static native String vad_infer(float[] data_in, int n, int sr);
    public static void feed(float[] data_in, int n, int sr) {
        if (true){
            String result = vad_infer(data_in, n, sr);
            if(result.length() > 0) DashboardFragment.updateView("mtTextview", result);
        }else
        synchronized (ringBuffer) {
            if (sr != cfg_sr)       return;
            if ( head%total + n > total){
                System.arraycopy(data_in, 0, ringBuffer, head%total, total-(head%total));
                System.arraycopy(data_in, total-head%total, ringBuffer, 0, (n + head%total - total));
            }
            System.arraycopy(data_in, 0, ringBuffer, 0, n);
            head += n;
            ringBuffer.notify();
        }
    }
    @Override
    public void run() {
        while (isrunning){
            synchronized (ringBuffer) {
                try {
                    while (tail+once >= head) ringBuffer.wait();
                    float[] data = Arrays.copyOfRange(
                            ringBuffer, tail % total, (tail % total) + once);
                    tail += (512);
                    String result = vad_infer(data, data.length, cfg_sr);
                    DashboardFragment.updateView("mtTextview", result);
                } catch (InterruptedException e) {
                    throw new RuntimeException(e);
                }
            }
        }
        super.run();
    }
}

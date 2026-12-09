package com.mi.kws_system.algoes;

import android.util.Log;

import com.mi.kws_system.ui.dashboard.DashboardFragment;

public class kws_system extends Thread {
    public static String TAG = "XCX kws_system: ";
    public static boolean kws_inited;

    public static int tail, head, total = 1024 * 100, once = 1024;
    public kws_system(){
        Log.d(TAG, "kws_system thread start");
    }
    public static int feed(float[] data, int length, int sr)
    {
        String result = kws_infer(data, length, sr);
        if (!result.isEmpty())
            DashboardFragment.updateView("mtTextview", result+"\n");
        return result.length();
    }

    @Override
    public void run() {

        super.run();
    }

    public static native int kws_init(String s, String s1, String s2, String s3, String s4, String s5);
    public static native String kws_infer(float[] plot_data, int length, int sr);
}

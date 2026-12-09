package com.mi.kws_system.algoes;

import android.util.Log;

import com.mi.kws_system.Utils;
import com.mi.kws_system.ui.dashboard.AudioRecorder;
import com.mi.kws_system.ui.dashboard.DashboardFragment;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.HashMap;
import java.util.concurrent.BlockingDeque;
import java.util.concurrent.LinkedBlockingDeque;

public class vpnr_system extends Thread{
    public static String TAG = "XCX vpnr_system: ";
    public static int cfgSR = 16000;
    public static boolean vpr_inited = false;
    public static boolean isRunning = false;
    public static boolean stopRec = false, goTrain = false;
    public  static  String  speaker_main = new String();
    public static int train_buffer_frames = 0;
    public static ArrayList<float[]> train_buffer = new ArrayList<>();
    public vpnr_system() {
        Log.d(TAG, "vpnr_system thread start");
    }
    public static void start_record_train() {
        train_buffer.clear();
        new Thread(new Runnable() {
            @Override
            public void run() {
                stopRec = false;
                goTrain = false;
                AudioRecorder recorder = new AudioRecorder("vp-trainnig-with_vpr.pcm");
                recorder.start();
                while (!stopRec) {
                    recorder.read();
                    if (recorder.cur_offset == recorder.all_offset) {
                        float[] floatData = new float[recorder.all_offset / recorder.getBitWtdth()];
                        Utils.mfc(recorder.audioRecordData, floatData, recorder.all_offset, recorder.getBitWtdth());
                        train_buffer.add(floatData);
                        train_buffer_frames += floatData.length;
                        Log.d(TAG, train_buffer.size() + " train_buffer collecting ..... " + floatData.length);
                    }
                }
                recorder.stop();

                int cur_sz = 0;
                float[] train_buff = new float[train_buffer_frames];
                for (float[] buf: train_buffer){
                    System.arraycopy(buf, 0, train_buff, cur_sz, buf.length);
                    cur_sz += buf.length;
                }
                train_buffer.clear();
                Log.d(TAG, "train_buffer merged into one buffer: " + train_buff.length);

                try{
                    while (!goTrain) {  Utils.safe_sleep(33 );   }
                    int ret = vprint_train(train_buff, train_buffer_frames, cfgSR, speaker_main);
                    Log.d(TAG, "train_buffer vprint_trained at for " + speaker_main + " ret " + ret);
                }catch (Exception e){
                    e.printStackTrace();
                    Log.e(TAG, e.toString());
                }
            }
        }).start();
    }
    public static void stop_record() {  stopRec = true;     }
    public static void start_train() { goTrain = true;  }

    public static BlockingDeque<float[]> Q = new LinkedBlockingDeque<>(128);
    public static void eval(float[] data_in, int length, int sr, String name)
    {
        int ret = vprint_eval(data_in, data_in.length, sr, name);
        if (ret == 0){
            DashboardFragment.updateView("mtTextview", "|\n|-> " + name + " saying ......");
        }
    }
    public static void test(float[] data_in, int length, int sr)
    {
        try{
            Q.putLast(data_in.clone());
        }catch (Exception e){
            Log.e(TAG, "put elem failed, " + length);
        }
    }
    @Override
    public void run() {
        isRunning = true;
        while (!interrupted() && isRunning){
            if (Q.isEmpty()){
                Utils.safe_sleep(33);
                continue;
            }
            float[] data_in = Q.removeFirst();
            String ret = vprint_test(data_in, data_in.length, cfgSR);
            if (ret.length() != 0){
                DashboardFragment.updateView("mtTextview", "|-> " + ret + " saying ......");
            }
        }
        super.run();
    }
    public static native int vprint_init(String model);
    public static native int vprint_train(float[] data, int length, int sr, String set_name);
    public static native int vprint_eval(float[] data, int length, int sr, String matched);
    public static native String vprint_test(float[] data, int length, int sr);
}

package com.mi.kws_system;
import static android.system.Os.setenv;

import com.mi.kws_system.algoes.*;

import android.content.Context;
import android.content.res.AssetManager;

import android.graphics.Color;
import android.system.Os;
import android.util.Log;

import java.io.BufferedReader;
import java.io.BufferedWriter;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.io.OutputStreamWriter;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;

import com.github.mikephil.charting.charts.ScatterChart;
import com.github.mikephil.charting.components.YAxis;
import com.github.mikephil.charting.data.Entry;
import com.github.mikephil.charting.data.ScatterData;
import com.github.mikephil.charting.data.ScatterDataSet;

public class Utils {
    private static final String TAG = "XCX " + Utils.class.getName();
    static {
        Log.d(TAG, "loadLibrary kws_system");
        System.loadLibrary("kws_system");
    }
    private static Context CTX = null;
    public static  String adbPath = "";
    public static  String cachePath = "";
    public static  String extCachePath = "";

    public static void prepareEnv(Context Ctx){
        CTX = Ctx;
        Utils.cachePath = CTX.getCacheDir().getAbsolutePath() + "/";
        Utils.extCachePath = CTX.getExternalCacheDir().getAbsolutePath() + "/";
        adbPath = cachePath + "/adb";

        if ( !new File(extCachePath + "VAD").exists()) {
            for (String str : new String[]{"VAD", "KWS", "ASR", "VPNR", "DENOISE", "adspLibs", "etc", "deepfilternet3"})
                new File(extCachePath + str).mkdir();

            for (String str : new String[]{
                    "adb",
                    "effect_det_onnx.onnx",
                    "cases.json", "Crush.mp3", "胆怯.m4a", "跨过山海去表白.mp3", "a-little-story.mp3", "xiaoai_ZAI.wav", "cai-qin-du-kou-30s.wav", "scaner2.wav", "scaner.wav",
                    "KWS/encoder-epoch-12-avg-2-chunk-16-left-64.int8.onnx",
                    "KWS/decoder-epoch-12-avg-2-chunk-16-left-64.onnx",
                    "KWS/joiner-epoch-12-avg-2-chunk-16-left-64.int8.onnx",
                    "KWS/keywords_raw.txt", "KWS/keywords.txt", "KWS/test_keywords.txt", "KWS/tokens.txt",
                    "VPNR/3dspeaker_speech_campplus_sv_zh-cn_16k-common.onnx",

                    "DENOISE/gtcrn_simple.onnx",
                    "inception_v3_qnn_npu_v219.minn",
                    "inception_v3_snpe_npu_v233.minn",

                    "DENOISE/YOLOv8-MNN-CPU-best.minn", "DENOISE/YOLOv8-MNN-GPU-best.minn",
                    "DENOISE/YOLOv8-SNPE-NPU-best.minn", "DENOISE/YOLOv8-best.minn",
                    "DENOISE/YOLOv8-MACE-GPU-best.minn", "DENOISE/YOLOv8-SNPE-NPU-FP16-best.minn", "inception_v3_snpe_npu_v219.minn",
                    "DENOISE/model924k.minn",

                    "VAD/ten-vad.int8.onnx", "VAD/ten-vad.onnx",
                    "ASR/asr-wenet-model.int8.onnx", "ASR/tokens.txt",
                    "yolov5s-coco.tflite", "kws_xatx.tflite",
                    "etc/H0e000a.wav", "etc/H0e005a.wav", "etc/H0e010a.wav", "etc/H0e015a.wav", "etc/H0e020a.wav", "etc/H0e025a.wav", "etc/H0e030a.wav", "etc/H0e035a.wav", "etc/H0e040a.wav", "etc/H0e045a.wav", "etc/H0e050a.wav", "etc/H0e055a.wav", "etc/H0e060a.wav", "etc/H0e065a.wav", "etc/H0e070a.wav", "etc/H0e075a.wav", "etc/H0e080a.wav", "etc/H0e085a.wav", "etc/H0e090a.wav", "etc/H0e095a.wav", "etc/H0e100a.wav", "etc/H0e105a.wav", "etc/H0e110a.wav", "etc/H0e115a.wav", "etc/H0e120a.wav", "etc/H0e125a.wav", "etc/H0e130a.wav", "etc/H0e135a.wav", "etc/H0e140a.wav", "etc/H0e145a.wav", "etc/H0e150a.wav", "etc/H0e155a.wav", "etc/H0e160a.wav", "etc/H0e165a.wav", "etc/H0e170a.wav", "etc/H0e175a.wav", "etc/H0e180a.wav",
                    "POP2.wav", "POP4.wav", "ZERO1.wav", "ZERO2.wav", "ZERO21.wav", "ZERO4.wav",

                    "adspLibs/libQnnSystem.so",

                    "adspLibs/libQnnHtpV73.so",
                    "adspLibs/libQnnHtpV73Skel.so",
                    "adspLibs/libSnpeHtpV73Skel.so",
                    "adspLibs/libmage_hexagon_skel.so",

                    "deepfilternet3/config.ini",
                    "deepfilternet3/enc.onnx",
                    "deepfilternet3/df_dec.onnx",
                    "deepfilternet3/erb_dec.onnx",

            })  Utils.copyPaset(str);
        }
    }
    public static void setupEnv(Context Ctx)
    {
        if(0 != kws_system.kws_init(extCachePath+"KWS/encoder-epoch-12-avg-2-chunk-16-left-64.int8.onnx",
                extCachePath+"KWS/decoder-epoch-12-avg-2-chunk-16-left-64.onnx",
                extCachePath+"KWS/joiner-epoch-12-avg-2-chunk-16-left-64.int8.onnx",
                extCachePath+"KWS/tokens.txt", extCachePath+"KWS/keywords.txt", "f ǎ g uó @法国"
        ))      kws_system.kws_inited = true;

        if(0 != face_det_system.fd_init(extCachePath+"/yolov5s-coco.tflite")) face_det_system.fd_inited = true;
        if(0 != face_det_system.kws_init(extCachePath+"/kws_xatx.tflite")) face_det_system.fd_inited = true;

        if(0 != vpnr_system.vprint_init(extCachePath+"VPNR/3dspeaker_speech_campplus_sv_zh-cn_16k-common.onnx")) vpnr_system.vpr_inited = true;

        if(0 != vad_system.vad_init(extCachePath+"VAD/ten-vad.onnx")) vad_system.vad_inited = true;

        if(0 != stt_system.stt_init(extCachePath+"ASR/asr-wenet-model.int8.onnx",
                extCachePath+"ASR/tokens.txt")) stt_system.stt_inited = true;

        if(0 != audio_effects.chains_init(new String[]{"沉浸声", "低音点增强", "空间音频", "CUSTOM"})) audio_effects.effect_inited = true;

//        if (0 != audio_effects.initEffectDet(extCachePath+"effect_det_onnx.onnx")) Log.d(TAG, "initEffectDet ret -1");

        if(0 != tts_system.tts_system_init(extCachePath+"kokoro-multi-lang-v1_0")) tts_system.tts_inited = true;
        tts_system.enqueue("你好!");
        String[] hrif_audios = new String[]{
                "etc/H0e000a.wav", "etc/H0e005a.wav", "etc/H0e010a.wav", "etc/H0e015a.wav",
                "etc/H0e020a.wav", "etc/H0e025a.wav", "etc/H0e030a.wav", "etc/H0e035a.wav",
                "etc/H0e040a.wav", "etc/H0e045a.wav", "etc/H0e050a.wav", "etc/H0e055a.wav",
                "etc/H0e060a.wav", "etc/H0e065a.wav", "etc/H0e070a.wav", "etc/H0e075a.wav",
                "etc/H0e080a.wav", "etc/H0e085a.wav", "etc/H0e090a.wav", "etc/H0e095a.wav",
                "etc/H0e100a.wav", "etc/H0e105a.wav", "etc/H0e110a.wav", "etc/H0e115a.wav",
                "etc/H0e120a.wav", "etc/H0e125a.wav", "etc/H0e130a.wav", "etc/H0e135a.wav",
                "etc/H0e140a.wav", "etc/H0e145a.wav", "etc/H0e150a.wav", "etc/H0e155a.wav",
                "etc/H0e160a.wav", "etc/H0e165a.wav", "etc/H0e170a.wav", "etc/H0e175a.wav"}; //  "etc/H0e180a.wav"
        for (int i=0; i<hrif_audios.length; i++)
        {
            if(0 != audio_effects.initHrirCalibs( extCachePath+hrif_audios[i], i, audio_effects.block_sz)) audio_effects.effect_inited = true;
        }

        tts_system.enqueue("你好!我是一直小乌龟，咿呀咿呀呦！");

        if(0 != denoise_system.sd_gtcrn_init(extCachePath+"DENOISE/gtcrn_simple.onnx")) denoise_system.sd_inited = true;

        if(0 != denoise_system.seaaudio_mage_init(extCachePath, "DENOISE/YOLOv8-MNN-CPU-best.minn", 48000, 2, 2, 16))   denoise_system.mira_inited = true;
        if(0 != denoise_system.seaaudio_mage_init(extCachePath, "DENOISE/YOLOv8-MNN-GPU-best.minn", 48000, 2, 2, 16))   denoise_system.mira_inited = true;
        if(0 != denoise_system.seaaudio_mage_init(extCachePath, "DENOISE/YOLOv8-MACE-GPU-best.minn", 48000, 2, 2, 16))   denoise_system.mira_inited = true;
        if(0 != denoise_system.seaaudio_mage_init(extCachePath,"inception_v3_qnn_npu_v219.minn", 48000, 2, 2, 16))   denoise_system.mira_inited = true;
        if(0 != denoise_system.seaaudio_mage_init(extCachePath,"inception_v3_snpe_npu_v219.minn", 48000, 2, 2, 16))   denoise_system.mira_inited = true;

        if(0 != denoise_system.seaaudio_mage_init(extCachePath,"DENOISE/model924k.minn", 48000, 2, 2, 16))   denoise_system.mira_inited = true;

        // Only Qnn NPU is Error
        if(0 != denoise_system.seaaudio_mage_init(extCachePath,"DENOISE/YOLOv8-SNPE-NPU-FP16-best.minn", 48000, 2, 2, 16))   denoise_system.mira_inited = true;
    }

    /************************************************
     * 算法 工具
     ************************************************/
    public static native void globalInit();

    /************************************************
     * 调音 工具
     ************************************************/

    public static native byte[] getAudioWaveHdr(String file, int[] infos);

    public static native boolean mfc(byte[] source, float[] dest, int sz, int bw);

    public static native int stft(float[] signal, int sz, float[] fft, int window, int hop);






    /************************************************
     * 文件系统 工具
     ************************************************/
    public static String copyPaset(String filename) {
        Context context = CTX;
        Log.d(TAG, "copyPaset %s " + filename);
        // 创建目标文件
        String[] path_name = filename.split("/", 1);
        if (path_name.length > 1)
            new File(extCachePath + path_name[0]).mkdir();
        File destFile = new File(extCachePath, filename);
        // 打开源文件
        AssetManager assetManager = context.getAssets();
        try {
            InputStream inputStream = assetManager.open(filename);
            // 打开目标文件
            OutputStream outputStream = new FileOutputStream(destFile);
            // 复制文件
            byte[] buffer = new byte[1024];
            int length;
            while ((length = inputStream.read(buffer)) > 0) {
                outputStream.write(buffer, 0, length);
            }
            inputStream.close();
            outputStream.close();
        } catch (IOException e) {
            Log.e(TAG, "IOException for " + filename + " " + e);
            return "";
        }
        String fileName = extCachePath + "/" + filename;
        executeShellCmd( "chmod 777 " + fileName );
        Log.d(TAG, "[copyPaset] copyed \t [" + filename + "] >>> [" + extCachePath + "]");
        return fileName;
    }

    public static String exeAdbCmd(String cmd) {
        String adbcmd = adbPath + " " + cmd;
        return executeShellCmd(adbcmd);
    }

    public static String executeShellCmd(String cmd) {
//        Log.d(TAG, "start " + cmd);
        String result = "";
        Log.d(TAG, "executeShellCmd " + cmd);
        BufferedReader bufferedReader = null;
        BufferedWriter bufferedWriter = null;
        try {
            Process p = Runtime.getRuntime().exec(isSuperUserAvailable() ? "su" : "sh");
            bufferedReader = new BufferedReader(new InputStreamReader(
                    p.getInputStream(), StandardCharsets.UTF_8));
            bufferedWriter = new BufferedWriter(new OutputStreamWriter
                    (p.getOutputStream(), StandardCharsets.UTF_8));

            bufferedWriter.write(cmd + "\n");
            bufferedWriter.flush();
            bufferedWriter.write("exit\n");
            bufferedWriter.flush();

            String str;
            StringBuilder sb = new StringBuilder();
            while ((str = bufferedReader.readLine()) != null) {
                if (str.isEmpty()) {
                    continue;
                }
                str = str.replaceAll("\n", "").replaceAll("\r", "");
                sb.append(str).append("\n");
            }
            result = sb.toString();
            p.waitFor();
            p.destroy();
        } catch (Exception e) {
            Log.d(TAG, "executeShellCmd failed");
            e.printStackTrace();
        } finally {
            try {
                if (bufferedReader != null) {
                    bufferedReader.close();
                }
                if (bufferedWriter != null) {
                    bufferedWriter.close();
                }
            } catch (IOException e) {
                e.printStackTrace();
            }
        }
        Log.d(TAG, "executeShellCmd finish");
        return result;
    }

    public static boolean isSuperUserAvailable() {
        BufferedWriter bufferedWriter = null;
        try {
            Process process = Runtime.getRuntime().exec("su");
            bufferedWriter = new BufferedWriter(new OutputStreamWriter(
                    process.getOutputStream(), StandardCharsets.UTF_8));
            bufferedWriter.write("exit\n");
            bufferedWriter.flush();
            process.waitFor();
            process.destroy();
            return true;
        } catch (Exception e) {
            e.printStackTrace();
            return false;
        }
    }

    /************************************************
     * UI 系统 工具
     ************************************************/

    public static void safe_sleep(int i) {
        try {
            Thread.sleep(i);
        }catch (Exception e){
        }
    }

    public static int DrawPoints(ScatterChart which, float[] float_star, int sz) {
        if (float_star == null) return 0;
        ArrayList<Entry> entries = new ArrayList<>();
        int strip = 1;
        if (sz > 4096) strip = sz / 4096;
        for (int i = 0; i < sz; i+=strip)
            entries.add(new Entry(i, float_star[i]));

        ScatterDataSet dataSet = new ScatterDataSet(entries, " Data");
        dataSet.setScatterShape(ScatterChart.ScatterShape.CIRCLE);
        dataSet.setScatterShapeSize(1f); // 设置点的大小，单位为dp
        dataSet.setScatterShapeHoleRadius(1f); // 设置点中心的半径
        dataSet.setColors(Color.RED); // 设置点的颜色
        dataSet.setScatterShapeHoleColor(Color.RED); // 设置点的颜色
        ScatterData scatterData = new ScatterData(dataSet);

        YAxis righttAxis = which.getAxisRight();
        righttAxis.setAxisMaximum(1.0f);
        righttAxis.setAxisMinimum(-1.0f);
        YAxis lefttAxis = which.getAxisLeft();
        lefttAxis.setAxisMaximum(1.0f);
        lefttAxis.setAxisMinimum(-1.0f);

        which.setData(scatterData);
        which.invalidate();

        return sz;
    }

}

package com.mi.kws_system.ui.dashboard;

import static android.content.Context.AUDIO_SERVICE;
import static com.mi.kws_system.Utils.safe_sleep;

import android.Manifest;
import android.annotation.SuppressLint;
import android.content.Context;
import android.content.pm.PackageManager;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioRecord;
import android.media.MediaRecorder;
import android.util.Log;

import androidx.core.app.ActivityCompat;

import com.mi.kws_system.MainActivity;
import com.mi.kws_system.Utils;
import com.mi.kws_system.ui.notifications.NotificationsFragment;

import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;

public class AudioRecorder {
    private final String TAG = "XCX AudioRecorder";
    @SuppressLint("StaticFieldLeak")
    public static Context context = null;
    public boolean is_runing = false;
    private String session = "";
    private MediaRecorder mr = null;
    private AudioRecord ar = null;
    public static AudioManager mAudioManager;
    public int sr = 48000, ch = AudioFormat.CHANNEL_IN_MONO, enc = AudioFormat.ENCODING_PCM_16BIT;
    private int mic_type = MediaRecorder.AudioSource.MIC;
    public byte[] audioRecordData = null;
    public int cur_offset, all_offset, mini_offset, ratio=16;
    private FileOutputStream fis = null;
    public AudioRecorder(String name) {
        mAudioManager = (AudioManager) NotificationsFragment.activity.getSystemService(AUDIO_SERVICE);
        is_runing = false;
        session = name;
        set();
    }

    public void stop() {
        is_runing = false;
        if (ar != null) {
            ar.stop();
            ar.release();
            ar = null;
        } else if(mr!= null) {
            mr.stop();
            mr.release();
            mr = null;
        }
        try{
            fis.close();
        }catch (Exception e){
            Log.e(TAG, session + " stop " + e);
            e.printStackTrace();
        }
    }

    public void read() {
        if (ar != null) {
            try {
                if (cur_offset + mini_offset > all_offset) cur_offset = 0;
                ar.read(audioRecordData, cur_offset, mini_offset);
                cur_offset += mini_offset;
            } catch (Exception e) {
                Log.e(TAG, session + "read failed " + e);
                throw new RuntimeException(e);
            } finally {
                try {
                    fis.write(audioRecordData, cur_offset - mini_offset, mini_offset);
                } catch (IOException | NullPointerException e) {
                    e.printStackTrace();
                    Log.e(TAG, "audioRecordData failed");
                }
            }
        } else {
            mr.start();
            Utils.safe_sleep(1000);
        }
    }

    public void start() {
        if (ar == null) {
            set();
        }
        if (ar != null) {
            ar.startRecording();
        } else if (mr != null) {
            mr.start();
        } else return;
        try{
            if ( fis == null ) fis = new FileOutputStream(Utils.extCachePath + session);
            Log.d(TAG, "PCM dump at " + Utils.extCachePath + session);
        }catch (FileNotFoundException e){
            Log.e(TAG, session + " start " + e);
            return;
        }
        is_runing = true;
    }

    public void set() {
        sr = 16000;
        ch = AudioFormat.CHANNEL_IN_MONO;
        enc = AudioFormat.ENCODING_PCM_16BIT;
        mAudioManager.setMode( AudioManager.MODE_NORMAL );

        if (session.contains("MIC-2"))
            ch = AudioFormat.CHANNEL_IN_STEREO;
        else if (session.contains("MIC-4"))
            ch = AudioFormat.CHANNEL_IN_STEREO;// | AudioFormat.CHANNEL_IN_BACK | AudioFormat.CHANNEL_IN_FRONT;

        if (session.contains("with_clear")){
            ratio = 64;
            ch = AudioFormat.CHANNEL_IN_MONO;
        }
        if (session.contains("with_vpr")){
            ratio = session.contains("train") ?  4 : 16;
            ch = AudioFormat.CHANNEL_IN_STEREO;
        }
        if (session.contains("with_vad")){
            ratio = 16;
            ch = AudioFormat.CHANNEL_IN_MONO;
            mic_type=MediaRecorder.AudioSource.VOICE_RECOGNITION;
            mAudioManager.setParameters("mic_mode=speech_recognition");
        }
        if (session.contains("with_kws")){
            ratio = 32;
            ch = AudioFormat.CHANNEL_IN_MONO;
            mic_type=MediaRecorder.AudioSource.VOICE_RECOGNITION;
            mAudioManager.setParameters("mic_mode=speech_recognition");
        }
        if (session.contains("with_stt")){
            ratio = 64;
            ch = AudioFormat.CHANNEL_IN_MONO;
            mic_type=MediaRecorder.AudioSource.VOICE_RECOGNITION;
            mAudioManager.setParameters("mic_mode=speech_recognition");
        }
        if (session.contains("with_fft")){
            ratio = 64;
            ch = AudioFormat.   CHANNEL_IN_STEREO;
        }
        if (session.contains("with_aaa")){
            ratio = 32;
            ch = AudioFormat.CHANNEL_IN_STEREO;
        }
        if (session.contains("with_voip")){
            ratio = 8;
            mic_type = MediaRecorder.AudioSource.VOICE_CALL;  // [Incall_Record]
            mAudioManager.setMode( AudioManager.MODE_IN_COMMUNICATION );
            mAudioManager.setParameters("remote_record_mode=single_on");
        }
        if (session.contains("with_raw")){
            ratio = 6;
            sr = 48000;
            ch = AudioFormat.CHANNEL_IN_MONO;
            enc = AudioFormat.ENCODING_PCM_16BIT;
            mic_type = MediaRecorder.AudioSource.UNPROCESSED;  // [RAW_Record]
        }

        if (session.contains(".pcm"))
            setAudioRecord(session);
        else
            setMediaRecorder(session);
    }

    public void setMediaRecorder(String session) {
        Log.d(TAG, "initMediaPlayer: enter " + session);
        mr = new MediaRecorder();
    }

    public int getBitWtdth(){
        switch (enc){
            case AudioFormat.ENCODING_PCM_8BIT:
                return 1;
            case AudioFormat.ENCODING_PCM_16BIT:
                return 2;
            case AudioFormat.ENCODING_PCM_32BIT:
            case AudioFormat.ENCODING_PCM_FLOAT:
                return 4;
            case AudioFormat.ENCODING_PCM_24BIT_PACKED:
                return 3;
        }
        return -1;
    }

    private void setAudioRecord(String name) {
        Log.d(TAG, "setAudioRecord: " + name);

        mini_offset = AudioRecord.getMinBufferSize(sr, ch, enc);

        all_offset = mini_offset * ratio;
        audioRecordData = new byte[ all_offset ];

        if (ActivityCompat.checkSelfPermission(context, Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            Log.e(TAG, "setAudioRecord: builder " + name + " checkSelfPermission failed");
            return;
        }
        if (session.contains("with_voip")){
            sr = 16000; enc = AudioFormat.ENCODING_PCM_16BIT;
            try{
                ch = 12;
                ar = new AudioRecord.Builder()
                        .setAudioSource(MediaRecorder.AudioSource.VOICE_COMMUNICATION)
                        .setAudioFormat(new AudioFormat.Builder()
                                .setSampleRate(16000)
                                .setChannelMask( ch )
                                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                                .build())
                        .build();
            }catch (Exception ee){
                ch = 16;
                ar = new AudioRecord.Builder()
                        .setAudioSource(MediaRecorder.AudioSource.VOICE_COMMUNICATION)
                        .setAudioFormat(new AudioFormat.Builder()
                                .setSampleRate(16000)
                                .setChannelMask( ch )
                                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                                .build())
                        .build();
            }
        }else{
            ar = new AudioRecord.Builder()
                    .setAudioSource(mic_type)
                    .setAudioFormat(new AudioFormat.Builder()
                            .setSampleRate( sr )
                            .setChannelMask( ch )
                            .setEncoding( enc )
                            .build())
                    .build();
        }
        Log.d(TAG, "audioRecordData sz=" + all_offset + " minBufferSize: " + mini_offset + " sr: " + sr + " ch: " + ch + " fmt: " + enc);
        Log.d(TAG, "setAudioRecord, " + ar.toString());
    }
}

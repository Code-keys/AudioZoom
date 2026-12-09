package com.mi.kws_system.ui.home;

import android.annotation.SuppressLint;
import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.media.MediaPlayer;
import android.util.Log;
import android.util.Pair;

import androidx.lifecycle.viewmodel.ViewModelInitializer;

import com.mi.kws_system.Utils;
import com.mi.kws_system.algoes.audio_effects;

import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Objects;

public class AudioTracker {
    private static final String TAG = "XCX AudioTracker";
    @SuppressLint("StaticFieldLeak")
    public static Context context = null;
    private String cachePath = null;

    public boolean is_runing = true;
    private String session = "";

    public MediaPlayer mp = null;
    public AudioTrack at = null;

    private int MinBufSize = 0;
    int all_offset = 44100, cur_offset = 0;

    byte[] audioTrackData = null;
    public int sr = 48000, ch = AudioFormat.CHANNEL_OUT_MONO, fmt = AudioFormat.ENCODING_PCM_16BIT;

    private byte[] effect_buffer = null;
    private int[] fmts =  new int[4];

    public AudioTracker(String name) {
        is_runing = false;
        session = name;
        cur_offset = 0;
        all_offset = 0;
        cachePath = context.getExternalCacheDir().getAbsolutePath();

        set();
    }

    public AudioTracker(String name, int sr1, int ch1, int btw) {
        sr = sr1; ch = ch1; fmt = btw;
        is_runing = false;
        session = name;
        cur_offset = 0;
        all_offset = 0;
        cachePath = context.getExternalCacheDir().getAbsolutePath();
        set();
    }

    public void release() {
        is_runing = false;
        if (at != null) {
            at.release();
            at = null;
        } else {
            mp.release();
            mp = null;
        }
        cur_offset = 0;
    }

    public void stop() {
        is_runing = false;
        if (at != null) {
            at.stop();
        } else mp.stop();
        cur_offset = 0;
    }

    public void flush() {
        is_runing = false;
        if (at != null) {
            at.flush();
        } else mp.stop();
        cur_offset = 0;
    }

    private FileOutputStream dump_fos = null;
    public void write() {
        if (at != null) {
            try {
                if (cur_offset + 2 * MinBufSize > all_offset) cur_offset = 0;
                if ( audio_effects.effect_inited && !Objects.equals(audio_effects.effect_uuid, "CUSTOM"))
                    if (audio_effects.effect_uuid != null)
                    {
                        byte[] effect_buffer = audio_effects.circleBuffs.get(session).getByteBufFromPool();
                        System.arraycopy(audioTrackData, cur_offset, effect_buffer, 0, MinBufSize);
                        audio_effects.effect_buffer_in.putLast( new Pair<>(session, effect_buffer) );

                        Pair<String, byte[]> pa = audio_effects.effect_buffer_out.pollFirst();
                        if (pa != null)
                        {
                            byte[] processedData = pa.second;
                            if (dump_fos == null)
                            {
                                 dump_fos = new FileOutputStream(Utils.extCachePath + this.getClass().getName() + "_dump.pcm");
                            }else{
                                dump_fos.write(processedData, 0, processedData.length);
                            }

                            at.write(processedData, 0, MinBufSize);
                            // 写完立刻归还数组到缓冲池，复用！关键！
                            audio_effects.circleBuffs.get(session).releaseByteBufToPool(processedData);
                        } else {
                            // 极端情况：算法还没处理完，写静音数据填充，彻底杜绝断流POP杂音
                            byte[] silenceBuf = audio_effects.circleBuffs.get(session).getByteBufFromPool();
                            at.write(silenceBuf, 0, MinBufSize);
                            audio_effects.circleBuffs.get(session).releaseByteBufToPool(silenceBuf);
                        }
                    }
                else
                {
                    at.write(audioTrackData, cur_offset, MinBufSize);
                }
                cur_offset += MinBufSize;
            } catch (Exception e) {
                Log.e(TAG, "write failed " + e);
                throw new RuntimeException(e);
            }
        } else {
            if (!mp.isPlaying()) mp.start();
            Utils.safe_sleep(1000);
            cur_offset = mp.getCurrentPosition();
        }
    }

    public void pause() {
        is_runing = false;
        if (at != null) {
            at.pause();
        } else mp.pause();
    }

    public void start() {
        if (at != null) {
            at.play();
        } else {
            mp.start();
        }
        is_runing = true;
    }

    public void set() {
        if (Objects.equals(session, "")) return;
        if (session.contains("stream")){
            at = buildAudioTrack(session, sr, ch, fmt);
        } else if (session.contains(".wav"))
            setAudioTrackByFile(session);
        else
            setMediaPlayer(session);
    }

    public void setMediaPlayer(String session) {
        Log.d(TAG, "initMediaPlayer: enter " + session);
        mp = new MediaPlayer();
        try {
            FileInputStream fis =  new FileInputStream( cachePath + "/" + session );
            mp.setDataSource( fis.getFD() );
            mp.setAudioAttributes(new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_MEDIA)
                    .build()); // 0x104r
            Log.d(TAG, "initMediaPlayer: config OK " + session + cachePath);
        } catch (FileNotFoundException e) {
            Log.d(TAG, "initMediaPlayer: FileNotFoundException ing " + e.getMessage());
        } catch (IOException e) {
            Log.d(TAG, "initMediaPlayer: IOException ing " + e.getMessage());
        }
        try {
            mp.prepare();
            all_offset = mp.getDuration();
            mp.setLooping(true);
            Log.d(TAG, "initMediaPlayer: prepare OK " + session);
        } catch (IOException e) {
            Log.e(TAG, "initMediaPlayer: prepare IOException " + session);
            e.printStackTrace();
            mp = null;
        } catch (IllegalStateException e){
            Log.e(TAG, "initMediaPlayer: prepare IllegalStateException " + session);
            e.printStackTrace();
            mp = null;
        }
        if (Objects.equals(audio_effects.effect_uuid, "CUSTOM")){
            if(mp != null) audio_effects.aosp.attach( mp.getAudioSessionId(), 0);
        }
    }

    private void setAudioTrackByFile(String session) {
        Log.d(TAG, "setAudioTrack: " + session);

        audioTrackData = Utils.getAudioWaveHdr(cachePath + "/" + session, fmts);

        cur_offset = 0;
        all_offset = audioTrackData.length;

        Log.d(TAG, "getAudioWaveHdr: " + fmts[3] + " sr: " + fmts[0] + " ch: " + fmts[1] + " fmt: " + fmts[2] + " " + audioTrackData.length);
        sr = fmts[0];
        ch = fmts[1] == 2 ? AudioFormat.CHANNEL_OUT_STEREO : AudioFormat.CHANNEL_OUT_MONO;
        fmt = fmts[2] == 2 ? AudioFormat.ENCODING_PCM_16BIT :
                (fmts[2] == 3 ? AudioFormat.ENCODING_PCM_24BIT_PACKED : AudioFormat.ENCODING_PCM_32BIT);

        MinBufSize = AudioTrack.getMinBufferSize(sr, ch, fmt);
        if (audio_effects.effect_inited){
            MinBufSize = audio_effects.block_sz * 8 ; //  * AudioTrack.getMinBufferSize(sr, ch, fmt);
            audio_effects.circleBuffs.put(session, new audio_effects.LinkedBufferPool(MinBufSize, fmts));
        }

        at = buildAudioTrack(session, sr, ch, fmt);

        Log.d(TAG, "minBufferSize: " + MinBufSize + " sr: " + sr + " ch: " + ch + " fmt: " + fmt);
    }

    public static AudioTrack buildAudioTrack(String session, int sr, int ch, int fmt)
    {
        AudioTrack.Builder builder = new AudioTrack.Builder();

        AudioAttributes.Builder aattrs = new AudioAttributes.Builder();
        if (session.contains("low_lantency")) {
                aattrs.setUsage(AudioAttributes.USAGE_MEDIA);
                aattrs.setLegacyStreamType(AudioManager.STREAM_RING);
                aattrs.setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION);
                builder.setTransferMode(AudioTrack.MODE_STREAM); // Fixed NOT shared Memory
                builder.setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY);
        } else // if (session.contains("spatializer") || session.contains("deepbuffer"))
        {
            aattrs.setUsage(AudioAttributes.USAGE_MEDIA);
            aattrs.setLegacyStreamType(AudioManager.STREAM_MUSIC);
            aattrs.setContentType(AudioAttributes.CONTENT_TYPE_MUSIC);
            builder.setTransferMode(AudioTrack.MODE_STREAM); // Fixed NOT shared Memory
        }
        builder.setAudioFormat(new AudioFormat.Builder()
                        .setSampleRate(sr)
                        .setChannelMask(ch)
                        .setEncoding(fmt)
                        .build())
                .setAudioAttributes(aattrs.build())
//                .setSessionId(1997)
        ;
        AudioTrack at = builder.build();
        Log.d(TAG,  "setAudioTrack: builder " + session + " done, " + at);

        if (Objects.equals(audio_effects.effect_uuid, "CUSTOM")){
            audio_effects.aosp.attach( at.getAudioSessionId(), 0);
        }

        return at;
    }
}

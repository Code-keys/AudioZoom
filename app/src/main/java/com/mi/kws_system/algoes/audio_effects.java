package com.mi.kws_system.algoes;

import android.util.Log;
import android.util.Pair;

import com.mi.kws_system.Utils;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.Objects;
import java.util.concurrent.BlockingDeque;
import java.util.concurrent.LinkedBlockingDeque;

public class audio_effects extends Thread
{
    private static final String TAG = "Audio-Effect: ";
    public static audio_effects self = null;
    public static final int block_sz = 1280;

    public static String effect_uuid = null;
    public static ArrayList<String> effect_chains = null;

    public static boolean effect_inited = false;
    public static boolean isRunning = false;

    public static BlockingDeque< Pair<String, byte[]> > effect_buffer_in = new LinkedBlockingDeque<>(128);
    public static BlockingDeque< Pair<String, byte[]> > effect_buffer_out = new LinkedBlockingDeque<>(128);

    public static HashMap<String, LinkedBufferPool> circleBuffs = new LinkedHashMap<>();

    public static HiddenAudioEffect aosp;

    public static int chains_init(String[] uuids)
    {
        effect_chains = new ArrayList<>();
        for (String uuid: uuids)
        {
            effect_chains.add( uuid );
            initEffectByUUID( uuid );
        }
        self = new audio_effects();
        self.start();
        return 1;
    }

    public audio_effects()
    {
        self = this;
        isRunning = true;
        aosp = new HiddenAudioEffect();
        setName( "audioEffect" );
        Log.d(TAG, "audio_effects thread init start thread");
    }

    @Override
    public void run() {
        while (isRunning)
        {
            if (Objects.equals(effect_uuid, "CUSTOM")) Utils.safe_sleep( 1000 );
            try {
                Pair<String, byte[]> pa = effect_buffer_in.takeFirst();
                String session = pa.first;byte[] data = pa.second;

                applyEffectByUUID(effect_uuid,
                        data, 0, circleBuffs.get( session ).buf_infos,
                        data, data.length, circleBuffs.get( session ).buf_infos);

                effect_buffer_out.putLast( new Pair<>(session, data) );
            }catch (InterruptedException e){
                Log.e(TAG, "effect_buffer_in takeFirst failed " + effect_buffer_in);
            }
        }
        super.run();
    };

    public static class LinkedBufferPool {
        // ========== 新增：核心优化2 - 字节数组缓冲池 (彻底杜绝new byte[]引发的GC和内存抖动) ==========
        // 复用MinBufSize大小的byte数组，避免频繁创建销毁，这是解决GC导致杂音的核心
        private int minBufSize = 0;
        public  int[] buf_infos = new int[8];
        private final LinkedBlockingDeque<byte[]> byteBufPool = new LinkedBlockingDeque<>();

        // 缓冲池默认初始化10个复用数组，足够应对你的播放需求，按需扩容即可
        public LinkedBufferPool(int MinBufSize, int[] fmts) {
            if (!byteBufPool.isEmpty()) byteBufPool.clear();
            buf_infos = fmts;
            minBufSize = MinBufSize;
            for (int i = 0; i < 10; i++) {
                byteBufPool.offer(new byte[MinBufSize]);
            }
        }
        // 从缓冲池获取数组，无可用则新建，用完后归还
        public byte[] getByteBufFromPool() {
            byte[] buf = byteBufPool.poll();
            return buf == null ? new byte[minBufSize] : buf;
        }

        // 归还数组到缓冲池，复用
        public void releaseByteBufToPool(byte[] buf) {
            if (buf != null) {
                Arrays.fill(buf, (byte) 0);
                byteBufPool.offer(buf);
            }
        }
    }

    public static native long initHrirCalibs(String path, int location, int block_sz);

    public static native void initEffectByUUID(String effectUuid);

    public static native void changeEffectPercent(String effectUuid, float v);

    public static native void applyEffectByUUID(String effectUuid,
                                                byte[] buff1, int sz1, int[] fmt1,
                                                byte[] buff2, int sz2, int[] fmt2);

    public static native int initEffectDet(String path);
}

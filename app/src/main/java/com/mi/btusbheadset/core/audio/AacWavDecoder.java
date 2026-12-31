package com.mi.btusbheadset.core.audio;

import android.media.MediaCodec;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;

/**
 * 把 ADTS 封装的 AAC 流用 {@link MediaCodec} 解成 PCM，写 WAV。
 *
 * <p>A2DP 的 AAC 载荷不是 ADTS/LATM，是「N 字节头 + 裸 raw_data_block」，
 * 所以由 A2dpStreamAnalyzer 先包好 ADTS 头再交给这里。
 */
public final class AacWavDecoder {

    private static final String TAG = "BtUsbHeadset";
    private static final int TIMEOUT_US = 10_000;

    public interface Progress {
        void onDecoded(long bytes, long samples);
    }

    private AacWavDecoder() {
    }

    /**
     * 解 {@code adts} 字节流到 {@code wavOut}，同时算出 PCM 电平（RMS / 峰值 dBFS）。
     *
     * @return 电平统计；解不出音频时 {@link PcmStats#frames()} 为 0
     */
    public static PcmStats decode(byte[] adts, File wavOut, Progress progress) throws IOException {
        File tmp = File.createTempFile("a2dp_adts", ".bin", wavOut.getParentFile());
        FileOutputStream fos = new FileOutputStream(tmp);
        try {
            fos.write(adts);
        } finally {
            fos.close();
        }

        MediaExtractor extractor = new MediaExtractor();
        MediaCodec codec = null;
        WavFile wav = null;
        int sampleRate = 48000;
        int channels = 2;
        PcmStats stats = new PcmStats();
        try {
            extractor.setDataSource(tmp.getAbsolutePath());
            int track = -1;
            MediaFormat format = null;
            for (int i = 0; i < extractor.getTrackCount(); i++) {
                MediaFormat f = extractor.getTrackFormat(i);
                String mime = f.getString(MediaFormat.KEY_MIME);
                if (mime != null && mime.startsWith("audio/")) {
                    track = i;
                    format = f;
                    break;
                }
            }
            if (track < 0 || format == null) {
                throw new IOException("ADTS 流里没有音频轨");
            }
            extractor.selectTrack(track);

            String mime = format.getString(MediaFormat.KEY_MIME);
            sampleRate = format.containsKey(MediaFormat.KEY_SAMPLE_RATE)
                    ? format.getInteger(MediaFormat.KEY_SAMPLE_RATE) : 48000;
            channels = format.containsKey(MediaFormat.KEY_CHANNEL_COUNT)
                    ? format.getInteger(MediaFormat.KEY_CHANNEL_COUNT) : 2;

            codec = MediaCodec.createDecoderByType(mime);
            codec.configure(format, null, null, 0);
            codec.start();

            wav = new WavFile(wavOut, sampleRate, channels, 16);
            run(extractor, codec, wav, stats, sampleRate, channels, progress);
        } finally {
            if (codec != null) {
                try {
                    codec.stop();
                } catch (Throwable ignored) {
                    // 已经在异常路径
                }
                try {
                    codec.release();
                } catch (Throwable ignored) {
                    // ignore
                }
            }
            try {
                extractor.release();
            } catch (Throwable ignored) {
                // ignore
            }
            if (wav != null) {
                wav.close();
            }
            tmp.delete();
        }
        return stats;
    }

    private static void run(MediaExtractor extractor, MediaCodec codec, WavFile wav,
            PcmStats stats, int sampleRate, int channels, Progress progress) throws IOException {
        MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
        boolean inputDone = false;
        boolean outputDone = false;
        while (!outputDone) {
            if (!inputDone) {
                int index = codec.dequeueInputBuffer(TIMEOUT_US);
                if (index >= 0) {
                    ByteBuffer buf = codec.getInputBuffer(index);
                    int size = buf == null ? -1 : extractor.readSampleData(buf, 0);
                    if (size < 0) {
                        codec.queueInputBuffer(index, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                        inputDone = true;
                    } else {
                        codec.queueInputBuffer(index, 0, size, extractor.getSampleTime(), 0);
                        extractor.advance();
                    }
                }
            }
            int outIndex = codec.dequeueOutputBuffer(info, TIMEOUT_US);
            if (outIndex == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                continue;
            }
            if (outIndex >= 0) {
                ByteBuffer out = codec.getOutputBuffer(outIndex);
                if (out != null && info.size > 0) {
                    out.position(info.offset);
                    out.limit(info.offset + info.size);
                    byte[] pcm = new byte[info.size];
                    out.get(pcm);
                    wav.write(pcm, 0, pcm.length);
                    stats.add(pcm, 0, pcm.length, sampleRate, channels);
                    if (progress != null) {
                        progress.onDecoded(wav.dataBytes(), wav.dataBytes() / (channels * 2));
                    }
                }
                codec.releaseOutputBuffer(outIndex, false);
                if ((info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) {
                    outputDone = true;
                }
            }
        }
        Log.d(TAG, "AAC 解码完成: " + wav.dataBytes() + " bytes");
    }
}

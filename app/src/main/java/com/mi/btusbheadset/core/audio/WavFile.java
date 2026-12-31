package com.mi.btusbheadset.core.audio;

import java.io.Closeable;
import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * Minimal RIFF/WAVE writer for 16-bit PCM.
 *
 * <p>The 44-byte header is written up front with zero sizes and patched when
 * the file is closed, so an interrupted recording still leaves a playable
 * (if short) file behind.
 */
public final class WavFile implements Closeable {

    public static final int HEADER_SIZE = 44;

    private final RandomAccessFile mFile;
    private final int mSampleRate;
    private final int mChannels;
    private final int mBitsPerSample;
    private long mDataBytes;

    public WavFile(File file, int sampleRate, int channels, int bitsPerSample)
            throws IOException {
        if (sampleRate <= 0 || channels <= 0 || bitsPerSample <= 0
                || bitsPerSample % 8 != 0) {
            throw new IllegalArgumentException("bad wav format: rate=" + sampleRate
                    + " channels=" + channels + " bits=" + bitsPerSample);
        }
        mSampleRate = sampleRate;
        mChannels = channels;
        mBitsPerSample = bitsPerSample;
        mFile = new RandomAccessFile(file, "rw");
        mFile.setLength(0);
        mFile.write(buildHeader(0));
    }

    /** Appends {@code length} bytes of PCM data. */
    public void write(byte[] data, int offset, int length) throws IOException {
        if (length <= 0) {
            return;
        }
        mFile.write(data, offset, length);
        mDataBytes += length;
    }

    public long dataBytes() {
        return mDataBytes;
    }

    public long durationMs() {
        return durationMs(mDataBytes, mSampleRate, mChannels, mBitsPerSample);
    }

    public static long durationMs(long dataBytes, int sampleRate, int channels,
            int bitsPerSample) {
        long bytesPerSecond = (long) sampleRate * channels * (bitsPerSample / 8);
        if (bytesPerSecond <= 0) {
            return 0;
        }
        return dataBytes * 1000L / bytesPerSecond;
    }

    @Override
    public void close() throws IOException {
        try {
            mFile.seek(0);
            mFile.write(buildHeader(mDataBytes));
        } finally {
            mFile.close();
        }
    }

    /** Builds the 44-byte canonical PCM header for {@code dataBytes} of payload. */
    public static byte[] buildHeader(long dataBytes, int sampleRate, int channels,
            int bitsPerSample) {
        int blockAlign = channels * (bitsPerSample / 8);
        long byteRate = (long) sampleRate * blockAlign;
        long riffSize = 36 + dataBytes;
        if (riffSize > 0xFFFFFFFFL) {
            riffSize = 0xFFFFFFFFL;
        }
        ByteBuffer buf = ByteBuffer.allocate(HEADER_SIZE).order(ByteOrder.LITTLE_ENDIAN);
        buf.put("RIFF".getBytes());
        buf.putInt((int) riffSize);
        buf.put("WAVE".getBytes());
        buf.put("fmt ".getBytes());
        buf.putInt(16);                 // fmt chunk size
        buf.putShort((short) 1);        // PCM
        buf.putShort((short) channels);
        buf.putInt(sampleRate);
        buf.putInt((int) byteRate);
        buf.putShort((short) blockAlign);
        buf.putShort((short) bitsPerSample);
        buf.put("data".getBytes());
        buf.putInt((int) Math.min(dataBytes, 0xFFFFFFFFL));
        return buf.array();
    }

    private byte[] buildHeader(long dataBytes) {
        return buildHeader(dataBytes, mSampleRate, mChannels, mBitsPerSample);
    }
}

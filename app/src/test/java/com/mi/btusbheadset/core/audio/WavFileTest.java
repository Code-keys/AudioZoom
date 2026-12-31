package com.mi.btusbheadset.core.audio;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

import java.io.File;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

public class WavFileTest {

    @Rule
    public TemporaryFolder tmp = new TemporaryFolder();

    @Test
    public void headerHasCanonicalFields() {
        byte[] header = WavFile.buildHeader(0, 48000, 2, 16);
        assertEquals(44, header.length);
        ByteBuffer buf = ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN);

        assertEquals("RIFF", ascii(header, 0, 4));
        assertEquals(36, buf.getInt(4));
        assertEquals("WAVE", ascii(header, 8, 4));
        assertEquals("fmt ", ascii(header, 12, 4));
        assertEquals(16, buf.getInt(16));
        assertEquals(1, buf.getShort(20));            // PCM
        assertEquals(2, buf.getShort(22));            // stereo
        assertEquals(48000, buf.getInt(24));          // sample rate
        assertEquals(48000 * 2 * 2, buf.getInt(28));  // byte rate
        assertEquals(4, buf.getShort(32));            // block align
        assertEquals(16, buf.getShort(34));           // bits per sample
        assertEquals("data", ascii(header, 36, 4));
        assertEquals(0, buf.getInt(40));
    }

    @Test
    public void headerSizesMatchDataBytes() {
        byte[] header = WavFile.buildHeader(1234, 48000, 2, 16);
        ByteBuffer buf = ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN);
        assertEquals(36 + 1234, buf.getInt(4));
        assertEquals(1234, buf.getInt(40));
    }

    @Test
    public void monoEightBitHeader() {
        byte[] header = WavFile.buildHeader(10, 8000, 1, 8);
        ByteBuffer buf = ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN);
        assertEquals(1, buf.getShort(22));
        assertEquals(8000, buf.getInt(24));
        assertEquals(8000, buf.getInt(28));
        assertEquals(1, buf.getShort(32));
        assertEquals(8, buf.getShort(34));
    }

    @Test
    public void writingPatchesHeaderOnClose() throws Exception {
        File file = tmp.newFile("out.wav");
        byte[] payload = new byte[1000];
        for (int i = 0; i < payload.length; i++) {
            payload[i] = (byte) i;
        }
        WavFile wav = new WavFile(file, 48000, 2, 16);
        wav.write(payload, 0, payload.length);
        assertEquals(payload.length, wav.dataBytes());
        wav.close();

        assertEquals(44 + payload.length, file.length());
        try (RandomAccessFile raf = new RandomAccessFile(file, "r")) {
            byte[] header = new byte[44];
            raf.readFully(header);
            ByteBuffer buf = ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN);
            assertEquals(36 + payload.length, buf.getInt(4));
            assertEquals(payload.length, buf.getInt(40));
            byte[] read = new byte[payload.length];
            raf.readFully(read);
            assertEquals(payload[0], read[0]);
            assertEquals(payload[999], read[999]);
        }
    }

    @Test
    public void zeroLengthWriteKeepsSizesZero() throws Exception {
        File file = tmp.newFile("empty.wav");
        WavFile wav = new WavFile(file, 48000, 2, 16);
        wav.write(new byte[10], 0, 0);
        assertEquals(0, wav.dataBytes());
        wav.close();
        assertEquals(44, file.length());
    }

    @Test
    public void durationMatchesByteRate() {
        // 48000Hz * 2ch * 2byte = 192000 B/s -> 192000 bytes == 1000ms
        assertEquals(1000, WavFile.durationMs(192000, 48000, 2, 16));
        assertEquals(0, WavFile.durationMs(0, 48000, 2, 16));
        assertEquals(0, WavFile.durationMs(1000, 0, 2, 16));
        assertTrue(WavFile.durationMs(19200, 48000, 2, 16) == 100);
    }

    @Test(expected = IllegalArgumentException.class)
    public void invalidFormatIsRejected() throws Exception {
        File file = tmp.newFile("bad.wav");
        new WavFile(file, 0, 2, 16);
    }

    private static String ascii(byte[] data, int offset, int length) {
        return new String(data, offset, length, StandardCharsets.US_ASCII);
    }
}

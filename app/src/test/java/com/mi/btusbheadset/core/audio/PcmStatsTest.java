package com.mi.btusbheadset.core.audio;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

import java.util.List;

/**
 * PCM 电平统计：RMS / 峰值 dBFS 与分段曲线。
 */
public class PcmStatsTest {

    /** 造一段恒定值的 16bit LE 立体声 PCM（左右同值）。 */
    private static byte[] pcm(int frames, int value) {
        byte[] out = new byte[frames * 2 * 2];
        byte lo = (byte) (value & 0xFF);
        byte hi = (byte) ((value >> 8) & 0xFF);
        for (int i = 0; i < out.length; i += 2) {
            out[i] = lo;
            out[i + 1] = hi;
        }
        return out;
    }

    @Test
    public void fullScaleSquareWaveIsZeroDbfs() {
        PcmStats s = new PcmStats();
        s.add(pcm(48000, 32767), 0, 48000 * 4, 48000, 2);
        // 恒定值的 RMS = |值|，满刻度 → 0 dBFS
        assertTrue("RMS 应接近 0 dBFS，实际 " + s.rmsDbfs(), Math.abs(s.rmsDbfs()) < 0.01);
        assertTrue("峰值应接近 0 dBFS，实际 " + s.peakDbfs(), Math.abs(s.peakDbfs()) < 0.01);
    }

    @Test
    public void halfScaleIsAboutMinusSixDb() {
        PcmStats s = new PcmStats();
        s.add(pcm(48000, 16384), 0, 48000 * 4, 48000, 2);
        // 20*log10(0.5) = -6.0206 dBFS
        assertTrue("RMS 应约 -6.02 dBFS，实际 " + s.rmsDbfs(),
                Math.abs(s.rmsDbfs() - (-6.0206)) < 0.01);
    }

    @Test
    public void silenceFallsToFloor() {
        PcmStats s = new PcmStats();
        s.add(pcm(1000, 0), 0, 1000 * 4, 48000, 2);
        assertEquals(PcmStats.SILENCE_DB, s.rmsDbfs(), 0.001);
        assertEquals(PcmStats.SILENCE_DB, s.peakDbfs(), 0.001);
    }

    @Test
    public void peakTracksLoudestSample() {
        PcmStats s = new PcmStats();
        byte[] buf = pcm(100, 1000);
        // 塞一个尖峰
        buf[20 * 4] = 0x00;
        buf[20 * 4 + 1] = 0x40;         // 0x4000 = 16384
        s.add(buf, 0, buf.length, 48000, 2);
        assertTrue("峰值应反映尖峰，实际 " + s.peakDbfs(),
                s.peakDbfs() > s.rmsDbfs() + 10);
    }

    @Test
    public void segmentsSplitByTime() {
        PcmStats s = new PcmStats(1000);      // 1 秒一段
        // 48000Hz → 1 秒 = 48000 帧
        s.add(pcm(48000, 32767), 0, 48000 * 4, 48000, 2);   // 第 1 秒满刻度
        s.add(pcm(48000, 0), 0, 48000 * 4, 48000, 2);       // 第 2 秒静音
        List<Double> seg = s.segmentRmsDbfs();
        assertEquals(2, seg.size());
        assertTrue("第一段应接近 0 dBFS，实际 " + seg.get(0), seg.get(0) > -1);
        assertEquals(PcmStats.SILENCE_DB, seg.get(1), 0.001);
    }

    @Test
    public void segmentRangeAndLoudest() {
        PcmStats s = new PcmStats(1000);
        s.add(pcm(48000, 0), 0, 48000 * 4, 48000, 2);        // 静音
        s.add(pcm(48000, 32767), 0, 48000 * 4, 48000, 2);    // 最响
        s.add(pcm(48000, 8192), 0, 48000 * 4, 48000, 2);     // 中等
        double[] range = s.segmentRange();
        assertEquals(PcmStats.SILENCE_DB, range[0], 0.001);   // min
        assertTrue("max 应接近 0 dBFS，实际 " + range[2], range[2] > -1);
        double[] loudest = s.loudestSegment();
        assertEquals(1.0, loudest[0], 0.001);                 // 第 2 段最响
    }

    @Test
    public void framesCountIsPerChannel() {
        PcmStats s = new PcmStats();
        byte[] buf = pcm(1000, 5000);                        // 1000 帧 stereo = 4000 字节
        s.add(buf, 0, buf.length, 48000, 2);
        assertEquals(1000, s.frames());
    }

    @Test
    public void summaryShowsRmsAndPeak() {
        PcmStats s = new PcmStats();
        s.add(pcm(4800, 16384), 0, 4800 * 4, 48000, 2);
        String text = s.summary();
        assertTrue(text.contains("RMS"));
        assertTrue(text.contains("dBFS"));
        assertTrue(text.contains("峰值"));
    }

    @Test
    public void trailingPartialFrameIsIgnored() {
        PcmStats s = new PcmStats();
        byte[] buf = pcm(10, 1000);
        s.add(buf, 0, buf.length - 1, 48000, 2);     // 少 1 字节，整帧才能处理
        assertEquals(9, s.frames());
    }
}

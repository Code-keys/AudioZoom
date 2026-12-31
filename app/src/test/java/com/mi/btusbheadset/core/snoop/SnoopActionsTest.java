package com.mi.btusbheadset.core.snoop;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import com.mi.btusbheadset.core.audio.PcmStats;

import org.junit.Test;

/**
 * {@code SnoopActions.AnalyzeResult#noiseInfo()} 的输出格式：
 * 无杂音输出 200，有杂音输出四类杂音（CutOFF/M1/M2/P1）的 info。
 */
public class SnoopActionsTest {

    private static SnoopActions.AnalyzeResult resultWith(PcmStats stats) {
        SnoopActions.AnalyzeResult r = new SnoopActions.AnalyzeResult();
        r.stats = stats;
        return r;
    }

    @Test
    public void noNoiseOutputs200() {
        PcmStats stats = new PcmStats();
        assertEquals(SnoopActions.NO_NOISE, resultWith(stats).noiseInfo());
    }

    @Test
    public void noiseInfoCarriesAllFourClassesAndDetails() {
        PcmStats stats = new PcmStats();
        stats.addPopEvent(0, 1.0240f, 1.0400f, 0.91f);  // CutOFF
        stats.addPopEvent(0, 2.1000f, 2.1100f, 0.80f);  // CutOFF
        stats.addPopEvent(1, 3.0000f, 3.0200f, 0.77f);  // M1
        stats.addPopEvent(3, 4.5000f, 4.5300f, 0.66f);  // P1

        String out = resultWith(stats).noiseInfo();
        assertTrue(out, out.startsWith("CutOFF:2 M1:1 M2:0 P1:1"));
        assertTrue(out, out.contains("1.0240s~1.0400s CutOFF(0.91)"));
        assertTrue(out, out.contains("3.0000s~3.0200s M1(0.77)"));
        assertTrue(out, out.contains("4.5000s~4.5300s P1(0.66)"));
    }

    @Test
    public void analyzeFailureIsErrorNot200() {
        SnoopActions.AnalyzeResult r = new SnoopActions.AnalyzeResult();
        r.failReason = "没有解析出媒体流";
        assertEquals("ERROR: 没有解析出媒体流", r.noiseInfo());
    }

    @Test
    public void missingStatsIsErrorNot200() {
        assertEquals("ERROR: 解码失败", new SnoopActions.AnalyzeResult().noiseInfo());
    }
}

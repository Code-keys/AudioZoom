package com.mi.btusbheadset.core.snoop;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.List;

/**
 * 用合成的 btsnoop 验证解析链路：HCI ACL → L2CAP → RTP → 压缩帧 + 杂音指标。
 */
public class A2dpStreamAnalyzerTest {

    private static final int HANDLE = 0x0040;
    private static final int CID_MEDIA = 0x0049;

    @Rule
    public TemporaryFolder tmp = new TemporaryFolder();

    // ------------------------------------------------------------------
    // 合成 btsnoop
    // ------------------------------------------------------------------

    private static byte[] btsnoopHeader() {
        ByteBuffer b = ByteBuffer.allocate(16).order(ByteOrder.BIG_ENDIAN);
        b.put("btsnoop\0".getBytes());
        b.putInt(1);          // version
        b.putInt(1002);       // datalink = H4
        return b.array();
    }

    private static byte[] record(long tsUs, byte[] h4Data) {
        ByteBuffer b = ByteBuffer.allocate(24 + h4Data.length).order(ByteOrder.BIG_ENDIAN);
        b.putInt(h4Data.length);
        b.putInt(h4Data.length);
        b.putInt(0);          // flags
        b.putInt(0);          // drops
        b.putLong(tsUs);
        b.put(h4Data);
        return b.array();
    }

    /** 一条 ACL 包：H4 类型 + ACL 头 + L2CAP PDU */
    private static byte[] acl(int cid, byte[] l2capPayload) {
        byte[] l2 = ByteBuffer.allocate(4 + l2capPayload.length).order(ByteOrder.LITTLE_ENDIAN)
                .putShort((short) l2capPayload.length)
                .putShort((short) cid)
                .put(l2capPayload).array();
        return ByteBuffer.allocate(1 + 4 + l2.length).order(ByteOrder.LITTLE_ENDIAN)
                .put((byte) 0x02)                       // H4: ACL
                .putShort((short) ((HANDLE & 0x0FFF) | (0b10 << 12)))   // PB = 首片
                .putShort((short) l2.length)
                .put(l2).array();
    }

    /** 一个 RTP 包 */
    private static byte[] rtp(int seq, long ts, byte[] payload) {
        return ByteBuffer.allocate(12 + payload.length).order(ByteOrder.BIG_ENDIAN)
                .put((byte) 0x80)                       // V=2
                .put((byte) 0x60)                       // PT=96
                .putShort((short) seq)
                .putInt((int) ts)
                .putInt(0x12345678)                     // SSRC
                .put(payload).array();
    }

    /** A2DP AAC 载荷：6 字节头 + 一帧 */
    private static byte[] aacPayload(int frameBytes) {
        byte[] p = new byte[6 + frameBytes];
        p[0] = (byte) 0x47;
        p[1] = (byte) 0xFC;
        p[4] = (byte) 0xB0;
        p[5] = (byte) 0x90;
        for (int i = 6; i < p.length; i++) {
            p[i] = (byte) (i * 7);
        }
        return p;
    }

    /** AVDTP SET_CONFIGURATION：声明 Media Codec = AAC */
    private static byte[] avdtpSetConfig() {
        // hdr | sig=0x03 | ACP SEID | INT SEID | cat=0x07 LLOS=8 | codec info | cat=0x08 LLOS=0
        return new byte[]{
                (byte) 0xD0, 0x03, 0x08, 0x2C,
                0x01, 0x00,
                0x07, 0x08,
                0x00, 0x02, (byte) 0x80, 0x01, 0x04, (byte) 0x82, (byte) 0x84, (byte) 0x88,
                0x08, 0x00
        };
    }

    private File buildLog(int packets, int skipSeq, int payloadSize) throws Exception {
        ByteArrayOutputStream bos = new ByteArrayOutputStream();
        bos.write(btsnoopHeader());
        long ts = 1_000_000L;
        for (int i = 0; i < packets; i++) {
            int seq = i + 1;
            if (skipSeq > 0 && seq == skipSeq) {
                continue;                     // 故意丢一包
            }
            bos.write(record(ts, acl(CID_MEDIA, rtp(seq, (long) i * 1024, aacPayload(payloadSize)))));
            ts += 21_333;
        }
        // AVDTP 信令（另一条 CID）声明编码
        bos.write(record(ts, acl(0x0042, avdtpSetConfig())));

        File f = tmp.newFile("test_btsnoop.log");
        FileOutputStream out = new FileOutputStream(f);
        try {
            out.write(bos.toByteArray());
        } finally {
            out.close();
        }
        return f;
    }

    // ------------------------------------------------------------------
    // 用例
    // ------------------------------------------------------------------

    @Test
    public void parsesAacMediaStream() throws Exception {
        File log = buildLog(64, 0, 200);
        A2dpStreamAnalyzer.Result r = A2dpStreamAnalyzer.analyze(log);

        assertEquals("aac", r.codec);
        assertEquals(64, r.packets);
        assertEquals(1, r.seqFirst);
        assertEquals(64, r.seqLast);
        assertEquals(0, r.lost);
        assertEquals(1024, r.tsDelta);
        assertEquals(CID_MEDIA, r.l2capCid);
        // 原始流 = 64 帧 × 200 字节（载荷头 6 字节已剥掉）
        assertEquals(64 * 200, r.rawFrames.length);
        // ADTS = 64 × (7 + 200)
        assertEquals(64 * 207, r.adts.length);
    }

    @Test
    public void detectsPacketLoss() throws Exception {
        File log = buildLog(40, 20, 100);      // seq 20 缺失
        A2dpStreamAnalyzer.Result r = A2dpStreamAnalyzer.analyze(log);

        assertEquals(39, r.packets);
        assertEquals(1, r.lost);
        assertNotNull(r.lostAt);
        assertTrue(r.lostAt.length > 0);
        assertEquals(20, r.lostAt[0]);
    }

    @Test
    public void adtsHeaderHasValidSyncAndLength() throws Exception {
        byte[] h = A2dpStreamAnalyzer.adtsHeader(200);
        assertEquals(7, h.length);
        assertEquals(0xFF, h[0] & 0xFF);
        assertEquals(0xF1, h[1] & 0xFF);
        // sync 12bit + profile/id + sfi + channel + length(13bit)
        int total = 207;
        int len = (((h[3] & 0x03) << 11) | ((h[4] & 0xFF) << 3) | ((h[5] & 0xE0) >> 5));
        assertEquals(total, len);
    }

    @Test
    public void payloadStatisticsMatchInput() throws Exception {
        File log = buildLog(50, 0, 300);
        A2dpStreamAnalyzer.Result r = A2dpStreamAnalyzer.analyze(log);

        // 载荷统计包含 6 字节 A2DP AAC 头
        assertEquals(306, r.sizeMin);
        assertEquals(306, r.sizeMax);
        assertEquals(306, r.sizeAvg);
    }

    @Test
    public void nonRtpStreamYieldsEmptyResult() throws Exception {
        // 只放 AVDTP 信令，没有媒体流
        ByteArrayOutputStream bos = new ByteArrayOutputStream();
        bos.write(btsnoopHeader());
        bos.write(record(1_000_000L, acl(0x0042, avdtpSetConfig())));
        File f = tmp.newFile("no_media.log");
        FileOutputStream out = new FileOutputStream(f);
        try {
            out.write(bos.toByteArray());
        } finally {
            out.close();
        }

        A2dpStreamAnalyzer.Result r = A2dpStreamAnalyzer.analyze(f);
        assertEquals(0, r.packets);
        assertEquals("aac", r.codec);          // 编码仍能从信令里读出来
    }

    @Test
    public void summaryContainsKeyMetrics() throws Exception {
        File log = buildLog(32, 0, 150);
        A2dpStreamAnalyzer.Result r = A2dpStreamAnalyzer.analyze(log);
        String s = r.summary();
        assertTrue(s.contains("aac"));
        assertTrue(s.contains("RTP 包数"));
        assertTrue(s.contains("丢包"));
        assertTrue(s.contains("到达间隔"));
    }

    /**
     * 编码在会话开始时由 AVDTP 协商，抓取窗口是中途开的——
     * SET_CONFIGURATION 落在窗口外也必须能认出编码并提取 AAC 帧。
     */
    @Test
    public void codecDetectedWhenSignalingPrecedesCaptureWindow() throws Exception {
        byte[] header = btsnoopHeader();
        byte[] sig = record(1_000_000L, acl(0x0042, avdtpSetConfig()));

        ByteArrayOutputStream media = new ByteArrayOutputStream();
        long ts = 2_000_000L;
        for (int i = 0; i < 40; i++) {
            media.write(record(ts, acl(CID_MEDIA, rtp(i + 1, (long) i * 1024, aacPayload(100)))));
            ts += 21_333;
        }

        ByteArrayOutputStream all = new ByteArrayOutputStream();
        all.write(header);
        all.write(sig);
        all.write(media.toByteArray());
        File f = tmp.newFile("window.log");
        FileOutputStream out = new FileOutputStream(f);
        try {
            out.write(all.toByteArray());
        } finally {
            out.close();
        }

        // 抓取窗口从媒体起点开始：SET_CONFIGURATION 在窗口之外
        long windowStart = header.length + sig.length;
        A2dpStreamAnalyzer.Result r = A2dpStreamAnalyzer.analyze(f, windowStart);

        assertEquals("aac", r.codec);
        // codecInfoHex 只可能来自 AVDTP SET_CONFIGURATION，证明信令识别生效
        // （载荷兜底只填 codec，不填这个）
        assertEquals("0002800104828488", r.codecInfoHex);
        assertEquals(40, r.packets);
        assertEquals(40 * 100, r.rawFrames.length);
        assertTrue("ADTS 流应非空", r.adts.length > 0);
    }

    /** 认不出编码时靠载荷特征（47 fc）兜底，仍能提取 AAC 帧。 */
    @Test
    public void fallsBackToPayloadSniffingWithoutAvdtp() throws Exception {
        ByteArrayOutputStream bos = new ByteArrayOutputStream();
        bos.write(btsnoopHeader());
        long ts = 1_000_000L;
        for (int i = 0; i < 40; i++) {
            bos.write(record(ts, acl(CID_MEDIA, rtp(i + 1, (long) i * 1024, aacPayload(80)))));
            ts += 21_333;
        }
        // 没有任何 AVDTP 信令
        File f = tmp.newFile("no_avdtp.log");
        FileOutputStream out = new FileOutputStream(f);
        try {
            out.write(bos.toByteArray());
        } finally {
            out.close();
        }

        A2dpStreamAnalyzer.Result r = A2dpStreamAnalyzer.analyze(f);
        assertEquals("aac", r.codec);                 // 靠 47 fc 认出来
        assertEquals("", r.codecInfoHex);             // 没有信令，只能靠兜底
        assertEquals(40 * 80, r.rawFrames.length);
        assertTrue(r.adts.length > 0);
    }

    /** 载荷头是 6 字节：剥掉后才是裸 AAC。 */
    @Test
    public void aacPayloadHeaderIsSixBytes() {
        assertEquals(6, A2dpStreamAnalyzer.AAC_PAYLOAD_HEADER);
    }

    /** 乱序到达也要能按 seq 还原。 */
    @Test
    public void reordersOutOfSequencePackets() throws Exception {
        List<byte[]> pkts = new ArrayList<>();
        for (int i = 0; i < 40; i++) {
            pkts.add(acl(CID_MEDIA, rtp(i + 1, (long) i * 1024, aacPayload(80))));
        }
        ByteArrayOutputStream bos = new ByteArrayOutputStream();
        bos.write(btsnoopHeader());
        long ts = 1_000_000L;
        // 倒序写入
        for (int i = pkts.size() - 1; i >= 0; i--) {
            bos.write(record(ts, pkts.get(i)));
            ts += 21_333;
        }
        File f = tmp.newFile("reorder.log");
        FileOutputStream out = new FileOutputStream(f);
        try {
            out.write(bos.toByteArray());
        } finally {
            out.close();
        }

        A2dpStreamAnalyzer.Result r = A2dpStreamAnalyzer.analyze(f);
        assertEquals(40, r.packets);
        assertEquals(1, r.seqFirst);
        assertEquals(40, r.seqLast);
        assertEquals(0, r.lost);
    }
}

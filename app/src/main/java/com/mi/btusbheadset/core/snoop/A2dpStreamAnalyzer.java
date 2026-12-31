package com.mi.btusbheadset.core.snoop;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * 从 btsnoop 日志里解析出 A2DP Sink 的媒体流，产出"对端原始数据"和杂音检测指标。
 *
 * <p>链路：HCI ACL → L2CAP PDU → AVDTP 媒体通道的 RTP → 压缩帧。
 * 取到的是对端发出来的 bit-exact 压缩流，不经 AudioFlinger，所以丢包 / 帧损坏 /
 * 码率塌陷 / 抖动这些杂音源头都还在。
 *
 * <p>已实测（HyperOS A2DP Sink + Galaxy Tab S8）：编码 AAC-LC 48kHz 立体声，
 * 每个 RTP 包一帧 1024 采样；载荷是「6 字节头 + 裸 {@code raw_data_block}」，
 * **不是** ADTS 也不是 LATM，解码要自己包 ADTS 头。
 */
public final class A2dpStreamAnalyzer {

    private static final int L2CAP_CID_SIGNALING = 0x0001;
    private static final int PSM_AVDTP = 0x0019;
    private static final int AVDTP_SET_CONFIG = 0x03;

    /** A2DP AAC 的 RTP 载荷头字节数（实测 {@code 47 fc 00 00 b0 90}）。 */
    public static final int AAC_PAYLOAD_HEADER = 6;

    /** AAC-LC 48kHz 立体声的 sfi / channel，用于生成 ADTS 头。 */
    private static final int AAC_SFI_48K = 3;
    private static final int AAC_CHANNELS = 2;

    /** 内存上限，超过就停止收集（长录屏保护）。 */
    private static final long MAX_PAYLOAD_BYTES = 48L * 1024 * 1024;

    private A2dpStreamAnalyzer() {
    }

    /** 解析结果：杂音指标 + 原始压缩流。 */
    public static final class Result {
        public String codec = "未知";
        public String codecInfoHex = "";
        public int l2capCid = -1;

        public int packets;
        public int seqFirst;
        public int seqLast;
        public int lost;
        public int[] lostAt = new int[0];

        public long tsDelta;                 // 主流 RTP timestamp 步长（= 每包采样数）
        public long gapMinUs;
        public long gapP50Us;
        public long gapP95Us;
        public long gapMaxUs;
        public int gapOutliers;              // 到达间隔 > 5×中位 的次数

        public int sizeMin;
        public int sizeP50;
        public int sizeMax;
        public long sizeAvg;

        public int rtpPayloadHeader = AAC_PAYLOAD_HEADER;
        public byte[] rawFrames = new byte[0];   // 去掉载荷头的原始压缩流（bit-exact）
        public byte[] adts = new byte[0];        // 包好 ADTS 头的流，可直接喂解码器

        public boolean truncatedRecords;         // 日志被 filtered 模式截断过
        public int aclPackets;
        public int l2capPdus;

        /** 给界面看的多行摘要。 */
        public String summary() {
            StringBuilder sb = new StringBuilder();
            sb.append("编码     ").append(codec)
                    .append(codecInfoHex.isEmpty() ? "" : "  [" + codecInfoHex + "]")
                    .append('\n');
            sb.append("通道     L2CAP CID ").append(l2capCid).append('\n');
            sb.append("RTP 包数 ").append(packets)
                    .append("   seq ").append(seqFirst).append("..").append(seqLast).append('\n');
            sb.append("丢包     ").append(lost);
            if (lost > 0 && lostAt.length > 0) {
                sb.append("  首个缺号 ").append(lostAt[0]);
            }
            sb.append('\n');
            sb.append("ts 步长  ").append(tsDelta).append(" 采样/包\n");
            sb.append("到达间隔 ").append(gapMinUs).append('/').append(gapP50Us)
                    .append('/').append(gapP95Us).append('/').append(gapMaxUs)
                    .append(" us (min/p50/p95/max)\n");
            sb.append("间隔异常 ").append(gapOutliers).append(" 次 (>5×中位)\n");
            sb.append("载荷大小 ").append(sizeMin).append('/').append(sizeP50).append('/')
                    .append(sizeMax).append(" B (min/p50/max, 均 ").append(sizeAvg).append(")\n");
            sb.append("原始流   ").append(rawFrames.length).append(" B\n");
            if (truncatedRecords) {
                sb.append("⚠ 日志被截断(filtered 模式)，数据不完整\n");
            }
            return sb.toString();
        }
    }

    // ------------------------------------------------------------------
    // 入口
    // ------------------------------------------------------------------

    public static Result analyze(File btsnoop) throws IOException {
        return analyze(btsnoop, 0L);
    }

    /**
     * 只解析文件偏移 {@code startOffset} 之后的记录。
     *
     * <p>配合「抓取 = 清空缓冲区 + 记录起点」使用，分析出来的就是开启抓取之后的窗口。
     */
    public static Result analyze(File btsnoop, long startOffset) throws IOException {
        final ParseState st = new ParseState(startOffset);
        // 全量读：媒体流按窗口过滤，但 AVDTP 信令不过滤——
        // 编码是会话开始时协商的，可能远早于抓取窗口起点。
        Btsnoop.read(btsnoop, new Btsnoop.Visitor() {
            @Override
            public void onRecord(Btsnoop.Record r) {
                st.feed(r);
            }
        });
        return st.finish();
    }

    // ------------------------------------------------------------------
    // 解析状态
    // ------------------------------------------------------------------

    private static final class RtpPacket {
        int seq;
        long ts;
        int pt;
        long arrivalUs;
        byte[] payload;
    }

    private static final class ParseState {
        /** 抓取窗口起点（文件偏移），媒体流只取这之后的；信令不受限制。 */
        final long startOffset;
        final Map<String, byte[]> aclBufs = new HashMap<>();
        final Map<Integer, Integer> cidToPsm = new HashMap<>();
        final Map<Integer, Integer> reqPsm = new HashMap<>();
        final Map<Integer, List<RtpPacket>> perCid = new HashMap<>();
        final List<byte[]> avdtp = new ArrayList<>();

        int aclPackets;
        int l2capPdus;
        boolean truncated;
        long payloadBytes;

        ParseState(long startOffset) {
            this.startOffset = startOffset < 0 ? 0 : startOffset;
        }

        void feed(Btsnoop.Record rec) {
            if (rec.packetType != Btsnoop.HCI_ACL) {
                return;
            }
            aclPackets++;
            if (rec.truncated) {
                truncated = true;
            }
            byte[] data = rec.data;
            if (data.length < 4) {
                return;
            }
            int hdr = (data[0] & 0xFF) | ((data[1] & 0xFF) << 8);
            int handle = hdr & 0x0FFF;
            int pb = (hdr >> 12) & 0x03;
            int length = (data[2] & 0xFF) | ((data[3] & 0xFF) << 8);
            if (4 + length > data.length) {
                length = data.length - 4;
            }
            String key = handle + ":" + (rec.flags & 0x01);

            byte[] buf;
            if (pb == 0b01) {
                byte[] old = aclBufs.get(key);
                buf = new byte[(old == null ? 0 : old.length) + length];
                if (old != null) {
                    System.arraycopy(old, 0, buf, 0, old.length);
                }
                System.arraycopy(data, 4, buf, old == null ? 0 : old.length, length);
            } else {
                buf = new byte[length];
                System.arraycopy(data, 4, buf, 0, length);
            }
            aclBufs.put(key, buf);

            int off = 0;
            while (buf.length - off >= 4) {
                int l2len = (buf[off] & 0xFF) | ((buf[off + 1] & 0xFF) << 8);
                if (buf.length - off < 4 + l2len) {
                    break;
                }
                int cid = (buf[off + 2] & 0xFF) | ((buf[off + 3] & 0xFF) << 8);
                byte[] payload = Arrays.copyOfRange(buf, off + 4, off + 4 + l2len);
                off += 4 + l2len;
                l2capPdus++;
                dispatch(rec.timestampUs, rec.offset, cid, payload);
            }
            if (off > 0) {
                aclBufs.put(key, Arrays.copyOfRange(buf, off, buf.length));
            }
        }

        void dispatch(long tsUs, long recOffset, int cid, byte[] payload) {
            if (cid == L2CAP_CID_SIGNALING) {
                onL2capSignaling(payload);
                return;
            }
            // AVDTP 的信令通道和媒体通道 PSM 都是 0x19，按"能不能解析成 RTP"再分
            RtpPacket rtp = parseRtp(payload);
            if (rtp != null) {
                if (recOffset < startOffset) {
                    return;                    // 媒体流只统计抓取窗口内的
                }
                if (payloadBytes < MAX_PAYLOAD_BYTES) {
                    payloadBytes += payload.length;
                    rtp.arrivalUs = tsUs;
                    List<RtpPacket> list = perCid.get(cid);
                    if (list == null) {
                        list = new ArrayList<>();
                        perCid.put(cid, list);
                    }
                    list.add(rtp);
                }
            } else if (cidToPsm.get(cid) == null
                    || cidToPsm.get(cid) == PSM_AVDTP
                    || cid != L2CAP_CID_SIGNALING) {
                // AVDTP 信令全收：SET_CONFIGURATION 在会话开始时协商，不在抓取窗口里也要认编码
                avdtp.add(payload);
            }
        }

        void onL2capSignaling(byte[] p) {
            int i = 0;
            while (i + 4 <= p.length) {
                int code = p[i] & 0xFF;
                int ident = p[i + 1] & 0xFF;
                int length = (p[i + 2] & 0xFF) | ((p[i + 3] & 0xFF) << 8);
                if (i + 4 + length > p.length) {
                    break;
                }
                byte[] body = Arrays.copyOfRange(p, i + 4, i + 4 + length);
                i += 4 + length;
                if (code == 0x02 && body.length >= 4) {           // Connection Request
                    int psm = (body[0] & 0xFF) | ((body[1] & 0xFF) << 8);
                    int scid = (body[2] & 0xFF) | ((body[3] & 0xFF) << 8);
                    cidToPsm.put(scid, psm);
                    reqPsm.put(ident, psm);
                } else if (code == 0x03 && body.length >= 4) {    // Connection Response
                    int dcid = (body[0] & 0xFF) | ((body[1] & 0xFF) << 8);
                    int scid = (body[2] & 0xFF) | ((body[3] & 0xFF) << 8);
                    Integer psm = reqPsm.get(ident);
                    if (psm != null) {
                        if (!cidToPsm.containsKey(dcid)) {
                            cidToPsm.put(dcid, psm);
                        }
                        if (!cidToPsm.containsKey(scid)) {
                            cidToPsm.put(scid, psm);
                        }
                    }
                }
            }
        }

        Result finish() {
            Result out = new Result();
            out.truncatedRecords = truncated;
            out.aclPackets = aclPackets;
            out.l2capPdus = l2capPdus;

            int cid = pickMedia(perCid);
            // 编码信息在 AVDTP 信令里，跟有没有媒体流无关，先取
            extractCodec(out, avdtp);
            if (cid < 0) {
                return out;
            }
            out.l2capCid = cid;
            List<RtpPacket> pkts = perCid.get(cid);
            // 按 seq 排序，容忍乱序
            java.util.Collections.sort(pkts, new java.util.Comparator<RtpPacket>() {
                @Override
                public int compare(RtpPacket a, RtpPacket b) {
                    return Integer.compare(a.seq, b.seq);
                }
            });
            computeStats(out, pkts);
            extractFrames(out, pkts);
            return out;
        }
    }

    // ------------------------------------------------------------------
    // RTP / AVDTP
    // ------------------------------------------------------------------

    static RtpPacket parseRtp(byte[] p) {
        if (p.length < 12 || ((p[0] & 0xFF) >> 6) != 2) {
            return null;
        }
        int b0 = p[0] & 0xFF;
        int b1 = p[1] & 0xFF;
        int cc = b0 & 0x0F;
        boolean ext = ((b0 >> 4) & 1) != 0;
        boolean pad = ((b0 >> 5) & 1) != 0;
        int off = 12 + cc * 4;
        if (ext) {
            if (p.length < off + 4) {
                return null;
            }
            int words = ((p[off + 2] & 0xFF) << 8) | (p[off + 3] & 0xFF);
            off += 4 + words * 4;
        }
        int end = p.length - (pad ? 1 : 0);
        if (end <= off) {
            return null;
        }
        RtpPacket r = new RtpPacket();
        r.pt = b1 & 0x7F;
        r.seq = ((p[2] & 0xFF) << 8) | (p[3] & 0xFF);
        r.ts = ((long) (p[4] & 0xFF) << 24) | ((long) (p[5] & 0xFF) << 16)
                | ((long) (p[6] & 0xFF) << 8) | (p[7] & 0xFF);
        r.payload = Arrays.copyOfRange(p, off, end);
        return r;
    }

    /** 选 seq 连续、包数最多的那条作为 AVDTP 媒体通道。 */
    static int pickMedia(Map<Integer, List<RtpPacket>> perCid) {
        int best = -1;
        long bestScore = -1;
        for (Map.Entry<Integer, List<RtpPacket>> e : perCid.entrySet()) {
            List<RtpPacket> pkts = e.getValue();
            if (pkts.size() < 32) {
                continue;
            }
            int contiguous = 0;
            for (int i = 1; i < pkts.size(); i++) {
                int d = (pkts.get(i).seq - pkts.get(i - 1).seq) & 0xFFFF;
                if (d == 1) {
                    contiguous++;
                }
            }
            long score = contiguous * 1000L + pkts.size();
            if (score > bestScore) {
                bestScore = score;
                best = e.getKey();
            }
        }
        return best;
    }

    static void extractCodec(Result out, List<byte[]> avdtp) {
        for (byte[] s : avdtp) {
            if (s.length < 4) {
                continue;
            }
            if ((s[0] & 0x03) != 0 && (s[0] & 0x03) != 2) {
                continue;
            }
            if ((s[1] & 0x3F) != AVDTP_SET_CONFIG) {
                continue;
            }
            // SET_CONFIGURATION body = ACP SEID(1) + INT SEID(1) + Capabilities
            byte[] body = s.length > 4 ? Arrays.copyOfRange(s, 4, s.length) : new byte[0];
            int i = 0;
            while (i + 2 <= body.length) {
                int cat = body[i] & 0x3F;
                int clen = body[i + 1] & 0xFF;
                if (i + 2 + clen > body.length) {
                    break;
                }
                byte[] cdata = Arrays.copyOfRange(body, i + 2, i + 2 + clen);
                i += 2 + clen;
                if (cat == 0x07 && cdata.length >= 2) {      // Media Codec
                    out.codec = codecName(cdata[1] & 0xFF);
                    out.codecInfoHex = hex(cdata);
                    return;
                }
            }
        }
    }

    private static String codecName(int t) {
        switch (t) {
            case 0x00:
                return "sbc";
            case 0x01:
                return "mp12";
            case 0x02:
                return "aac";
            case 0x03:
                return "atrac";
            case 0xFF:
                return "vendor";
            default:
                return "codec=" + t;
        }
    }

    // ------------------------------------------------------------------
    // 统计
    // ------------------------------------------------------------------

    static void computeStats(Result out, List<RtpPacket> pkts) {
        out.packets = pkts.size();
        out.seqFirst = pkts.get(0).seq;
        out.seqLast = pkts.get(pkts.size() - 1).seq;

        List<Integer> lostAt = new ArrayList<>();
        for (int i = 1; i < pkts.size(); i++) {
            int d = (pkts.get(i).seq - pkts.get(i - 1).seq) & 0xFFFF;
            if (d > 1) {
                out.lost += d - 1;
                lostAt.add((pkts.get(i - 1).seq + 1) & 0xFFFF);
            }
        }
        out.lostAt = new int[Math.min(lostAt.size(), 20)];
        for (int i = 0; i < out.lostAt.length; i++) {
            out.lostAt[i] = lostAt.get(i);
        }

        Map<Long, Integer> tsDelta = new HashMap<>();
        for (int i = 1; i < pkts.size(); i++) {
            long d = (pkts.get(i).ts - pkts.get(i - 1).ts) & 0xFFFFFFFFL;
            Integer c = tsDelta.get(d);
            tsDelta.put(d, c == null ? 1 : c + 1);
        }
        long bestDelta = 0;
        int bestCount = 0;
        for (Map.Entry<Long, Integer> e : tsDelta.entrySet()) {
            if (e.getValue() > bestCount) {
                bestCount = e.getValue();
                bestDelta = e.getKey();
            }
        }
        out.tsDelta = bestDelta;

        long[] gaps = new long[Math.max(0, pkts.size() - 1)];
        // 到达间隔按到达时间算，与 seq 顺序无关
        List<RtpPacket> byArrival = new ArrayList<>(pkts);
        java.util.Collections.sort(byArrival, new java.util.Comparator<RtpPacket>() {
            @Override
            public int compare(RtpPacket a, RtpPacket b) {
                return Long.compare(a.arrivalUs, b.arrivalUs);
            }
        });
        for (int i = 1; i < byArrival.size(); i++) {
            gaps[i - 1] = byArrival.get(i).arrivalUs - byArrival.get(i - 1).arrivalUs;
        }
        if (gaps.length > 0) {
            long[] sorted = gaps.clone();
            Arrays.sort(sorted);
            out.gapMinUs = sorted[0];
            out.gapP50Us = sorted[sorted.length / 2];
            out.gapP95Us = sorted[(int) (sorted.length * 0.95)];
            out.gapMaxUs = sorted[sorted.length - 1];
            long threshold = out.gapP50Us * 5;
            for (long g : gaps) {
                if (g > threshold) {
                    out.gapOutliers++;
                }
            }
        }

        int[] sizes = new int[pkts.size()];
        long sum = 0;
        for (int i = 0; i < pkts.size(); i++) {
            sizes[i] = pkts.get(i).payload.length;
            sum += sizes[i];
        }
        int[] sortedSizes = sizes.clone();
        Arrays.sort(sortedSizes);
        out.sizeMin = sortedSizes[0];
        out.sizeP50 = sortedSizes[sortedSizes.length / 2];
        out.sizeMax = sortedSizes[sortedSizes.length - 1];
        out.sizeAvg = sum / Math.max(1, sizes.length);
    }

    // ------------------------------------------------------------------
    // 压缩帧提取
    // ------------------------------------------------------------------

    static void extractFrames(Result out, List<RtpPacket> pkts) {
        // 认不出编码时靠载荷特征兜底（A2DP AAC 载荷以 47 fc 开头），
        // 否则 AVDTP 信令不在抓取窗口里就会漏掉 AAC 帧。
        boolean aac = "aac".equals(out.codec)
                || looksLikeAacPayload(pkts.get(0).payload);
        if ("未知".equals(out.codec) && aac) {
            out.codec = "aac";
        }
        if (!aac) {
            // 其他编码：整段拼接就是 bit-exact 原始流
            ByteArrayOutputStream bos = new ByteArrayOutputStream();
            for (RtpPacket p : pkts) {
                bos.write(p.payload, 0, p.payload.length);
            }
            out.rawFrames = bos.toByteArray();
            return;
        }

        int off = out.rtpPayloadHeader;
        ByteArrayOutputStream raw = new ByteArrayOutputStream();
        ByteArrayOutputStream adts = new ByteArrayOutputStream();
        for (RtpPacket p : pkts) {
            if (p.payload.length <= off + 1) {
                continue;
            }
            byte[] frame = Arrays.copyOfRange(p.payload, off, p.payload.length);
            raw.write(frame, 0, frame.length);
            byte[] h = adtsHeader(frame.length);
            adts.write(h, 0, h.length);
            adts.write(frame, 0, frame.length);
        }
        out.rawFrames = raw.toByteArray();
        out.adts = adts.toByteArray();
    }

    /** 实测：A2DP AAC 载荷以 {@code 47 fc} 开头。 */
    private static boolean looksLikeAacPayload(byte[] p) {
        return p.length > 2 && (p[0] & 0xFF) == 0x47 && (p[1] & 0xFF) == 0xFC;
    }

    /** AAC-LC 48kHz 立体声的 ADTS 头。 */
    static byte[] adtsHeader(int frameLen) {
        int total = frameLen + 7;
        return new byte[]{
                (byte) 0xFF, (byte) 0xF1,
                (byte) ((1 << 6) | (AAC_SFI_48K << 2) | ((AAC_CHANNELS >> 2) & 1)),
                (byte) (((AAC_CHANNELS & 3) << 6) | ((total >> 11) & 3)),
                (byte) ((total >> 3) & 0xFF),
                (byte) (((total & 7) << 5) | 0x1F),
                (byte) 0xFC
        };
    }

    private static String hex(byte[] b) {
        StringBuilder sb = new StringBuilder(b.length * 2);
        for (byte x : b) {
            sb.append(String.format("%02x", x));
        }
        return sb.toString();
    }
}

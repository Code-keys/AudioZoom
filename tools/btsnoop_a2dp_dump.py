#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""btsnoop_hci.log -> A2DP Sink 对端原始音频（压缩流 + WAV）+ 杂音检测指标

方案1 实现。拿的是**对端发出来的 bit-exact 压缩帧**，不是 AudioFlinger 混音后的数据，
所以丢包 / 帧损坏 / 码率塌陷 / 抖动这些"杂音"源头都还在。

    python3 tools/btsnoop_a2dp_dump.py btsnoop_hci.log -o /tmp/a2dp

输出:
    <prefix>.aac / .sbc / .bin      原始压缩流（bit-exact）
    <prefix>.wav                    ffmpeg 解码后的 PCM
    <prefix>.rtp.json               每个 RTP 包的 seq/ts/到达时间（杂音分析用）
    <prefix>.stats.json             丢包 / 抖动 / 帧长统计

日志怎么拿（root / userdebug）:
    adb shell setprop persist.bluetooth.btsnooplogmode full
    # adb shell cmd bluetooth_manager disable && adb shell cmd bluetooth_manager enable
    # …播放有问题的音频…
    adb pull /data/misc/bluetooth/logs/ btsnoop/
"""
import argparse
import collections
import json
import os
import struct
import subprocess
import sys

BTSNOOP_MAGIC = b"btsnoop\x00"

AVDTP_SET_CONFIG = 0x03

CODEC_NAMES = {0x00: "sbc", 0x01: "mp12", 0x02: "aac", 0x03: "atrac", 0xFF: "vendor"}

# A2DP AAC 的 RTP 载荷 = N 字节头 + 一帧 AAC raw_data_block。
# 实测（小米 HyperOS / A2DP Sink / 对端 Galaxy Tab S8）为 6 字节头:
#   47 fc 00 00 b0 90 | 80 03 00 ff ...
AAC_PAYLOAD_HEADER = 6


# --------------------------------------------------------------------------
# btsnoop / HCI ACL / L2CAP
# --------------------------------------------------------------------------

def iter_btsnoop(path):
    """yield (timestamp_us, hci_type, flags, data)"""
    with open(path, "rb") as f:
        if f.read(8) != BTSNOOP_MAGIC:
            raise ValueError("不是 btsnoop 文件: %s" % path)
        _version, datalink = struct.unpack(">II", f.read(8))
        while True:
            hdr = f.read(24)
            if len(hdr) < 24:
                break
            _orig, incl_len, flags, _drops, ts = struct.unpack(">IIIIq", hdr)
            data = f.read(incl_len)
            if len(data) < incl_len:
                break
            pkt_type = data[0] if data else 0
            if datalink == 1002:          # H4: 首字节是包类型
                data = data[1:]
            yield ts, pkt_type, flags, data


class AclReassembler:
    """按 (handle, direction) 重组 HCI ACL 分片 -> L2CAP PDU"""

    def __init__(self):
        self.bufs = {}

    def feed(self, flags, data):
        if len(data) < 4:
            return []
        hdr = data[0] | (data[1] << 8)
        handle = hdr & 0x0FFF
        pb = (hdr >> 12) & 0x03
        length = data[2] | (data[3] << 8)
        body = data[4:4 + length]
        key = (handle, flags & 0x01)
        if pb == 0b01:
            self.bufs.setdefault(key, bytearray()).extend(body)
        else:
            self.bufs[key] = bytearray(body)
        buf = self.bufs[key]
        out = []
        while len(buf) >= 4:
            l2len = buf[0] | (buf[1] << 8)
            if len(buf) < 4 + l2len:
                break
            cid = buf[2] | (buf[3] << 8)
            out.append((cid, bytes(buf[4:4 + l2len])))
            del buf[:4 + l2len]
        return out


class L2capChannels:
    """从 L2CAP 信令里学 PSM <-> CID 映射，识别 AVDTP 信令/媒体通道"""

    PSM_AVDTP = 0x0019

    def __init__(self):
        self.cid_psm = {}
        self.req_psm = {}

    def on_signaling(self, payload):
        i = 0
        while i + 4 <= len(payload):
            code, ident = payload[i], payload[i + 1]
            length = payload[i + 2] | (payload[i + 3] << 8)
            body = payload[i + 4:i + 4 + length]
            i += 4 + length
            if code == 0x02 and len(body) >= 4:          # Connection Request
                psm = body[0] | (body[1] << 8)
                self.cid_psm[body[2] | (body[3] << 8)] = psm
                self.req_psm[ident] = psm
            elif code == 0x03 and len(body) >= 4:        # Connection Response
                dcid = body[0] | (body[1] << 8)
                scid = body[2] | (body[3] << 8)
                psm = self.req_psm.get(ident)
                if psm is not None:
                    self.cid_psm.setdefault(dcid, psm)
                    self.cid_psm.setdefault(scid, psm)


# --------------------------------------------------------------------------
# RTP / AVDTP
# --------------------------------------------------------------------------

def parse_rtp(p):
    if len(p) < 12 or (p[0] >> 6) != 2:
        return None
    b0, b1 = p[0], p[1]
    cc, x, pad = b0 & 0x0F, (b0 >> 4) & 1, (b0 >> 5) & 1
    off = 12 + cc * 4
    if x:
        if len(p) < off + 4:
            return None
        off += 4 + int.from_bytes(p[off + 2:off + 4], "big") * 4
    end = len(p) - (1 if pad else 0)
    if end <= off:
        return None
    return {
        "pt": b1 & 0x7F, "marker": (b1 >> 7) & 1,
        "seq": int.from_bytes(p[2:4], "big"),
        "ts": int.from_bytes(p[4:8], "big"),
        "ssrc": int.from_bytes(p[8:12], "big"),
        "payload": p[off:end],
    }


def avdtp_codec(payloads):
    """从 SET_CONFIGURATION 里取 Media Codec Type"""
    for s in payloads:
        if len(s) < 4:
            continue
        if (s[0] & 0x03) not in (0, 2):
            continue
        if (s[1] & 0x3F) != AVDTP_SET_CONFIG:
            continue
        # SET_CONFIGURATION body = ACP SEID(1) + INT SEID(1) + Capabilities
        body = s[4:] if len(s) > 4 else b""
        i = 0
        while i + 2 <= len(body):
            cat, clen = body[i] & 0x3F, body[i + 1]
            cdata = body[i + 2:i + 2 + clen]
            i += 2 + clen
            if cat == 0x07 and len(cdata) >= 2:      # Media Codec
                return CODEC_NAMES.get(cdata[1], "codec=%d" % cdata[1]), cdata
    return None, None


# --------------------------------------------------------------------------
# AAC 封装
# --------------------------------------------------------------------------

def adts_header(frame_len, sfi=3, channels=2):
    """AAC-LC, sfi=3 -> 48000Hz"""
    total = frame_len + 7
    return bytes([0xFF, 0xF1,
                  (1 << 6) | (sfi << 2) | ((channels >> 2) & 1),
                  ((channels & 3) << 6) | ((total >> 11) & 3),
                  (total >> 3) & 0xFF, ((total & 7) << 5) | 0x1F, 0xFC])


# --------------------------------------------------------------------------
# 主流程
# --------------------------------------------------------------------------

def analyze(path):
    reasm = AclReassembler()
    l2 = L2capChannels()
    per_cid = collections.defaultdict(list)
    avdtp = []

    for ts, pkt_type, flags, data in iter_btsnoop(path):
        if pkt_type != 0x02:                     # 只看 ACL
            continue
        for cid, payload in reasm.feed(flags, data):
            if cid == 0x0001:
                l2.on_signaling(payload)
                continue
            # AVDTP 的信令通道和媒体通道 PSM 都是 0x19，先按 RTP 判：
            # 能解析成 RTP 的是媒体流，剩下的才是 AVDTP 信令。
            rtp = parse_rtp(payload)
            if rtp is not None:
                rtp["t_us"] = ts
                per_cid[cid].append(rtp)
            elif l2.cid_psm.get(cid) == l2.PSM_AVDTP or cid != 0x0001:
                # PSM 映射可能没抓到（连接早于日志开始），非 RTP 的都当信令候选
                avdtp.append(payload)
    return l2, per_cid, avdtp


def pick_media(per_cid):
    """选 seq 连续、包数多的那条作为 AVDTP 媒体通道"""
    best, best_score = None, -1
    for cid, pkts in per_cid.items():
        if len(pkts) < 32:
            continue
        seqs = [p["seq"] for p in pkts]
        contiguous = sum(1 for a, b in zip(seqs, seqs[1:]) if ((b - a) & 0xFFFF) == 1)
        score = contiguous * 1000 + len(pkts)
        if score > best_score:
            best, best_score = cid, score
    return best


def rtp_stats(pkts):
    seqs = [p["seq"] for p in pkts]
    tss = [p["ts"] for p in pkts]
    lost, lost_at = 0, []
    for a, b in zip(seqs, seqs[1:]):
        d = (b - a) & 0xFFFF
        if d > 1:
            lost += d - 1
            lost_at.append(a + 1)
    ts_delta = collections.Counter(((b - a) & 0xFFFFFFFF) for a, b in zip(tss, tss[1:]))
    gaps = [t2["t_us"] - t1["t_us"] for t1, t2 in zip(pkts, pkts[1:])]
    gs = sorted(gaps)
    sizes = [len(p["payload"]) for p in pkts]
    ss = sorted(sizes)
    return {
        "packets": len(pkts),
        "seq_first": seqs[0], "seq_last": seqs[-1],
        "lost": lost, "lost_at": lost_at[:20],
        "ts_delta": dict(ts_delta.most_common(5)),
        "gap_us": {"min": gs[0], "p50": gs[len(gs) // 2],
                   "p95": gs[int(len(gs) * 0.95)], "max": gs[-1]},
        "gap_outliers": sum(1 for g in gaps if g > gs[len(gs) // 2] * 5),
        "size": {"min": sizes[0], "p50": ss[len(ss) // 2],
                 "max": sizes[-1], "avg": round(sum(sizes) / len(sizes), 1)},
    }


def decode_aac(payloads, prefix):
    off = AAC_PAYLOAD_HEADER
    frames = b"".join(pl[off:] for pl in payloads if len(pl) > off)
    raw_path = prefix + ".aac"
    with open(raw_path, "wb") as f:
        f.write(frames)
    print("原始 AAC 流: %s (%d bytes, %d 帧)" % (raw_path, len(frames), len(payloads)))
    print("RTP 载荷头(%d 字节): %s" % (off, payloads[0][:off].hex()))

    adts = b"".join(adts_header(len(pl) - off) + pl[off:]
                    for pl in payloads if len(pl) > off)
    adts_path = prefix + "_adts.bin"
    with open(adts_path, "wb") as f:
        f.write(adts)
    wav = prefix + ".wav"
    r = subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "aac",
                        "-i", adts_path, "-ar", "48000", "-ac", "2", wav],
                       capture_output=True, text=True)
    if os.path.exists(wav):
        print("解码 WAV: %s (%d bytes)" % (wav, os.path.getsize(wav)))
    else:
        print("解码失败: %s" % r.stderr.strip()[:200])


def decode_sbc(payloads, prefix):
    raw = b"".join(payloads)
    raw_path = prefix + ".sbc"
    with open(raw_path, "wb") as f:
        f.write(raw)
    print("原始 SBC 流: %s (%d bytes)" % (raw_path, len(raw)))
    wav = prefix + ".wav"
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "sbc",
                    "-i", raw_path, wav], capture_output=True, text=True)
    if os.path.exists(wav):
        print("解码 WAV: %s (%d bytes)" % (wav, os.path.getsize(wav)))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("log")
    ap.add_argument("-o", "--out", default=None, help="输出前缀")
    ap.add_argument("--no-decode", action="store_true")
    args = ap.parse_args()

    prefix = args.out or os.path.splitext(args.log)[0] + "_a2dp"
    _l2, per_cid, avdtp = analyze(args.log)

    codec, cfg = avdtp_codec(avdtp)
    cid = pick_media(per_cid)
    if cid is None:
        print("没找到 A2DP 媒体 RTP 流（L2CAP CID 统计: %s）"
              % {c: len(v) for c, v in sorted(per_cid.items(), key=lambda x: -len(x[1]))[:8]})
        return 1

    pkts = sorted(per_cid[cid], key=lambda p: p["seq"])
    print("== A2DP 媒体流 (L2CAP CID %d) ==" % cid)
    print("编码: %s   AVDTP codec info: %s"
          % (codec or "未知", cfg.hex() if cfg else "-"))
    st = rtp_stats(pkts)
    print("RTP 包数: %d  seq %d..%d" % (st["packets"], st["seq_first"], st["seq_last"]))
    print("seq 丢包: %d %s" % (st["lost"], st["lost_at"] if st["lost"] else ""))
    print("timestamp 步长: %s" % st["ts_delta"])
    print("到达间隔(us): %s   异常(>5x中位): %d" % (st["gap_us"], st["gap_outliers"]))
    print("载荷大小: %s" % st["size"])

    with open(prefix + ".rtp.json", "w") as f:
        json.dump([{k: p[k] for k in ("seq", "ts", "pt", "marker", "t_us")}
                   for p in pkts], f)
    with open(prefix + ".stats.json", "w") as f:
        json.dump(st, f, indent=1)

    payloads = [p["payload"] for p in pkts]
    if codec == "aac" or (codec is None and payloads
                          and payloads[0][:2] == b"\x47\xfc"):
        decode_aac(payloads, prefix)
    elif codec == "sbc":
        decode_sbc(payloads, prefix)
    else:
        raw = b"".join(payloads)
        raw_path = prefix + ".bin"
        with open(raw_path, "wb") as f:
            f.write(raw)
        print("原始流: %s (%d bytes) — 编码 %s，ffmpeg 可能没有对应解码器"
              % (raw_path, len(raw), codec))
    return 0


if __name__ == "__main__":
    sys.exit(main())

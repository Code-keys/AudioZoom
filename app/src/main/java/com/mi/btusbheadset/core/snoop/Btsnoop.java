package com.mi.btusbheadset.core.snoop;

import java.io.BufferedInputStream;
import java.io.EOFException;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;

/**
 * btsnoop 日志读取器（HCI 抓包）。
 *
 * <p>文件格式：8 字节魔数 {@code btsnoop\0}，4 字节版本，4 字节 datalink；
 * 之后每条记录 = 24 字节头（原长 / 含长 / flags / 丢包数 / 时间戳）+ 载荷。
 * {@code datalink=1002} 是 H4：载荷首字节是 HCI 包类型，读出来后要剥掉。
 */
public final class Btsnoop {

    public static final int HCI_COMMAND = 0x01;
    public static final int HCI_ACL = 0x02;
    public static final int HCI_SCO = 0x03;
    public static final int HCI_EVENT = 0x04;

    private static final byte[] MAGIC = {'b', 't', 's', 'n', 'o', 'o', 'p', 0};
    private static final int DATALINK_H4 = 1002;

    /** 一条抓包记录。{@link #data} 已经剥掉 H4 类型字节。 */
    public static final class Record {
        public final long timestampUs;
        public final int flags;
        public final int packetType;
        public final int originalLength;
        /** 载荷被截断过（filtered 模式），{@link #data} 不完整。 */
        public final boolean truncated;
        /** 这条记录在文件里的起始偏移，用来做抓取窗口过滤。 */
        public final long offset;
        public final byte[] data;

        Record(long timestampUs, int flags, int packetType, int originalLength,
                boolean truncated, long offset, byte[] data) {
            this.timestampUs = timestampUs;
            this.flags = flags;
            this.packetType = packetType;
            this.originalLength = originalLength;
            this.truncated = truncated;
            this.offset = offset;
            this.data = data;
        }
    }

    public interface Visitor {
        void onRecord(Record record) throws IOException;
    }

    private Btsnoop() {
    }

    /**
     * 逐条回调记录。
     *
     * @return 读到的记录数
     */
    public static int read(File file, Visitor visitor) throws IOException {
        return read(file, 0L, visitor);
    }

    /**
     * 从文件偏移 {@code startOffset} 起逐条回调记录（跳过更早的）。
     *
     * <p>full 模式下日志是追加写的，用「开启抓取时的文件长度」当起点，就能只看
     * 开启之后的包，等价于清空抓包缓冲区。
     *
     * @return 读到的记录数
     */
    public static int read(File file, long startOffset, Visitor visitor) throws IOException {
        InputStream in = new BufferedInputStream(new FileInputStream(file), 64 * 1024);
        try {
            byte[] head = readFully(in, 16);
            for (int i = 0; i < MAGIC.length; i++) {
                if (head[i] != MAGIC[i]) {
                    throw new IOException("不是 btsnoop 文件: " + file);
                }
            }
            int datalink = be32(head, 12);
            boolean h4 = datalink == DATALINK_H4;

            long position = 16;
            int count = 0;
            while (true) {
                byte[] hdr = readUpTo(in, 24);
                if (hdr == null) {
                    break;
                }
                int originalLength = be32(hdr, 0);
                int includedLength = be32(hdr, 4);
                int flags = be32(hdr, 8);
                long ts = be64(hdr, 16);
                byte[] data = readUpTo(in, includedLength);
                if (data == null) {
                    break;
                }
                long recordStart = position;
                position += 24L + includedLength;
                if (recordStart < startOffset) {
                    continue;                    // 这条在开启抓取之前
                }
                int packetType = data.length > 0 ? (data[0] & 0xFF) : 0;
                byte[] body = data;
                if (h4 && data.length > 0) {
                    body = new byte[data.length - 1];
                    System.arraycopy(data, 1, body, 0, body.length);
                }
                boolean truncated = includedLength < originalLength;
                visitor.onRecord(new Record(ts, flags, packetType, originalLength, truncated,
                        recordStart, body));
                count++;
            }
            return count;
        } finally {
            try {
                in.close();
            } catch (IOException ignored) {
                // 关闭失败不影响结果
            }
        }
    }

    /** 读满 n 字节，不足则抛 EOF。 */
    private static byte[] readFully(InputStream in, int n) throws IOException {
        byte[] buf = new byte[n];
        int off = 0;
        while (off < n) {
            int r = in.read(buf, off, n - off);
            if (r < 0) {
                throw new EOFException("btsnoop 头部不完整");
            }
            off += r;
        }
        return buf;
    }

    /** 读 n 字节；文件结束返回 null。 */
    private static byte[] readUpTo(InputStream in, int n) throws IOException {
        if (n < 0) {
            throw new IOException("btsnoop 记录长度非法: " + n);
        }
        byte[] buf = new byte[n];
        int off = 0;
        while (off < n) {
            int r = in.read(buf, off, n - off);
            if (r < 0) {
                return off == 0 ? null : null;
            }
            off += r;
        }
        return buf;
    }

    private static int be32(byte[] b, int off) {
        return ((b[off] & 0xFF) << 24) | ((b[off + 1] & 0xFF) << 16)
                | ((b[off + 2] & 0xFF) << 8) | (b[off + 3] & 0xFF);
    }

    private static long be64(byte[] b, int off) {
        long v = 0;
        for (int i = 0; i < 8; i++) {
            v = (v << 8) | (b[off + i] & 0xFFL);
        }
        return v;
    }
}

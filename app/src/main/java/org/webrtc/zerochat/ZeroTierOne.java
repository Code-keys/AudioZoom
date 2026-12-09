package org.webrtc.zerochat;

import android.util.Log;

public class ZeroTierOne
{
	private static final String TAG = "libzt-java: ";

	public static String  ip = "";

	public static final long netId = 0xb6079f73c65fbab7L;

	public static final int ERR_OK = 0;

	public static void Setup(String storagePath) {
		if (nativeIsOnline()) return;
		// 1. 启动节点(p = 身份持久化目录,null = 仅内存)
		int rc = nativeStart(storagePath);
		if (rc != ERR_OK) {
			Log.d(TAG, "nativeStart failed: " + rc);
			return;
		}


		// 2. 等待上线
		Log.d(TAG, "Waiting for node to come online...");
		long elapsed = 0;
		while (! nativeIsOnline()) {
			if (elapsed >= 30_000) {
				Log.d(TAG, "Node did not come online in time");
				nativeStop();
				return;
			}
			sleep(50);
			elapsed += 50;
		}
		long nodeId = nativeGetNodeId();
		Log.d(TAG, "Node online, id=" + Long.toHexString(nodeId));

		// 3. 加入网络
		Log.d(TAG, "Joining network " + Long.toHexString(netId));
		rc = nativeJoin(netId);
		if (rc != ERR_OK) {
			Log.d(TAG, "nativeJoin failed: " + rc);
			nativeStop();
			return;
		}

		// 4. 等待并获取分配的 IP(4 = IPv4,超时 60s)
		ip = nativeWaitForAddr(netId, 4, 60_000);
		if (ip == null) {
			Log.d(TAG, "No IPv4 assigned (authorize this node on the network?)");
			nativeStop();
			return;
		}
		Log.d(TAG, "Assigned IP: " + ip);

		// 5. (可选)通过虚拟网络与对端建 TCP 连接
		// int fd = nativeTcpConnect("10.147.20.1", 8080);
		// if (fd >= 0) {
		//     ... send/recv ...
		//     nativeClose(fd);
		// }

		// 节点保持运行,供后续收发使用;结束时:
		// nativeStop();
	}

	private static void sleep(long ms) {
		try {
			Thread.sleep(ms);
		} catch (InterruptedException e) {
			Thread.currentThread().interrupt();
		}
	}

	public static native int nativeStop();

	public static native int nativeClose(int fd);

	public static native int nativeTcpConnect(String IP, int port);

	public static native String nativeWaitForAddr(long net_id, int family, long timeout);

	public static native int nativeJoin(long p);

	public static native long nativeGetNodeId();

	public static native boolean nativeIsOnline();

	public static native int nativeStart(String p);

}

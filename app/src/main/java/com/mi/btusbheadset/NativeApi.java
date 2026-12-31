package com.mi.btusbheadset;

import java.util.ArrayList;
import java.util.Map;

public class NativeApi {
	static {
		System.loadLibrary("btusbheadset");
	}

	/**
	 * 检测一段多声道 PCM 里的杂音(POP/CutOFF/零填充)，算法即
	 * {@code AudioQualityDet_strict.py} 的严格模式。
	 *
	 * <p>返回<b>列式事件表</b>，4 条等长列表，第 i 个元素是第 i 条事件：
	 * <pre>
	 *   "label" : 0=CutOFF  1=M1  2=M2  3=P1
	 *   "start" : 起始时间(秒)
	 *   "end"   : 结束时间(秒)
	 *   "conf"  : 置信度 [0,1]
	 * </pre>
	 *
	 * @param pcm 原始 PCM 字节，little-endian、多声道交错
	 * @param off 起始字节偏移
	 * @param len 有效字节长度
	 * @param sr  采样率(Hz)
	 * @param ch  声道数；{@code <=0} 时按单声道处理
	 * @param bw  每样本字节数：2=16bit、3=24bit、4=32bit 有符号整型
	 * @return 列式事件表；入参非法时返回含 4 个空列表的 Map，{@code pcm == null} 返回 null
	 */
	public native static Map<String, ArrayList<Float>> DetectAudioPOP(byte[]pcm, int off, int len,
																	  int sr, int ch, int bw);
}

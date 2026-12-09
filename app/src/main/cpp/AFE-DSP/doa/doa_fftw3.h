
typedef struct DoaStream DoaStream;

extern "C" {
/*
 * 创建流式处理句柄。本实现不保留全量音频, 增强输出为当批数据;
 * max_sec 兼作帧角度历史的保留时长(默认30s, 超出丢最旧帧, 防长跑内存膨胀)。
 */
DoaStream *doa_stream_create(double sample_rate, double mic_spacing,
                             double frame_sec, double max_sec, int keep_audio);
void doa_stream_destroy(DoaStream *st);

/* 清空累计状态(fed/frames/帧角度/组装缓冲), 保留配置, 供切换目标/重启会话 */
void doa_stream_reset(DoaStream *st);
/*
 * 喂入交织双声道 float [L0,R0,L1,R1,...], sz1 = 数组总长(浮点数, 同JNI的sz1)。
 * 返回累计已处理的DOA帧数(int, 饱和不回绕); 参数错误返回 -1。
 */
int doa_stream_feed(DoaStream *st, const float *data, int sz1);
/*
 * 方向性抑制增强: 以 target_deg 为目标方向, 输出"本批"双通道交织增强音频
 * 到 out(2*本批样本数 == sz1 个 float)。返回写入的 float 数; 失败返回 -1。
 * target_deg=NAN: 不做角度门控(全部通过)。
 * 最简角度门控: 帧DOA角度命中 target±ANGLE_THRESH(7.5°) 才通过, 否则置零(无平滑)。
 */
int doa_stream_enhanced(DoaStream *st, double target_deg, float *out, int sz1);
/* 逐帧DOA角度(度), 静音帧 NAN; 返回累计总帧数(int, 饱和)。
 * 仅保留最近 max_sec 对应的帧(丢最旧), 写出 min(cap, 保留数) 个 */
int doa_stream_frame_angles(DoaStream *st, double *out, int cap);
}


// btusbheadset.cpp — AudioQualityDet_strict.py 的 C++/JNI 移植
// =============================================================================
// detect_channel(): 单通道样本级杂音"严格模式"检测, 语义与 Python 版逐条对齐:
//
//   - POP 离群:      5σ (sigma_k)
//   - dy 必须离群:    dy_required
//   - 稳态门限:       |mean(dy)| > |mean(y)|/10 -> 跳过 (steady_gate)
//   - 离群票数:      y/dy/ddy 至少 2 项
//   - CutOFF:        连续相同样本 >= cutoff_len, 幅度 > maxx/10, 入口跳变 > pop_aware
//   - 零填充:        仅 M1/M2 (3 连零 + 邻端大样本), 不加 M1s/M2s/M0
//   - 无 P0 单票毛刺
//
// 返回: [(label, start_sample, end_sample, conf)], conf = conf_weibull(N_eff)
//   - P1:            N_eff = 事件窗内 y/dy/ddy 最大 σ 倍数
//   - CutOFF/M1/M2:  N_eff = 1 + max(0, 跳变 dB 余量)/conf_db_step
//
// Java 侧声明 (com.mi.btusbheadset.core.audio.AudioQualityDetector):
//   public static native double[] detectChannel(float[] audio, int sampleRate);
//   public static native double[] detectChannelPcm16(short[] audio, int sampleRate);
// 返回扁平 double[]: [label, startSample, endSample, conf] × Nevents
// =============================================================================

#include <jni.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

// ---------------- 参数 (与 AudioQualityDet_strict.py PARAMS 一致) ----------------
struct DetectParams {
    double sigma_k      = 5.0;    // POP 离群: > mean ± sigma_k*std
    int    cutoff_len   = 5;      // CutOFF 连续相同样本最小长度 (原版 cutoff_length > 4)
    double win_ms       = 1.0;    // P1 滑窗宽度 (ms)
    double pop_aware    = 3e-3;   // 跳变/能量门限 (-50dBFS)
    bool   steady_gate  = true;   // 原版: |mean(dy)| > |mean(y)|/10 -> 跳过
    bool   dy_required  = true;   // 原版: not sigma3Idy -> 跳过
    double conf_db_step = 3.0;    // 跳变类置信度: 每 +3dB 余量等效 +1σ
};

enum Label {
    LABEL_CUTOFF = 0,
    LABEL_M1     = 1,
    LABEL_M2     = 2,
    LABEL_P1     = 3,
};

struct AudioEvent {
    int     label;
    int64_t start;   // 样本下标, [start, end)
    int64_t end;
    double  conf;    // [0, 1]
};

// ---------------- 置信度: Weibull 校准曲线 ----------------
// conf = 1 - exp(-((N-1)/3.9767)^0.53327), N <= 1 -> 0
static double conf_weibull(double N) {
    if (N <= 1.0) return 0.0;
    double x = (N - 1.0) / 3.9767;
    return 1.0 - std::exp(-std::pow(x, 0.53327));
}

// ---------------- 中心 ±w 窗的 mean/std ----------------
// cumsum O(N), 含边界退化窗 (窗口超出边界时自动收缩)
static void win_mean_std(const std::vector<double>& x, int w,
                         std::vector<double>& mean, std::vector<double>& sd) {
    const int64_t n = (int64_t)x.size();
    std::vector<double> cs(n + 1, 0.0), cs2(n + 1, 0.0);
    for (int64_t i = 0; i < n; i++) {
        cs[i + 1]  = cs[i]  + x[i];
        cs2[i + 1] = cs2[i] + x[i] * x[i];
    }
    mean.assign((size_t)n, 0.0);
    sd.assign((size_t)n, 0.0);
    for (int64_t i = 0; i < n; i++) {
        int64_t lo = i - w;
        if (lo < 0) lo = 0;
        int64_t hi = i + (int64_t)w + 1;
        if (hi > n) hi = n;
        double cnt = (double)(hi - lo);
        double m   = (cs[hi] - cs[lo]) / cnt;
        double v   = (cs2[hi] - cs2[lo]) / cnt - m * m;
        if (v < 0.0) v = 0.0;
        mean[(size_t)i] = m;
        sd[(size_t)i]   = std::sqrt(v);
    }
}

// ---------------- 相邻触发点合并为 [start, end) 区间 ----------------
// idx 需已排序升序
static void merge_events(const std::vector<int64_t>& idx, int half, int64_t n,
                         std::vector<std::pair<int64_t, int64_t>>& spans) {
    spans.clear();
    if (idx.empty()) return;

    int64_t s = idx[0], e = idx[0];
    for (size_t i = 1; i < idx.size(); i++) {
        int64_t v = idx[i];
        if (v - e <= 2 * (int64_t)half) {
            e = v;
        } else {
            int64_t a = s - half;
            if (a < 0) a = 0;
            int64_t b = e + half + 1;
            if (b > n) b = n;
            spans.push_back({a, b});
            s = e = v;
        }
    }
    int64_t a = s - half;
    if (a < 0) a = 0;
    int64_t b = e + half + 1;
    if (b > n) b = n;
    spans.push_back({a, b});
}

// =============================================================================
// detect_channel — 单通道严格检测
// =============================================================================
void detect_channel(const double* audio, int64_t n, int sr,
                    const DetectParams& P, std::vector<AudioEvent>& events) {
    events.clear();
    if (n < 16) return;

    std::vector<double> x(audio, audio + n);
    std::vector<double> absx((size_t)n);
    double maxx = 0.0;
    for (int64_t i = 0; i < n; i++) {
        double a = std::fabs(x[(size_t)i]);
        absx[(size_t)i] = a;
        if (a > maxx) maxx = a;
    }
    if (maxx < 1e-3) return;                       // 静音文件, 直接跳过 (原版同)

    const double minmin = std::min(maxx / 1000.0, 1e-5);   // 原版零门限
    const double maxmax = std::max(maxx / 100.0, 4e-5);    // 原版大样本门限

    std::vector<uint8_t> zero((size_t)n), loud((size_t)n);
    for (int64_t i = 0; i < n; i++) {
        zero[(size_t)i] = absx[(size_t)i] < minmin;
        loud[(size_t)i] = absx[(size_t)i] > maxmax;
    }

    const double pop_aware = P.pop_aware;
    const double step_db   = P.conf_db_step;

    // 一阶 / 二阶差分 (端点补 0, 与原版一致)
    std::vector<double> dy((size_t)n, 0.0), ddy((size_t)n, 0.0);
    for (int64_t i = 1; i < n; i++) {
        dy[(size_t)i] = x[(size_t)i] - x[(size_t)(i - 1)];
    }
    for (int64_t i = 1; i + 1 < n; i++) {
        ddy[(size_t)i] = x[(size_t)(i + 1)] - 2.0 * x[(size_t)i] + x[(size_t)(i - 1)];
    }

    std::vector<std::pair<int64_t, int64_t>> spans;
    std::vector<int64_t> hits;

    // ---------------- CutOFF: 连续相同样本游程 (>= cutoff_len) ----------------
    {
        std::vector<int64_t> starts, ends;
        int64_t run_s = 0;
        for (int64_t i = 1; i < n; i++) {
            if (x[(size_t)i] != x[(size_t)(i - 1)]) {
                starts.push_back(run_s);
                ends.push_back(i);
                run_s = i;
            }
        }
        starts.push_back(run_s);
        ends.push_back(n);

        const int64_t nruns = (int64_t)starts.size();
        const double  gate_db = 20.0 * std::log10(pop_aware);

        for (int64_t j = 0; j < nruns; j++) {
            const int64_t s0 = starts[(size_t)j];
            const int64_t e0 = ends[(size_t)j];
            const int64_t len = e0 - s0;

            const double vals = x[(size_t)s0];
            const double prev = (s0 > 0) ? x[(size_t)(s0 - 1)] : vals;
            const double nxt  = (e0 < n) ? x[(size_t)e0]       : vals;

            const double entry = std::fabs(vals - prev);
            const double exitj = std::fabs(vals - nxt);

            bool ok = (len >= P.cutoff_len)
                      && (std::fabs(vals) > maxx / 10.0)
                      && (entry > pop_aware);
            // 边界特例: run 从样本 0 开始时无入口跳变, 只保留幅度条件
            if (j == 0 && s0 == 0 && len >= P.cutoff_len) {
                ok = std::fabs(vals) > maxx / 10.0;
            }
            if (!ok) continue;

            // 入口/出口跳变取大
            double jump = std::max(entry, exitj);
            if (jump < 1e-12) jump = 1e-12;

            const double margin_db = 20.0 * std::log10(jump) - gate_db;
            const double conf = conf_weibull(1.0 + std::max(margin_db, 0.0) / step_db);
            events.push_back({LABEL_CUTOFF, s0, e0, conf});
        }
    }

    // ---------------- 零填充 M1/M2 (仅 3 连零) ----------------
    // 低能量剔除: 邻域(±3)内最大值 < pop_aware 的候选不处理
    std::vector<double> wmax = absx;
    for (int k = 1; k <= 3; k++) {
        for (int64_t i = k; i < n; i++) {
            if (absx[(size_t)(i - k)] > wmax[(size_t)i]) wmax[(size_t)i] = absx[(size_t)(i - k)];
        }
        for (int64_t i = 0; i + k < n; i++) {
            if (absx[(size_t)(i + k)] > wmax[(size_t)i]) wmax[(size_t)i] = absx[(size_t)(i + k)];
        }
    }

    std::vector<uint8_t> energy_ok((size_t)n);
    for (int64_t i = 0; i < n; i++) {
        energy_ok[(size_t)i] = wmax[(size_t)i] >= pop_aware;
    }

    std::vector<uint8_t> m1((size_t)n, 0), m2((size_t)n, 0);
    if (n > 3) {
        // M1: 零段前有大样本 -> i ∈ [1, n-3]
        for (int64_t i = 1; i + 2 < n; i++) {
            if (zero[(size_t)i] && zero[(size_t)(i + 1)] && zero[(size_t)(i + 2)]
                && loud[(size_t)(i - 1)] && energy_ok[(size_t)i]) {
                m1[(size_t)i] = 1;
            }
        }
        // M2: 零段后有大样本 -> i ∈ [2, n-2]
        for (int64_t i = 2; i + 1 < n; i++) {
            if (zero[(size_t)i] && zero[(size_t)(i - 1)] && zero[(size_t)(i - 2)]
                && loud[(size_t)(i + 1)] && energy_ok[(size_t)i]) {
                m2[(size_t)i] = 1;
            }
        }
    }

    const double gate_db_m = 20.0 * std::log10(maxmax);
    for (int pass = 0; pass < 2; pass++) {
        const std::vector<uint8_t>& mask = (pass == 0) ? m1 : m2;
        const int label = (pass == 0) ? LABEL_M1 : LABEL_M2;

        hits.clear();
        for (int64_t i = 0; i < n; i++) {
            if (mask[(size_t)i]) hits.push_back(i);
        }
        merge_events(hits, 2, n, spans);

        for (size_t t = 0; t < spans.size(); t++) {
            const int64_t s0 = spans[t].first;
            const int64_t e0 = spans[t].second;
            double jump_amp = 0.0;
            for (int64_t i = s0; i < e0; i++) {
                if (absx[(size_t)i] > jump_amp) jump_amp = absx[(size_t)i];
            }
            if (jump_amp < 1e-12) jump_amp = 1e-12;
            const double margin_db = 20.0 * std::log10(jump_amp) - gate_db_m;
            const double conf = conf_weibull(1.0 + std::max(margin_db, 0.0) / step_db);
            events.push_back({label, s0, e0, conf});
        }
    }

    // ---------------- P1: 滑窗 5σ 离群 + dy 必需 + 稳态门限 ----------------
    int w = (int)(sr * P.win_ms / 1000.0);
    if (w < 4) w = 4;

    std::vector<double> mu_y, sd_y, mu_dy, sd_dy, mu_ddy, sd_ddy;
    win_mean_std(x,   w, mu_y,   sd_y);
    win_mean_std(dy,  w, mu_dy,  sd_dy);
    win_mean_std(ddy, w, mu_ddy, sd_ddy);

    const double k = P.sigma_k;
    std::vector<uint8_t> oy((size_t)n), ody((size_t)n), oddy((size_t)n);
    for (int64_t i = 0; i < n; i++) {
        oy[(size_t)i]   = std::fabs(x[(size_t)i]   - mu_y[(size_t)i])   > k * (sd_y[(size_t)i]   + 1e-12);
        ody[(size_t)i]  = std::fabs(dy[(size_t)i]  - mu_dy[(size_t)i])  > k * (sd_dy[(size_t)i]  + 1e-12);
        oddy[(size_t)i] = std::fabs(ddy[(size_t)i] - mu_ddy[(size_t)i]) > k * (sd_ddy[(size_t)i] + 1e-12);
    }

    // bigjump: |dy| >= maxmax, 并向前后各扩散 1 点
    std::vector<uint8_t> bigjump((size_t)n, 0);
    for (int64_t i = 1; i < n; i++) {
        if (std::fabs(dy[(size_t)i]) >= maxmax) {
            bigjump[(size_t)i] = 1;
            bigjump[(size_t)(i - 1)] = 1;
        }
    }

    std::vector<uint8_t> cand((size_t)n);
    for (int64_t i = 0; i < n; i++) cand[(size_t)i] = bigjump[(size_t)i];
    // 去掉首尾各 3 点 (边界不可靠)
    for (int64_t i = 0; i < 3 && i < n; i++) cand[(size_t)i] = 0;
    for (int64_t i = std::max<int64_t>(n - 3, 0); i < n; i++) cand[(size_t)i] = 0;

    if (P.dy_required) {
        for (int64_t i = 0; i < n; i++) {
            if (!ody[(size_t)i]) cand[(size_t)i] = 0;
        }
    }
    if (P.steady_gate) {
        for (int64_t i = 0; i < n; i++) {
            if (std::fabs(mu_dy[(size_t)i]) > std::fabs(mu_y[(size_t)i]) / 10.0) {
                cand[(size_t)i] = 0;
            }
        }
    }

    hits.clear();
    for (int64_t i = 0; i < n; i++) {
        const int votes = (oy[(size_t)i] ? 1 : 0) + (ody[(size_t)i] ? 1 : 0) + (oddy[(size_t)i] ? 1 : 0);
        if (cand[(size_t)i] && votes >= 2) hits.push_back(i);
    }

    int half = w / 2;
    if (half < 2) half = 2;
    merge_events(hits, half, n, spans);

    for (size_t t = 0; t < spans.size(); t++) {
        const int64_t s0 = spans[t].first;
        const int64_t e0 = spans[t].second;
        double z = 0.0;
        for (int64_t i = s0; i < e0; i++) {
            const double zy  = std::fabs(x[(size_t)i]   - mu_y[(size_t)i])   / (sd_y[(size_t)i]   + 1e-12);
            const double zdy = std::fabs(dy[(size_t)i]  - mu_dy[(size_t)i])  / (sd_dy[(size_t)i]  + 1e-12);
            const double zdd = std::fabs(ddy[(size_t)i] - mu_ddy[(size_t)i]) / (sd_ddy[(size_t)i] + 1e-12);
            const double t3  = std::max(zy, std::max(zdy, zdd));
            if (t3 > z) z = t3;
        }
        events.push_back({LABEL_P1, s0, e0, conf_weibull(z)});
    }
}



// =============================================================================
// NativeApi.DetectAudioPOP — 多声道 PCM 缓冲区的杂音(POP)检测
// =============================================================================
//   Map<String, ArrayList<Float>> DetectAudioPOP(byte[] pcm, int off, int len,
//                                                int sr, int ch, int bw)
//
//   pcm : 原始 PCM 字节 (little-endian, 交错多声道)
//   off : 起始字节偏移        len : 有效字节长度
//   sr  : 采样率(Hz)          ch  : 声道数
//   bw  : 每样本字节数 (2=16bit / 3=24bit / 4=32bit 有符号整型)
//
//   返回列式事件表, 4 条等长列表, 第 i 个元素是第 i 条事件:
//     "label" : 0=CutOFF 1=M1 2=M2 3=P1
//     "start" : 起始时间(秒)    "end" : 结束时间(秒)    "conf" : 置信度 [0,1]
//
//   多声道时逐声道检测后, 同标签 5ms 内的事件跨声道合并(与 AudioQualityDet_strict
//   的 detect_file 一致, 最多处理前 16 声道)。
//   入参非法(off<0 / len<=0 / sr<=0 / bw∉{2,3,4})返回含 4 个空列表的 Map;
//   off/len 超出数组范围按实际长度裁剪; ch<=0 回退单声道; pcm == null 返回 null。
// =============================================================================

namespace {

// 将交错 PCM 的第 target_ch 声道解成归一化 [-1,1] 样本
void decode_pcm(const uint8_t* raw, int64_t frames, int ch, int bw, int target_ch,
                std::vector<double>& out) {
    out.resize((size_t)frames);
    const int64_t stride = (int64_t)ch * bw;
    const uint8_t* p = raw + (int64_t)target_ch * bw;

    if (bw == 2) {
        const double norm = 1.0 / 32768.0;
        for (int64_t i = 0; i < frames; i++, p += stride) {
            int32_t v = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8));
            if (v & 0x8000) v -= 0x10000;                  // 16bit 符号扩展
            out[(size_t)i] = (double)v * norm;
        }
    } else if (bw == 3) {
        const double norm = 1.0 / 8388608.0;
        for (int64_t i = 0; i < frames; i++, p += stride) {
            int32_t v = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16));
            if (v & 0x800000) v -= 0x1000000;              // 24bit 符号扩展
            out[(size_t)i] = (double)v * norm;
        }
    } else {                                               // bw == 4
        const double norm = 1.0 / 2147483648.0;
        for (int64_t i = 0; i < frames; i++, p += stride) {
            int32_t v = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8)
                                  | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
            out[(size_t)i] = (double)v * norm;
        }
    }
}

// 跨声道/跨事件的同标签合并: 5ms 内相邻事件并成一条 (同 Python detect_file)
struct PopEvent {
    int    label;
    double t0, t1, conf;
};

void merge_cross_channel(std::vector<PopEvent>& ev) {
    std::sort(ev.begin(), ev.end(), [](const PopEvent& a, const PopEvent& b) {
        return (a.t0 != b.t0) ? (a.t0 < b.t0) : (a.label < b.label);
    });
    std::vector<PopEvent> merged;
    merged.reserve(ev.size());
    for (size_t i = 0; i < ev.size(); i++) {
        if (!merged.empty()
            && merged.back().label == ev[i].label
            && ev[i].t0 - merged.back().t1 < 0.005) {
            if (ev[i].t1 > merged.back().t1) merged.back().t1 = ev[i].t1;
            if (ev[i].conf > merged.back().conf) merged.back().conf = ev[i].conf;
        } else {
            merged.push_back(ev[i]);
        }
    }
    ev.swap(merged);
}

}  // namespace

extern "C"
JNIEXPORT jobject JNICALL
Java_com_mi_btusbheadset_NativeApi_DetectAudioPOP(JNIEnv *env, jclass, jbyteArray pcm,
                                                  jint off, jint len, jint sr, jint ch,
                                                  jint bw/*每样本字节数: 2/3/4*/) {
    if (pcm == nullptr) return nullptr;

    // ---- java.util.HashMap<String, ArrayList<Float>> ----
    jclass map_cls = env->FindClass("java/util/HashMap");
    jclass list_cls = env->FindClass("java/util/ArrayList");
    jclass float_cls = env->FindClass("java/lang/Float");
    if (map_cls == nullptr || list_cls == nullptr || float_cls == nullptr) return nullptr;

    jmethodID map_ctor = env->GetMethodID(map_cls, "<init>", "()V");
    jmethodID map_put = env->GetMethodID(map_cls, "put",
            "(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;");
    jmethodID list_ctor = env->GetMethodID(list_cls, "<init>", "()V");
    jmethodID list_add = env->GetMethodID(list_cls, "add", "(Ljava/lang/Object;)Z");
    jmethodID f_value = env->GetStaticMethodID(float_cls, "valueOf", "(F)Ljava/lang/Float;");
    if (map_ctor == nullptr || map_put == nullptr || list_ctor == nullptr
        || list_add == nullptr || f_value == nullptr) {
        return nullptr;
    }

    jobject map = env->NewObject(map_cls, map_ctor);
    if (map == nullptr) return nullptr;

    static const char* kKeys[4] = {"label", "start", "end", "conf"};
    jobject cols[4] = {nullptr, nullptr, nullptr, nullptr};
    for (int i = 0; i < 4; i++) {
        cols[i] = env->NewObject(list_cls, list_ctor);
        if (cols[i] == nullptr) return nullptr;
        jstring k = env->NewStringUTF(kKeys[i]);
        if (k == nullptr) return nullptr;
        env->CallObjectMethod(map, map_put, k, cols[i]);
        env->DeleteLocalRef(k);
    }

    // ---- 入参校验/裁剪 ----
    // 明显非法 -> 空表; 仅 off/len 超出数组范围时按实际长度裁剪
    const jsize arr_len = env->GetArrayLength(pcm);
    const int nch = (ch >= 1) ? ch : 1;                    // ch<=0 回退单声道(同 PcmStats)
    if (off < 0 || len <= 0 || sr <= 0 || (bw != 2 && bw != 3 && bw != 4)) {
        return map;
    }
    int64_t o = off;
    int64_t l = len;
    if (o > arr_len) o = arr_len;
    if (o + l > arr_len) l = arr_len - o;

    const int64_t frame_bytes = (int64_t)nch * bw;
    const int64_t frames = l / frame_bytes;
    if (frames <= 0) return map;

    jbyte* raw = env->GetByteArrayElements(pcm, nullptr);
    if (raw == nullptr) return map;
    const uint8_t* base = (const uint8_t*)raw + o;

    // ---- 逐声道检测 ----
    const int max_ch = (nch < 16) ? nch : 16;              // 与 Python detect_file 一致
    std::vector<PopEvent> all;
    std::vector<double> chbuf;
    for (int c = 0; c < max_ch; c++) {
        decode_pcm(base, frames, nch, bw, c, chbuf);
        std::vector<AudioEvent> ev;
        detect_channel(chbuf.data(), frames, sr, DetectParams(), ev);
        for (size_t i = 0; i < ev.size(); i++) {
            PopEvent e;
            e.label = ev[i].label;
            e.t0 = (double)ev[i].start / (double)sr;
            e.t1 = (double)ev[i].end / (double)sr;
            e.conf = ev[i].conf;
            all.push_back(e);
        }
    }
    env->ReleaseByteArrayElements(pcm, raw, JNI_ABORT);

    merge_cross_channel(all);

    // ---- 填列: label / start / end / conf ----
    for (size_t i = 0; i < all.size(); i++) {
        const float vals[4] = {
                (float)all[i].label, (float)all[i].t0, (float)all[i].t1, (float)all[i].conf};
        for (int c = 0; c < 4; c++) {
            jobject f = env->CallStaticObjectMethod(float_cls, f_value, (jfloat)vals[c]);
            if (f == nullptr) return map;
            env->CallBooleanMethod(cols[c], list_add, f);
            env->DeleteLocalRef(f);
        }
    }
    return map;
}
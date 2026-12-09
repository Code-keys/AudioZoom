/**
 * AGC / AGC_DRC (Dynamic Range Compression) — float32 / int32 版
 *
 * ┌─ 数据格式 ─────────────────────────────────────────────────────────────────┐
 * │  WAV I/O:   int32_t 原始 PCM 样本（兼容 16/24/32-bit）                       │
 * │  DSP 处理:  float (32-bit) 归一化样本 + 全部中间变量                          │
 * │  无 double:  所有浮点常量带 f 后缀，math 函数用 *f 变体                        │
 * └─────────────────────────────────────────────────────────────────────────────┘
 *
 * ┌─ 核心逻辑 ──────────────────────────────────────────────────────────────────┐
 * │  电平检测：RMS平滑计算信号幅度，避免瞬态波动导致的增益抖动                    │
 * │  Soft Knee：在阈值附近（±knee_width/2）平滑过渡增益曲线，减少听觉突变感        │
 * │  Attack/Release：指数平滑，快速抑制喷麦，缓慢恢复增益                          │
 * │  噪声门/向下扩展：低于gate_threshold的信号只减不增，抵消makeup避免抬底噪       │
 * │  输出限幅：最终输出限制在[-1, 1]范围，防止削波失真                             │
 * └─────────────────────────────────────────────────────────────────────────────┘
 *
 * 编译:  gcc -O2 -std=c99 -Wall -o agc_process agc_process.c -lm
 * 运行:  ./agc_process <input.wav> [output.wav]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
// ─────────────────────────────────────────────────────────────────────────────
// AGC_DRC — 动态范围压缩器（float32 核心）
// ─────────────────────────────────────────────────────────────────────────────
#include "agc_process.h"
/**
 * 初始化 AGC_DRC 参数（与 Python 版完全一致，float32 精度）
 */
void agc_drc_init(AGC_DRC *d,
                     float threshold, float ratio,
                     float attack, float release,
                     float knee_width, float makeup_gain,
                     float rms_alpha, int sample_rate,
                     float gate_threshold, float gate_ratio)
{
    d->threshold      = powf(10.0f, threshold / 20.0f);
    d->ratio          = ratio;
    d->knee_width     = knee_width;
    d->makeup_gain    = powf(10.0f, makeup_gain / 20.0f);
    d->makeup_db      = makeup_gain;
    d->rms_alpha      = rms_alpha;

    d->gate_threshold = powf(10.0f, gate_threshold / 20.0f);
    d->gate_ratio     = gate_ratio;

    d->attack_coeff   = expf(-1.0f / (attack  * (float)sample_rate));
    d->release_coeff  = expf(-1.0f / (release * (float)sample_rate));
}

/**
 * 逐样本处理：RMS检测 → 目标增益 → Attack/Release → Makeup → 限幅
 */
void agc_drc_process(const AGC_DRC *d, const float *signal, float *output, size_t n) {
    float rms  = 0.0f;
    float gain = 1.0f;

    for (size_t i = 0; i < n; ++i) {
        float x = signal[i];

        // ── 1. RMS平滑 ──
        rms = (1.0f - d->rms_alpha) * rms + d->rms_alpha * x * x;
        float amplitude = sqrtf(rms);

        // ── 2. 目标增益（dB域）──
        float gate_over_db = 20.0f * log10f(amplitude / d->gate_threshold + 1e-10f);

        float target_gain_db;
        if (gate_over_db < 0.0f && d->gate_ratio > 1.0f) {
            // 低于噪声门限：向下扩展 + 抵消 makeup
            target_gain_db = gate_over_db * (1.0f - 1.0f / d->gate_ratio) - d->makeup_db;
        } else {
            float over_db = 20.0f * log10f(amplitude / d->threshold + 1e-10f);
            if (over_db < -d->knee_width / 2.0f) {
                target_gain_db = 0.0f;
            } else if (over_db > d->knee_width / 2.0f) {
                target_gain_db = -(over_db * (1.0f - 1.0f / d->ratio));
            } else {
                target_gain_db = -(over_db * (1.0f - 1.0f / d->ratio))
                                 * (over_db + d->knee_width / 2.0f) / d->knee_width;
            }
        }

        float target_gain_linear = powf(10.0f, target_gain_db / 20.0f);

        // ── 3. Attack / Release ──
        if (target_gain_linear < gain) {
            gain = d->attack_coeff * gain + (1.0f - d->attack_coeff) * target_gain_linear;
        } else {
            gain = d->release_coeff * gain + (1.0f - d->release_coeff) * target_gain_linear;
        }

        // ── 4. Makeup + 限幅 ──
        float out = x * gain * d->makeup_gain;
        output[i] = fmaxf(-1.0f, fminf(1.0f, out));
    }
}










// ─────────────────────────────────────────────────────────────────────────────
// main
//      WAV I/O — int32_t 原始样本 + float 归一化，自包含实现
// ─────────────────────────────────────────────────────────────────────────────

typedef struct {
    uint32_t  sample_rate;
    uint16_t  num_channels;
    uint16_t  bits_per_sample;
    float    *mic;          // ch0，归一化到 [-1, 1]
    float    *ref;          // ch1，归一化到 [-1, 1]（单声道时为 NULL）
    size_t    num_samples;
} WavData;

static void wav_free(WavData *w) {
    free(w->mic);
    free(w->ref);
    w->mic = NULL;
    w->ref = NULL;
    w->num_samples = 0;
}

/**
 * 读取 PCM WAV 文件（16/24/32-bit 整数），统一转成 float [-1, 1]。
 */
static int load_wav(const char *path, WavData *out) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "无法打开文件: %s\n", path); return -1; }

    // ── RIFF 头 ──
    char riff[4];
    if (fread(riff, 1, 4, f) != 4 || memcmp(riff, "RIFF", 4) != 0) {
        fprintf(stderr, "不是 RIFF 文件\n"); fclose(f); return -1;
    }
    uint32_t riff_size;
    if (fread(&riff_size, 4, 1, f) != 1) { fclose(f); return -1; }

    char wave[4];
    if (fread(wave, 1, 4, f) != 4 || memcmp(wave, "WAVE", 4) != 0) {
        fprintf(stderr, "不是 WAVE 文件\n"); fclose(f); return -1;
    }

    // ── 遍历 chunk，解析 fmt 和 data ──
    uint16_t audio_format = 0, num_channels = 0, bits_per_sample = 0;
    uint32_t sample_rate = 0;
    int32_t *raw = NULL;
    size_t   raw_count = 0;   // 样本总数（跨所有通道）

    while (!feof(f) && !raw) {
        char chunk_id[4];
        if (fread(chunk_id, 1, 4, f) != 4) break;

        uint32_t chunk_size;
        if (fread(&chunk_size, 4, 1, f) != 1) break;

        if (memcmp(chunk_id, "fmt ", 4) == 0) {
            if (fread(&audio_format,    2, 1, f) != 1) break;
            if (fread(&num_channels,    2, 1, f) != 1) break;
            if (fread(&sample_rate,     4, 1, f) != 1) break;
            uint32_t tmp32; uint16_t tmp16;
            if (fread(&tmp32, 4, 1, f) != 1) break;
            if (fread(&tmp16, 2, 1, f) != 1) break;
            if (fread(&bits_per_sample, 2, 1, f) != 1) break;
            if (chunk_size > 16) fseek(f, chunk_size - 16, SEEK_CUR);
        }
        else if (memcmp(chunk_id, "data", 4) == 0) {
            // 每个样本按实际位宽读入，统一存 int32_t
            int bytes_per_sample = bits_per_sample / 8;
            raw_count = chunk_size / bytes_per_sample;
            raw = (int32_t *)calloc(raw_count, sizeof(int32_t));
            if (!raw) { fprintf(stderr, "内存分配失败\n"); fclose(f); return -1; }

            // 按位宽逐样本读入 → int32_t
            for (size_t i = 0; i < raw_count; ++i) {
                switch (bytes_per_sample) {
                    case 2: {  // 16-bit
                        int16_t s;
                        if (fread(&s, 2, 1, f) != 1) { /* pad */ }
                        raw[i] = (int32_t)s << 16;   // 扩展到 32-bit 对齐
                        break;
                    }
                    case 3: {  // 24-bit
                        uint8_t b[3];
                        if (fread(b, 1, 3, f) != 3) { /* pad */ }
                        int32_t s = (int32_t)((b[2] << 24) | (b[1] << 16) | (b[0] << 8));
                        raw[i] = s;
                        break;
                    }
                    case 4: {  // 32-bit
                        int32_t s;
                        if (fread(&s, 4, 1, f) != 1) { /* pad */ }
                        raw[i] = s;
                        break;
                    }
                    default:
                        fprintf(stderr, "不支持的位宽: %d\n", bits_per_sample);
                        free(raw); fclose(f); return -1;
                }
            }
            break;
        }
        else {
            fseek(f, chunk_size + (chunk_size & 1), SEEK_CUR);
        }
    }

    fclose(f);

    if (audio_format != 1) {
        fprintf(stderr, "仅支持 PCM (format=1)，实际 format=%d\n", audio_format);
        free(raw); return -1;
    }
    if (!raw || raw_count == 0) {
        fprintf(stderr, "未找到 data chunk\n"); free(raw); return -1;
    }

    out->sample_rate     = sample_rate;
    out->num_channels    = num_channels;
    out->bits_per_sample = bits_per_sample;
    size_t frames = raw_count / num_channels;
    out->num_samples = frames;

    out->mic = (float *)malloc(frames * sizeof(float));
    out->ref = (num_channels >= 2) ? (float *)malloc(frames * sizeof(float)) : NULL;

    // 归一化到 [-1, 1]：int32 对齐后除以 2^31
    const float inv_scale = 1.0f / 2147483648.0f;  // 1 / 2^31
    for (size_t i = 0; i < frames; ++i) {
        out->mic[i] = (float)raw[i * num_channels] * inv_scale;
        if (num_channels >= 2)
            out->ref[i] = (float)raw[i * num_channels + 1] * inv_scale;
    }

    free(raw);
    return 0;
}

/**
 * 写入单声道 16-bit PCM WAV 文件。
 */
static int save_wav(const char *path, const float *samples, size_t count, uint32_t sample_rate) {
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "无法写入文件: %s\n", path); return -1; }

    uint32_t data_bytes = (uint32_t)(count * 2);
    uint32_t byte_rate  = sample_rate * 2;
    uint16_t block_align = 2;

    fwrite("RIFF", 1, 4, f);
    uint32_t v32 = 36 + data_bytes;  fwrite(&v32, 4, 1, f);
    fwrite("WAVE", 1, 4, f);
    fwrite("fmt ", 1, 4, f);
    v32 = 16;  fwrite(&v32, 4, 1, f);
    uint16_t v16 = 1;   fwrite(&v16, 2, 1, f);  // PCM
    v16 = 1;            fwrite(&v16, 2, 1, f);  // mono
    v32 = sample_rate;  fwrite(&v32, 4, 1, f);
    v32 = byte_rate;    fwrite(&v32, 4, 1, f);
    v16 = block_align;  fwrite(&v16, 2, 1, f);
    v16 = 16;           fwrite(&v16, 2, 1, f);
    fwrite("data", 1, 4, f);
    v32 = data_bytes;   fwrite(&v32, 4, 1, f);

    for (size_t i = 0; i < count; ++i) {
        float s = samples[i] * 32768.0f;
        int32_t q = (int32_t)lroundf(s);
        if (q >  32767) q =  32767;
        if (q < -32768) q = -32768;
        int16_t q16 = (int16_t)q;
        fwrite(&q16, 2, 1, f);
    }

    fclose(f);
    return 0;
}

int agc_drc_main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "用法: %s <input.wav> [output.wav]\n", argv[0]);
        return 1;
    }

    const char *input_path  = argv[1];
    const char *output_path = (argc >= 3) ? argv[2] : "output_drc.wav";

    printf("[INFO] 处理文件: %s\n", input_path);

    WavData wav = {0};
    if (load_wav(input_path, &wav) != 0) return 1;

    printf("[INFO] 读取完毕: %zu samples, %u Hz, %u-bit, %.2f s\n",
           wav.num_samples, wav.sample_rate, wav.bits_per_sample,
           (float)wav.num_samples / (float)wav.sample_rate);

    // AGC 配置（与 Python 版 __main__ 一致）
    AGC_DRC drc;
    agc_drc_init(&drc,
             -15.0f,    // threshold (dBFS)
             20.0f,     // ratio
             0.002f,    // attack (s)
             0.05f,     // release (s)
             3.0f,      // knee_width (dB)
             10.0f,     // makeup_gain (dB)
             0.05f,     // rms_alpha
             (int)wav.sample_rate,
             -45.0f,    // gate_threshold (dBFS)
             4.0f);     // gate_ratio

    float *output = (float *)malloc(wav.num_samples * sizeof(float));
    agc_drc_process(&drc, wav.mic, output, wav.num_samples);

    if (save_wav(output_path, output, wav.num_samples, wav.sample_rate) != 0) {
        free(output); wav_free(&wav); return 1;
    }
    printf("[INFO] 输出文件: %s\n", output_path);

    free(output);
    wav_free(&wav);
    return 0;
}

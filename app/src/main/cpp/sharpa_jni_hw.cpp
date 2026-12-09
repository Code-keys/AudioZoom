#define TAG "XCX JNI-HW: "
#include "utils.h"

#include <jni.h>
#include <chrono>
#include <stdlib.h>
#include <string.h>

extern "C"
{
    int*  audioread_wav(const char *file_path, char* data);
}

extern "C"
JNIEXPORT jbyteArray JNICALL
Java_com_mi_kws_1system_Utils_getAudioWaveHdr(JNIEnv *env, jclass clazz, jstring s, jintArray jfm)
{
    const char* wav = env->GetStringUTFChars(s, nullptr);
    jint*   fm = env->GetIntArrayElements(jfm, 0);
    jbyteArray jbArray = nullptr;
    int* fmt = audioread_wav(wav, nullptr);
    if (fmt)
    {
        fm[0] = fmt[0];fm[1] = fmt[1];fm[2] = fmt[2]; fm[3] = fmt[3];
        jbArray = env->NewByteArray(fmt[3]);
        jbyte *   buff = env->GetByteArrayElements(jbArray, 0);
        audioread_wav(wav, (char*) buff);
        env->ReleaseByteArrayElements(jbArray, buff, 0);
    }
    env->ReleaseStringUTFChars(s, wav);
    env->ReleaseIntArrayElements(jfm, fm, 0);

    return jbArray;
}

extern "C"
{
    enum {
        LOW_PASS = 0,
        HIGH_PASS,
        BANK_PASS,
        ALL_PASS_0_5,
        ALL_PASS_1,
        ALL_PASS_2,
        ALL_PASS_3,
        POINT_ALLPASS,
        LR_ALLPASS
    };
    void* iir_init(int, int, double, double, double);
    int   iir_infer(int tpe, float*, int sz);
    void  iir_reset();

    int main_blink( void );
};

extern "C"
JNIEXPORT void JNICALL
Java_com_mi_kws_1system_Utils_globalInit(JNIEnv *env, jclass clazz) {
    TIME_EVAL_START
    __android_log_print(ANDROID_LOG_DEBUG, TAG, "CX2CN %d", 0);
    TIME_EVAL_END("Java_com_mi_kws1_system_AlgoJNI_globalInit")

//    ALOGD("globalInit: LOW  %p ", iir_init(4, 48000, 200, 0));
//    ALOGD("globalInit: HIGH %p ", iir_init(4, 48000, 0, 900));
//    ALOGD("globalInit: BANK %p ", iir_init(4, 48000, 20, 20000));
//    ALOGD("globalInit: BANK %p ", iir_init(4, 48000, 0, 0));

    //IIR 全通滤波器： 实现左右方位感，人的最大 ITD 约为 0.6ms（600μs）。为了产生明显的定位效果，0.2ms + 48KHz。d ≈ tan(2 * π * τ * Fs) ≈ tan(2 * π * 0.0002 * 48000) ≈ tan(6.03) ≈ -0.291

    //IIR 低通滤波器：实现距离感
    //  近距离（如 1 米）：几乎不需要滤波，或使用一个非常高的截止频率（如 15kHz）。
    //  中距离（如 10 米）：需要适度的高频衰减，设置一个中等的截止频率，例如 8kHz。
    //  远距离（如 50 米）：需要大量的高频衰减，设置一个较低的截止频率，例如 3kHz。

}

extern "C"
JNIEXPORT jboolean JNICALL
Java_com_mi_kws_1system_Utils_mfc(JNIEnv *env, jclass thiz, jbyteArray source, jfloatArray dest,
                                  jint sz_in, jint bw) {
    jbyte  * src = env->GetByteArrayElements(source, nullptr);
    jfloat * dst = env->GetFloatArrayElements(dest, nullptr);
    memset(dst, 0, sz_in);
    switch (bw) {
        case 2:{
            int16_t * srcc = (int16_t*) src;
            for(int i=0; i < sz_in/bw ;i++) {
                dst[i] = srcc[i] / 32768.0;
            }
        }; break;
        case 4:{
            int32_t * srcc = (int32_t*) src;
            for(int i=0; i < sz_in/bw; i++) {
                dst[i] = srcc[i] / 2147483647.0;
            }
        }; break;
        default: break;
    }

//    static FILE* fp = fopen("/storage/emulated/0/Android/data/com.mi.kws_system/cache/TASK_TUNIING-MIC-FP32-mfc.pcm", "ab+");
//    if (fp) fwrite(dst, sz_in/bw, 4, fp);

    env->ReleaseByteArrayElements(source, src, 0);
    env->ReleaseFloatArrayElements(dest,  dst, 0);
    return true;
}


extern "C" int stft(float *signal, float *stft, int sz, int fft_len, int hop_len);
extern "C" int kiss_stft(float *signal, float *stft, int sz, int fft_len, int hop_len);

extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_Utils_stft(JNIEnv *env, jclass clazz, jfloatArray source,
                                   jint sz, jfloatArray ffts, jint win, jint hop){
    jfloat * src = env->GetFloatArrayElements(source, nullptr);
    jfloat * dst = env->GetFloatArrayElements(ffts, nullptr);

    iir_infer(BANK_PASS, src, sz);

    ALOGD("Java_com_mi_kws_1system_Utils_stft %p %p %d %d %dX", src, dst, sz, win, win);

    memset(dst, 0, sz * 4);
//    int ret = stft(src, dst, sz, win, hop);
    int ret = kiss_stft(src, dst, sz, win, win);

    env->ReleaseFloatArrayElements(source, src, 0);
    env->ReleaseFloatArrayElements(ffts,  dst, 0);

    return ret;
}

extern "C"
{
    static void* global_hdr[ 80 ];            // 空间音频的HRIR 滤波器组
    static int location = 10;                // 空间音频的方位
    void* binauralizer_create(const char *hrir_calib_path, int block);
    void binauralizer_process_conv1d(void *hdr, const float *in_block, float *out_block, int frames); // #ifdef USING_CONV1D
    void binauralizer_process_stftistft(void *hdr, const float *in_block, float *out_block, int frames);
    void binauralizer_process_fftifft(void *hdr, const float *in_block, float *out_block, int frames);

    // 采用 M/S 编码算法来实现 “沉浸声” 效果。这是目前最可靠、效果最好的方法。
    static float deep_degree = 0.0;         // 沉浸声的参数
    void mid_side_coding(float* samples, int sz, float degree)
    {
        for (int i = 0; i < sz; i+=2)
        {
            float L = samples[ i ], R = samples[i+1];
            double Mid = (L+R)/2.0, Side = (L-R) / 2.0;
            double nSide = degree * Side;
            samples[ i ] = Mid + nSide;
            samples[i+1] = Mid - nSide;
        }
    };
}

extern "C"
JNIEXPORT long JNICALL
Java_com_mi_kws_1system_algoes_audio_1effects_initHrirCalibs(JNIEnv *env, jclass clazz, jstring path, int locIdx, int block_sz)
{
    const char* name = env->GetStringUTFChars(path, 0);
    if ( locIdx <= 70 and locIdx >= 0 )
        global_hdr[ locIdx ] = global_hdr[ 70 - locIdx ] = binauralizer_create(name, block_sz);

    ALOGD("initHrirCalibs: %p,          using %s,  location is (%d)", global_hdr[ locIdx ], name, locIdx);
    env->ReleaseStringUTFChars(path, name);
    return (long) global_hdr;
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mi_kws_1system_algoes_audio_1effects_initEffectByUUID(JNIEnv *env, jclass clazz, jstring effect_uuid)
{
    const char* name = env->GetStringUTFChars(effect_uuid, 0);

    ALOGD("initEffectByUUID: '%s' enter", name);

    if (!strcmp(name, "空间音频"))
    {
        ALOGD("initEffectByUUID: 空间音频 at other ways", "");
    }
    if (!strcmp(name, "低音点增强"))
    {
        ALOGD("initEffectByUUID: 低音点增强 POINT_ALLPASS %p ", iir_init(POINT_ALLPASS, 4, 48000, 150, 9.0));
    }
    if (!strcmp(name, "沉浸声"))
    {
        deep_degree = 7.0;
        ALOGD("initEffectByUUID: 沉浸声 deep_degree  %f ", deep_degree);
    }
    env->ReleaseStringUTFChars(effect_uuid, name);
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mi_kws_1system_algoes_audio_1effects_applyEffectByUUID(JNIEnv *env, jclass clazz, jstring effect_uuid,
                                                jbyteArray jsink_buffer, jint diff, jintArray fmts1,
                                                jbyteArray jeffect_buffer, jint sz, jintArray fmts2)
{
    TIME_EVAL_START

    const char* name = env->GetStringUTFChars(effect_uuid, 0);
    jint * fmt1 = env->GetIntArrayElements(fmts1, 0);
    jbyte * sink_buf = env->GetByteArrayElements(jsink_buffer, 0);
    jbyte * effect_buf = env->GetByteArrayElements(jeffect_buffer, 0);
//    jint * fmt2 = env->GetIntArrayElements(fmts2, 0);

    int sr = fmt1[0], chs = fmt1[1], bw = fmt1[2], N = sz / fmt1[2];
    ALOGD("applyEffectByUUID Enter:  %d %d %d %d", sr, bw, chs, N);

    float temp_buffer[ N ];

    switch ( bw ) {
        case 2:{
            auto * srcc = (int16_t*) (sink_buf + diff);
            for(int ch=0; ch < chs; ch++)
                for(int i=0; i < N / chs; i++)
                {
                    temp_buffer[chs * i + ch] = srcc[ chs * i + ch ] / 32768.0;
                }
        }; break;
        case 4:{
            auto * srcc = (int32_t*) (sink_buf + diff);
            for(int ch=0; ch < chs; ch++)
                for(int i=0; i < N / chs; i++)
                {
                    temp_buffer[chs * i + ch] = srcc[ chs * i + ch ] / 2147483647.0;
                }
        }; break;
        default:
            break;
    }

    if (!strcmp(name, "沉浸声"))
    {
        // // 采用 M/S 编码算法来实现 “沉浸声” 效果。这是目前最可靠、效果最好的方法。
//        static uint8_t rond = 0; rond++;
//        float degree = 1.0f + (rond % 48) / 8.0f;
//        ALOGD("changeEffectPercent: 沉浸声 to %d      %f", rond, degree);
        mid_side_coding(temp_buffer, N, deep_degree);
    }
    else if (!strcmp(name, "空间音频"))
    {   // 进阶 3D 空间音频（基于 HRTF，真实方位感）// HRIR数据集《多系列滤波器》
        static float* pre_cache = new float[2 * N];
        memcpy(pre_cache, pre_cache + N, N * 4 );
        memcpy(pre_cache + N, temp_buffer, N * 4 );

        ALOGD("binauralizer_process: 空间音频  %d, %p -> %d",N,  global_hdr[location % 36], 5  *  location);

        binauralizer_process_fftifft(global_hdr[location % 36], pre_cache+N, temp_buffer, N / 2);
    }
    else if (!strcmp(name, "低音点增强"))
    {
        iir_infer(POINT_ALLPASS, temp_buffer, N);
    }

    switch ( bw ) {
        case 2:{
            auto * dst_buf = (int16_t*) effect_buf;
            for(int i=0; i < N ;i++) {
                dst_buf[i] = temp_buffer[i] * 32768.0;
            }
        }; break;
        case 4:{
            auto * dst_buf = (int32_t*) effect_buf;
            for(int i=0; i < N; i++) {
                dst_buf[i] = temp_buffer[i] * 2147483647.0;
            }
        }; break;
        default:
            memcpy( effect_buf, sink_buf, sz);
            break;
    }

    env->ReleaseByteArrayElements(jsink_buffer, const_cast<jbyte *>(sink_buf), 0);
    env->ReleaseByteArrayElements(jeffect_buffer, effect_buf, 0);
    env->ReleaseIntArrayElements( fmts1, fmt1, 0);
//    env->ReleaseIntArrayElements(fmts2, fmt2, 0);

    TIME_EVAL_END("Java_com_mi_kws_1system_algoes_audio_1effects_applyEffectByUUID")
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mi_kws_1system_algoes_audio_1effects_changeEffectPercent(JNIEnv *env, jclass clazz, jstring uuid, jfloat v)
{
    const char* name = env->GetStringUTFChars(uuid, 0);

    if (!strcmp(name, "低音点增强"))
    {
        ALOGD("changeEffectPercent: 低音增强 to x=%d    %p", int(v * 48000 / 2), iir_init(POINT_ALLPASS, 4, 48000, int(v * 48000 / 2), 12.0));
    }
    if (!strcmp(name, "沉浸声"))
    {
        deep_degree = 7.0f * v;
        ALOGD("changeEffectPercent: 沉浸声 to %f", deep_degree);
    }
    if(!strcmp(name, "空间音频")){
        location = int(72 * v);
        ALOGD("changeEffectPercent: 空间音频 to %d", location);
    }
    env->ReleaseStringUTFChars(uuid, name);
}



#include <audiopop_s32/detect_zero_padding_signal.h>
extern "C"
JNIEXPORT void JNICALL
Java_com_mi_kws_1system_algoes_tunning_1system_audioQualityDet(JNIEnv *env, jclass clazz,
    jstring wav_path, jfloat arg)
{
    const char* name = env->GetStringUTFChars(wav_path, 0);
    ALOGD("audioQualityDet:  %s", name);

    int nums = audio_zero_pad_detect_plugin_demo(name);
    ALOGD("audioQualityDet: Found %d", nums);

    env->ReleaseStringUTFChars(wav_path, name);
}

#include "speechenhance/deepfilternet.h"

extern "C"{

#include "aec/webrtc_aec.h"
#include "anc/webrtc_ns.h"
#include "agc/webrtc_agc.h"
#include "vad/webrtc_vad.h"
#include "anc/webrtc_ns_s16.h"

#include "beam/anc_beam.h"
#include "doa/doa_fftw3.h"
#include "agc/agc_process.h"

static void* aec_hdr = nullptr;
static void* anc_hdr = nullptr;
static void* agc_hdr = nullptr;
enum  {
    TYPE_CUSTOM = 0x0,
    TYPE_WEBRTC = 0x1,
    TYPE_OTHER1 = 0x2,
    TYPE_OTHER2 = 0x3,
    TYPE_OTHER3 = 0x4,

    EN_VAD = 0x1 << 8,
    EN_AEC = 0x1 << 9,
    EN_ANC = 0x1 << 10,
    EN_AGC = 0x1 << 11,
};}
extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_tunning_1system_audio_1AAA(JNIEnv *env, jclass clazz,
                                                          jint type_3A,
                                                          jfloatArray data1, jint sz1,
                                                          jfloatArray data2, jint sz2)
{
    float * source_buf = env->GetFloatArrayElements(data1, nullptr);
    float * sink_buf = env->GetFloatArrayElements(data2,   nullptr);

    memcpy(sink_buf, source_buf, sz1 * sizeof(float));
    int main_type = type_3A >> 8 << 8, sub_type = type_3A & 0xF;
    ALOGD("audio_1AAA  main_type=%d,    main_type=%d,    %d", main_type, sub_type,  sz1);

    if (main_type & EN_AEC){
        switch (sub_type) {
            case TYPE_CUSTOM:{

            }break;
            case TYPE_WEBRTC:{
                int samp_per_ch = sz1 / 2;  memset(sink_buf, 0, sz1 * sizeof(float));
                float *d = (float *) malloc(samp_per_ch * sizeof(float)); /* MIC */
                float *x = (float *) malloc(samp_per_ch * sizeof(float)); /* PA/EC */
                for (int i = 0; i < samp_per_ch; i++) { /* ch0 = MIC */ /* ch1 = PA/EC */
                    d[i] = source_buf[i * 2] * 10;      x[i] = source_buf[i * 2 + 1] * 10;
                }
                int delay = 0, out_len;
                if (!aec_hdr)       aec_hdr = webrtc_aec_create(16000, WAEC_NLP_AGGRESSIVE, 0);
                out_len     =       webrtc_aec_process((WebRTCAEC *) aec_hdr, x, d,
                                                       samp_per_ch, samp_per_ch, sink_buf, &delay);
                ALOGD("  延迟: %d samples (%.1f ms)\n", delay, (float) delay / 16);
            }break;
            default:{
            }break;
        }
    }

    if (main_type & EN_ANC){
        switch (sub_type) {
            case TYPE_CUSTOM:{
                if(anc_hdr == nullptr)  anc_hdr = iir_init(LOW_PASS, 4, 16000, 20, 0);
                else                    iir_infer(LOW_PASS, sink_buf, sz1);
            }break;
            case TYPE_WEBRTC:{
                auto* hdr = (WebRtcNs*) anc_hdr;
                int block_len = (16000 == 8000) ? 80 : 160;
                int n_blocks = sz1 / block_len;
                int n_out = n_blocks * block_len;
                if (!hdr){
                    anc_hdr = hdr = new WebRtcNs( 16000, 3);
                    hdr->init();
                }
                for (int i = 0; i < n_blocks; i++)
                    hdr->processFloat(source_buf + i * block_len, sink_buf + i * block_len);
            }break;
            case 0x2:{
                int     samp_per_ch = sz1 / 2;
                float  mic1 [ samp_per_ch ], mic2 [ samp_per_ch ];
                if(anc_hdr == nullptr) anc_hdr = beam_create(16000, 21.50, 30);

                for (int i=0; i < sz1; i+=2) mic1[ i >> 1 ] = source_buf[i];
                for (int i=1; i < sz1; i+=2) mic2[ i >> 1 ] = source_buf[i];

                beam_process_frame(anc_hdr, mic1, mic2, sink_buf, samp_per_ch);
            }break;
            case 0x4:{
                if(anc_hdr == nullptr)
                    anc_hdr = deepfilter_init(
                            "/storage/emulated/0/Android/data/com.mi.kws_system/cache/deepfilternet3/");
                else deepfilter_infer((const void*) anc_hdr, source_buf, sz1, sink_buf, sz2);
                /* static FILE* f1 = fopen("/storage/emulated/0/Android/data/com.mi.kws_system/cache/deepfilternet3/noisy.deepfilternet3.fp32.pcm", "ab+");
                static FILE* f2 = fopen("/storage/emulated/0/Android/data/com.mi.kws_system/cache/deepfilternet3/enhanced.deepfilternet3.fp32.pcm", "ab+");
                fwrite( source_buf, 4, sz1, f1 ); fwrite( sink_buf, 4, sz2, f2 ); */
            }break;
            case 0x8:{
                if(anc_hdr == nullptr) anc_hdr = doa_stream_create( 16000, 0.166, 0.08, 30, sz1 );
                if ( doa_stream_feed( (DoaStream*)anc_hdr, source_buf, sz1 ) )
                    ALOGD(" doa_stream_enhanced     %d     ->   %d", sz1,
                          doa_stream_enhanced( (DoaStream*) anc_hdr, 0, sink_buf, sz2 ));
            }break;
        }
    }

    if (main_type & EN_AGC){
        switch (sub_type) {
            case TYPE_CUSTOM:{
                if (agc_hdr == nullptr) {
                    agc_hdr = new AGC_DRC;
                    agc_drc_init((AGC_DRC*) agc_hdr,
                                 -15.0f,    // threshold (dBFS)
                                 20.0f,     // ratio
                                 0.002f,    // attack (s)
                                 0.05f,     // release (s)
                                 3.0f,      // knee_width (dB)
                                 10.0f,     // makeup_gain (dB)
                                 0.05f,     // rms_alpha
                                 16000,
                                 -45.0f,    // gate_threshold (dBFS)
                                 4.0f);     // gate_ratio
                } else  agc_drc_process((AGC_DRC*) agc_hdr, source_buf, sink_buf, sz2);
            }break;
            case TYPE_WEBRTC: {
                if (agc_hdr == nullptr)
                    agc_hdr = webrtc_agc_create(16000, kAgcModeAdaptiveDigital, AGC_DEFAULT_TARGET_LEVEL, 20);
                else { /* Process through AGC */
                    int ret = 0, out_mic_level;
                    bool saturation_warning;
                    for (int i = 0; i < sz1 / 160 /*    nblocks     */; ++i)
                        ret = webrtc_agc_process_fp32((AgcState *) agc_hdr, source_buf + i * 160, 160,
                                                      127/*mic_level*/, 0, sink_buf + i * 160,
                                                      &out_mic_level, &saturation_warning);
                    if (sz1 % 160)
                        ret = webrtc_agc_process_fp32((AgcState *) agc_hdr, source_buf + sz1 - 160, 160,
                                                      127/*mic_level*/, 0, sink_buf + sz1 - 160,
                                                      &out_mic_level, &saturation_warning);
                    if (ret != 0) ALOGD("agc_process_fp32 ret %d", ret);
                }
            }break;
            default:   break;
        }
    }

    env->ReleaseFloatArrayElements(data1, source_buf, 0);
    env->ReleaseFloatArrayElements(data2,   sink_buf, 0);
    return 0;
}

extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_tunning_1system_audio_1AAA_1S16(JNIEnv *env, jclass clazz, jint tp,
                                                               jbyteArray d1, jint nBytes,
                                                               jfloatArray d2, jint sz2)
{
    auto* source_buf = (int16_t*)env->GetByteArrayElements(d1, nullptr);
    float * sink_buf = env->GetFloatArrayElements(d2,  nullptr);

    auto* out_buf = (int16_t*) (sink_buf + sz2/2);

    int num_infos = 0;

    if (tp & EN_VAD){
        int num_frames = 0;
        int frame_length = 20 * 16;
        static VadState dhr;
        if (!dhr.mode)            WebRtcVad_Create(&dhr, 3);
        for(int i=0; i < sz2; i+=frame_length)
            num_infos += WebRtcVad_Process(&dhr, 16000, source_buf + i, frame_length), num_frames++;
        ALOGD("Java_com_mi_kws_1system_algoes_tunning_1system_audio_1AAA_1S16  VAD  num_speech   %d / %d", num_infos, num_frames);
    }
    if (tp & EN_ANC){
        {
            static NoiseSuppressor* hdr = nullptr;
            if (!hdr){
                hdr = new NoiseSuppressor();
            }
            int block_len =  160;
            int n_blocks = sz2 / block_len;
            for (int i = 0; i < n_blocks; i++) {
                hdr->Process(source_buf + i * block_len, out_buf + i * block_len);
            }
        }
    }
    if (tp & EN_AGC){
        static AgcState* agc = nullptr;
        if (agc == nullptr){
            agc = webrtc_agc_create( 16000, kAgcModeAdaptiveDigital, AGC_DEFAULT_TARGET_LEVEL, 20);
            if (!agc) {
                ALOGD("Failed to create AGC\n", 0);
                return -1;
            }
        }
        /* Process through AGC */
        int ret = 0;
        int out_mic_level;
        bool saturation_warning;
        int nblocks = sz2 / 160;
        for (int i=0; i < nblocks; ++i)
            ret = webrtc_agc_process(agc, source_buf + i * 160,   160,  127/*mic_level*/, 0,
                              out_buf + i * 160, &out_mic_level, &saturation_warning);
    }

    for (int i = 0; i < sz2; i++)   sink_buf[ i ] = out_buf[ i ] * 1.0f / 32768.0f;

    env->ReleaseByteArrayElements(d1, (int8_t*)source_buf, 0);
    env->ReleaseFloatArrayElements(d2,   sink_buf, 0);
    return num_infos;
}
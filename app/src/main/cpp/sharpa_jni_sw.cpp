#define TAG "XCX JNI-SW: "
#include "utils.h"

#include <jni.h>
#include <chrono>
#include <string>
#include <stdlib.h>
#include <string.h>

using namespace std;

extern "C"
{
    static void* kws_hdr = nullptr;
    void *mi_kws_init(const char*, const char*, const char*, const char*, const char*, const char*);
    int   mi_kws_infer(const void*, const float*, const int, const int, char*);
    void  mi_kws_exit(const void*);
}

extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_kws_1system_kws_1init(JNIEnv *env, jclass clazz,
    jstring arg0, jstring arg1, jstring arg2, jstring arg3, jstring arg4, jstring arg5) {
    const char* encoder = env->GetStringUTFChars(arg0, 0);
    const char* decoder = env->GetStringUTFChars(arg1, 0);
    const char* joiner = env->GetStringUTFChars(arg2, 0);
    const char* tokens = env->GetStringUTFChars(arg3, 0);
    const char* kws = env->GetStringUTFChars(arg4, 0);
    const char* custom = env->GetStringUTFChars(arg5, 0);

    TIME_EVAL_START

    kws_hdr = mi_kws_init( encoder, decoder, joiner, tokens, kws, custom);

    TIME_EVAL_END("Java_com_mi_kws_1system_Utils_kws_1init")

    env->ReleaseStringUTFChars(arg0, encoder);
    env->ReleaseStringUTFChars(arg1, decoder);
    env->ReleaseStringUTFChars(arg2, joiner);
    env->ReleaseStringUTFChars(arg3, tokens);
    env->ReleaseStringUTFChars(arg4, kws);
    env->ReleaseStringUTFChars(arg5, custom);
    return (jlong) kws_hdr;
}

extern "C"
JNIEXPORT jstring JNICALL
Java_com_mi_kws_1system_algoes_kws_1system_kws_1infer(JNIEnv *env, jclass clazz, jfloatArray float_data,
                                         jint length, jint sr) {
    jfloat* encoder = env->GetFloatArrayElements(float_data, 0);

    char statues[512] = "";
    TIME_EVAL_START
    if(kws_hdr) mi_kws_infer(kws_hdr, encoder, length, sr, statues);
    TIME_EVAL_END("Java_com_mi_kws_1system_algoes_kws_1system_kws_1infer")

    env->ReleaseFloatArrayElements(float_data, encoder, 0);
    return env->NewStringUTF( statues );
}

extern "C"
JNIEXPORT jstring JNICALL
Java_com_mi_kws_1system_algoes_kws_1system_kws_1exit(JNIEnv *env, jclass clazz)
{
    mi_kws_exit((void*) kws_hdr);
}

extern "C"
{
    static void *sd_gtcrn = NULL;
    void *sd_gtcrn_init(const char*);
    int  sd_gtcrn_infer(const void*, const float*, const int, const int, float*);
    void sd_gtcrn_exit(const void*);
}

extern "C"
JNIEXPORT jlong JNICALL
Java_com_mi_kws_1system_algoes_denoise_1system_sd_1gtcrn_1init(JNIEnv *env, jclass clazz, jstring model) {
    const char* m = env->GetStringUTFChars(model, nullptr);
    sd_gtcrn = sd_gtcrn_init(m);
    ALOGD("sd_gtcrn_init success at %p", sd_gtcrn);
    env->ReleaseStringUTFChars(model, m);
    return (jlong)sd_gtcrn;
}
extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_denoise_1system_sd_1gtcrn_1infer(JNIEnv *env, jclass clazz,
                                               jfloatArray data_in, jint n, jint sr,
                                               jfloatArray data_out) {
    int32_t statues = 0;
    jfloat* data1 = env->GetFloatArrayElements(data_in, nullptr);
    jfloat* data2 = env->GetFloatArrayElements(data_out, nullptr);

    if(sd_gtcrn) statues = sd_gtcrn_infer(sd_gtcrn, data1, n, sr, data2);

    env->ReleaseFloatArrayElements(data_in, data1, 0);
    env->ReleaseFloatArrayElements(data_out, data2, 0);
    return  statues;
}
extern "C"
JNIEXPORT void JNICALL
Java_com_mi_kws_1system_algoes_denoise_1system_sd_1gtcrn_1exit(JNIEnv *env, jclass clazz, jlong hdr) {
    if (sd_gtcrn) sd_gtcrn_exit((void*) sd_gtcrn);
}

extern "C"
{
static void * vad_hdr = NULL;
void* vad_init(const char*);
int   vad_infer(const void*, const float*, const int, const int, char*);
void  vad_exit(void *);
}
extern "C"
JNIEXPORT jlong JNICALL
Java_com_mi_kws_1system_algoes_vad_1system_vad_1init(JNIEnv *env, jclass clazz, jstring model) {
    const char* mf = env->GetStringUTFChars(model, nullptr);
    vad_hdr = vad_init(mf);
    ALOGD("Java_com_mi_kws_1system_algoes_vad_1system_vad_1init at %p", vad_hdr);
    env->ReleaseStringUTFChars(model, mf);
    return (jlong) vad_hdr;
}

extern "C"
JNIEXPORT jstring JNICALL
Java_com_mi_kws_1system_algoes_vad_1system_vad_1infer(JNIEnv *env, jclass clazz, jfloatArray data_in, jint n,
                                         jint sr) {
    char statuestr[512] = "";
    jfloat* data1 = env->GetFloatArrayElements(data_in, nullptr);

    TIME_EVAL_START
    if(vad_hdr) vad_infer(vad_hdr, data1, n, sr, statuestr);
    TIME_EVAL_END("Java_com_mi_kws_1system_algoes_vad_1system_vad_1infer")

    env->ReleaseFloatArrayElements(data_in, data1, 0);
    return env->NewStringUTF(statuestr);
}


extern "C"
{
    static void * stt_hdr = NULL;
    void* stt_init(const char*, const char*);
    int   stt_infer(const void*, const float*, const int, const int, char*);
    void  stt_exit(void *);
}
extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_stt_1system_stt_1init(JNIEnv *env, jclass clazz, jstring model,
                                                     jstring text) {
    int result = 0;
    return result;
    if(stt_hdr == NULL) {
        const char* m = env->GetStringUTFChars(model, nullptr);
        const char* t = env->GetStringUTFChars(text, nullptr);
        ALOGD("Java_com_mi_kws_1system_algoes_stt_1system_stt_1init: %s %s", m, t);
        stt_hdr = stt_init(m, t);
        ALOGD("Java_com_mi_kws_1system_algoes_stt_1system_stt_1init: %d  %p", result, stt_hdr);
        env->ReleaseStringUTFChars(model, m);
        env->ReleaseStringUTFChars(text, t);
    }
    return (long) stt_hdr;
}
extern "C"
JNIEXPORT jstring JNICALL
Java_com_mi_kws_1system_algoes_stt_1system_stt_1infer(JNIEnv *env, jclass clazz,
                                                      jfloatArray data, jint length, jint sr) {
    jfloat* data1 = env->GetFloatArrayElements(data, nullptr);

    char newResultChar [512] = "";

    TIME_EVAL_START
    if (stt_hdr != NULL) stt_infer(stt_hdr, data1, length, sr, newResultChar);
    TIME_EVAL_END("Java_com_mi_kws_1system_algoes_stt_1system_stt_1infer")

    env->ReleaseFloatArrayElements(data, data1, 0);
    return env->NewStringUTF(newResultChar);
}


extern "C"
{
    static void * speaker_id_ex = NULL;
    static void * speaker_id_mgr = NULL;
    int  vprint_init(const char*, void** ex, void** mgr);
    int  vprint_train(const void*, const void*,     float**, const int, const int, const char*);
    int  vprint_test(const void*, const void*,  const float*, const int n, const int sr, char*);
    int  vprint_eval(const void*, const void*,  const float*, const int n, const int sr, const char*);
    void vprint_exit(void *, void *);
}
extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_vpnr_1system_vprint_1init(JNIEnv *env, jclass clazz, jstring model) {
    const char* mf = env->GetStringUTFChars(model, nullptr);
    int statue = vprint_init(mf, &speaker_id_ex, &speaker_id_mgr);
    ALOGD("Java_com_mi_kws_1system_algoes_vpnr_1system_vprint_1init at %p  %p  %d", speaker_id_ex, speaker_id_mgr, statue);

    env->ReleaseStringUTFChars(model, mf);
    return statue;
}

extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_vpnr_1system_vprint_1train(JNIEnv *env, jclass clazz,
                                                          jfloatArray jdata, jint jlength, jint jsr,
                                                          jstring jname) {
    jfloat* data = env->GetFloatArrayElements(jdata, 0);
    const char * name = env->GetStringUTFChars(jname, 0);
    int once_sz = jlength >> 1;
    float* dataArr[2] = {
            new float [once_sz],    new float [once_sz]
    };
    for(int i=0; i < once_sz; i++){
        dataArr[0][i] = data[2 * i + 0];
        dataArr[1][i] = data[2 * i + 1];
    }
    env->ReleaseFloatArrayElements(jdata, data, 0);

    TIME_EVAL_START
    int ret = vprint_train(speaker_id_ex, speaker_id_mgr, dataArr, once_sz, jsr, name);
    ALOGD("Java_com_mi_kws_1system_algoes_vpnr_1system_vprint_1train ret %d", ret);
    TIME_EVAL_END("Java_com_mi_kws_1system_algoes_vpnr_1system_vprint_1train")

    for(int i=0; i<2; i++) free(dataArr[i]);
    env->ReleaseStringUTFChars(jname, name);
    return ret;
}

extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_vpnr_1system_vprint_1eval(JNIEnv *env, jclass clazz,
                                                         jfloatArray jdata, jint length, jint sr,
                                                         jstring jmatched) {
    jfloat* data = env->GetFloatArrayElements(jdata, 0);
    const char * name = env->GetStringUTFChars(jmatched, 0);

    int ret = vprint_eval(speaker_id_ex, speaker_id_mgr, data, length, sr, name);

    env->ReleaseFloatArrayElements(jdata, data, 0);
    env->ReleaseStringUTFChars(jmatched, name);

    return ret;
}


extern "C"
JNIEXPORT jstring JNICALL
Java_com_mi_kws_1system_algoes_vpnr_1system_vprint_1test(JNIEnv *env, jclass clazz,
                                                         jfloatArray jdata, jint length, jint sr) {
    char name_result[128] = "";
    jfloat* data = env->GetFloatArrayElements(jdata, nullptr);

//    TIME_EVAL_START
    int ret = vprint_test(speaker_id_ex, speaker_id_mgr, data, length, sr, name_result);
    if (!ret)
        ALOGD("vprint_test fond spk %s", name_result);
//    TIME_EVAL_END("Java_com_mi_kws_1system_algoes_vpnr_1system_vprint_1test")

    env->ReleaseFloatArrayElements(jdata, data, 0);
    return env->NewStringUTF(name_result);
}

extern "C"
{
    void getTFVersion(void);

    void* interpreter = NULL;
    void* YOLOv5PipeLineInit(const char* model_path);
    int   YOLOv5PipeLineInfer(void *interpreter, float *data_in, int *infer_out);
    void  YOLOv5PipeLineDestory(void *interpreter);
}

extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_face_1det_1system_fd_1init(JNIEnv *env, jclass clazz, jstring s)
{
    // getTFVersion();

    const char* model = env->GetStringUTFChars(s, nullptr);

    //interpreter = YOLOv5PipeLineInit(model);

    ALOGD("Java_com_mi_kws_1system_algoes_face_1det_1system_fd_1init %p", interpreter);

    TIME_EVAL_START
//    if (interpreter){
//        YOLOv5PipeLineInfer(interpreter, NULL, NULL);
//    }
    TIME_EVAL_END("Java_com_mi_kws_1system_algoes_face_1det_1system_fd_infer")

    env->ReleaseStringUTFChars(s, model);
    return 0;
}
extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_face_1det_1system_fd_1infer(JNIEnv *env, jclass clazz,
                                                           jfloatArray img, jint h, jint w,
                                                           jint c) {
    return 1;
}

extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_face_1det_1system_kws_1init(JNIEnv *env, jclass clazz, jstring s) {
    // TODO: implement kws_init()
    const char* model = env->GetStringUTFChars(s, nullptr);

    YOLOv5PipeLineInit(model);

    env->ReleaseStringUTFChars(s, model);
    return 0;
}

extern "C"{
    void* tts_hdr;
    void* tts_init(const char* model_root);
    void* tts_infer(const void* hdr, const char *text, int32_t sid, float speed, const char *filename);
    void  tts_exit(void *hdr);
}

typedef struct SherpaAudio {
    const float *samples;  // in the range [-1, 1]
    int32_t sz;             // number of samples
    int32_t sr;
}SherpaAudio;

extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_tts_1system_tts_1init(JNIEnv *env, jclass clazz, jstring model) {
    const char* m = env->GetStringUTFChars(model, nullptr);
    if(tts_hdr = tts_init( m ), tts_hdr != nullptr) ALOGD("tts_1system_tts_1init %p", tts_hdr);
    env->ReleaseStringUTFChars(model, m);
    return tts_hdr == nullptr;
}

extern "C"
JNIEXPORT jfloatArray JNICALL
Java_com_mi_kws_1system_algoes_tts_1system_tts_1infer(JNIEnv *env, jclass clazz, jstring jtext, jintArray jfmts)
{
    if(!tts_hdr)        return nullptr;
    const char* text = env->GetStringUTFChars(jtext, nullptr);
    int* fmts = env->GetIntArrayElements(jfmts, nullptr);
    ALOGD("tts_infer   %s", text);
    auto audio = (SherpaAudio*) tts_infer(tts_hdr, text, 1, 1.0, nullptr);

    fmts[0] = audio->sz; fmts[1] = audio->sr; fmts[2] = 32;

    jfloatArray jbArray = env->NewFloatArray(audio->sz);
    float *   buff = env->GetFloatArrayElements(jbArray, 0);
    memcpy(buff, audio->samples, audio->sz * sizeof (float));
    env->ReleaseFloatArrayElements(jbArray, buff, 0);
    ALOGD("tts_infer audio len=%d, sr=%d", audio->sz, audio->sr );

    static FILE* fp = fopen("/sdcard/Android/data/com.mi.kws_system/cache/tts_system-sr24000-ch1-fp32.pcm", "wb");

    size_t bytes_written = fwrite(audio->samples, sizeof(float), audio->sz, fp);

    env->ReleaseIntArrayElements(jfmts, fmts, 0);
    env->ReleaseStringUTFChars(jtext, text);
    return jbArray;
}


#include "effect_det_onnx/onnx_api.h"
extern "C"
JNIEXPORT jint JNICALL
Java_com_mi_kws_1system_algoes_audio_1effects_initEffectDet(JNIEnv *env, jclass clazz,
                                                            jstring jpath) {
    const char* path = env->GetStringUTFChars(jpath, nullptr);
    effect_det_init( path );
    return -1;
}

#include "dlfcn.h"
//#include "memory_profiler.h"
#include <seaAudio_mage/RecordCnn.h>

extern "C"
JNIEXPORT jlong JNICALL
Java_com_mi_kws_1system_algoes_denoise_1system_seaaudio_1mage_1init(JNIEnv *env, jclass clazz,
                                                                    jstring jpath, jstring model, jint sr, jint ch,
                                                                    jint bw, jint fade) {
    const char* p = env->GetStringUTFChars(jpath, nullptr);
    const char* m = env->GetStringUTFChars(model, nullptr);

    std::string path = "/vendor/lib/rfsa/adsp:/vendor/lib64/:/vendor/lib64/egl";
    if (setenv("LD_LIBRARY_PATH", (path +   ":/vendor/dsp/cdsp:/vendor/lib64:/vendor/dsp/dsp:/vendor/dsp/images").c_str(), 1) == 0) {
        ALOGD("setenv LD_LIBRARY_PATH finished %d", 0);
    } else {
        ALOGD("setenv LD_LIBRARY_PATH failed %d", 0);
    }
    path = "/odm/lib/rfsa/adsp;/vendor/lib/rfsa/adsp/;/system/lib/rfsa/adsp;/system/vendor/lib/rfsa/adsp;/dsp";
    if (setenv("ADSP_LIBRARY_PATH", (path + ";/vendor/lib64/;/vendor/dsp/cdsp;/vendor/lib/rfsa/adsp;/system/lib/rfsa/adsp;/vendor/dsp/dsp;/vendor/dsp/images;/dsp").c_str(), 1) == 0){
        ALOGD("setenv ADSP_LIBRARY_PATH finished %d", 0);
    } else {
        ALOGD("setenv ADSP_LIBRARY_PATH failed %d", 0);
    }

//    if ( std::string(m).find("_snpe_") != std::string::npos ) {
//        dlopen( (std::string(p) + "/arm_libs/" + "libSnpeHtpPrepare.so").c_str(), RTLD_LAZY | RTLD_GLOBAL);
//        dlopen( (std::string(p) + "/arm_libs/" + "libSnpeHtpV81Stub.so").c_str(), RTLD_LAZY | RTLD_GLOBAL);
//        dlopen( (std::string(p) + "/arm_libs/" + "libSNPE.so").c_str(), RTLD_LAZY | RTLD_GLOBAL);
//        copyTo_ADSP_LIBRARY_PATH("libSnpeHtpV81Skel.so", dspPath);
//    }
//    else if ( std::string(m).find("_qnn_") != std::string::npos ) {
//        dlopen("libQnnHtp.so",          RTLD_LAZY|RTLD_GLOBAL);
//        dlopen("libQnnSystem.so",       RTLD_LAZY|RTLD_GLOBAL);
//        dlopen("libQnnHtpPrepare.so",   RTLD_LAZY|RTLD_GLOBAL);
//        dlopen("libQnnHtpV75Stub.so",   RTLD_LAZY|RTLD_GLOBAL);
//        copyTo_ADSP_LIBRARY_PATH("libQnnHtpV75.so", dspPath);
//        copyTo_ADSP_LIBRARY_PATH("libQnnHtpV75Skel.so", dspPath);
//        copyTo_ADSP_LIBRARY_PATH("libQnnSystem.so", dspPath);
//    }else if (  std::string(m).find("_np_") != std::string::npos ){
//        dlopen("libbase.so",          RTLD_LAZY|RTLD_GLOBAL);
//        dlopen("libcutils.so",       RTLD_LAZY|RTLD_GLOBAL);
//        dlopen("libapu_mdw.so",   RTLD_LAZY|RTLD_GLOBAL);
//        dlopen("libapu_mdw_batch.so",   RTLD_LAZY|RTLD_GLOBAL);
//        dlopen("libneuron_runtime.8.so",   RTLD_LAZY|RTLD_GLOBAL);
//    }

    void* hdr = mirecord_api_init( (string(p) + m).c_str() , sr, ch, bw, fade);

    env->ReleaseStringUTFChars(model, m);
    return (jlong) hdr;
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mi_kws_1system_algoes_denoise_1system_seaaudio_1mage_1infer(JNIEnv *env, jclass clazz,
                                                                     jlong hdr, jbyteArray data_in,
                                                                     jbyteArray data_out,
                                                                     jint bytesize,
                                                                     jboolean enable_flag,
                                                                     jboolean seek_flag) {
}

extern "C"
JNIEXPORT void JNICALL
Java_com_mi_kws_1system_algoes_denoise_1system_seaaudio_1mage_1exit(JNIEnv *env, jclass clazz,
                                                                    jlong hdr) {

}
extern "C"
JNIEXPORT jlong JNICALL
Java_com_mi_kws_1system_algoes_denoise_1system_deepfilter_1init(JNIEnv *env, jclass clazz,
                                                                jstring model_cfg_path) {
    // TODO: implement deepfilter_init()
}
extern "C"
JNIEXPORT void JNICALL
Java_com_mi_kws_1system_algoes_denoise_1system_deepfilter_1infer(JNIEnv *env, jclass clazz,
                                                                 jint sr, jint ch, jint bw,
                                                                 jbyteArray data_in, jint size_1,
                                                                 jbyteArray data_out, jint size_2) {
    // TODO: implement deepfilter_infer()
}
extern "C"
JNIEXPORT void JNICALL
Java_com_mi_kws_1system_algoes_denoise_1system_deepfilter_1exit(JNIEnv *env, jclass clazz) {
    // TODO: implement deepfilter_exit()
}
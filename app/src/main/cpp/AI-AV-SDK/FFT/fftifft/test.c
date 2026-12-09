
#include <time.h>
#include <unistd.h>
#include <stdio.h>
#include <sys/time.h>
#include "fft.h"

#define S16_SMP_MAX (32768)
#define S24_SMP_MAX (2147483648)
#define end_buf2_to_int16(_buf) (((_buf)[0]) | ((_buf)[1] << 8))
#define end_buf3_to_int(_buf) (((_buf)[0] << 8) | ((_buf)[1] << 16) | ((_buf)[2] << 24))

void pre_emphasis(float *signal, int signalLength, float preEmphasisFactor) {
    double previousSample = signal[0];
    for (int i = 1; i < signalLength; i++) {
        double currentSample = signal[i];
        signal[i] = currentSample - preEmphasisFactor * previousSample;
        previousSample = currentSample;
    }
}

int format_source(float *data_buf_out, size_t out_buf_bytes,
                  const void *data_buf_in, size_t in_buf_bytes,
                  int samplerate, int n_chs, int bytes_sample) {
    printf("format_source Enter %d %d %d %d", in_buf_bytes, samplerate, n_chs, bytes_sample);
    char samp_buf[4];
    int interleaved = n_chs > 1 ? 1 : 0;   // multi-channel
    float *buf_start_pos = data_buf_out;
    for (int i = 0; i < out_buf_bytes; i++) {
        if (!interleaved) // not interleaved
            memcpy(samp_buf, ((char *) data_buf_in) + i * bytes_sample, bytes_sample);
        else // interleaved
            memcpy(samp_buf, ((char *) data_buf_in) + i * bytes_sample * n_chs + bytes_sample,
                   bytes_sample);
        switch (bytes_sample) {
            case 2: // D_INT16
                buf_start_pos[i] = (short) (end_buf2_to_int16(samp_buf)) / (float) S16_SMP_MAX;
                break;
            case 3: // D_INT24
                buf_start_pos[i] = (int32_t)(end_buf3_to_int(samp_buf)) / (float) S24_SMP_MAX;
                break;
            case 4: // D_FLOAT
                buf_start_pos[i] = *((float *) samp_buf);
                break;
            default: {
                printf("format_source unkown format");
                return -2;
            }
        }
    }
    // preemphasis 预加重
    printf("format_source pre_emphasis %d", out_buf_bytes);
    pre_emphasis(buf_start_pos, out_buf_bytes, 0.95);
    printf("format_source format_source Exit");
    return 0;
}

int framing_fix(float *src, int src_len,
                float *dst, int nsample_feat, int nfeat,
                int sample_rate, float frame_size_s, float frame_stride_s) {
    int samples_frame = (frame_size_s * sample_rate) / 1000;
    int samples_stride = (frame_stride_s * sample_rate) / 1000;
    printf("\nframing_fix >>  %d, %d, %d, %d, %f, %f %d %d\n", src_len, nsample_feat, nfeat,
           sample_rate, frame_size_s, frame_stride_s, samples_frame, samples_stride);
    // #program omp
    for (int h = 0; h < nfeat; h++) {
        memcpy(dst + h * samples_frame, src + h * samples_stride, sizeof(float) * samples_frame);
    }
    printf("<< framing_fix");
    return 0;
}

int amain(const char *file) {    // 打开文件
    printf("\n\n%s", file);
    FILE *ffp;
    ffp = fopen(file, "rb");
    if (ffp == NULL) {
        exit(0);
    }
    char data0[640 * 4];
    fread(data0, sizeof(float), 640, ffp);
    fclose(ffp);

    float data1[640] = {0};

    format_source(data1, 320,
                  data0, 640 * 4, 16000, 1, 2
    );
    // pre_emphasis(data1, 3200, 0.95);

    // printf("\ndata1[5] %f\n", data1[5]);
//     framing_fix(data1, 3200, &data2[0], -1, 48, 16000, 8, 4);
    // printf("\ndata2[5] %f\n", data2[5]);

//    float data2[ 128 * 48 ] = {0};
//    fread(data2, sizeof(float), 128 * 48, ffp);
//
//    float data3[ 64 * 48 ] = {0};
//    for (int w = 0; w < 48; w++) {
//        int err = magnitude_calc(
//                data2 + w * 128,
//                &data3[0] + w * 64, 128); // rNFFT
//    }
//    printf("\ndata3[5] %f\n", data3[5]);
    float *data3 = data1;
    for (int i = 0; i < 640; i++) {
        if (i % 8 == 0) printf(" \n");
        if (data3[i] < 0) printf(" %d ", data3[i]);
        else printf(" %d ", data3[i]);
    }

    return 0;
}

int bmain(const char *file) {    // 打开文件
    printf("\n\n%s", file);
    FILE *ffp;
    ffp = fopen(file, "rb");
    if (ffp == NULL) {
        exit(0);
    }
    float data1[3200] = {0};
    fread(data1, sizeof(float), 3200, ffp);
    fclose(ffp);

    for (int i = 0; i < 3200; i++) {
        if (i % 8 == 0) printf(" \n");
        if (data1[i] < 0) printf(" %x ", data1[i]);
        else printf(" %x ", data1[i]);
    }

    return 0;
}

int
main() {    // 打开文件 audio_data_once_63600  audio_preemphasis_63600  audio_framing_fix_63600.pcm audio_fft_feature_63600.pcm
    amain("/home/mi/work/专项-音频异常检测/PythonProject/feature-groups/audio-cls-YOLO/audioclassify/pcms/pop_01_01.pcm");
    bmain("/home/mi/work/专项-音频异常检测/PythonProject/feature-groups/audio-cls-YOLO/audioclassify/pcms/audio_data_once_1400.pcm");
    return 0;
} // audio_data_once_0.pcm
#define TAG "XCX JNI-SW: "
//
// Created by mi on 2026/1/6.
//
#include "utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <assert.h>

#include "FFT/fftw3/fftw3.h" // 引入 FFTW3

#define FFTW3_DEBUG false
#define USING_CONV1D false

extern "C" int* audioread_wav(const char *file_path, char* data);

// 定义 Binauralizer 状态结构体
typedef struct
{
    double *hrir_left;
    double *hrir_right;
    int hrir_len;
    int sample_rate;

    // HRIR 在频域的表示 (只需计算一次)
    fftw_complex *H_left;
    fftw_complex *H_right;

    // --- FFTW3 相关成员 ---
    float *window;
    int block_size; // 音频块大小
    int fft_size;   // FFT/IFFT 的大小 (>= block_size + hrir_len - 1)

    // 输入/输出缓冲区
    fftw_complex *in_left;
    fftw_complex *in_right;
    fftw_complex *out_left;
    fftw_complex *out_right;
    fftw_complex *dst_left;
    fftw_complex *dst_right;

    // FFTW3 计划
    fftw_plan p_forward_left;
    fftw_plan p_forward_right;
    fftw_plan p_inverse_left;
    fftw_plan p_inverse_right;

    // 重叠相加状态
    float *overlap_left;
    float *overlap_right;
    int overlap_len;

} Binauralizer;

// --- 辅助函数：加载 WAV 文件 ---
static int load_hrir_calib(const char *filename, Binauralizer *b)
{
    int* fmts = audioread_wav( filename, nullptr );
    if (fmts == NULL) return -1;
    int chs = fmts[1], bw = fmts[2], sz_in = fmts[3], sr = fmts[0];
    assert(chs == 2);
    b->hrir_len = sz_in / bw / 2;
    b->hrir_left = (double*) calloc( sz_in / bw / 2 , sizeof(double));
    b->hrir_right = (double*) calloc( sz_in / bw / 2 , sizeof(double));

    char src[ sz_in ];

    audioread_wav( filename, src );

    ALOGD("load_hrir_calib %s,  %p%p + %d, fmt=%d %d %d", filename,  b->hrir_left,  b->hrir_right, b->hrir_len, bw, chs);

    switch (bw) {
        case 2:{
            auto * srcc = (int16_t*) src;
            for(int i=0; i < sz_in/bw/2;i++) {
                b->hrir_left [ i ] = srcc[ 2*i ] / 32767.0;
                b->hrir_right[ i ] = srcc[ 2*i+1] / 32767.0;
            }
        }; break;
        case 4:{
            auto * srcc = (int32_t*) src;
            for(int i=0; i < sz_in/bw/2;i++) {
                b->hrir_left [ i ] = srcc[ 2*i ] / 2147483647.0;
                b->hrir_right[ i ] = srcc[ 2*i+1] / 2147483647.0;
            }
        }; break;
        default:
            assert("HRTF load_wav failed BW not Support! ");
    }
    return sz_in/bw/2;
}

/**
 * @brief 创建并初始化 Binauralizer (使用 FFTW3)
 */
extern "C"
void *binauralizer_append_calib(void *hdr, const char *hrir_stereo_path, int args, int block_size)
{
    ;
}
/**
 * @brief 销毁 Binauralizer
 */
extern "C"
void binauralizer_destroy(void *hdr)
{
    if (!hdr)
        return;
    auto *b = (Binauralizer*) hdr;
    if (b->p_forward_left)
        fftw_destroy_plan(b->p_forward_left);
    if (b->p_forward_right)
        fftw_destroy_plan(b->p_forward_right);
    if (b->p_inverse_left)
        fftw_destroy_plan(b->p_inverse_left);
    if (b->p_inverse_right)
        fftw_destroy_plan(b->p_inverse_right);

    fftw_cleanup();

    if (b->in_left)
        fftw_free(b->in_left);
    if (b->in_right)
        fftw_free(b->in_right);
    if (b->out_left)
        fftw_free(b->out_left);
    if (b->out_right)
        fftw_free(b->out_right);
    if (b->H_left)
        fftw_free(b->H_left);
    if (b->H_right)
        fftw_free(b->H_right);

    if (b->window) free(b->window);
    free(b->hrir_left);
    free(b->hrir_right);
    free(b->overlap_left);
    free(b->overlap_right);
    free(b);
}

/**
 * @brief 创建并初始化 Binauralizer (使用 FFTW3)
 */
extern "C"
void *binauralizer_create(const char *hrir_stereo_path, int block_size)
{
    int next_pow2 = 1;
    auto b = (Binauralizer *) calloc(1, sizeof(Binauralizer));
    if (!b)     return NULL;

    // 1. 加载 HRIR
    int sr_hrtf = load_hrir_calib(hrir_stereo_path, b);
    if (b->hrir_len <= 0)                                                                           goto error;

    b->sample_rate = sr_hrtf;

    // 2. 计算 FFT/STFT 大小
    if( USING_CONV1D ){
        // 2. 计算 STFT 大小
        b->fft_size = b->hrir_len - 1; // block_size
        while (next_pow2 < b->fft_size) next_pow2 <<= 1;
        b->fft_size = next_pow2;
        b->overlap_len = b->fft_size / 2;
        return b;
    }
    else
    {
        // 2. 计算 FFT 大小
        b->block_size = block_size; // 1280
        b->fft_size = b->hrir_len - 1 + b->block_size; // block_size
        while (next_pow2 < b->fft_size) next_pow2 <<= 1;
        b->fft_size = next_pow2;
        b->overlap_len = b->fft_size -1;
    }

    b->window = (float *)calloc(b->fft_size, sizeof(float));
    for (int i = 0; i < b->fft_size; ++i)
    {
        b->window[i] = 0.5 - 0.5 * cos(2 * M_PI * i / (b->fft_size - 1));
    }
    ALOGD("计算 FFT 大小: fft_size %d, hrir_len %d, overlap_len %d, block_size %d", b->fft_size, b->hrir_len, b->overlap_len, b->block_size);

    // 3. 分配 FFTW3 缓冲区
    b->in_left = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * b->fft_size);
    b->in_right = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * b->fft_size);
    b->out_left = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * b->fft_size);
    b->out_right = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * b->fft_size);
    b->dst_left = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * b->fft_size);
    b->dst_right = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * b->fft_size);
    b->H_left = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * b->fft_size);
    b->H_right = (fftw_complex *)fftw_malloc(sizeof(fftw_complex) * b->fft_size);
    if (!b->in_left || !b->in_right || !b->out_left || !b->out_right || !b->H_left || !b->H_right)  goto error;

    // 4. 创建 FFTW3 计划
    b->p_forward_left = fftw_plan_dft_1d(b->fft_size, b->in_left, b->out_left, FFTW_FORWARD, FFTW_ESTIMATE);
    b->p_inverse_left = fftw_plan_dft_1d(b->fft_size, b->out_left, b->dst_left, FFTW_BACKWARD, FFTW_ESTIMATE);
    b->p_forward_right = fftw_plan_dft_1d(b->fft_size, b->in_right, b->out_right, FFTW_FORWARD, FFTW_ESTIMATE);
    b->p_inverse_right = fftw_plan_dft_1d(b->fft_size, b->out_right, b->dst_right, FFTW_BACKWARD, FFTW_ESTIMATE);
    if (!b->p_forward_left || !b->p_inverse_left || !b->p_forward_right || !b->p_inverse_right)     goto error;

    // 5. 计算 HRIR 的频域表示 H(k) (只需一次)
    // 左耳
    memset(b->in_left, 0, sizeof(fftw_complex) * b->fft_size);
    for (int i = 0; i < b->hrir_len; ++i)
        b->in_left[i][0] = b->hrir_left[i];
    fftw_execute(b->p_forward_left);
    memcpy(b->H_left, b->out_left, sizeof(fftw_complex) * b->fft_size);
    if(FFTW3_DEBUG){
        for (int i = 0; i < b->hrir_len; i += 6)
            ALOGD(" FFT %d:  %f %f %f %f %f %f", i,
                  b->hrir_right[i], b->hrir_right[i + 1],
                  b->hrir_right[i + 2], b->hrir_right[i + 3],
                  b->hrir_right[i + 4], b->hrir_right[i + 5]);
    }
    // 右耳
    memset(b->in_right, 0, sizeof(fftw_complex) * b->fft_size);
    for (int i = 0; i < b->hrir_len; ++i)
        b->in_right[i][0] = b->hrir_right[i];
    fftw_execute(b->p_forward_right);
    memcpy(b->H_right, b->out_right, sizeof(fftw_complex) * b->fft_size);
    if(FFTW3_DEBUG){
        memset(b->dst_right, 0, sizeof(fftw_complex) * b->fft_size);
        fftw_execute(b->p_inverse_right);
        for(int i=0; i<b->hrir_len; i++) b->dst_right[i ][0] /= b->fft_size;
        for(int i=0; i<b->hrir_len; i+=6)         ALOGD("IFFT %d:  %f %f %f %f %f %f", i,
                                                        b->dst_right[i ][0], b->dst_right[i+1][0],
                                                        b->dst_right[i+2][0], b->dst_right[i+3][0],
                                                        b->dst_right[i+4][0], b->dst_right[i+5][0]);
    }

    // 6. 初始化重叠缓冲区
    b->overlap_left = (float *)calloc(b->fft_size, sizeof(float));  // Bigger For not overflow for padding 0
    b->overlap_right = (float *)calloc(b->fft_size, sizeof(float));
    if (!b->overlap_left || !b->overlap_right)                                                      goto error;
    memset(b->overlap_left, 0, b->fft_size * sizeof(float));
    memset(b->overlap_right, 0, b->fft_size * sizeof(float));

    printf("Binauralizer (FFTW3) created. Block: %d, FFT Size: %d\n", b->block_size, b->fft_size);
    return (void*) b;

error:
    if (b) binauralizer_destroy(b);
    return NULL;
}

// fft_size 128, hrir_len 128, overlap_len 64, block_size 128
extern "C"
void binauralizer_process_conv1d(void *hdr, const float *in_block, float *out_block, int frames)
{
    if (!hdr || !in_block || !out_block)    return;
    auto *b = (Binauralizer*)               hdr;

    // 1. STFT + ISTFT
    int n_fft = (frames - b->fft_size) / b->overlap_len + 1;
    ALOGD("binauralizer_process_conv1d %p -> %p +%d, overlap_len %d  fft_size %d n_fft,    %p", in_block, out_block, frames, b->overlap_len,  b->fft_size, hdr);
    for (int frame_idx=0; frame_idx < frames; frame_idx++) {
        const float *cur_frame1 = in_block + frame_idx * 2 - 2 * b->fft_size;
        float *cur_frame2 = out_block + frame_idx * 2;
        double ratio = 1 / 256.0f;
        for (int i = 0; i < b->fft_size; ++i) {
            cur_frame2[0] += b->hrir_left[i] * cur_frame1[2 * i] * ratio;
            cur_frame2[1] += b->hrir_right[i] * cur_frame1[2 * i] * ratio;
        }
    }
}

// fft_size 128, hrir_len 128, overlap_len 64, block_size 128
extern "C"
void binauralizer_process_stftistft(void *hdr, const float *in_block, float *out_block, int frames)
{
    if (!hdr || !in_block || !out_block)    return;
    // 0. 准备输
    // 1. STFT + ISTFT
    auto *b = (Binauralizer*)   hdr;
    int n_fft = frames / b->overlap_len;
    int n_ext = frames % b->overlap_len;
    assert( n_ext == 0 );
    ALOGD("binauralizer_process_stftistft  %p+%d  ->  [:-1]=%f, n_fft %d n_ext %d, by overlap_len %d", in_block, frames, out_block[frames-1],  n_fft, n_ext, b->overlap_len);

    bool last = false;
    for (int frame_idx=0; !last && frame_idx <= n_fft; frame_idx++)
    {
        const float*        cur_frame1;
        float*              cur_frame2;
        if (frame_idx == n_fft){
            last = true;
            if ( n_ext == 0)            return;
            cur_frame1 = in_block + frames * 2 - b->fft_size * 2;
            cur_frame2 = out_block + frames * 2 - b->fft_size * 2;
        }else{
            cur_frame1 = in_block + b->overlap_len * frame_idx * 2;
            cur_frame2 = out_block + b->overlap_len * frame_idx * 2;
        }

        memset(b->in_left, 0,   sizeof(fftw_complex) * b->fft_size);
        memset(b->in_right, 0,  sizeof(fftw_complex) * b->fft_size);
        memset(b->out_left, 0,  sizeof(fftw_complex) * b->fft_size);
        memset(b->out_right, 0, sizeof(fftw_complex) * b->fft_size);
        memset(b->dst_left, 0,  sizeof(fftw_complex) * b->fft_size);
        memset(b->dst_right, 0, sizeof(fftw_complex) * b->fft_size);

        for (int i = 0; i < b->fft_size; ++i)
        {
            b->in_left[i][0] = b->window[i] * cur_frame1[2*i]; // b->window[i] *
            b->in_right[i][0] = b->window[i] * cur_frame1[2*i]; // b->window[i] *
        }

        // 2. 执行 FFT
        fftw_execute(b->p_forward_left);
        fftw_execute(b->p_forward_right);

        // 3. 频域相乘 (Y(k) = X(k) * H(k))
        if( 0 )
        for (int i = 0; i < b->fft_size; ++i)
        {
            // 左耳
            float re = b->out_left[i][0] * b->H_left[i][0] - b->out_left[i][1] * b->H_left[i][1];
            float im = b->out_left[i][0] * b->H_left[i][1] + b->out_left[i][1] * b->H_left[i][0];
            b->out_left[i][0] = re;
            b->out_left[i][1] = im;
            // 右耳
            re = b->out_right[i][0] * b->H_right[i][0] - b->out_right[i][1] * b->H_right[i][1];
            im = b->out_right[i][0] * b->H_right[i][1] + b->out_right[i][1] * b->H_right[i][0];
            b->out_right[i][0] = re;
            b->out_right[i][1] = im;
        }
        else
            for (int i = 0; i < b->fft_size; ++i)
            {
                b->out_left[i][0]  = b->out_left[i][0] * 0.0;
                b->out_left[i][1]  = b->out_left[i][1] * 0.0;
                b->out_right[i][0] = b->out_right[i][0] * 1;
                b->out_right[i][1] = b->out_right[i][1] * 1;
            }

        // 4. 执行 IFFT
        fftw_execute(b->p_inverse_left); fftw_execute(b->p_inverse_right);

        // 5. 重叠相加
        const float scale = 1.0f / b->fft_size;
        for (int i = 0; i < b->fft_size; ++i)
        {   // 应用重叠并缩放 写入输出
            cur_frame2[i * 2] += (float)(b->dst_left [i][0] * scale);// + b->overlap_left[i];
            cur_frame2[i*2+1] += (float)(b->dst_right[i][0] * scale);// + b->overlap_right[i];
        }
    }
}

/**
 * @brief 处理一个 2声道输入块:
 *      fft = block = overlap = hrir_len = 128
 */
extern "C"
void binauralizer_process_stftistft0(void *hdr, const float *in_block, float *out_block, int frames)
{
    if (!hdr || !in_block || !out_block)    return;
    auto *b = (Binauralizer*)               hdr;
    if (FFTW3_DEBUG)
        ALOGD("binauralizer_process_fftifft %p -> %p +%d, %p", in_block, out_block, frames, b);

    // 0. 准备输
    memset(out_block, 0, sizeof(float) * 2 * frames);

    // 1. STFT + ISTFT
    bool go_to_break = false;
    for (int frame_idx=0; !go_to_break; frame_idx += b->overlap_len)
    {
        const float*    cur_frame1;
        float*          cur_frame2;

        if( frame_idx + b->block_size >= frames ){
            go_to_break = true;
            cur_frame1 = in_block + 2 * (frames-b->block_size);
            cur_frame2 = out_block + 2 * (frames-b->block_size);
        }else{
            cur_frame1 = in_block+ 2 * frame_idx;
            cur_frame2 = out_block+ 2 * frame_idx;
        }

        memset(b->in_left, 0,  sizeof(fftw_complex) * b->fft_size);
        memset(b->in_right, 0, sizeof(fftw_complex) * b->fft_size);
        memset(b->out_left, 0,  sizeof(fftw_complex) * b->fft_size);
        memset(b->out_right, 0, sizeof(fftw_complex) * b->fft_size);

        for (int i = 0; i < b->block_size; ++i)
        {
            b->in_left[i][0] = b->window[i] * cur_frame1[2*i]; //
            b->in_right[i][0] = b->window[i] * cur_frame1[2*i +1]; // b->window[i] *
        }
        if( FFTW3_DEBUG ) {
            for(int i=0; i<b->block_size; i+=6)         ALOGD(" FFT %d:  %f %f %f %f %f %f", i,
                                                            b->in_right[i ][0], b->in_right[i+1][0],
                                                            b->in_right[i+2][0], b->in_right[i+3][0],
                                                            b->in_right[i+4][0], b->in_right[i+5][0]);
            for (int i = 0; i < b->block_size; ++i) {
                cur_frame2[2 * i] = cur_frame1[2 * i];
                cur_frame2[2 * i + 1] = cur_frame1[2 * i + 1];
            }
            continue;
        }

        // 2. 执行 FFT
        fftw_execute(b->p_forward_left);
        fftw_execute(b->p_forward_right);

        // 3. 频域相乘 (Y(k) = X(k) * H(k))
//        for (int i = 0; i < b->fft_size; ++i)
//        {
//            // 左耳
//            float re = b->out_left[i][0] * b->H_left[i][0] - b->out_left[i][1] * b->H_left[i][1];
//            float im = b->out_left[i][0] * b->H_left[i][1] + b->out_left[i][1] * b->H_left[i][0];
//            b->out_left[i][0] = re;
//            b->out_left[i][1] = im;
//            // 右耳
//            re = b->out_right[i][0] * b->H_right[i][0] - b->out_right[i][1] * b->H_right[i][1];
//            im = b->out_right[i][0] * b->H_right[i][1] + b->out_right[i][1] * b->H_right[i][0];
//            b->out_right[i][0] = re;
//            b->out_right[i][1] = im;
//        }

        if ( 1 ) {
            for (int i = 0; i < b->fft_size; ++i)
            {
                float ratio = i > 64 ? 0.1: 1.0;
                b->out_left[i][0] = ratio * b->out_left[i][0];
                b->out_left[i][1] = ratio * b->out_left[i][1];
                b->out_right[i][0] = ratio * b->out_right[i][0];
                b->out_right[i][1] = ratio * b->out_right[i][1];
            }
        }
        // 4. 执行 IFFT
        fftw_execute(b->p_inverse_left);
        fftw_execute(b->p_inverse_right);

        // 5. 重叠相加
        const float scale = 1.0f / b->fft_size;
        for (int i = 0; i < b->block_size; ++i)
        {
            // 应用重叠并缩放 写入输出
            cur_frame2[i * 2] = (float)(b->in_left [i][0] * scale);// + b->overlap_left[i];
            cur_frame2[i*2+1] = (float)(b->in_right[i][0] * scale);// + b->overlap_right[i];
        }
        if(FFTW3_DEBUG) {
            for (int i = 0; i < b->fft_size / 2; i += 6)
                ALOGD("IFFT %d:  %lf %lf %lf %lf %lf %lf", i,
                      b->in_right[  i  ][0], b->in_right[i + 1][0],
                      b->in_right[i + 2][0], b->in_right[i + 3][0],
                      b->in_right[i + 4][0], b->in_right[i + 5][0]);
        }
        // 6. 更新重叠缓冲区
//        for (int i = 0; i < b->overlap_len; ++i)
//        {
//            b->overlap_left[i] = b->in_left[i + b->overlap_len][0] * scale;
//            b->overlap_right[i] = b->in_right[i + b->overlap_len][0] * scale;
//        }
    }
}


extern "C"
void binauralizer_process_fftifft(void *hdr, const float *in_block, float *out_block, int frames)
{
    if (!hdr || !in_block || !out_block)    return;
    auto *b = (Binauralizer*)               hdr;
    if (FFTW3_DEBUG)    ALOGD("binauralizer_process_fftifft %p -> %p +%d, %p", in_block, out_block, frames, b);

    assert( frames == b->block_size );

    memset(b->in_left, 0,  sizeof(fftw_complex) * b->fft_size);
    memset(b->in_right, 0, sizeof(fftw_complex) * b->fft_size);
    memset(b->out_left, 0,  sizeof(fftw_complex) * b->fft_size);
    memset(b->out_right, 0, sizeof(fftw_complex) * b->fft_size);
    memset(b->dst_left, 0,  sizeof(fftw_complex) * b->fft_size);
    memset(b->dst_right, 0, sizeof(fftw_complex) * b->fft_size);

    for (int i = 0; i < b->block_size; ++i)
    {
        float hanning = 1; //0.5f - 0.5f * cos(2 * M_PI * i / (b->block_size - 1));
        b->in_left[i][0] = in_block[2*i] * hanning; // b->window[i] *
        b->in_right[i][0] = in_block[2*i +1] * hanning; // b->window[i] *
    }

    // 2. 执行 FFT
    fftw_execute(b->p_forward_left);
    fftw_execute(b->p_forward_right);

    // 3. 频域相乘 (Y(k) = X(k) * H(k))
    for (int i = 0; i < b->fft_size; ++i)
    {
        if (FFTW3_DEBUG){
            b->out_left[i][0] *= 5;
            b->out_left[i][1] *= 5;
            b->out_right[i][0] *= 0.001;
            b->out_right[i][1] *= 0.001;
        }else{
//             左耳
            float re = b->out_left[i][0] * b->H_left[i][0] - b->out_left[i][1] * b->H_left[i][1];
            float im = b->out_left[i][0] * b->H_left[i][1] + b->out_left[i][1] * b->H_left[i][0];
            b->out_left[i][0] = re;
            b->out_left[i][1] = im;
    //             右耳
             re = b->out_right[i][0] * b->H_right[i][0] - b->out_right[i][1] * b->H_right[i][1];
             im = b->out_right[i][0] * b->H_right[i][1] + b->out_right[i][1] * b->H_right[i][0];
            b->out_right[i][0] = re;
            b->out_right[i][1] = im;
        }
    }

    // 4. 执行 IFFT
    fftw_execute(b->p_inverse_left);
    fftw_execute(b->p_inverse_right);

    // 5. 重叠相加
    const float scale = 1.0f / b->fft_size;
    for (int i = 0; i < b->block_size; ++i)
    {
        // 应用重叠并缩放 写入输出
        out_block[i * 2] = (float)(b->dst_left [i][0] * scale) + b->overlap_left[i];
        out_block[i*2+1] = (float)(b->dst_right[i][0] * scale) + b->overlap_right[i];
    }

    // 6. 更新重叠缓冲区
    // 重叠缓冲区保存：当前块IFFT结果中，“超出当前输出长度”的部分（用于下一块的重叠相加）
    for (int i = 0; i < b->fft_size - b->block_size; ++i)
    {
        // 取当前块的 [block_size, block_size + overlap_len) 部分作为下一块的重叠
        b->overlap_left[i]  = (float)(b->dst_left[b->block_size + i][0] * scale);
        b->overlap_right[i] = (float)(b->dst_right[b->block_size + i][0] * scale);
    }
}

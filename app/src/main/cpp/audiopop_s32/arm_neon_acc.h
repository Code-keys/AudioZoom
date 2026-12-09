//
// Created by mi on 2026/6/9.
//

#ifndef KWS_SYSTEM_ARM_NEON_ACC_H
#define KWS_SYSTEM_ARM_NEON_ACC_H

/*
 * 4. 常用 NEON Intrinsics 速查表
  ┌────────┬──────────────────────────────┬───────────────────────────┐
  │  操作  │          Intrinsics          │           说明            │
  ├────────┼──────────────────────────────┼───────────────────────────┤
  │ 加载   │ vld1q_f32(ptr)               │ 加载 4 个 float           │
  ├────────┼──────────────────────────────┼───────────────────────────┤
  │ 存储   │ vst1q_f32(ptr, val)          │ 存储 4 个 float           │
  ├────────┼──────────────────────────────┼───────────────────────────┤
  │ 加法   │ vaddq_f32(a, b)              │ 4 路并行加法              │
  ├────────┼──────────────────────────────┼───────────────────────────┤
  │ 乘法   │ vmulq_f32(a, b)              │ 4 路并行乘法              │
  ├────────┼──────────────────────────────┼───────────────────────────┤
  │ 乘累加 │ vfmaq_f32(acc, a, b)         │ acc += a * b              │
  ├────────┼──────────────────────────────┼───────────────────────────┤
  │ 广播   │ vmovq_n_f32(val)             │ 4 个 lane 都设为 val      │
  ├────────┼──────────────────────────────┼───────────────────────────┤
  │ 最大值 │ vmaxq_f32(a, b)              │ 逐 lane 取 max            │
  ├────────┼──────────────────────────────┼───────────────────────────┤
  │ 减法   │ vsubq_f32(a, b)              │ 4 路并行减法              │
  ├────────┼──────────────────────────────┼───────────────────────────┤
  │ ReLU   │ vmaxq_f32(v, vmovq_n_f32(0)) │ 逐 lane ReLU              │
  ├────────┼──────────────────────────────┼───────────────────────────┤
  │ 水平加 │ vaddvq_f32(v)                │ 4 个 lane 求和（AArch64） │
  └────────┴──────────────────────────────┴───────────────────────────┘
 * */

#include <stdint.h>
#include <stdio.h>
#include <sys/types.h>
#include <arm_neon.h>
#include <string.h>

// #if defined(__ARM_NEON) || defined(__ARM_NEON__)

// UNROLL = 每次处理几个 float（必须是 4 的倍数）
#define NEON_ADD_UNROLL_FP32(a, b, c, n, UNROLL)                             \
      do {                                                                 \
          if ((n) % (UNROLL)) return -1;                                   \
          for (ssize_t _i = 0; _i < (n); _i += (UNROLL)) {                \
              for (ssize_t _j = 0; _j < (UNROLL); _j += 4) {              \
                  float32x4_t _va = vld1q_f32((a) + _i + _j);             \
                  float32x4_t _vb = vld1q_f32((b) + _i + _j);             \
                  vst1q_f32((c) + _i + _j, vaddq_f32(_va, _vb));          \
              }                                                            \
          }                                                                \
      } while (0)


// UNROLL = 每次处理几个 float（必须是 4 的倍数）
#define NEON_SUB_UNROLL_FP32(a, b, c, n, UNROLL)                             \
      do {                                                                 \
          if ((n) % (UNROLL)) return -1;                                   \
          for (ssize_t _i = 0; _i < (n); _i += (UNROLL)) {                \
              for (ssize_t _j = 0; _j < (UNROLL); _j += 4) {              \
                  float32x4_t _va = vld1q_f32((a) + _i + _j);             \
                  float32x4_t _vb = vld1q_f32((b) + _i + _j);             \
                  vst1q_f32((c) + _i + _j, vsubq_f32(_va, _vb));          \
              }                                                            \
          }                                                                \
      } while (0)

/* ========== float32 Convolution, Pooling, ReLU ========== */
/**
 * 1D convolution for float32
 * @param input      输入信号
 * @param kernel     卷积核权重
 * @param bias       偏置 (可为NULL)
 * @param output     输出信号
 * @param input_len  输入长度
 * @param kernel_len 卷积核长度
 * @param stride     步长
 * @param padding    填充大小 (两侧各补零个数)
 * @return output_len on success, -1 on error
 */
static inline int conv1d_f32(const float* input, const float* kernel,
                             const float* bias, float* output,
                             int input_len, int kernel_len,
                             int stride, int padding) {
    /*
     * conv1d_f32
     *      ;
     * */
    if (!input || !kernel || !output || input_len <= 0 ||
        kernel_len <= 0 || stride <= 0) {
        //("[ERROR] conv1d_f32: Invalid params\n");
        return -1;
    }
    int out_len = (input_len + 2 * padding - kernel_len) / stride + 1;
    for (int o = 0; o < out_len; o++) {
        float sum = 0.0f;
        int start = o * stride - padding;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        int k = 0;
        float32x4_t vsum = vdupq_n_f32(0.0f);
        for (; k + 3 < kernel_len; k += 4) {
            int idx = start + k;
            float in0 = (idx >= 0 && idx < input_len) ? input[idx] : 0.0f;
            float in1 = (idx + 1 >= 0 && idx + 1 < input_len) ? input[idx + 1] : 0.0f;
            float in2 = (idx + 2 >= 0 && idx + 2 < input_len) ? input[idx + 2] : 0.0f;
            float in3 = (idx + 3 >= 0 && idx + 3 < input_len) ? input[idx + 3] : 0.0f;
            float32x4_t vin = {in0, in1, in2, in3};
            float32x4_t vker = vld1q_f32(&kernel[k]);
            vsum = vmlaq_f32(vsum, vin, vker);
        }
        sum = vaddvq_f32(vsum);
        for (; k < kernel_len; k++) {
            int idx = start + k;
            float in_val = (idx >= 0 && idx < input_len) ? input[idx] : 0.0f;
            sum += in_val * kernel[k];
        }
#else
        for (int k = 0; k < kernel_len; k++) {
            int idx = start + k;
            float in_val = (idx >= 0 && idx < input_len) ? input[idx] : 0.0f;
            sum += in_val * kernel[k];
        }
#endif
        if (bias) sum += *bias;
        output[o] = sum;
    }
    return out_len;
}

/**
 * 1D convolution + ReLU 融合 for float32
 */
static inline int conv1d_relu_f32(const float* input, const float* kernel,
                                  const float* bias, float* output,
                                  int input_len, int kernel_len,
                                  int stride, int padding) {
    if (!input || !kernel || !output || input_len <= 0 ||
        kernel_len <= 0 || stride <= 0) {
        //("[ERROR] conv1d_relu_f32: Invalid params\n");
        return -1;
    }
    int out_len = (input_len + 2 * padding - kernel_len) / stride + 1;
    for (int o = 0; o < out_len; o++) {
        float sum = 0.0f;
        int start = o * stride - padding;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        int k = 0;
        float32x4_t vsum = vdupq_n_f32(0.0f);
        for (; k + 3 < kernel_len; k += 4) {
            int idx = start + k;
            float in0 = (idx >= 0 && idx < input_len) ? input[idx] : 0.0f;
            float in1 = (idx + 1 >= 0 && idx + 1 < input_len) ? input[idx + 1] : 0.0f;
            float in2 = (idx + 2 >= 0 && idx + 2 < input_len) ? input[idx + 2] : 0.0f;
            float in3 = (idx + 3 >= 0 && idx + 3 < input_len) ? input[idx + 3] : 0.0f;
            float32x4_t vin = {in0, in1, in2, in3};
            float32x4_t vker = vld1q_f32(&kernel[k]);
            vsum = vmlaq_f32(vsum, vin, vker);
        }
        sum = vaddvq_f32(vsum);
        for (; k < kernel_len; k++) {
            int idx = start + k;
            float in_val = (idx >= 0 && idx < input_len) ? input[idx] : 0.0f;
            sum += in_val * kernel[k];
        }
#else
        for (int k = 0; k < kernel_len; k++) {
            int idx = start + k;
            float in_val = (idx >= 0 && idx < input_len) ? input[idx] : 0.0f;
            sum += in_val * kernel[k];
        }
#endif
        if (bias) sum += *bias;
        output[o] = sum > 0.0f ? sum : 0.0f;
    }
    return out_len;
}

/**
 * 1D mean pooling for float32
 * @param input      输入信号
 * @param output     输出信号
 * @param input_len  输入长度
 * @param pool_size  池化窗口大小
 * @param stride     步长
 * @return output_len on success, -1 on error
 */
static inline int meanpool_f32(const float* input, float* output,
                               int input_len, int pool_size, int stride) {
    if (!input || !output || input_len <= 0 || pool_size <= 0 || stride <= 0) {
        printf("[ERROR] meanpool_f32: Invalid params\n");
        return -1;
    }
    int out_len = (input_len - pool_size) / stride + 1;
    float inv_pool = 1.0f / (float)pool_size;
    for (int o = 0; o < out_len; o++) {
        float sum = 0.0f;
        int start = o * stride;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        int k = 0;
        float32x4_t vsum = vdupq_n_f32(0.0f);
        for (; k + 3 < pool_size; k += 4) {
            float32x4_t vdata = vld1q_f32(&input[start + k]);
            vsum = vaddq_f32(vsum, vdata);
        }
        sum = vaddvq_f32(vsum);
        for (; k < pool_size; k++) {
            sum += input[start + k];
        }
#else
        for (int k = 0; k < pool_size; k++) {
            sum += input[start + k];
        }
#endif
        output[o] = sum * inv_pool;
    }
    return out_len;
}

/**
 * 1D max pooling for float32
 * @param input      输入信号
 * @param output     输出信号
 * @param input_len  输入长度
 * @param pool_size  池化窗口大小
 * @param stride     步长
 * @return output_len on success, -1 on error
 */
static inline int maxpool_f32(const float* input, float* output,
                              int input_len, int pool_size, int stride) {
    if (!input || !output || input_len <= 0 || pool_size <= 0 || stride <= 0) {
        printf("[ERROR] maxpool_f32: Invalid params\n");
        return -1;
    }
    int out_len = (input_len - pool_size) / stride + 1;
    for (int o = 0; o < out_len; o++) {
        int start = o * stride;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        float32x4_t vmax = vdupq_n_f32(-1e-10);
        int k = 0;
        for (; k + 3 < pool_size; k += 4) {
            float32x4_t vdata = vld1q_f32(&input[start + k]);
            vmax = vmaxq_f32(vmax, vdata);
        }
        float max_val = vmaxvq_f32(vmax);
        for (; k < pool_size; k++) {
            if (input[start + k] > max_val) max_val = input[start + k];
        }
#else
        float max_val = input[start];
        for (int k = 1; k < pool_size; k++) {
            if (input[start + k] > max_val) max_val = input[start + k];
        }
#endif
        output[o] = max_val;
    }
    return out_len;
}

/**
 * ReLU 激活 for float32 (in-place)
 * @param data  数据指针
 * @param len   数据长度
 * @return 0 on success, -1 on error
 */
static inline int relu_f32(float* data, int len) {
    if (!data || len <= 0) {
        printf("[ERROR] relu_f32: Invalid params\n");
        return -1;
    }
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    float32x4_t vzero = vdupq_n_f32(0.0f);
    int i = 0;
    for (; i + 3 < len; i += 4) {
        float32x4_t vdata = vld1q_f32(&data[i]);
        vdata = vmaxq_f32(vdata, vzero);
        vst1q_f32(&data[i], vdata);
    }
    for (; i < len; i++) {
        if (data[i] < 0.0f) data[i] = 0.0f;
    }
#else
    for (int i = 0; i < len; i++) {
        if (data[i] < 0.0f) data[i] = 0.0f;
    }
#endif
    return 0;
}

#endif //KWS_SYSTEM_ARM_NEON_ACC_H

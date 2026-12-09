#include "util.h"
#include <math.h>
#include <string.h>
#include <assert.h>

void padding(const float *ori_p, int ori_len, int pad_len, float *output) {
    assert(ori_len <= pad_len);
    if (ori_len == pad_len)
        memcpy(output, ori_p, sizeof(float) * ori_len);
    else {
        int n_left = (int) ((pad_len - ori_len) / 2);
        for (int i = 0; i < pad_len; i++)
            output[i] = 0;
        memcpy(output + n_left, ori_p, sizeof(float) * ori_len);
    }
}

void diff1(const float *x, size_t n, float *output) {
    for (size_t i = 0; i < n - 1; i++)
        output[i] = (x[i] - x[i + 1]);
}

void diff1_binary(const float *x, size_t n, float *output, float threshold) {
    for (size_t i = 0; i < n - 1; i++)
        output[i] = (x[i] - x[i + 1]) > threshold ? 1 : 0;
}

/// vector mod calculation
static float mod(const float *array, size_t n) {
    float mod_v = 0;
    for (size_t i = 0; i < n; i++)
        mod_v += pow(array[i], 2);
    return sqrt(mod_v);
}

float cos_corr_calc(const float *array1, const float *array2, size_t n) {
    float cos_sim;
    float dot_prod = 0;
    float mod_arr1 = mod(array1, n);
    float mod_arr2 = mod(array2, n);

    for (size_t i = 0; i < n; i++)
        dot_prod += array1[i] * array2[i];
    cos_sim = dot_prod / (mod_arr1 * mod_arr2 + eps);
    return cos_sim;
}

/* standard deviation calc */
static float std_calc(float *x, size_t n) {
    float v_mean = 0;
    float v_std = 0;
    for (size_t i = 0; i < n; i++)
        v_mean += x[i];
    v_mean = v_mean / n;
    for (size_t i = 0; i < n; i++)
        v_std += pow(x[i] - v_mean, 2);
    v_std = sqrt(v_std / n);
    return v_std;
}

float variation_speed_calc(float *x, size_t n) {
    diff1(x, n, x);

    int reg_cnt = 0;
    for (size_t i = 0; i < n - 1; i++) {
        if (x[i] != 0) {
            x[reg_cnt] = (float) i + 1;
            reg_cnt += 1;
        }
    }
    if (reg_cnt <= 2)
        return (1 / eps); // no variation but set a large number

    for (int low = 0, high = reg_cnt - 1; low < high; low++, high--) {
        float temp = x[low];
        x[low] = x[high];
        x[high] = temp;
    }
    diff1(x, reg_cnt, x);
    return std_calc(x, reg_cnt - 1);
}

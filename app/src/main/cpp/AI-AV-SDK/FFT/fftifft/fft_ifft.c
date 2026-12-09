//
// Created by mi on 2025/10/16.
//

/**
 * FFT transform and magnitude calculation
 * Performance: fft~25us, magnitude calc~40us
 * */
#include <string.h>
#include <stdlib.h>
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif
// extern int istft( ... );
extern  int fft(float *real_part_pos, float *imag_part_pos, int fft_len);
extern  int ifft(float *real_part_pos, float *imag_part_pos, int fft_len);
extern  int stft(float *signal, float *stft, int sz, int fft_len, int hop_len);
extern int magnitude_db_calc(const float *signal_t, float *magnitude, int fft_len);

static void make_sintbl(int n, float *sintbl)
{
    int i, n2, n4, n8;
    float c, s, dc, ds, t;
    n2 = n / 2;
    n4 = n / 4;
    n8 = n / 8;
    t = sin(M_PI / n);
    dc = 2 * t * t;
    ds = sqrt(dc * (2 - dc));
    t = 2 * dc;
    c = sintbl[n4] = 1;
    s = sintbl[0] = 0;
    for (i = 1; i < n8; i++) {
        c -= dc;
        dc += t * c;
        s += ds;
        ds -= t * s;
        sintbl[i] = s;
        sintbl[n4 - i] = c;
    }
    if (n8 != 0)
        sintbl[n8] = sqrt(0.5);
    for (i = 0; i < n4; i++)
        sintbl[n2 - i] = sintbl[i];
    for (i = 0; i < n2 + n4; i++)
        sintbl[i + n2] = -sintbl[i];
}
static void make_bitrev(int n, int *bitrev)
{
    int i, j, k, n2;
    n2 = n / 2;
    i = j = 0;
    for (;;) {
        bitrev[i] = j;
        if (++i >= n)
            break;
        k = n2;
        while (k <= j) {
            j -= k;
            k /= 2;
        }
        j += k;
    }
}

int fft(float *real_part_pos, float *imag_part_pos, int fft_len)
{
    static int last_n = 0;         /* previous n */
    static int *bitrev = NULL;     /* bit reversal table */
    static float *sintbl = NULL; /* trigonometric function table */
    int i, j, k, ik, h, d, k2, n4, inverse;
    float t, s, c, dx, dy;
    /* preparation */
    if (fft_len < 0) {
        fft_len = -fft_len;
        inverse = 1; /* inverse transform */
    } else {
        inverse = 0;
    }
    n4 = fft_len / 4;
    if (fft_len != last_n || fft_len == 0) {
        last_n = fft_len;
        if (sintbl != NULL)
            free(sintbl);
        if (bitrev != NULL)
            free(bitrev);
        if (fft_len == 0)
            return 1; /* free the memory */
        sintbl = (float *) malloc((fft_len + n4) * sizeof(float));
        bitrev = (int *) malloc(fft_len * sizeof(int));
        if (sintbl == NULL || bitrev == NULL) {
            // Error("%s in %f(%d): out of memory\n", __func__, __FILE__, __LINE__);
            return 1;
        }
        make_sintbl(fft_len, sintbl);
        make_bitrev(fft_len, bitrev);
    }
    /* bit reversal */
    for (i = 0; i < fft_len; i++) {
        j = bitrev[i];
        if (i < j) {
            t = real_part_pos[i];
            real_part_pos[i] = real_part_pos[j];
            real_part_pos[j] = t;
            t = imag_part_pos[i];
            imag_part_pos[i] = imag_part_pos[j];
            imag_part_pos[j] = t;
        }
    }
    /* transformation */
    for (k = 1; k < fft_len; k = k2) {
        h = 0;
        k2 = k + k;
        d = fft_len / k2;
        for (j = 0; j < k; j++) {
            c = sintbl[h + n4];
            if (inverse)
                s = -sintbl[h];
            else
                s = sintbl[h];
            for (i = j; i < fft_len; i += k2) {
                ik = i + k;
                dx = s * imag_part_pos[ik] + c * real_part_pos[ik];
                dy = c * imag_part_pos[ik] - s * real_part_pos[ik];
                real_part_pos[ik] = real_part_pos[i] - dx;
                real_part_pos[i] += dx;
                imag_part_pos[ik] = imag_part_pos[i] - dy;
                imag_part_pos[i] += dy;
            }
            h += d;
        }
    }
    if (inverse) {
        /* divide by n in case of the inverse transformation */
        for (i = 0; i < fft_len; i++) {
            real_part_pos[i] /= fft_len;
            imag_part_pos[i] /= fft_len;
        }
    }
    return 0;
}

int ifft(float *real_part_pos, float *imag_part_pos, int fft_len)
{
    int i;

    /* 1. 取共轭复数 */
    for (i = 0; i < fft_len; i++) {
        imag_part_pos[i] = -imag_part_pos[i];
    }

    /* 2. 执行FFT */
    if (fft(real_part_pos, imag_part_pos, fft_len) != 0) {
        return 1; // Error
    }

    /* 3. 再次取共轭并归一化 */
    for (i = 0; i < fft_len; i++) {
        imag_part_pos[i] = -imag_part_pos[i];
        real_part_pos[i] /= fft_len;
        imag_part_pos[i] /= fft_len;
    }

    return 0;
}

int magnitude_db_calc(const float* signal_t, float* magnitude, int fft_len)
{
    static float* spec = NULL;
    static int last_fft_len;
    static float* window = NULL;
    if(last_fft_len!=fft_len)
    {
        last_fft_len = fft_len;
        if(spec!=NULL) free(spec);
        spec = (float*) malloc(sizeof(float)*fft_len*2);
        if(spec==NULL) return 1;
        if(window!=NULL) free(window);
        window = (float*) malloc(sizeof(float)*fft_len);
        if(window==NULL) return 1;
        for(int i=0; i<fft_len; i++) window[i] = 0.5 * (1 - cos(2*M_PI*i/(fft_len-1)));
    }
    memcpy(spec, signal_t, sizeof(float)*fft_len);
    for(int i=0; i<fft_len; i++) spec[i] *= window[i];
    for(int i=0; i<fft_len; i++) spec[i+fft_len] = 0;
    int err = fft(spec, spec+fft_len, fft_len);
    if(err!=0) return 1;

    int rN = (int)(fft_len / 2);
    for(int i=0; i<rN; i++)
    {
        magnitude[i] = pow(spec[i], 2) + pow(spec[i+fft_len], 2);
//        magnitude[i] = 10 * log10(magnitude[i] + 1e-9);
    }
    return 0;
}

int stft(float *signal, float *stft, int sz, int fft_len, int hop_len)
{
    int ret = 0;
    int i = 0;
    for(i = 0; i * hop_len + fft_len < sz; i++)
    {
        ret += magnitude_db_calc(signal + i * hop_len, stft + i * fft_len / 2, fft_len);
    }
    return i;
};

int istft(float *stft, float *signal, int num_frame, int frame_sz, int hop_len)
{
    int ret = 0;

    return ret;
};
/*
 *  Copyright (c) 2003-2004, Mark Borgerding. All rights reserved.
 *  This file is part of KISS FFT - https://github.com/mborgerding/kissfft
 *
 *  SPDX-License-Identifier: BSD-3-Clause
 *  See COPYING file for more information.
 */

#include "kiss_fftndr.h"
#include "_kiss_fft_guts.h"
#define MAX(x,y) ( ( (x)<(y) )?(y):(x) )

struct kiss_fftndr_state
{
    int dimReal;
    size_t dimOther;
    kiss_fftr_cfg cfg_r;
    kiss_fftnd_cfg cfg_nd;
    void * tmpbuf;
};

static size_t prod(const int *dims, int ndims)
{
    size_t x=1;
    while (ndims--) 
        x *= *dims++;
    return x;
}

kiss_fftndr_cfg kiss_fftndr_alloc(const int *dims,int ndims,int inverse_fft,void*mem,size_t*lenmem)
{
    KISS_FFT_ALIGN_CHECK(mem)

    kiss_fftndr_cfg st = NULL;
    size_t nr=0 , nd=0,ntmp=0;
    int dimReal = dims[ndims-1];
    size_t dimOther = prod(dims,ndims-1);
    size_t memneeded;
    char * ptr = NULL;
    int k,check;

    (void)kiss_fftr_alloc(dimReal,inverse_fft,NULL,&nr);
    (void)kiss_fftnd_alloc(dims,ndims-1,inverse_fft,NULL,&nd);
    ntmp =
        MAX( 2*dimOther , dimReal+2) * sizeof(kiss_fft_scalar)  // freq buffer for one pass
        + dimOther*(size_t)(dimReal+2) * sizeof(kiss_fft_scalar);  // large enough to hold entire input in case of in-place

    memneeded = KISS_FFT_ALIGN_SIZE_UP(sizeof( struct kiss_fftndr_state )) + KISS_FFT_ALIGN_SIZE_UP(nr) + KISS_FFT_ALIGN_SIZE_UP(nd) + KISS_FFT_ALIGN_SIZE_UP(ntmp);

    /* check for overflow */
    check = memneeded;
    for (k=0;k<ndims;++k) {
        check /= dims[k];
        if (check <= sizeof(kiss_fft_scalar)) {
            if (lenmem!=NULL)
                *lenmem = (size_t)(-1);
            return NULL;
        }
    }

    if (lenmem==NULL) {
        ptr = (char*) malloc(memneeded);
    }else{
        if (*lenmem >= memneeded)
            ptr = (char *)mem;
        *lenmem = memneeded; 
    }
    if (ptr==NULL)
        return NULL;
    
    st = (kiss_fftndr_cfg) ptr;
    memset( st , 0 , memneeded);
    ptr += KISS_FFT_ALIGN_SIZE_UP(sizeof(struct kiss_fftndr_state));
    
    st->dimReal = dimReal;
    st->dimOther = dimOther;
    st->cfg_r = kiss_fftr_alloc( dimReal,inverse_fft,ptr,&nr);
    ptr += KISS_FFT_ALIGN_SIZE_UP(nr);
    st->cfg_nd = kiss_fftnd_alloc(dims,ndims-1,inverse_fft, ptr,&nd);
    ptr += KISS_FFT_ALIGN_SIZE_UP(nd);
    st->tmpbuf = ptr;

    return st;
}

void kiss_fftndr(kiss_fftndr_cfg st,const kiss_fft_scalar *timedata,kiss_fft_cpx *freqdata)
{
    size_t k1,k2;
    size_t dimReal = (size_t)st->dimReal;
    size_t dimOther = st->dimOther;
    int nrbins = dimReal/2+1;

    kiss_fft_cpx * tmp1 = (kiss_fft_cpx*)st->tmpbuf; 
    kiss_fft_cpx * tmp2 = tmp1 + MAX(nrbins,dimOther);

    // timedata is N0 x N1 x ... x Nk real

    // take a real chunk of data, fft it and place the output at correct intervals
    for (k1=0;k1<dimOther;++k1) {
        kiss_fftr( st->cfg_r, timedata + k1*dimReal , tmp1 ); // tmp1 now holds nrbins complex points
        for (k2=0;k2<nrbins;++k2)
           tmp2[ k2*dimOther+k1 ] = tmp1[k2];
    }

    for (k2=0;k2<nrbins;++k2) {
        kiss_fftnd(st->cfg_nd, tmp2+k2*dimOther, tmp1);  // tmp1 now holds dimOther complex points
        for (k1=0;k1<dimOther;++k1) 
            freqdata[ k1*(nrbins) + k2] = tmp1[k1];
    }
}

void kiss_fftndri(kiss_fftndr_cfg st,const kiss_fft_cpx *freqdata,kiss_fft_scalar *timedata)
{
    int k1,k2;
    int dimReal = st->dimReal;
    int dimOther = st->dimOther;
    int nrbins = dimReal/2+1;
    kiss_fft_cpx * tmp1 = (kiss_fft_cpx*)st->tmpbuf; 
    kiss_fft_cpx * tmp2 = tmp1 + MAX(nrbins,dimOther);

    for (k2=0;k2<nrbins;++k2) {
        for (k1=0;k1<dimOther;++k1) 
            tmp1[k1] = freqdata[ k1*(nrbins) + k2 ];
        kiss_fftnd(st->cfg_nd, tmp1, tmp2+k2*dimOther);
    }

    for (k1=0;k1<dimOther;++k1) {
        for (k2=0;k2<nrbins;++k2)
            tmp1[k2] = tmp2[ k2*dimOther+k1 ];
        kiss_fftri( st->cfg_r,tmp1,timedata + k1*dimReal);
    }
}

/*
 * ============================================================
 *  Demo: 多维实数 FFT / IFFT (2D 4x6 纯实数, int16 定点)
 *  编译: gcc -O2 -DNDEBUG -DDEMO_MAIN -o demo_fftndr \
 *        kiss_fft.c kiss_fftr.c kiss_fftnd.c kiss_fftndr.c -lm
 * ============================================================
 */
#ifdef DEMO_MAIN
#include <stdio.h>
#include <math.h>

int main(void)
{
    /*
     * 2D: 4行 x 6列 纯实数
     * dims 顺序: {ROWS, COLS}, 最后一维 (COLS) 是实数维, 必须偶数.
     * kiss_fftndr 内部用 dims[ndims-1]=COLS 做实数 FFT, 前面的维度做复数 FFT.
     */
    const int ROWS = 4, COLS = 6;
    const int N = ROWS * COLS;
    const int dims[2] = {ROWS, COLS};
    int16_t timedata[N], recovered[N];
    int nrbins = COLS/2 + 1;
    kiss_fft_cpx freqdata[ROWS * nrbins];

    printf("=== [kiss_fftndr] 2D 实数 FFT/IFFT Demo (4x6, FIXED_POINT=16) ===\n\n");

    /*
     * 构造信号: 2D 余弦, 幅度缩小避免归一化溢出
     *   f[r][c] = 0.125*cos(2pi*1*c/6) + 0.0625*cos(2pi*2*r/4)
     */
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            double v = 0.125*cos(2*M_PI*1*c/COLS) + 0.0625*cos(2*M_PI*2*r/ROWS);
            timedata[r*COLS+c] = (int16_t)(v * 32767.0 + (v >= 0 ? 0.5 : -0.5));
        }
    }

    printf("输入矩阵 f[row][col]:\n");
    for (int r = 0; r < ROWS; r++) {
        printf("  ");
        for (int c = 0; c < COLS; c++)
            printf("%6d ", timedata[r*COLS+c]);
        printf("\n");
    }

    kiss_fftndr_cfg fwd = kiss_fftndr_alloc(dims, 2, 0, NULL, NULL);
    kiss_fftndr_cfg inv = kiss_fftndr_alloc(dims, 2, 1, NULL, NULL);
    if (!fwd || !inv) { fprintf(stderr, "alloc failed\n"); return 1; }

    /* 2D 实数 FFT: N 实数 → ROWS*(COLS/2+1) 复数 */
    kiss_fftndr(fwd, timedata, freqdata);

    printf("\n2D 频谱 F[row][col] (幅度, 正频率 0~%d):\n", COLS/2);
    for (int r = 0; r < ROWS; r++) {
        printf("  ");
        for (int c = 0; c < nrbins; c++) {
            int32_t re = freqdata[r*nrbins+c].r;
            int32_t im = freqdata[r*nrbins+c].i;
            int32_t e = re*re + im*im;
            int32_t mg = e > 0 ? e/2+1 : 0;
            for (int k = 0; k < 4 && mg; k++) mg = (mg + e/mg)/2;
            printf("%5d ", mg);
        }
        printf("\n");
    }

    /* 2D 实数 IFFT + 归一化
     * 总缩放与 kiss_fftnd 类似: log2(N*M) 位左移 */
    kiss_fftndri(inv, freqdata, recovered);
    int shift = 0; { int t = N; while (t > 1) { shift++; t >>= 1; } }

    printf("\nIFFT 归一化 (<<%d) 后矩阵:\n", shift);
    int64_t err = 0;
    for (int r = 0; r < ROWS; r++) {
        printf("  ");
        for (int c = 0; c < COLS; c++) {
            int16_t v = (int16_t)(recovered[r*COLS+c] << shift);
            int32_t d = (int32_t)v - timedata[r*COLS+c];
            err += (int64_t)d * d;
            printf("%6d ", v);
        }
        printf("\n");
    }
    printf("RMS 误差: %d (Q15) ≈ %.6f\n",
           (int)sqrt((double)err/N), sqrt((double)err/N)/32768.0);

    kiss_fftndr_free(fwd);
    kiss_fftndr_free(inv);
    return 0;
}
#endif /* DEMO_MAIN */

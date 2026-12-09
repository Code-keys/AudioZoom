//
// Created by mi on 2026/1/6.
//
#include <math.h>
#include "fftw3.h"

void stft_fftw3(double *signal, int signal_length, int n_fft, int hop_length, fftw_complex *stft_result)
{
    fftw_plan plan = fftw_plan_dft_1d(n_fft, NULL, NULL, FFTW_FORWARD, FFTW_ESTIMATE);
    double window[n_fft];
    for (int i = 0; i < n_fft; i++) {
        window[i] = 0.5 * (1 - cos(2 * M_PI * i / (n_fft - 1)));  // 汉宁窗
    }
    for (int t = 0; t < signal_length; t += hop_length) {
        double frame[n_fft];
        for (int i = 0; i < n_fft; i++) {
            frame[i] = signal[t + i] * window[i];
        }
        fftw_execute_dft_r2c(plan, frame, stft_result + t / hop_length * (n_fft / 2 + 1));
    }
    fftw_destroy_plan(plan);
}

void istft_fftw3(fftw_complex *stft_result, int n_fft, int hop_length, int signal_length, double *reconstructed_signal)
{
    fftw_plan plan = fftw_plan_dft_1d(n_fft, NULL, NULL, FFTW_BACKWARD, FFTW_ESTIMATE);
    double window[n_fft];
    for (int i = 0; i < n_fft; i++) {
        window[i] = 0.5 * (1 - cos(2 * M_PI * i / (n_fft - 1)));  // 汉宁窗
    }
    for (int t = 0; t < signal_length; t += hop_length) {
        double frame[n_fft];
        fftw_execute_dft_c2r(plan, stft_result + t / hop_length * (n_fft / 2 + 1), frame);
        for (int i = 0; i < n_fft; i++) {
            reconstructed_signal[t + i] += frame[i] * window[i];
        }
    }
    fftw_destroy_plan(plan);
}
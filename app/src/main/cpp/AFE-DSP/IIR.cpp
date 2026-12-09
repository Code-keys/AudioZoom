//
// Created by mi on 2025/10/17.
//
#define TAG "XCX IIR: "
#include "android/log.h"
#define ALOGD(fmt, ...) __android_log_print(ANDROID_LOG_DEBUG, TAG, fmt, __VA_ARGS__)

#include "iir/Common.h"

#include "iir/Biquad.h"
#include "iir/Cascade.h"
#include "iir/PoleFilter.h"
#include "iir/State.h"

#include "iir/Butterworth.h"
#include "iir/ChebyshevI.h"
#include "iir/ChebyshevII.h"
#include "iir/Custom.h"
#include "iir/RBJ.h"

/*
 *
 * 参数	作用	推荐值（立体声）
        相位中心频率	控制相位延迟的核心频段（人耳敏感区）	左：800~1200Hz，右：1000~1500Hz
        Q 值	相位延迟的范围（Q 越小，延迟覆盖频率越宽）	0.4~0.707（过阻尼 / 临界阻尼）
        声道幅度差	模拟声波传播的距离衰减（后声道幅度更低）	前声道：0.8~1.0，后声道：0.5~0.7
        采样率	越高，相位延迟精度越高	44100/48000Hz（音频标准）
 *
    低频增强：:
        Iir::Butterworth::LowPass<4> lfeFilter;
        lfeFilter.setup(SAMPLING_RATE, 80); // 低通截止80Hz
        double lfeOut = 1.2 * lfeFilter.filter(monoIn); // 低音增益提升
    可通过 iir1 库的response函数查看滤波器的频率响应，验证低频增强效果：
        // 计算并打印10~1000Hz的增益
        for (double freq = 10; freq <= 1000; freq += 10) {
            double normalizedFreq = freq / sampleRate;
            std::complex<double> resp = lowShelf.response(normalizedFreq);
            double gain = 20 * log10(abs(resp)); // 转换为dB
            std::cout << "频率：" << freq << "Hz → 增益：" << gain << "dB" << std::endl;
        }

    动态延迟：
        // 动态调整右声道相位频率（模拟声源移动）
        for (int i = 0; i < SAMPLE_COUNT; i++) {
            double dynamicFreq = 1200 + 300 * sin(2 * M_PI * 0.1 * t); // 0.1Hz缓慢变化
            allpassR.setupN(normFreq(dynamicFreq, SAMPLING_RATE), Q_VALUE);
            // ... 滤波逻辑
        }

    混响叠加：结合混响算法 FDN （如 Freeverb），模拟空间反射（墙壁 / 家具的声波反射），进一步增强环绕感。

 * */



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

static bool Filter_Inited[8] = {0, 0, 0};
static Iir::Butterworth::LowPass <4> G_Filter_LOW;  //  // 4th order (=2 biquads)
static Iir::Butterworth::HighPass<4> G_Filter_HIGH; //  // 4th order (=2 biquads)
static  Iir::ChebyshevII::HighPass<4> G_Filter_CheII_HIGH;
static Iir::Butterworth::BandPass<4> G_Filter_Bank; //  // 4th order (=2 biquads)

// quan 配置参数
const double PHASE_FREQ = 1000;      // 相位偏移中心频率（Hz，人耳敏感的中频）
const double Q_FACTOR = 0.707;       // Q值（临界阻尼，无共振） 1/√2

// 左右声道相位延迟差异（通过Q值/相位频率区分，可调整数值改变方位感）
static Iir::RBJ::AllPass allpassMini;
static Iir::RBJ::AllPass allpassSmall;
static Iir::RBJ::AllPass allpassMid;
static Iir::RBJ::AllPass allpassBig;

static Iir::RBJ::LowShelf lowShelf;
static Iir::RBJ::AllPass G_Filter_L, G_Filter_R;


extern "C" void* iir_init(int type, int order, double sr, double low_frequency, double high_frequency)
{
    switch (type) {
        case POINT_ALLPASS:{
            lowShelf.setup(sr, low_frequency, high_frequency,1.4 );
            break;
        }
        case LR_ALLPASS:{
            G_Filter_L.setup(sr, 1000, low_frequency); // less delay  1.0
            G_Filter_R.setup(sr, 1000, high_frequency); // more delay  0.5
            break;
        }

        case BANK_PASS:{
            assert(low_frequency < high_frequency);
            G_Filter_Bank.setup (order, sr, (low_frequency+high_frequency) / 2,
                                 (high_frequency - low_frequency) / 2);  // 去除基线漂移
            Filter_Inited[ BANK_PASS ] = true;
            return &G_Filter_Bank;
        }
        case LOW_PASS:{
            assert(low_frequency > 0);
            G_Filter_LOW.setup (order, sr, low_frequency);
            Filter_Inited[ LOW_PASS ] = true;
            return &G_Filter_LOW;
        }
        case HIGH_PASS:{
            assert(high_frequency > 0);
            G_Filter_HIGH.setup(order,sr, high_frequency);
            Filter_Inited[ HIGH_PASS ] = true;
            return &G_Filter_HIGH;
        }


        case ALL_PASS_0_5: {    // 2. 配置滤波器参数（核心：逐渐引入更大的相位延迟）
            allpassMini.setup(sr, PHASE_FREQ, Q_FACTOR * 0.5);;
            break;
        };
        case ALL_PASS_1: {
            allpassSmall.setup(sr, PHASE_FREQ, Q_FACTOR * 1);
            break;
        };
        case ALL_PASS_2:{
            allpassMid.setup(sr, PHASE_FREQ, Q_FACTOR * 2);
            break;
        }
        case ALL_PASS_3:{
            allpassBig.setup(sr, PHASE_FREQ, Q_FACTOR *3);
            break;
        }

        default:
            lowShelf.setup(sr, 150, 7, 1.0);
    }
    return nullptr;
}

extern "C" int  iir_infer_e2e(int tpe, float* samples)
{
    switch (tpe) {
        case POINT_ALLPASS:{
            *samples = lowShelf.filter( *samples );
            break;
        };
        case LOW_PASS:{
            *samples = G_Filter_LOW.filter( *samples );
            break;
        }
        case HIGH_PASS:{
            *samples = G_Filter_HIGH.filter( *samples );
            break;
        }
        case BANK_PASS: {
            *samples = G_Filter_Bank.filter(*samples);
            break;
        }
        case ALL_PASS_0_5: {
            *samples = allpassMini.filter(*samples);
            break;
        }
        case ALL_PASS_1: {
            *samples = allpassSmall.filter(*samples);
            break;
        }
        case ALL_PASS_2: {
            *samples = allpassMid.filter(*samples);
            break;
        }
        case ALL_PASS_3: {
            *samples = allpassBig.filter(*samples);
            break;
        }
        default:
            return -1;
    }
    return 0;
}

extern "C" int  iir_infer(int tpe, float* samples, int sz)
{
    switch (tpe) {
        case LR_ALLPASS:{
            for (int i = 0; i < sz; i+=2){
                samples[ i ] = G_Filter_L.filter( samples[i] );
                samples[i+1] = G_Filter_R.filter( samples[i] );
            }
        };break;
        case POINT_ALLPASS:{
            for (int i = 0; i < sz; i++)
                samples[i]  = lowShelf.filter( samples[i] );
            break;
        }
        case LOW_PASS:{
            G_Filter_LOW.reset();
            for (int i = 0; i < sz; i++)
                samples[i] = G_Filter_LOW.filter(samples[i]);
        };break;
        case HIGH_PASS: {
            G_Filter_HIGH.reset();
            for (int i = 0; i < sz; i++)
                samples[i] = G_Filter_HIGH.filter(samples[i]);
        };break;
        case BANK_PASS: {
            G_Filter_Bank.reset();
            for (int i = 0; i < sz; i++)
                samples[i] = G_Filter_Bank.filter(samples[i]);
            break;
        }
        case ALL_PASS_0_5: {
            for (int i = 0; i < sz; i++)
                samples[i] = lowShelf.filter(samples[i]);
            break;
        }
        case ALL_PASS_1:{
            for (int i = 0; i < sz; i++)
                samples[i]  = allpassSmall.filter( samples[i] );
            break;
        }
        case ALL_PASS_2:{
            for (int i = 0; i < sz; i++)
                samples[i]  = allpassMid.filter( samples[i] );
            break;
        }
        case ALL_PASS_3: {
            for (int i = 0; i < sz; i++)
                samples[i] = allpassBig.filter(samples[i]);
            break;
        }
        default:    return -1;
    }
    return 0;
}

extern "C" void iir_reset()
{
    G_Filter_LOW.reset();
    G_Filter_HIGH.reset();
    G_Filter_Bank.reset();
}

extern "C" int iir_infer_demo(){
    const int order = 4; // 4th order (=2 biquads)
    const float samplingrate = 16000; // Hz
    const float cutoff_frequency = 2000; // Hz

    Iir::Butterworth::LowPass<order> f1;
    f1.setup (samplingrate, cutoff_frequency);  // 去除基线漂移
    // f.setupN(norm_cutoff_frequency);
    ALOGD("Butterworth LowPass 去除基线漂移: %p", f1);

    Iir::ChebyshevI::LowPass<order> f2;
    const float passband_ripple_in_db = 5;
    f2.setup (samplingrate,
             cutoff_frequency,
             passband_ripple_in_db);
    // f.setupN(norm_cutoff_frequency,passband_ripple_in_db);

    Iir::ChebyshevII::HighPass<order> f3;
    double stopband_ripple_in_dB = 20;
    f3.setup (samplingrate,
             cutoff_frequency,
             stopband_ripple_in_dB);
    // f.setupN(norm_cutoff_frequency,stopband_ripple_in_dB);

    Iir::RBJ::LowPass f4;
    const float cutoff_frequency4 = 100;
    const float Q_factor = 5;
    f4.setup (samplingrate, cutoff_frequency4, Q_factor);
    f4.setupN(cutoff_frequency4, Q_factor);

    float x = 0.5, y;
    y = f1.filter( x );
    y = f1.filter( y );
    y = f1.filter( y );
    y = f1.filter( y );

    return y;
}
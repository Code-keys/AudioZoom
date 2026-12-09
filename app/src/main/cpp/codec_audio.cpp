#define LOG_TAG "[XCX] WAVE_API"

#include <util.h>

#include "codec_audio.h"
#include <cstdio>
#include <string>
#include <cstring>
#include <cstdlib>
#include <sys/stat.h>

extern "C" {
#include <libavutil/opt.h>
#include <libavutil/channel_layout.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>

#include "libavcodec/avcodec.h"
#include "libavformat/avformat.h"
#include "libswresample/swresample.h"
#include "libavutil/imgutils.h"
#include "libavutil/avutil.h"
#include "libavutil/opt.h"
#include "libavutil/log.h"
}

#define WAVE_FILE_HEADER_SIZE   sizeof(wave_header_t)

static int grab_wav_header(wave_header_t *wave_header, uint8_t *src_data) {
    // check for RIFF
    memcpy(wave_header->riff, src_data, 4);
    src_data += 4;
    if (memcmp((uint8_t *) wave_header->riff, "RIFF", 4)) {
        return 0;
    }
    // Get size
    memcpy(&wave_header->size, src_data, 4);
    src_data += 4;
    ALOGD("WAV header size [%d]\n", wave_header->size);

    // .wav file flag
    memcpy(wave_header->waveFlag, src_data, 4);
    src_data += 4;
    if (memcmp((uint8_t *) wave_header->waveFlag, "WAVE", 4)) {
        return 0;
    }
    // fmt
    memcpy(wave_header->fmt, src_data, 4);
    src_data += 4;
    if (memcmp((uint8_t *) wave_header->fmt, "fmt ", 4)) {
        return 0;
    }
    // fmt length
    memcpy(&wave_header->fmtLen, src_data, 4);
    src_data += 4;

    // Tag: PCM or not
    memcpy(&wave_header->tag, src_data, 4);
    src_data += 2;

    // Channels
    memcpy(&wave_header->channels, src_data, 4);
    src_data += 2;

    ALOGD("WAV channels [%d]\n", wave_header->channels);

    // Sample Rate in Hz
    memcpy(&wave_header->sampFreq, src_data, 4);
    src_data += 4;
    memcpy(&wave_header->bytePerSecond, src_data, 4);
    src_data += 4;

    ALOGD("WAV sample_rate [%d]\n", wave_header->sampFreq);
    ALOGD("WAV bytePerSecond [%d]\n", wave_header->bytePerSecond);

    // quantize bytes for per samp point
    memcpy(&wave_header->blockAlign, src_data, 4);
    src_data += 2;
    memcpy(&wave_header->bitSamp, src_data, 4);
    src_data += 2;

    ALOGD("WAV bitSamp [%d]\n", wave_header->bitSamp);

    // Data
    memcpy(wave_header->dataFlag, src_data, 4);
    src_data += 4;
    if (memcmp((uint8_t *) wave_header->dataFlag, "data ", 4)) {
        return 0;
    }
    memcpy(&wave_header->length, src_data, 4);
    src_data += 4;
    return wave_header->length;
};

int grab_wav_file(const char *file, wave_file_t *ret_wave) {
    wave_header_t wave_header_temp;
    FILE *wfp = fopen(file, "rb");
    if (!wfp) return -1;

    fread(&wave_header_temp, WAVE_FILE_HEADER_SIZE, 1, wfp);
    int data_len = grab_wav_header(&(ret_wave->header), (uint8_t *) &wave_header_temp);
    if (!data_len) return -2;

    char *data = new char[data_len];
    data_len = fread(data, 1, data_len, wfp);

    ret_wave->data = data;
    fclose(wfp);
    return data_len;
}

int wav2pcm(const char *wave_path, const char *pcm_path) {
    wave_file_t wave_file_temp;
    if (grab_wav_file(wave_path, &wave_file_temp)) {
        return -1;
    };
    char endwithstr[20] = "";
    sprintf(endwithstr, ".%6d_%2d_%2d.pcm", wave_file_temp.header.sampFreq,
            wave_file_temp.header.channels, wave_file_temp.header.bitSamp);

    FILE *wfp = fopen((pcm_path + std::string(endwithstr)).c_str(), "wb");
    if (!wfp) return -1;
    fwrite((&wave_file_temp)->data, 1, (&wave_file_temp)->header.length, wfp);
    fclose(wfp);
    return (&wave_file_temp)->header.length;
}

int pcm2wav(const char *wave_path, int *fmt, const char *pcm_path) {
    return 0;
}

int pcm2pcm(const char *src_file, int *fmt1, const char *dst_file, int *fmt2) {
    ALOGD("pcm2pcm %s -> %s ", src_file, dst_file);
    int ret = 0, src_rate = fmt1[0], dst_rate = fmt2[0];

    wave_file_t ret_wave = {};
    AVChannelLayout src_ch_layout, dst_ch_layout;
    enum AVSampleFormat src_sample_fmt, dst_sample_fmt; // AV_SAMPLE_FMT_S16

    uint8_t *src_data = NULL, *dst_data = NULL;
    long src_nbytes = 0, src_nb_samples = 0, dst_nbytes, dst_nb_samples;

    av_channel_layout_default(&src_ch_layout, fmt1[1]);
    av_channel_layout_default(&dst_ch_layout, fmt2[1]);

    if/* */(fmt1[2] == 1600) src_sample_fmt = AV_SAMPLE_FMT_S16; // ENCODING_PCM_16BIT
    else if (fmt1[2] == 800) src_sample_fmt = AV_SAMPLE_FMT_U8;
    else if (fmt1[2] == 3200) src_sample_fmt = AV_SAMPLE_FMT_S32;
    else if (fmt1[2] == 3201)
        src_sample_fmt = AV_SAMPLE_FMT_FLT; // ENCODING_PCM_24BIT_PACKED  ctx->bits_per_raw_sample = 24
    else return -1;

    if/* */(fmt2[2] == 1600) dst_sample_fmt = AV_SAMPLE_FMT_S16; // ENCODING_PCM_16BIT
    else if (fmt2[2] == 800) dst_sample_fmt = AV_SAMPLE_FMT_U8;
    else if (fmt2[2] == 3200) dst_sample_fmt = AV_SAMPLE_FMT_S32;
    else if (fmt2[2] == 3201)
        dst_sample_fmt = AV_SAMPLE_FMT_FLT; // ENCODING_PCM_24BIT_PACKED  ctx->bits_per_raw_sample = 24
    else return -1;

    struct SwrContext *swr_ctx = swr_alloc();
    if (!swr_ctx) return -2;
    av_opt_set_chlayout(swr_ctx, "in_chlayout", &src_ch_layout, 0);
    av_opt_set_int(swr_ctx, "in_sample_rate", src_rate, 0);
    av_opt_set_sample_fmt(swr_ctx, "in_sample_fmt", src_sample_fmt, 0);

    av_opt_set_chlayout(swr_ctx, "out_chlayout", &dst_ch_layout, 0);
    av_opt_set_int(swr_ctx, "out_sample_rate", dst_rate, 0);
    av_opt_set_sample_fmt(swr_ctx, "out_sample_fmt", dst_sample_fmt, 0);

    if ((ret = swr_init(swr_ctx)) < 0) {
        ALOGD("Failed to initialize the resampling context\n");
        return -3;
    }

    if (fmt1[3] == 0) {
        struct stat statbuf{};
        stat(src_file, &statbuf);
        src_nbytes = statbuf.st_size;
        src_data = new uint8_t[src_nbytes];
        FILE *rfp = fopen(src_file, "rb");
        if (!rfp) return -4;
        fread(src_data, 1, src_nbytes, rfp);
        fclose(rfp);
    } else if (fmt1[3] == 1) {
        grab_wav_file(src_file, &ret_wave);
        if (!ret_wave.data) return -4;
        src_data = (uint8_t *) (&ret_wave.data[0]);
        src_nbytes = ret_wave.header.length;
    } else
        return -4;

    int in_sample_aligin = av_get_bytes_per_sample(src_sample_fmt) * src_ch_layout.nb_channels;
    src_nb_samples = src_nbytes / (in_sample_aligin);

    int out_sample_aligin = av_get_bytes_per_sample(dst_sample_fmt) * dst_ch_layout.nb_channels;
    dst_nb_samples = src_nb_samples * (dst_rate / 100) / (src_rate / 100) + 256;
    dst_nbytes = dst_nb_samples * out_sample_aligin;
    dst_data = new uint8_t[dst_nbytes];
    ALOGD("swr_convert-%p: %p+%ld %p+%ld", swr_ctx, dst_data, dst_nb_samples, src_data,
          src_nb_samples);

    /* convert to destination format */
    ret = swr_convert(swr_ctx, &dst_data, dst_nb_samples,
                      (const uint8_t **) &src_data, src_nb_samples);
    if (ret <= 0) return ret * 100 + (-4);

    FILE *wfp = fopen(dst_file, "wb");
    if (!wfp) return -6;
    fwrite(dst_data, ret * out_sample_aligin, 1, wfp);
    fclose(wfp);

    swr_free(&swr_ctx);
    delete[] dst_data;
    delete[] src_data;
    return ret;
};

int pcm2mp3(const char *pcm_file_path, int *fmt1, const char *mp3_file_path) {
    FILE *pcm_file = nullptr;
    FILE *mp3_file = nullptr;
    int result = 0;

    // parser format
    AVCodecID PACK = AV_CODEC_ID_MP3;
    int src_rate = fmt1[0], dst_rate = fmt1[0];
    AVChannelLayout src_ch_layout, dst_ch_layout;
    enum AVSampleFormat src_sample_fmt, dst_sample_fmt = AV_SAMPLE_FMT_FLTP;

    av_channel_layout_default(&src_ch_layout, fmt1[1]);
    av_channel_layout_default(&dst_ch_layout, fmt1[1]);

    if/* */(fmt1[2] == 1600) {
        src_sample_fmt = AV_SAMPLE_FMT_S16;
        dst_sample_fmt = AV_SAMPLE_FMT_S16P;
    } else if (fmt1[2] == 3200) {
        src_sample_fmt = AV_SAMPLE_FMT_FLT;
        dst_sample_fmt = AV_SAMPLE_FMT_FLTP;
    } else return -1;

    // 获取mp3编码器
    ALOGD("获取mp3编码器");
    const AVCodec *avCodec = avcodec_find_encoder(PACK);
    if (!avCodec) {
        ALOGD("初始化mp3 编码器失败");
        return -1;
    }

    // 创建编码器上下文
    AVCodecContext *avCodecContext = avcodec_alloc_context3(avCodec);
    if (!avCodecContext) {
        ALOGD("avcodec_alloc_context3 失败 %p", avCodecContext);
        return -1;
    }
    avCodecContext->bit_rate = 192000;
    avCodecContext->ch_layout = dst_ch_layout;
    avCodecContext->sample_rate = dst_rate;
    avCodecContext->sample_fmt = dst_sample_fmt;
    avCodecContext->time_base = av_get_time_base_q();
    // 打开编码器
    ALOGD("打开mp3编码器");
    result = avcodec_open2(avCodecContext, avCodec, NULL);
    if (result < 0) {
        ALOGD("avcodec_open2失败: %d", result);
        return result;
    }
    ALOGD("打开mp3文件 %s", mp3_file_path);
    // 打开输出文件
    mp3_file = fopen(mp3_file_path, "wb");
    if (!mp3_file) {
        ALOGD("打开mp3文件失败");
        return -1;
    }

    // AVFrame 接受重采样的每一帧的音频数据 每帧的样本大小为1152
    AVFrame *avFrame = av_frame_alloc();
    if (!avFrame) {
        ALOGD("分配avFrame帧失败");
        return -1;
    }
    // mp3一帧的样本数为1152
    avFrame->nb_samples = 1152;
    avFrame->ch_layout = dst_ch_layout;
    avFrame->format = dst_sample_fmt;

    // 给帧分配内存空间
    result = av_frame_get_buffer(avFrame, 0);
    if (result < 0) {
        ALOGD("分配帧内存失败");
        return result;
    }

    // 重采样  创建音频重采样上下文
    ALOGD("配置重采样器上下文");
    SwrContext *swrContext = swr_alloc();
    if (!swrContext) {
        ALOGD("配置重采样上下文失败");
        return -1;
    }
    // 设置重采样输入pcm参数:通道布局:立体声 采样率:44100  样本格式 s16交错存储
    av_opt_set_chlayout(swrContext, "in_chlayout", &src_ch_layout, 0);
    av_opt_set_int(swrContext, "in_sample_rate", src_rate, 0);
    av_opt_set_sample_fmt(swrContext, "in_sample_fmt", src_sample_fmt, 0);

    // 设置重采样输出mp3参数:通道布局: 立体声 采样率:44100  样本格式 s16平面存储
    av_opt_set_chlayout(swrContext, "out_chlayout", &dst_ch_layout, 0);
    av_opt_set_int(swrContext, "out_sample_rate", dst_rate, 0);
    av_opt_set_sample_fmt(swrContext, "out_sample_fmt", dst_sample_fmt, 0);

    // 重采样初始化
    result = swr_init(swrContext);
    if (result < 0) {
        ALOGD("重采样器初始化失败,error=%d", result);
        return result;
    }

    uint8_t **input_data = nullptr;
    uint8_t **output_data = nullptr;
    int input_linesize, output_linesize;

    // 打开pcm文件
    ALOGD("打开源 pcm 文件 %s", pcm_file_path);
    pcm_file = fopen(pcm_file_path, "rb");
    if (!pcm_file) {
        ALOGD("打开 pcm 文件失败");
        return -1;
    }

    ALOGD("开始编码转换");

    // 给pcm文件数据分配空间
    result = av_samples_alloc_array_and_samples(&input_data, &input_linesize,
                                                src_ch_layout.nb_channels,
                                                avFrame->nb_samples,
                                                src_sample_fmt, 0);
    if (result < 0) {
        ALOGD("给pcm文件分配空间失败, result = %d", result);
        return result;
    }

    // 缓存重采样数据的空间分配
    result = av_samples_alloc_array_and_samples(&output_data, &output_linesize,
                                                dst_ch_layout.nb_channels,
                                                avFrame->nb_samples,
                                                dst_sample_fmt, 0);
    if (result < 0) {
        ALOGD("获取mp3 重采样数据失败, result=%d", result);
        return result;
    }

    // 存放编码后的数据
    AVPacket *avPacket = av_packet_alloc();
    if (!avPacket) {
        ALOGD("分配 avPacket 内存失败");
        return -1;
    }

    ALOGD("==========循环读入帧==========");
    long total_size = 0;
    while (!feof(pcm_file)) {
        long read_size = (long) fread(input_data[0], src_ch_layout.nb_channels *
                                                     av_get_bytes_per_sample(src_sample_fmt),
                                      avFrame->nb_samples, pcm_file);
        total_size += read_size;
        if ((total_size / read_size) % 50 == 0) {
            ALOGD("读取数据:%ld, 字节; 累计: %ld 字节", read_size, total_size);
        }

        if (read_size <= 0) break;

        // 重采样
        result = swr_convert(swrContext, output_data, avFrame->nb_samples,
                             (const uint8_t **) input_data, avFrame->nb_samples);
        if (result < 0) {
            ALOGD("音频编码失败,错误信息 %d", result);
            return result;
        }
        // 将重采样后的数据存入frame，MP3是s16p 先存放左声道的数据 后存放右声道的数据， data[0]是左声道，1是右声道
        for (int i = 0; i < src_ch_layout.nb_channels; i++) {
            avFrame->data[i] = output_data[i];
        }

        // 编码，写入mp3文件，实际上是对frame这个结构体里面的数据进行编码操作,发送到编码线程:使用编码器  和 存储数据的frame
        result = avcodec_send_frame(avCodecContext, avFrame);
        if (result < 0) {
            ALOGD("mp3编码失败,错误信息:%d", result);
            return result;
        }

        while (result >= 0) {
            // 接收编码后的数据，使用编码器 和 存储编码数据的pkt, 有可能需要多次才能接收完成
            result = avcodec_receive_packet(avCodecContext, avPacket);

            // AVERROR_EOF表示没有数据了 这两个错误不影响继续接收数据
            if (result == AVERROR_EOF || result == AVERROR(EAGAIN)) continue;
            else if (result < 0) break;

            fwrite(avPacket->data, 1, avPacket->size, mp3_file);
            av_packet_unref(avPacket);
        }
    }
    // 告诉解码器没有帧了,如果没有这几行的逻辑，在关闭 avCodecContext 可能会提示 * fames left in the queu on closing
    avcodec_send_frame(avCodecContext, __null);
    while (avcodec_receive_packet(avCodecContext, avPacket) != AVERROR_EOF);

    // 关闭缓存
    if (input_data) {
        av_free(input_data);
    }
    if (output_data) {
        av_free(output_data);
    }
    ALOGD("关闭文件");
    fclose(pcm_file);
    fclose(mp3_file);
    ALOGD("释放资源");
    // s释放 frame pkt
    av_frame_free(&avFrame);
    av_packet_free(&avPacket);
    // 释放重采样上下文
    swr_free(&swrContext);
    // 释放编码器上下文
    avcodec_free_context(&avCodecContext);

    ALOGD("转码完成");

    return 0;
}

int format2any(const char *src_file, int *fmt1, const char *dst_file, int *fmt2) {
    if (fmt2[2] > 1000) return pcm2pcm(src_file, fmt1, dst_file, fmt2);
    else if (fmt2[2] == 0003) return pcm2mp3(src_file, fmt1, dst_file);
    else if (fmt2[2] == 0002) return pcm2wav(src_file, fmt1, dst_file);
    return -1;
}

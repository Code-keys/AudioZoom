//wav.h
#include <cstdint>

enum {
    SAMPLERATE,
    CHANNEL,
    FORMATS,
    PACKED
};
//typedef struct mp3_header{
//    unsigned int sync:11;                        //同步信息
//    unsigned int version:2;                      //版本
//    unsigned int layer: 2;                           //层
//    unsigned int error protection:1;           // CRC校验
//    unsigned int bitrate_index:4;              //位率
//    unsigned int sampling_frequency:2;         //采样频率
//    unsigned int padding:1;                    //帧长调节
//    unsigned int private:1;                    //保留字\
//    unsigned int mode:2;                         //声道模式
//    unsigned int mode extension:2;        //扩充模式
//    unsigned int copyright:1;                           // 版权
//    unsigned int original:1;                      //原版标志
//    unsigned int emphasis:2;                  //强调模式
//} mp3_header_t;

typedef struct wave_header {
    uint8_t riff[4]; // 'R I F F'
    uint32_t size;
    uint8_t waveFlag[4];//' W A V E'
    uint8_t fmt[4];//'F M T'
    uint32_t fmtLen; /* 16 for PCM */
    uint16_t tag;/* PCM = 1*/
    uint16_t channels;
    uint32_t sampFreq;
    uint16_t bitSamp;
    uint16_t blockAlign;/* = NumChannels * BitsPerSample/8 */
    uint8_t dataFlag[4];//'D A T A'
    uint32_t bytePerSecond;
    uint32_t length;/* data size */
} wave_header_t;

typedef struct wave_file {
    wave_header_t header;
    char *data;
} wave_file_t;

int grab_wav_file(const char *file, wave_file_t *ret_wave);

int pcm2wav(const char *src_file, int *fmt1, const char *dst_file);

int wav2pcm(const char *src_file, const char *dst_file);

int format2any(const char *src_file, int *fmt1, const char *dst_file, int *fmt2);

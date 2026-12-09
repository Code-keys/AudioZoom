//
// Created by mi on 2025/12/29.
//
//wav.c
#include <cstring>
#include <cstdlib>
#include <utils.h>

typedef unsigned char               uint8_t;
typedef signed char                 int8_t;
typedef unsigned short int          uint16_t;
typedef signed short int            int16_t;
typedef unsigned int                uint32_t;
typedef signed int                  int32_t;

#define WAVE_FILE_HEADER_SIZE   sizeof(wave_header_t)

typedef struct wave_header
{
    uint8_t  riff[4]; // 'R I F F'
    uint32_t size;
    uint8_t  waveFlag[4];//' W A V E'
    uint8_t  fmt[4];//'F M T'
    uint32_t fmtLen; /* 16 for PCM */
    uint16_t tag;/* PCM = 1*/
    uint16_t channels;
    uint32_t sampFreq;
    uint32_t byteRate;
    uint16_t blockAlign;/* = NumChannels * BitsPerSample/8 */
    uint16_t bitSamp;
    uint8_t  dataFlag[4];//'D A T A'
    uint32_t length; /* data size */
} wave_header_t;

typedef struct wave_file
{
    wave_header_t header;
    uint32_t *data; // the data of header
} wave_file_t;

static uint32_t get_wav_data(wave_file_t *waveFile)
{
    uint8_t *dataTemp = (uint8_t *)waveFile->data;
    // check for RIFF
    memcpy(waveFile->header.riff, dataTemp, 4);
    dataTemp +=  4;
    if( memcmp( (uint8_t*)waveFile->header.riff, "RIFF", 4) )
    {
        return 0;
    }
    // Get size
    memcpy(&waveFile->header.size, dataTemp, 4);
    dataTemp +=  4;
    printf( "WAV header size [%d]\n", waveFile->header.size);
    // .wav file flag
    memcpy(waveFile->header.waveFlag, dataTemp, 4);
    dataTemp +=  4;
    if( memcmp( (uint8_t*)waveFile->header.waveFlag, "WAVE", 4) )
        return 0;
    // fmt
    memcpy(waveFile->header.fmt, dataTemp, 4);
    dataTemp +=  4;
    if( memcmp( (uint8_t*)waveFile->header.fmt, "fmt ", 4) )
    {
        return 0;
    }
    // fmt length
    memcpy(&waveFile->header.fmtLen, dataTemp, 4);
    dataTemp +=  4;
    // Tag: PCM or not
    memcpy(&waveFile->header.tag, dataTemp, 4);
    dataTemp +=  2;
    // Channels
    memcpy(&waveFile->header.channels, dataTemp, 4);
    dataTemp +=  2;
    printf( "WAV channels [%d]\n", waveFile->header.channels);
    // Sample Rate in Hz
    memcpy(&waveFile->header.sampFreq, dataTemp, 4);
    dataTemp +=  4;
    memcpy(&waveFile->header.byteRate, dataTemp, 4);
    dataTemp +=  4;
    printf( "WAV sample_rate [%d]\n", waveFile->header.sampFreq);
    printf( "WAV byteRate [%d]\n", waveFile->header.byteRate);
    // quantize bytes for per samp point
    memcpy(&waveFile->header.blockAlign, dataTemp, 4);
    dataTemp +=  2;
    memcpy(&waveFile->header.bitSamp, dataTemp, 4);
    dataTemp +=  2;
    printf( "WAV bitSamp [%d]\n", waveFile->header.bitSamp);
    // Data
    memcpy(waveFile->header.dataFlag, dataTemp, 4);
    dataTemp +=  4;
    if( memcmp( (uint8_t*)waveFile->header.dataFlag, "data ", 4) )
    {
        return 0;
    }
    memcpy(&waveFile->header.length, dataTemp, 4);
    dataTemp +=  4;
    return 0;
}

extern "C" int* audioread_wav(const char *file_path, char* data)
{
    FILE *fp = NULL;
    int* attr = (int*) malloc( sizeof(int) * 4);

    fp = fopen(file_path, "rb");
    if (!fp) {
        ALOGD("%s can't open audio file\n", file_path);
        return nullptr;
    }

    wave_file_t wave_file_info;
    wave_file_t* newWav = &wave_file_info;
    char wav_header[WAVE_FILE_HEADER_SIZE];
    fread(wav_header, WAVE_FILE_HEADER_SIZE, 1, fp);
    memset(&wave_file_info, 0, sizeof(wave_file_t));
    newWav->data = (uint32_t *) wav_header;
    ALOGD("At %d, WAVE_FILE_HEADER_SIZE %d", __LINE__, WAVE_FILE_HEADER_SIZE);
    get_wav_data(newWav);
    ALOGD("At %d get_wav_data", __LINE__);

    uint32_t bytesToRead = newWav->header.length;
    if (data != nullptr)
    {
        ALOGD("At %d deserial_wav_file", __LINE__);
        fread(data, bytesToRead, sizeof(char), fp);
        ALOGD("At %d deserial_wav_file read data, ret  %d", __LINE__, bytesToRead);
    }

    fclose(fp);

    attr[0] = newWav->header.sampFreq;
    attr[1] = newWav->header.channels;
    attr[2] = newWav->header.bitSamp / 8;
    attr[3] = bytesToRead;
    return attr; // all bytes
}

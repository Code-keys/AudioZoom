//
// Created by mi on 2025/8/29.
// WAV file header parser — header-only, no external dependencies.
//
// Reference: IBM/Microsoft RIFF spec + WAV format
// ┌──────────────────────────────────────────────────────────┐
// │ Offset  Bytes  Field             C type                   │
// ├──────────────────────────────────────────────────────────┤
// │  0       4     riff              char[4]  "RIFF"          │
// │  4       4     fileSize          uint32_t (fileSize-8)    │
// │  8       4     wave              char[4]  "WAVE"          │
// │ 12       4     fmtId             char[4]  "fmt "          │
// │ 16       4     fmtSize           uint32_t (16 for PCM)    │
// │ 20       2     audioFormat       uint16_t (1=PCM,3=IEEE)  │
// │ 22       2     numChannels       uint16_t                 │
// │ 24       4     sampleRate        uint32_t                 │
// │ 28       4     byteRate          uint32_t                 │
// │ 32       2     blockAlign        uint16_t                 │
// │ 34       2     bitsPerSample     uint16_t                 │
// │ 36       4     dataId            char[4]  "data"          │
// │ 40       4     dataSize          uint32_t                 │
// └──────────────────────────────────────────────────────────┘
//

#ifndef WAVE_H
#define WAVE_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ========================================================================== */
/*  WAV header — 44 bytes, packed to match on-disk layout                     */
/* ========================================================================== */
typedef struct wave_header
{
    char     riff[4];          /* "RIFF"                                     */
    uint32_t fileSize;         /* file size - 8                              */
    char     wave[4];          /* "WAVE"                                     */
    char     fmtId[4];         /* "fmt " (note trailing space)               */
    uint32_t fmtSize;          /* fmt chunk size (16 for PCM)                */
    uint16_t audioFormat;      /* 1=PCM, 3=IEEE float, 6=A-law, 7=μ-law     */
    uint16_t numChannels;      /* 1=mono, 2=stereo, ...                      */
    uint32_t sampleRate;       /* 8000, 16000, 44100, 48000, ...             */
    uint32_t byteRate;         /* sampleRate * numChannels * bitsPerSample/8  */
    uint16_t blockAlign;       /* numChannels * bitsPerSample/8              */
    uint16_t bitsPerSample;    /* 8, 16, 24, 32                              */
    char     dataId[4];        /* "data"                                     */
    uint32_t dataSize;         /* raw PCM data size in bytes                 */
} wave_header_t;

/* verify struct size at compile time */
#ifdef __cplusplus
static_assert(sizeof(wave_header_t) == 44, "wave_header_t must be 44 bytes");
#else
_Static_assert(sizeof(wave_header_t) == 44, "wave_header_t must be 44 bytes");
#endif

/* ========================================================================== */
/*  WAV file = header + PCM payload                                           */
/* ========================================================================== */
typedef struct wave_file
{
    wave_header_t hdr;
    void         *pcm;         /* pointer to raw PCM data (not owned)        */
} wave_file_t;

/* ========================================================================== */
/*  Format constants                                                          */
/* ========================================================================== */
#define WAVE_FORMAT_PCM        1
#define WAVE_FORMAT_IEEE_FLOAT 3
#define WAVE_FORMAT_ALAW       6
#define WAVE_FORMAT_MULAW      7

#define WAVE_HEADER_SIZE       44

/* ========================================================================== */
/*  Convenience macros                                                        */
/* ========================================================================== */

/** Bytes per sample (single channel) */
#define WAVE_BYTES_PER_SAMPLE(w)   ((w)->hdr.bitsPerSample >> 3)

/** Bytes per frame (all channels) */
#define WAVE_BYTES_PER_FRAME(w)    ((w)->hdr.blockAlign)

/** Duration in seconds (float) */
#define WAVE_DURATION_SEC(w) \
    ((double)(w)->hdr.dataSize / ((w)->hdr.byteRate > 0 ? (w)->hdr.byteRate : 1))

/** Total sample frames (per channel) */
#define WAVE_TOTAL_FRAMES(w) \
    ((w)->hdr.blockAlign > 0 ? (w)->hdr.dataSize / (w)->hdr.blockAlign : 0)

/** Is valid PCM WAV? */
#define WAVE_IS_VALID(w) \
    (memcmp((w)->hdr.riff, "RIFF", 4) == 0 && \
     memcmp((w)->hdr.wave, "WAVE", 4) == 0 && \
     memcmp((w)->hdr.fmtId, "fmt ", 4) == 0 && \
     memcmp((w)->hdr.dataId, "data", 4) == 0)

/* ========================================================================== */
/*  API                                                                       */
/* ========================================================================== */

/**
 * Parse a WAV header from a raw 44-byte buffer.
 * Returns 0 on success, -1 on invalid header.
 */
static inline int wave_header_parse(wave_header_t *hdr, const void *buf, uint32_t bufSize)
{
    if (!hdr || !buf || bufSize < WAVE_HEADER_SIZE)
        return -1;

    memcpy(hdr, buf, WAVE_HEADER_SIZE);

    /* validate magic bytes */
    if (memcmp(hdr->riff, "RIFF", 4) != 0 ||
        memcmp(hdr->wave, "WAVE", 4) != 0 ||
        memcmp(hdr->fmtId, "fmt ", 4) != 0)
        return -1;

    return 0;
}

/**
 * Read a WAV file from disk into a wave_file_t.
 * On success, hdr is filled and pcm points to heap-allocated data.
 * Caller must free(wave->pcm) when done.
 *
 * Returns 0 on success, -1 on error.
 */
static inline int wave_file_read(wave_file_t *wave, const char *path)
{
    if (!wave || !path)
        return -1;

    memset(wave, 0, sizeof(wave_file_t));

    FILE *fp = fopen(path, "rb");
    if (!fp)
        return -1;

    /* read header */
    uint8_t hdrBuf[WAVE_HEADER_SIZE];
    if (fread(hdrBuf, 1, WAVE_HEADER_SIZE, fp) != WAVE_HEADER_SIZE)
    {
        fclose(fp);
        return -1;
    }

    if (wave_header_parse(&wave->hdr, hdrBuf, WAVE_HEADER_SIZE) != 0)
    {
        fclose(fp);
        return -1;
    }

    /* read PCM data */
    uint32_t dataSize = wave->hdr.dataSize;
    if (dataSize == 0)
    {
        /* some encoders omit dataSize; compute from file size */
        fseek(fp, 0, SEEK_END);
        long fileSize = ftell(fp);
        dataSize = (uint32_t)(fileSize - WAVE_HEADER_SIZE);
        wave->hdr.dataSize = dataSize;
        fseek(fp, WAVE_HEADER_SIZE, SEEK_SET);
    }

    wave->pcm = malloc(dataSize);
    if (!wave->pcm)
    {
        fclose(fp);
        return -1;
    }

    if (fread(wave->pcm, 1, dataSize, fp) != dataSize)
    {
        free(wave->pcm);
        wave->pcm = NULL;
        fclose(fp);
        return -1;
    }

    fclose(fp);
    return 0;
}

/**
 * Write a wave_file_t to a WAV file on disk.
 * Returns 0 on success, -1 on error.
 */
static inline int wave_file_write(const wave_file_t *wave, const char *path)
{
    if (!wave || !path || !wave->pcm)
        return -1;

    FILE *fp = fopen(path, "wb");
    if (!fp)
        return -1;

    /* update fileSize field before writing */
    wave_header_t hdr = wave->hdr;
    hdr.fileSize = WAVE_HEADER_SIZE - 8 + hdr.dataSize;
    memcpy(hdr.riff, "RIFF", 4);
    memcpy(hdr.wave, "WAVE", 4);
    memcpy(hdr.fmtId, "fmt ", 4);
    memcpy(hdr.dataId, "data", 4);

    fwrite(&hdr, 1, WAVE_HEADER_SIZE, fp);
    fwrite(wave->pcm, 1, hdr.dataSize, fp);

    fclose(fp);
    return 0;
}

/**
 * Fill a wave_header_t from PCM format parameters.
 * Does NOT allocate or set pcm pointer.
 */
static inline void wave_header_init(wave_header_t *hdr,
                                    uint32_t sampleRate,
                                    uint16_t numChannels,
                                    uint16_t bitsPerSample,
                                    uint16_t audioFormat,
                                    uint32_t dataSize)
{
    memset(hdr, 0, sizeof(wave_header_t));
    memcpy(hdr->riff, "RIFF", 4);
    hdr->fileSize     = WAVE_HEADER_SIZE - 8 + dataSize;
    memcpy(hdr->wave, "WAVE", 4);
    memcpy(hdr->fmtId, "fmt ", 4);
    hdr->fmtSize      = 16;
    hdr->audioFormat  = audioFormat;
    hdr->numChannels  = numChannels;
    hdr->sampleRate   = sampleRate;
    hdr->bitsPerSample = bitsPerSample;
    hdr->blockAlign   = numChannels * (bitsPerSample / 8);
    hdr->byteRate     = sampleRate * hdr->blockAlign;
    memcpy(hdr->dataId, "data", 4);
    hdr->dataSize     = dataSize;
}

/**
 * Print WAV header info to stdout (debug).
 */
#include "utils.h"
static inline void wave_header_dump(const wave_header_t *hdr)
{
    if (!hdr) return;
    ALOGD("WAV Header: %d\n", 0);
    ALOGD("  Format:       %.*s\n", 4, hdr->riff);
    ALOGD("  FileSize:     %u\n",   hdr->fileSize);
    ALOGD("  Wave:         %.*s\n", 4, hdr->wave);
    ALOGD("  FmtId:        %.*s\n", 4, hdr->fmtId);
    ALOGD("  FmtSize:      %u\n",   hdr->fmtSize);
    ALOGD("  AudioFormat:  %u (%s)\n", hdr->audioFormat,
           hdr->audioFormat == 1 ? "PCM" :
           hdr->audioFormat == 3 ? "IEEE_FLOAT" : "compressed");
    ALOGD("  Channels:     %u\n",   hdr->numChannels);
    ALOGD("  SampleRate:   %u Hz\n", hdr->sampleRate);
    ALOGD("  ByteRate:     %u B/s\n", hdr->byteRate);
    ALOGD("  BlockAlign:   %u\n",   hdr->blockAlign);
    ALOGD("  BitsPerSample:%u\n",   hdr->bitsPerSample);
    ALOGD("  DataId:       %.*s\n", 4, hdr->dataId);
    ALOGD("  DataSize:     %u bytes\n", hdr->dataSize);
    ALOGD("  Duration:     %.3f sec\n",
           hdr->byteRate > 0 ? (double)hdr->dataSize / hdr->byteRate : 0.0);
}

/**
 * Free PCM data allocated by wave_file_read().
 */
static inline void wave_file_free(wave_file_t *wave)
{
    if (wave && wave->pcm)
    {
        free(wave->pcm);
        wave->pcm = NULL;
    }
}

#ifdef __cplusplus
}
#endif

#endif /* WAVE_H */

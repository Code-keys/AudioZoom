//
// Created by mi on 2026/1/26.
//
#define LOG_TAG "XCX: RingBuffer"
#define LOG_NDEBUG 0

#include <stdio.h>

#include "utils.h"
#include "ring_buffer.h"

namespace std
{
    RingBuffer::RingBuffer(size_t capacity)
            : mCapacity(capacity)
            , mBuffer(new uint8_t[capacity]) {
        reset();
        ALOGD("%s", __func__ );
    }

    RingBuffer::~RingBuffer() {
        ALOGD("%s", __func__ );
    }

    bool RingBuffer::wait(Timepoint blockUntil, size_t size) {
        std::unique_lock<std::mutex> lock(mMutex);
        while (true) {
            if (mAvailableToConsume >= size) {
                return true;
            } else if (mConVar.wait_until(lock, blockUntil)
                       == std::cv_status::timeout) {
                return false;
            }
        }
        ALOGD("%s", __func__ );
    }

    size_t RingBuffer::readable() {
        std::lock_guard<std::mutex> lock(mMutex);
        return mAvailableToConsume;
    }

    size_t RingBuffer::writelable() {
        std::lock_guard<std::mutex> lock(mMutex);
        return (mCapacity - mAvailableToConsume);
    }

    int RingBuffer::reset() {
        std::lock_guard<std::mutex> lock(mMutex);
        mAvailableToConsume = 0;
        mProducePos = 0, mConsumePos = 0;
        memset(&mBuffer[0], 0, mCapacity);
        return 0;
    }

    size_t RingBuffer::produce(void *srcRaw, size_t size)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        size_t produceSize = size;

        if (!srcRaw) {
            ALOGD("%s %s", __func__ , "data is null");
            return 0;
        }

        uint8_t *src = static_cast<uint8_t *>(srcRaw);
        while (produceSize > 0) {
            size_t chunkSz = 0;
            void *dst = &mBuffer[mProducePos];

            if (mProducePos + produceSize > mCapacity) {
                chunkSz = mCapacity - mProducePos;
            } else {
                chunkSz = produceSize;
            }

            memcpy(dst, src, chunkSz);
            src += chunkSz;
            produceSize -= chunkSz;
            mProducePos = (mProducePos + chunkSz) % mCapacity;
            mAvailableToConsume += chunkSz;
            if (mAvailableToConsume > mCapacity) {
                mAvailableToConsume = mCapacity;
                mConsumePos = mProducePos;
            }
        }

        mConVar.notify_one();
        return size;
    }

    size_t RingBuffer::consume(void *dstRaw, size_t size, bool peek)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        size_t readSize = size;
        if (!dstRaw) {
            ALOGD("%s %s", __func__ , "data is null");
            return 0;
        }

        uint8_t *dst = static_cast<uint8_t *>(dstRaw);
        size_t preConsumePos = mConsumePos;
        size_t preAvailableToConsume = mAvailableToConsume;

        while (size > 0) {
            size_t chunkSz = 0;
            void *src = &mBuffer[mConsumePos];

            if (mConsumePos + size > mCapacity) {
                chunkSz = mCapacity - mConsumePos;
            } else {
                chunkSz = size;
            }

            memcpy(dst, src, chunkSz);
            dst += chunkSz;
            size -= chunkSz;
            mConsumePos = (mConsumePos + chunkSz) % mCapacity;
            mAvailableToConsume -= chunkSz;
        }

        if (peek) {
            mConsumePos = preConsumePos;
            mAvailableToConsume = preAvailableToConsume;
        }
        return readSize;
    }
}

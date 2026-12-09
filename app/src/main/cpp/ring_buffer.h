//
// Created by mi on 2026/1/26.
//

#ifndef KWS_SYSTEM_RING_BUFFER_H
#define KWS_SYSTEM_RING_BUFFER_H

#include <memory>
#include <chrono>
#include <utility>
#include <condition_variable>
#include <mutex>
#include <stdint.h>
#include <pthread.h>

namespace std {

    class RingBuffer {
    public:
        RingBuffer(size_t capacity);
        virtual ~RingBuffer();

        typedef std::chrono::time_point<std::chrono::high_resolution_clock> Timepoint;
        size_t capacity() const { return mCapacity; }
        int reset();
        bool wait(Timepoint blockUntil, size_t size);
        size_t readable();
        size_t writelable();
        size_t produce(void *data, size_t size);
        size_t consume(void *data, size_t size, bool peek = false);

    private:
        const size_t mCapacity;
        size_t mProducePos = 0;
        size_t mConsumePos = 0;
        size_t mAvailableToConsume = 0;
        std::mutex mMutex;
        std::condition_variable mConVar;
        std::unique_ptr<uint8_t[]> mBuffer;
    };

}  // aidl::android::hardware::audio::core


#endif //KWS_SYSTEM_RING_BUFFER_H

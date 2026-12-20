// Copyright EasyLink contributors. Apache-2.0
// Format at both pins: interleaved 48 kHz stereo signed PCM16. No allocation
// or index assumptions about the size of a WaveRT notification.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

struct EasyLinkPcmQueue {
    static constexpr size_t capacity = 480 * 4 * 4; // 40 ms
    uint8_t data[capacity];
    size_t readPos, size;
    uint64_t last;

    void clear() noexcept {
        memset(data, 0, sizeof(data));
        readPos = size = 0;
        last = 0;
    }

    void push(const uint8_t* source, size_t bytes, uint64_t ms) noexcept {
        if (!bytes) return;
        if (ms - last > 60) clear();
        last = ms;
        if (bytes >= capacity) {
            source += bytes - capacity;
            bytes = capacity;
            readPos = size = 0;
        }
        const size_t end = (readPos + size) % capacity;
        const size_t first = bytes < capacity - end ? bytes : capacity - end;
        memcpy(data + end, source, first);
        memcpy(data, source + first, bytes - first);
        size += bytes;
        if (size > capacity) {
            readPos = (readPos + size - capacity) % capacity;
            size = capacity;
        }
    }

    void pop(uint8_t* dest, size_t bytes, uint64_t ms) noexcept {
        if (size && ms - last > 60) clear();
        const size_t count = size < bytes ? size : bytes;
        const size_t first = count < capacity - readPos ? count : capacity - readPos;
        memcpy(dest, data + readPos, first);
        memcpy(dest + first, data, count - first);
        memset(dest + count, 0, bytes - count);
        readPos = (readPos + count) % capacity;
        size -= count;
    }
};

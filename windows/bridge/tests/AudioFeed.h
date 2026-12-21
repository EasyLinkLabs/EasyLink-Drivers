#pragma once
// Linux test double only. No WASAPI or physical endpoint. The Windows plugin
// copies AudioFeed.h from windows/audio, never from this directory.
#ifdef _WIN32
#error Linux null-sink test only
#endif
#include <atomic>
#include <string>
#include <cstdint>
#include <cstddef>

namespace easylink {
class AudioFeed {
public:
    static inline std::atomic<int> blocks{0}, audible{0};
    static inline std::atomic<bool> safe{true}, available{true}, pending{false};
    static bool MonitorSafe() { return safe; }
    static std::string Status() { return available ? "ready" : "missing"; }
    std::string LastStatus() const { return Status(); }
    bool Start() { return available; }
    bool Active() const { return available; }
    bool Mute(bool muted) {
        if (muted) pending = false;
        return available;
    }
    void Push(const int16_t* stereo, size_t frames) {
        if (!stereo || frames != 480) std::abort();
        ++blocks;
        pending = true;
        for (size_t i = 0; i < frames * 2; ++i) {
            if (stereo[i] > 100 || stereo[i] < -100) { ++audible; break; }
        }
    }
    void Stop() { pending = false; }
};
} // namespace easylink

// Copyright EasyLink contributors. Apache-2.0
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <future>
#include <mutex>
#include <thread>

namespace easylink {
// One producer, one WASAPI worker. The control thread serializes Start/Stop.
// Push never waits for the audio engine. Only consented remote PCM belongs here.
class AudioFeed final {
 public:
  AudioFeed() = default;
  ~AudioFeed() { Stop(); }
  AudioFeed(const AudioFeed&) = delete;
  AudioFeed& operator=(const AudioFeed&) = delete;
  bool Start();
  void Push(const int16_t* stereo, size_t frames);
  void Stop();
  bool Active() const { return active_.load(); }

 private:
  void Run(std::promise<bool> ready);
  static constexpr size_t kFrames = 480;
  std::array<int16_t, 2*kFrames> block_{};
  std::thread worker_;
  std::mutex mutex_;
  std::atomic<bool> active_{false};
  bool pending_ = false;
  uint64_t received_ = 0;
};
}

// Copyright EasyLink contributors. Apache-2.0
#pragma once
#include "RenderQueue.h"
#include <atomic>
#include <future>
#include <mutex>
#include <string>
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
  static std::string Status();
  static bool MonitorSafe();
  std::string LastStatus() const { return status_.load(); }
  bool Start();
  bool Mute(bool muted);
  void Push(const int16_t* stereo, size_t frames);
  void Stop();
  bool Active() const { return active_.load(); }

 private:
  void Run(std::promise<bool> ready);
  audio::RenderQueue queue_;
  std::thread worker_;
  std::mutex mutex_;
  std::atomic<bool> active_{false};
  std::atomic<bool> flush_{false};
  std::atomic<const char*> status_{"unavailable"};
  bool muted_ = false;
};
} // namespace easylink

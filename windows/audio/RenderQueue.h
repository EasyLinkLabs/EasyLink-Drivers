// Copyright EasyLink contributors. Apache-2.0
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace easylink::audio {
// A bounded queue of 10 ms blocks. After an underrun, wait for two fresh
// blocks to absorb one block of jitter. Never repeat old audio for padding.
class RenderQueue {
 public:
  static constexpr size_t kFrames = 480;
  static constexpr size_t kBytes = kFrames * 2 * sizeof(int16_t);
  void Clear() {
    for (auto& block : blocks_) Wipe(block);
    count_ = head_ = 0;
    primed_ = false;
  }
  void Push(const int16_t* data, uint64_t now) {
    if (count_ == blocks_.size()) Drop();
    auto& b = blocks_[(head_ + count_) % blocks_.size()];
    std::memcpy(b.samples.data(), data, kBytes);
    b.tick = now;
    ++count_;
  }
  bool Pop(void* dest, uint64_t now) {
    while (count_ && now - blocks_[head_].tick > 60) Drop();
    if (count_ >= 2) primed_ = true;
    if (!count_ || !primed_) {
      primed_ = false;
      std::memset(dest, 0, kBytes);
      return false;
    }
    std::memcpy(dest, blocks_[head_].samples.data(), kBytes);
    Drop();
    return true;
  }

 private:
  struct Block {
    std::array<int16_t, 2 * kFrames> samples{};
    uint64_t tick = 0;
  };
  static void Wipe(Block& b) {
    volatile int16_t* p = b.samples.data();
    for (size_t i = 0; i < b.samples.size(); ++i) p[i] = 0;
    b.tick = 0;
  }
  void Drop() {
    Wipe(blocks_[head_]);
    head_ = (head_ + 1) % blocks_.size();
    --count_;
  }
  std::array<Block, 4> blocks_{};
  size_t head_ = 0, count_ = 0;
  bool primed_ = false;
};
} // namespace easylink::audio

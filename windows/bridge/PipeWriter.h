#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace easylink {
// One outbound pipe per explicitly approved track. No shared files or network.
class PipeWriter final {
public:
    PipeWriter();
    ~PipeWriter();
    bool Start();
    bool Renew();
    void Submit(const void* packet, size_t length, uint64_t timestamp);
    void Stop();

private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace easylink

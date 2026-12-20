#include "Pipe.h"
#include <cassert>
#include <algorithm>
#include <deque>
#include <random>
#include <vector>

int main() {
    EasyLinkPcmQueue queue{};
    std::deque<uint8_t> reference;
    std::mt19937 engine(3343);
    for (unsigned tick = 0; tick < 10000; ++tick) {
        const size_t n = 4 * (1 + engine() % 2304);
        std::vector<uint8_t> b(n);
        if (engine() % 2) {
            for (auto& x : b) x = static_cast<uint8_t>(engine());
            queue.push(b.data(), n, tick);
            reference.insert(reference.end(), b.begin(), b.end());
            while (reference.size() > queue.capacity) reference.pop_front();
        } else {
            queue.pop(b.data(), n, tick);
            for (auto x : b) {
                if (reference.empty()) { assert(x == 0); }
                else { assert(x == reference.front()); reference.pop_front(); }
            }
        }
        assert(reference.size() == queue.size);
    }
    uint8_t out[] = {10,20,30,40};
    queue.push(out,sizeof(out),10001);
    queue.pop(out,sizeof(out),10100);
    for (auto x : out) assert(!x);
    queue.clear();
    for (auto x : queue.data) assert(!x);
}

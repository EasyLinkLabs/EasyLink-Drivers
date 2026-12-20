// SPDX-License-Identifier: Apache-2.0
#include "PcmBuffer.hpp"
#include <cstdio>
#include <cstdlib>

using namespace easy;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed at line %d: %s\n", \
    __LINE__, #x); std::abort(); } } while (false)

namespace {
constexpr Source alice{501, 2001};
constexpr Source bob{502, 2002};
using Frame = std::array<std::int16_t, samples>;
using Audio = std::array<float, samples>;

bool silent(const Audio& a) {
    return std::all_of(a.begin(), a.end(), [](float n) { return n == 0; });
}

void formatAndIsolation() {
    PcmBuffer p;
    Cursor r, other;
    Frame frame{};
    frame[0] = -32768;
    frame[1] = 32767;
    frame[2] = 16384;
    frame.back() = -16384;
    Audio out;
    out.fill(2);
    p.render(alice.uid, r, out.data(), samples, 0);
    CHECK(silent(out));
    CHECK(!p.submit({}, frame.data(), frameBytes, 1));
    CHECK(!p.submit(alice, frame.data(), frameBytes - 1, 1));
    CHECK(!p.submit(alice, nullptr, frameBytes, 1));
    CHECK(p.submit(alice, frame.data(), frameBytes, 1));
    CHECK(!p.submit(bob, frame.data(), frameBytes, 1));
    CHECK(!p.submit({alice.uid, 9001}, nullptr, 0, 1));
    p.render(bob.uid, other, out.data(), samples, 1);
    CHECK(silent(out));
    p.render(0, other, out.data(), samples, 1);
    CHECK(silent(out));
    p.render(alice.uid, r, out.data(), 3, 1);
    CHECK(out[0] == -1 && out[1] == 32767.0f / 32768 && out[2] == .5f);
    p.render(alice.uid, r, out.data(), samples, 1);
    CHECK(out[samples - 4] == -.5f && out[samples - 3] == 0 && out.back() == 0);
    p.render(alice.uid, r, out.data(), samples, 1);
    CHECK(silent(out)); // no replay when receiver is starved
    p.render(alice.uid, other, out.data(), samples, 1);
    CHECK(out.front() == -1 && out.back() == -.5f);
}

void expiryAndStop() {
    PcmBuffer p;
    Frame frame;
    frame.fill(1000);
    Cursor r;
    Audio out{};
    CHECK(p.submit(alice, frame.data(), frameBytes, 0));
    CHECK(p.submit(alice, frame.data(), frameBytes, expiryNs / 2));
    p.render(alice.uid, r, out.data(), samples, expiryNs);
    CHECK(!silent(out)); // the newer frame survives
    Cursor late;
    p.render(alice.uid, late, out.data(), samples, expiryNs + expiryNs / 2);
    CHECK(silent(out));
    CHECK(p.submit(bob, frame.data(), frameBytes, expiryNs * 2));
    p.render(alice.uid, r, out.data(), samples, expiryNs * 2);
    CHECK(silent(out));
    CHECK(p.submit(bob, nullptr, 0, expiryNs * 2));
    p.render(bob.uid, late, out.data(), samples, expiryNs * 2);
    CHECK(silent(out));
    CHECK(p.submit(alice, frame.data(), frameBytes, expiryNs * 2));
    CHECK(p.submit(alice, nullptr, 0, expiryNs * 2));
    p.render(alice.uid, r, out.data(), samples, expiryNs * 2);
    CHECK(silent(out));
}

void delayedCallback() {
    PcmBuffer p;
    Frame frame;
    frame.fill(1024);
    Cursor r;
    Audio out{};
    CHECK(p.submit(alice, frame.data(), frameBytes, 100));
    // A reader that sampled the clock before the writer arrived must
    // neither clear the packet nor release its owner's active lease.
    p.render(bob.uid, r, out.data(), samples, 99);
    CHECK(silent(out));
    CHECK(!p.submit(bob, frame.data(), frameBytes, 99));
    p.render(alice.uid, r, out.data(), samples, 101);
    CHECK(out.front() == 1024 / 32768.0f);
}

void overflowAndVariableReads() {
    PcmBuffer p;
    Frame frame;
    for (unsigned i = 0; i < capacity + 2; ++i) {
        frame.fill(static_cast<std::int16_t>(i + 1));
        CHECK(p.submit(alice, frame.data(), frameBytes, i));
    }
    Cursor reader;
    std::array<float, capacity * samples + 15> out{};
    p.render(alice.uid, reader, out.data(), out.size(), capacity + 2);
    for (unsigned i = 0; i < capacity * samples; ++i)
        CHECK(out[i] == (i / samples + 3) / 32768.0f);
    CHECK(out[capacity * samples] == 0 && out.back() == 0);
}

void concurrentStopAndHandover() {
    PcmBuffer p;
    std::atomic<bool> done{false};
    std::thread producer([&] {
        Frame f;
        for (unsigned i = 0; i < 5000; ++i) {
            const auto source = (i % 2 == 0) ? alice : bob;
            f.fill(source.uid == alice.uid ? 100 : -100);
            CHECK(p.submit(source, f.data(), frameBytes, 0));
            CHECK(p.submit(source, nullptr, 0, 0));
        }
        done = true;
    });
    Cursor reader;
    Audio out{};
    do {
        p.render(alice.uid, reader, out.data(), samples, 0);
        for (auto sample : out)
            CHECK(sample == 0 || sample == 100 / 32768.0f);
    } while (!done);
    producer.join();
    p.render(alice.uid, reader, out.data(), samples, 0);
    CHECK(silent(out));
}
}

int main() {
    formatAndIsolation();
    expiryAndStop();
    delayedCallback();
    overflowAndVariableReads();
    concurrentStopAndHandover();
    std::puts("PCM format, bounded buffering, expiry, user isolation and stop passed.");
}

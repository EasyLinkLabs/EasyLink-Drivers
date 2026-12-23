// Copyright EasyLink contributors. Apache-2.0
#include "EndpointPolicy.h"
#include "RenderQueue.h"
#ifdef _WIN32
#include "AudioFeed.h"
#endif
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <string_view>

using namespace easylink::audio;

void Policy() {
  using List = std::vector<Endpoint>;
  Adapter vb{LR"(ROOT\MEDIA\0001)", kCable, L"VBAudioVACMME", L"VB-Audio Software",
             L"VB-Audio Virtual Cable", L"3.5.2.0", true};
  Adapter lab{LR"(ROOT\MEDIA\0002)", kLab, L"EasyLinkAudio", L"EasyLinkLabs",
              L"EasyLink Audio", L"1.0", false};
  Endpoint headset{L"headset", L"Headphones", true,
                   {L"device-3", L"usb-device", L"", L"", L"", L"", false}};
  Endpoint input{L"standard", kInput, true, vb, true};
  Endpoint output{L"capture", kOutput, false, vb};
  Endpoint wide{L"secondary", kWide, true, vb};
  Endpoint feed{L"lab-render", L"EasyLink Feed", true, lab};
  Endpoint microphone{L"lab-capture", L"EasyLink Microphone", false, lab};
  Defaults roles{headset.id, headset.id, headset.id};
  auto check = [&](const List& list, std::string_view expected) {
    const auto selected = Select(list, roles);
    assert(selected.status == expected);
    if (expected == "ready") {
#ifdef EASYLINK_LAB_AUDIO
      assert(list.at(selected.output).id == feed.id);
#else
      assert(list.at(selected.output).id == input.id);
#endif
    }
  };
  check({}, "missing");
  check({headset}, "missing");
  assert(MonitorAllowed(headset));
  assert(!MonitorAllowed(input) && !MonitorAllowed(wide) && !MonitorAllowed(feed));
  assert(!MonitorAllowed(output) && !MonitorAllowed({}));
#ifdef EASYLINK_LAB_AUDIO
  check({headset, feed, microphone}, "ready");
  check({headset, input, wide, output}, "missing");
  check({headset, feed}, "incompatible");
  roles[2] = feed.id;
  check({headset, feed, microphone}, "default_communications");
#else
  check({headset, feed, microphone}, "missing"); // lab is never a fallback
  check({headset, input}, "pair_missing");
  check({headset, wide, output}, "pair_missing");
  check({headset, input, output}, "ready");
  auto compact = wide;
  compact.description = L"CABLE In 16ch";
  check({headset, input, compact, output}, "ready");
  check({headset, compact, output}, "pair_missing");
  roles[0] = compact.id;
  check({headset, compact, output, input}, "default_playback");
  roles[0] = headset.id;
  auto disguised = compact;
  disguised.adapter = headset.adapter;
  assert(!MonitorAllowed(disguised));
  compact.description = L"CABLE In 16ch (other)";
  check({headset, compact, output, input}, "port_name");
  List routes{wide, output, headset, input};
  check(routes, "ready");
  for (size_t role = 0; role < roles.size(); ++role) {
    roles[role] = input.id;
    check(routes, role == 2 ? "default_communications" : "default_playback");
    roles[role] = wide.id;
    check(routes, role == 2 ? "default_communications" : "default_playback");
    roles[role] = L"device-removed";
    check(routes, "changed");
    roles[role] = headset.id;
  }
  roles[0] = input.id;
  roles[2] = wide.id;
  check(routes, "default_output");
  roles[0] = roles[2] = headset.id;
  check(routes, "ready");
  auto old = vb;
  old.version = L"3.3.1.7";
  input.adapter = output.adapter = old;
  check({headset, input, output}, "ready");
  for (auto member : {&Adapter::node, &Adapter::hardware, &Adapter::service,
                      &Adapter::product, &Adapter::provider, &Adapter::version}) {
    auto wrong = input;
    (wrong.adapter.*member).clear();
    check({headset, wrong, output}, member == &Adapter::hardware ? "pair_missing" : "driver_identity");
  }
  auto mismatch = output;
  mismatch.adapter.node = L"other-adapter";
  check({headset, input, mismatch}, "ambiguous");
  check({headset, input, output, output}, "ambiguous");
  check({headset, input, output, input}, "ambiguous");
  auto unknown = headset;
  unknown.adapter.node.clear();
  check({unknown, input, output}, "unavailable");
  auto fake = input;
  fake.adapter.signedInf = false;
  check({headset, fake, output}, "driver_catalog");
  fake = input;
  fake.adapter.hardware = L"VBAudioVACWDM2";
  check({headset, fake, output}, "pair_missing");
  fake = input;
  fake.speaker = false;
  check({headset, fake, output}, "port_type");
  fake = input;
  fake.description = L"CABLE Input (other)";
  check({headset, fake, output}, "port_name");
  fake = input;
  fake.render = false;
  check({headset, fake, output}, "port_name");
  fake = headset;
  fake.description = kInput;
  check({headset, fake}, "driver_identity");
#endif
}

void Queue() {
  RenderQueue queue;
  using Block = std::array<int16_t, 2 * RenderQueue::kFrames>;
  static_assert(sizeof(Block) == 1920);
  auto push = [&](int16_t value, uint64_t now) {
    Block in{};
    in.fill(value);
    queue.Push(in.data(), now);
  };
  auto expect = [&](int16_t value, uint64_t now) {
    Block out{};
    out.fill(-1);
    assert(queue.Pop(out.data(), now) == (value != 0));
    assert(std::all_of(out.begin(), out.end(), [value](int16_t v) { return v == value; }));
  };
  push(12, 1);
  expect(0, 3); // jitter prefill
  push(13, 10);
  expect(12, 11);
  expect(13, 21);
  expect(0, 31); // underrun, never duplicate a block
  for (int16_t i = 1; i <= 6; ++i) push(i, 32);
  expect(3, 32); // newest four, discard two
  expect(4, 42);
  queue.Clear(); // mute or revoke with pending data
  expect(0, 43);
  push(19, 50);
  push(20, 60);
  expect(0, 121); // stale
  push(21, 130);
  expect(0, 131);
  push(22, 139);
  expect(21, 140);
  expect(22, 150);
}

int main() {
  Policy();
  Queue();
#ifdef _WIN32
  easylink::AudioFeed feed;
  assert(!feed.Active() && !feed.Mute(true));
  feed.Push(nullptr, 480);
  feed.Stop();
  // No Start call. Read-only status and monitor checks do not render or record.
  const auto status = easylink::AudioFeed::Status();
  assert(!status.empty());
  std::printf("Read-only status: %s, monitor safe: %s\n", status.c_str(),
              easylink::AudioFeed::MonitorSafe() ? "yes" : "no");
#endif
  std::puts("Endpoint selection and bounded PCM jitter tests passed.");
}

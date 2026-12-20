// SDK boundary check. Inject synthetic sources into local libwebrtc tracks.
// No network, capture-device selection or system device registration.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <thread>
#include <vector>

#include "libwebrtc.h"

namespace {
using namespace libwebrtc;
using namespace std::chrono_literals;

constexpr int kWidth = 1280;
constexpr int kHeight = 720;
constexpr int kRate = 48000;
constexpr int kBlock = kRate / 100;

class Meter final : public AudioTrackSink,
                    public RTCVideoRenderer<scoped_refptr<RTCVideoFrame>> {
 public:
  void OnData(const void* data, int bits, int rate, size_t channels,
              size_t frames) override {
    if (!data || bits != 16 || rate != kRate || channels != 1 ||
        frames != kBlock) {
      mismatch = true;
      return;
    }
    const auto* pcm = static_cast<const int16_t*>(data);
    for (size_t i = 0; i < frames; ++i) {
      if (pcm[i] != (i % 48 < 24 ? 4096 : -4096)) mismatch = true;
    }
    ++blocks;
  }

  void OnFrame(scoped_refptr<RTCVideoFrame> frame) override {
    if (!frame || frame->width() != kWidth || frame->height() != kHeight ||
        !frame->DataY() || !frame->DataU() || !frame->DataV() ||
        frame->StrideY() < kWidth || frame->StrideU() < kWidth / 2 ||
        frame->StrideV() < kWidth / 2) {
      mismatch = true;
      return;
    }
    const int y = frame->DataY()[kHeight / 2 * frame->StrideY() + kWidth / 2];
    if (y == 70) dark = true;
    else if (y == 180) light = true;
    else mismatch = true;
    if (frame->DataU()[kHeight / 4 * frame->StrideU() + kWidth / 4] != 91 ||
        frame->DataV()[kHeight / 4 * frame->StrideV() + kWidth / 4] != 143)
      mismatch = true;
    ++images;
  }

  std::atomic<int> blocks{0}, images{0};
  std::atomic<bool> dark{false}, light{false}, mismatch{false};
};

bool CheckTracks(RTCPeerConnectionFactory& factory) {
  Meter meter;
  auto camera = factory.CreateCustomVideoSource("pattern", RTCMediaConstraints::Create());
  auto mic = factory.CreateAudioSource("tone", RTCAudioSource::kCustom);
  if (!camera || !mic || mic->GetSourceType() != RTCAudioSource::kCustom ||
      camera->GetSourceType() != RTCVideoSource::SourceType::kCustom)
    return false;

  auto video = factory.CreateVideoTrack(camera, "synthetic-video");
  auto audio = factory.CreateAudioTrack(mic, "synthetic-audio");
  if (!video || !audio) return false;

  // Include row padding to catch incorrect assumptions about tightly packed I420.
  constexpr int stride = kWidth + 16;
  std::vector<uint8_t> y(stride * kHeight);
  std::vector<uint8_t> u(stride * kHeight / 4, 91);
  std::vector<uint8_t> v(stride * kHeight / 4, 143);
  std::vector<int16_t> pcm(kBlock);
  for (int i = 0; i < kBlock; ++i) pcm[i] = i % 48 < 24 ? 4096 : -4096;

  auto feed = [&](int blocks) {
    for (int i = 0; i < blocks; ++i) {
      if (i % 3 == 0) {
        std::fill(y.begin(), y.end(), i % 6 ? 70 : 180);
        camera->OnCapturedFrame(RTCVideoFrame::Create(
            kWidth, kHeight, y.data(), stride, u.data(), stride / 2,
            v.data(), stride / 2));
      }
      mic->CaptureFrame(pcm.data(), 16, kRate, 1, kBlock);
      std::this_thread::sleep_for(10ms);
    }
  };

  video->AddRenderer(&meter);
  audio->AddSink(&meter);
  feed(30);
  video->RemoveRenderer(&meter);
  const int images = meter.images;
  const int blocks = meter.blocks;
  feed(9);
  audio->RemoveSink(&meter);
  const int all_blocks = meter.blocks;
  feed(9);
  std::cout << "1280x720 I420 frames=" << images
            << " PCM16/48000 mono blocks=" << blocks
            << " after video removal=" << all_blocks - blocks
            << " mismatched=" << meter.mismatch.load() << std::endl;
  return !meter.mismatch && meter.dark && meter.light && images >= 2 &&
         blocks == 30 && all_blocks == 39 &&
         meter.images == images && meter.blocks == all_blocks;
}
}  // namespace

int main() {
  if (!libwebrtc::LibWebRTC::Initialize()) return 1;
  bool ok = false;
  {
    auto factory = libwebrtc::LibWebRTC::CreateRTCPeerConnectionFactory();
    if (factory && factory->Initialize()) {
      ok = CheckTracks(*factory);
      factory->Terminate();
    }
  }
  libwebrtc::LibWebRTC::Terminate();
  if (!ok) std::cerr << "Native track probe failed." << std::endl;
  return ok ? 0 : 1;
}

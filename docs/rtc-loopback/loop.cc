// Copyright EasyLink contributors. SPDX-License-Identifier: Apache-2.0
// Only synthetic 720p I420 and PCM16 sources. No system device installation.
#include "MediaBlocks.h"
#include "libwebrtc.h"
#include "rtc_peerconnection.h"
#include <atomic>
#include <chrono>
#include <future>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace libwebrtc;
using namespace std::chrono_literals;
using Peer = scoped_refptr<RTCPeerConnection>;

class Observer final : public RTCPeerConnectionObserver {
 public:
  void OnTrack(scoped_refptr<RTCRtpTransceiver> transceiver) override {
    auto rx = transceiver->receiver();
    auto track = rx->track();
    if (!track || !track->enabled() || rx->streams().size() != 1) return;
    if (track->kind().std_string() == "audio") {
      // Match the Windows plugin. Muting local playout must not silence
      // the remote PCM sink.
      static_cast<RTCAudioTrack*>(track.get())->SetVolume(0.0);
    }
    ++tracks;
  }
  void OnSignalingState(RTCSignalingState) override {}
  void OnPeerConnectionState(RTCPeerConnectionState) override {}
  void OnIceGatheringState(RTCIceGatheringState) override {}
  void OnIceConnectionState(RTCIceConnectionState) override {}
  void OnIceCandidate(scoped_refptr<RTCIceCandidate>) override {}
  void OnAddStream(scoped_refptr<RTCMediaStream>) override {}
  void OnRemoveStream(scoped_refptr<RTCMediaStream>) override {}
  void OnDataChannel(scoped_refptr<RTCDataChannel>) override {}
  void OnRenegotiationNeeded() override {}
  void OnAddTrack(vector<scoped_refptr<RTCMediaStream>>, scoped_refptr<RTCRtpReceiver>) override {}
  void OnRemoveTrack(scoped_refptr<RTCRtpReceiver>) override {}

  std::atomic<int> tracks{0};
};

class Meter final : public AudioTrackSink, public RTCVideoRenderer<scoped_refptr<RTCVideoFrame>> {
 public:
  void OnData(const void* data, int bits, int rate, size_t channels, size_t frames) override {
    easylink::AudioBlock output;
    if (!easylink::ToStereo(data, bits, rate, channels, frames, output)) {
      invalid = true;
      return;
    }
    ++blocks;
    for (auto x : output.samples) {
      if (x > 100 || x < -100) {
        ++audible;
        break;
      }
    }
  }

  void OnFrame(scoped_refptr<RTCVideoFrame> frame) override {
    auto& output = *pixels;
    if (!frame || !easylink::ToNv12({
            frame->width(), frame->height(), static_cast<int>(frame->rotation()),
            frame->DataY(), frame->DataU(), frame->DataV(),
            frame->StrideY(), frame->StrideU(), frame->StrideV()}, output)) {
      invalid = true;
      return;
    }
    const int center = output.pixels[640 + 1280 * 360];
    if (center > 40 && center < 110) ++dark;
    if (center > 150 && center < 210) ++light;
    ++images;
  }

  std::atomic<int> blocks{0}, audible{0}, images{0}, dark{0}, light{0};
  std::atomic<bool> invalid{false};
  std::unique_ptr<easylink::VideoBlock> pixels = std::make_unique<easylink::VideoBlock>();
};

// SDP is exchanged only in memory between two peers in this process. The
// Python harness bounds the complete test, including asynchronous callbacks.
bool Set(Peer pc, bool local, const std::string& type, const std::string& sdp) {
  std::promise<bool> done;
  auto ok = [&done]() { done.set_value(true); };
  auto error = [&done](const char*) { done.set_value(false); };
  if (local) pc->SetLocalDescription(sdp, type, ok, error);
  else pc->SetRemoteDescription(sdp, type, ok, error);
  return done.get_future().get();
}

bool Exchange(Peer from, Peer to, bool offer) {
  std::promise<std::string> initial;
  auto success = [&initial](const string sdp, const string) { initial.set_value(sdp.std_string()); };
  auto failure = [&initial](const char*) { initial.set_value(""); };
  if (offer) from->CreateOffer(success, failure, RTCMediaConstraints::Create());
  else from->CreateAnswer(success, failure, RTCMediaConstraints::Create());

  const auto type = offer ? "offer" : "answer";
  const auto sdp = initial.get_future().get();
  if (sdp.empty() || !Set(from, true, type, sdp)) return false;
  for (int i = 0; i < 80 && from->ice_gathering_state() != RTCIceGatheringStateComplete; ++i)
    std::this_thread::sleep_for(50ms);

  std::promise<std::string> finalSdp;
  from->GetLocalDescription(
      [&finalSdp](const char* text, const char*) { finalSdp.set_value(text); },
      [&finalSdp](const char*) { finalSdp.set_value(""); });
  const auto local = finalSdp.get_future().get();
  return !local.empty() && Set(to, false, type, local);
}

bool Measure(RTCPeerConnectionFactory& factory, Peer from, Peer to, Observer& observer) {
  auto video = factory.CreateCustomVideoSource("pattern", RTCMediaConstraints::Create());
  auto audio = factory.CreateAudioSource("tone", RTCAudioSource::kCustom);
  if (!video || !audio || audio->GetSourceType() != RTCAudioSource::kCustom ||
      video->GetSourceType() != RTCVideoSource::SourceType::kCustom) return false;
  auto videoTrack = factory.CreateVideoTrack(video, "synthetic-video");
  auto audioTrack = factory.CreateAudioTrack(audio, "synthetic-audio");
  auto init = RTCRtpTransceiverInit::Create(
      RTCRtpTransceiverDirection::kSendOnly, std::vector<string>{"synthetic"}, {});
  if (!videoTrack || !audioTrack || !init || !from->AddTransceiver(videoTrack, init) ||
      !from->AddTransceiver(audioTrack, init) || !Exchange(from, to, true) ||
      !Exchange(to, from, false)) return false;

  for (int i = 0; i < 100 && to->peer_connection_state() != RTCPeerConnectionStateConnected; ++i)
    std::this_thread::sleep_for(50ms);
  if (observer.tracks != 2 || to->peer_connection_state() != RTCPeerConnectionStateConnected) {
    std::cerr << "Local WebRTC connection failed or did not receive both tracks.\n";
    return false;
  }

  Meter meter;
  scoped_refptr<RTCAudioTrack> remoteAudio;
  scoped_refptr<RTCVideoTrack> remoteVideo;
  for (const auto& receiver : to->receivers().std_vector()) {
    auto track = receiver->track();
    if (!track || !track->enabled() || receiver->id().std_string().empty()) return false;
    const auto id = track->id().std_string();
    const auto kind = track->kind().std_string();
    if (id == "synthetic-audio" && kind == "audio" && !remoteAudio)
      remoteAudio = static_cast<RTCAudioTrack*>(track.get());
    else if (id == "synthetic-video" && kind == "video" && !remoteVideo)
      remoteVideo = static_cast<RTCVideoTrack*>(track.get());
    else return false;
  }
  if (!remoteAudio || !remoteVideo) return false;
  remoteAudio->AddSink(&meter);
  remoteVideo->AddRenderer(&meter);

  std::vector<int16_t> pcm(480);
  for (int i = 0; i < 480; ++i) pcm[i] = i % 48 < 24 ? 4096 : -4096;
  std::vector<uint8_t> y(1280 * 720), uv(640 * 360, 128);
  auto send = [&](int blocks) {
    for (int i = 0; i < blocks; ++i) {
      if (i % 3 == 0) {
        std::fill(y.begin(), y.end(), i % 18 < 9 ? 70 : 180);
        video->OnCapturedFrame(RTCVideoFrame::Create(
            1280, 720, y.data(), 1280, uv.data(), 640, uv.data(), 640));
      }
      audio->CaptureFrame(pcm.data(), 16, 48000, 1, 480);
      std::this_thread::sleep_for(10ms);
    }
  };
  send(200);
  remoteVideo->RemoveRenderer(&meter);
  const int frames = meter.images, both = meter.blocks;
  send(25);
  remoteAudio->RemoveSink(&meter);
  const int blocks = meter.blocks;
  send(25);
  std::cout << "decoded frames=" << frames << " dark=" << meter.dark << " light=" << meter.light
            << " PCM blocks=" << blocks << " non-silent=" << meter.audible
            << " audio-only=" << blocks - both << " callbacks after detach="
            << (meter.blocks - blocks) + (meter.images - frames) << std::endl;
  return !meter.invalid && meter.dark > 0 && meter.light > 0 && meter.audible > 0 &&
         both > 0 && blocks > both && meter.images == frames && meter.blocks == blocks;
}

bool Run(RTCPeerConnectionFactory& factory) {
  Observer observer;
  RTCConfiguration config{};
  config.sdp_semantics = SdpSemantics::kUnifiedPlan;
  auto from = factory.Create(config, RTCMediaConstraints::Create());
  auto to = factory.Create(config, RTCMediaConstraints::Create());
  if (!from || !to) return false;
  to->RegisterRTCPeerConnectionObserver(&observer);
  const bool ok = Measure(factory, from, to, observer);
  to->DeRegisterRTCPeerConnectionObserver();
  from->Close();
  to->Close();
  factory.Delete(from);
  factory.Delete(to);
  return ok;
}
} // namespace

int main() {
  if (!libwebrtc::LibWebRTC::Initialize()) return 1;
  bool ok = false;
  {
    auto factory = libwebrtc::LibWebRTC::CreateRTCPeerConnectionFactory();
    if (factory && factory->Initialize()) {
      ok = Run(*factory);
      factory->Terminate();
    }
  }
  libwebrtc::LibWebRTC::Terminate();
  return ok ? 0 : 1;
}

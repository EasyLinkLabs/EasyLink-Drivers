// Synthetic-only test. The launcher starts a private PulseAudio instance with
// one null sink and no hardware discovery. Probe only that null sink.
#include "AudioFeed.h"
#include "PipeWriter.h"
#include "MediaBlocks.h"
#include "RemoteOutput.h"
#include "Peer.h"
#include <pulse/simple.h>

namespace easylink {
static std::atomic<int> images{0};
struct PipeWriter::State {};
PipeWriter::PipeWriter() = default;
PipeWriter::~PipeWriter() = default;
bool PipeWriter::Start() { return true; }
void PipeWriter::Stop() {}
bool PipeWriter::Renew() { return true; }
void PipeWriter::Submit(const void* data, size_t bytes, uint64_t) {
    if (bytes == sizeof(VideoBlock) && static_cast<const VideoBlock*>(data)->pixels[640] > 32)
        ++images;
}
} // namespace easylink

namespace {
using easylink::RemoteOutput;
using easylink::AudioFeed;
class Observer final : public RTCPeerConnectionObserver {
public:
    void OnTrack(scoped_refptr<RTCRtpTransceiver> transceiver) override {
        RemoteOutput::Silence(transceiver->receiver()->track().get());
    }
    void OnAddTrack(vector<scoped_refptr<RTCMediaStream>>, scoped_refptr<RTCRtpReceiver> rx) override {
        RemoteOutput::Silence(rx->track().get());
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
    void OnRemoveTrack(scoped_refptr<RTCRtpReceiver>) override {}
};

class NullMeter final {
    std::atomic<bool> running_{true};
    std::thread worker_;
public:
    std::atomic<int> samples{0}, audible{0};
    NullMeter() {
        const auto* server = std::getenv("PULSE_SERVER");
        Require(server && std::string(server).find("unix:/tmp/easylink-synthetic-") == 0,
                "private PulseAudio server required");
        const pa_sample_spec spec{PA_SAMPLE_S16LE, 48000, 2};
        const pa_buffer_attr attr{UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, 1920};
        auto* probe = pa_simple_new(server, "Synthetic verification", PA_STREAM_RECORD,
            "easylink_test.monitor", "null meter", &spec, nullptr, &attr, nullptr);
        Require(probe != nullptr, "connect private null monitor");
        worker_ = std::thread([this, probe] {
            while (running_) {
                int16_t pcm[960]{};
                Require(pa_simple_read(probe, pcm, sizeof(pcm), nullptr) >= 0, "read null monitor");
                ++samples;
                for (const auto value : pcm) {
                    if (value > 32 || value < -32) { ++audible; break; }
                }
            }
            pa_simple_free(probe);
        });
    }
    ~NullMeter() { running_ = false; worker_.join(); }
};

void Exercise(RTCPeerConnectionFactory& factory) {
    Observer observer;
    RTCConfiguration config{};
    auto tx = factory.Create(config, RTCMediaConstraints::Create());
    auto rx = factory.Create(config, RTCMediaConstraints::Create());
    rx->RegisterRTCPeerConnectionObserver(&observer);
    auto source = factory.CreateAudioSource("tone", RTCAudioSource::kCustom);
    auto pixels = factory.CreateCustomVideoSource("pattern", RTCMediaConstraints::Create());
    auto init = RTCRtpTransceiverInit::Create(
        RTCRtpTransceiverDirection::kSendOnly, std::vector<string>{"synthetic"}, {});
    tx->AddTransceiver(factory.CreateAudioTrack(source, "tone"), init);
    tx->AddTransceiver(factory.CreateVideoTrack(pixels, "pattern"), init);
    Exchange(tx.get(), rx.get(), true);
    Exchange(rx.get(), tx.get(), false);
    for (int i = 0; i < 120 && rx->peer_connection_state() != RTCPeerConnectionStateConnected; ++i)
        std::this_thread::sleep_for(50ms);
    Require(rx->peer_connection_state() == RTCPeerConnectionStateConnected, "connected");

    int16_t tone[480];
    for (int i = 0; i < 480; ++i) tone[i] = i % 48 < 24 ? 4096 : -4096;
    std::vector<uint8_t> y(640 * 360, 135), uv(320 * 180, 128);
    RemoteOutput output;
    auto monitor = [&](bool enabled) { return output.Monitor(rx.get(), "pc", "tone", enabled); };
    auto audio = [&](const char* action, bool mute) {
        return output.Command(rx.get(), "pc", "tone", "audio", action, true, false, mute);
    };
    auto video = [&](const char* action) {
        return output.Command(rx.get(), "pc", "pattern", "video", action, true);
    };
    auto send = [&](int blocks) {
        for (int i = 0; i < blocks; ++i) {
            if (i % 4 == 0)
                pixels->OnCapturedFrame(RTCVideoFrame::Create(
                    640, 360, y.data(), 640, uv.data(), 320, uv.data(), 320));
            source->CaptureFrame(tone, 16, 48000, 1, 480);
            std::this_thread::sleep_for(10ms);
        }
    };
    NullMeter meter;
    send(210);
    Require(meter.samples > 0 && !meter.audible && !AudioFeed::blocks, "silent by default");
    Require(monitor(false), "confirm local mute");
    Require(!output.Command(rx.get(), "pc", "tone", "audio", "start", true), "require mute bit");
    Require(!output.Command(rx.get(), "pc", "tone", "audio", "start", false, false, false),
            "require explicit consent");
    AudioFeed::available = false;
    Require(!audio("start", false) && output.AudioStatus(true) == "missing", "no fallback");
    AudioFeed::available = true;
    Require(video("start") && audio("start", true), "start silently");
    send(35);
    Require(!monitor(true) && !AudioFeed::blocks && audio("renew", false), "unmute only feed");
    send(50);
    Require(output.ReadLevel("other", "tone") < 0 && output.ReadLevel("pc", "other") < 0, "meter scope");
    const auto level = output.ReadLevel("pc", "tone");
    Require(level > 0.01 && level <= 1.0, "meter reads remote PCM with playout disabled");
    Require(AudioFeed::audible > 0 && !meter.audible && easylink::images > 0, "isolated PCM and video");
    Require(audio("renew", true) && !AudioFeed::pending, "mute clears pending audio");
    const int silent = AudioFeed::blocks, frames = easylink::images;
    for (int i = 0; i < 4; ++i) {
        send(35);
        Require(video("renew") && audio("renew", true), "maintain silent lease");
    }
    Require(AudioFeed::blocks == silent && easylink::images > frames, "video independent");
    Require(audio("renew", false), "resume");
    send(40);
    Require(AudioFeed::blocks > silent && !meter.audible, "automatic resumption without playout");
    AudioFeed::available = false;
    Require(!audio("renew", false) && !AudioFeed::pending, "failed renewal clears audio");
    AudioFeed::available = true;
    Require(!audio("renew", false) && video("renew"), "no revival, video continues");
    Require(video("stop"), "stop video");
    AudioFeed::safe = false;
    Require(!monitor(true), "deny dangerous default output");
    AudioFeed::safe = true;
    Require(monitor(true) && !audio("start", false), "explicit monitor excludes feed");
    send(70);
    Require(meter.audible > 0, "positive control on null monitor");
    AudioFeed::safe = false;
    send(85);
    Require(!monitor(true), "device change revokes monitor");
    const int heard = meter.audible;
    send(40);
    Require(meter.audible == heard, "monitor muted after change");
    AudioFeed::safe = true;
    Require(audio("start", false), "restart with a click");
    send(210);
    Require(!audio("renew", false) && !AudioFeed::pending, "expired lease clears audio");
    Require(audio("start", false), "new click after expiration");
    send(25);
    output.Disconnect("pc");
    const int last = AudioFeed::blocks;
    send(30);
    Require(output.ReadLevel("pc", "tone") < 0, "disconnected meter cleared");
    Require(!AudioFeed::pending && AudioFeed::blocks == last && !audio("renew", false), "disconnect");
    std::cout << "Synthetic WebRTC: feed=" << last << " non-silent=" << AudioFeed::audible
              << " video=" << easylink::images << " monitor positive control=" << heard
              << " unauthorized playout=0\n";
    rx->DeRegisterRTCPeerConnectionObserver();
    tx->Close();
    rx->Close();
    factory.Delete(tx);
    factory.Delete(rx);
}
} // namespace

int main() {
    Require(LibWebRTC::Initialize(), "WebRTC");
    {
        auto factory = LibWebRTC::CreateRTCPeerConnectionFactory();
        Require(factory && factory->Initialize(), "factory");
        Exercise(*factory);
        factory->Terminate();
    }
    LibWebRTC::Terminate();
}

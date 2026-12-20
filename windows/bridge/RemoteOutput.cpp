#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "RemoteOutput.h"
#include "AudioFeed.h"
#include "PipeWriter.h"
#include "MediaBlocks.h"
#include "libwebrtc.h"
#include "rtc_peerconnection.h"
#include "rtc_rtp_receiver.h"
#include <windows.h>

namespace easylink {
using namespace libwebrtc;
namespace {
// Never use FlutterWebRTCBase::MediaTrackForId. It includes local camera,
// microphone and screen tracks and is not scoped to this approved connection.
scoped_refptr<RTCMediaTrack> Received(RTCPeerConnection* pc,
                                      const std::string& id, const std::string& kind,
                                      std::string& receiverId) {
    if (!pc || pc->peer_connection_state() != RTCPeerConnectionStateConnected) return {};
    scoped_refptr<RTCMediaTrack> match;
    for (const auto& receiver : pc->receivers().std_vector()) {
        const auto track = receiver->track();
        if (track && track->state() == RTCMediaTrack::kLive &&
            track->enabled() && track->id().std_string() == id &&
            track->kind().std_string() == kind) {
            if (match) return {}; // Ambiguous receiver.
            receiverId = receiver->id().std_string();
            if (receiverId.empty()) return {};
            match = track;
        }
    }
    return match;
}
} // namespace

class RemoteOutput::Sink final : public AudioTrackSink,
                                 public RTCVideoRenderer<scoped_refptr<RTCVideoFrame>> {
public:
    Sink(const std::string& owner, const std::string& id)
        : connection(owner), trackId(id) {}
    const std::string connection;
    const std::string trackId;

    bool Attach(const scoped_refptr<RTCMediaTrack>& source, const std::string& receiverId) {
        receiverId_ = receiverId;
        if (source->kind().std_string() == "video") {
            frame_ = std::make_unique<VideoBlock>();
            if (!pipe_.Start()) return false;
            video_ = static_cast<RTCVideoTrack*>(source.get());
        } else {
            if (!feed_.Start()) return false;
            audio_ = static_cast<RTCAudioTrack*>(source.get());
        }
        consent_ = sample_ = GetTickCount64();
        live_ = true;
        if (video_) video_->AddRenderer(this);
        if (audio_) audio_->AddSink(this);
        return true;
    }

    ~Sink() override {
        live_ = false;
        if (video_) video_->RemoveRenderer(this);
        if (audio_) audio_->RemoveSink(this);
        pipe_.Stop();
        feed_.Stop();
    }

    bool Renew(RTCPeerConnection* pc, const std::string& kind) {
        // RTCRtpReceiverImpl::track() allocates a new SDK wrapper on each
        // call. Match the receiver identity, not the wrapper address. Never
        // attach to a new track during a renewal.
        std::string receiverId;
        if (!Live() || !Received(pc, trackId, kind, receiverId) ||
            receiverId != receiverId_) return false;
        const RTCMediaTrack* original = video_
            ? static_cast<RTCMediaTrack*>(video_.get())
            : static_cast<RTCMediaTrack*>(audio_.get());
        if (!original || !original->enabled() || original->state() != RTCMediaTrack::kLive)
            return false;
        consent_ = GetTickCount64();
        return video_ ? pipe_.Renew() : feed_.Active();
    }

    void OnData(const void* data, int bits, int rate, size_t channels, size_t frames) override {
        if (!Live()) return;
        AudioBlock block;
        if (!ToStereo(data, bits, rate, channels, frames, block)) return;
        sample_ = GetTickCount64();
        if (live_) feed_.Push(block.samples.data(), 480);
    }

    void OnFrame(scoped_refptr<RTCVideoFrame> frame) override {
        if (!frame || !Live()) return;
        std::unique_lock<std::mutex> guard(frameLock_, std::try_to_lock);
        if (!guard) return;
        const auto now = GetTickCount64();
        if (now - lastSent_ < 1000 / camera::kFps) return;
        if (!ToNv12({frame->width(), frame->height(), static_cast<int>(frame->rotation()),
                     frame->DataY(), frame->DataU(), frame->DataV(),
                     frame->StrideY(), frame->StrideU(), frame->StrideV()}, *frame_)) return;
        lastSent_ = sample_ = now;
        frame_->header.captureTickMs = now;
        if (live_) pipe_.Submit(frame_.get(), sizeof(*frame_), now);
    }

private:
    bool Live() const {
        const auto sample = sample_.load(), consent = consent_.load(), now = GetTickCount64();
        return live_ && now - sample < 1000 && now - consent < 2000;
    }

    std::string receiverId_;
    scoped_refptr<RTCVideoTrack> video_;
    scoped_refptr<RTCAudioTrack> audio_;
    PipeWriter pipe_;
    AudioFeed feed_;
    std::unique_ptr<VideoBlock> frame_;
    std::mutex frameLock_;
    uint64_t lastSent_ = 0;
    std::atomic<bool> live_{false};
    std::atomic<uint64_t> sample_{0}, consent_{0};
};

RemoteOutput::RemoteOutput() = default;
RemoteOutput::~RemoteOutput() = default;

bool RemoteOutput::Command(RTCPeerConnection* pc, const std::string& connection,
                           const std::string& track, const std::string& kind,
                           const std::string& action, bool userConfirmed) {
    if (connection.empty() || track.empty() || (kind != "audio" && kind != "video")) return false;
    auto& sink = kind == "video" ? camera_ : mic_;
    if (action == "start") {
        if (!userConfirmed || sink) return false;
        std::string receiverId;
        const auto source = Received(pc, track, kind, receiverId);
        if (!source) return false;
        auto pending = std::make_unique<Sink>(connection, track);
        if (!pending->Attach(source, receiverId)) return false;
        sink = std::move(pending);
        return true;
    }
    if (!sink || connection != sink->connection || track != sink->trackId) return false;
    if (action == "stop") {
        sink.reset();
        return true;
    }
    if (action == "renew" && sink->Renew(pc, kind)) return true;
    sink.reset();
    return false;
}

void RemoteOutput::Disconnect(const std::string& connection) {
    for (auto* sink : {&camera_, &mic_})
        if (*sink && (*sink)->connection == connection) sink->reset();
}
void RemoteOutput::Disable(const std::string& track) {
    for (auto* sink : {&camera_, &mic_})
        if (*sink && (*sink)->trackId == track) sink->reset();
}
} // namespace easylink

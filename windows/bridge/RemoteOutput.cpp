#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "RemoteOutput.h"
#ifdef EASYLINK_LAB_AUDIO
#include "AudioFeed.h"
#endif
#include "PipeWriter.h"
#include "MediaBlocks.h"
#include "libwebrtc.h"
#include "rtc_peerconnection.h"
#include "rtc_rtp_receiver.h"
#include <windows.h>
#include <atomic>
#include <chrono>
#include <mutex>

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
        if (!receiver) continue;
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

class RemoteOutput::Sink final : public RTCVideoRenderer<scoped_refptr<RTCVideoFrame>>
#ifdef EASYLINK_LAB_AUDIO
                               , public AudioTrackSink
#endif
{
public:
    Sink(const std::string& owner, const std::string& id)
        : connection(owner), trackId(id) {}
    const std::string connection;
    const std::string trackId;

    bool Attach(const scoped_refptr<RTCMediaTrack>& source, const std::string& receiverId,
                bool mirror) {
        receiverId_ = receiverId;
        if (source->kind().std_string() == "video") {
            frame_ = std::make_unique<VideoBlock>();
            if (!pipe_.Start()) return false;
            mirror_ = mirror;
            video_ = static_cast<RTCVideoTrack*>(source.get());
        }
#ifdef EASYLINK_LAB_AUDIO
        else if (source->kind().std_string() == "audio") {
            if (!feed_.Start()) return false;
            audio_ = static_cast<RTCAudioTrack*>(source.get());
        }
#endif
        else return false;
        consent_ = sample_ = GetTickCount64();
        live_ = true;
        if (video_) video_->AddRenderer(this);
#ifdef EASYLINK_LAB_AUDIO
        if (audio_) audio_->AddSink(this);
#endif
        return true;
    }

    ~Sink() override {
        live_ = false;
        if (video_) video_->RemoveRenderer(this);
#ifdef EASYLINK_LAB_AUDIO
        if (audio_) audio_->RemoveSink(this);
        feed_.Stop();
#endif
        pipe_.Stop();
    }

    bool Renew(RTCPeerConnection* pc, const std::string& kind, bool mirror) {
        // RTCRtpReceiverImpl::track() allocates a new SDK wrapper on each
        // call. Match the receiver identity, not the wrapper address. Never
        // attach to a new track during a renewal.
        std::string receiverId;
        if (!Live() || !Received(pc, trackId, kind, receiverId) ||
            receiverId != receiverId_) return false;
        const RTCMediaTrack* original = video_.get();
#ifdef EASYLINK_LAB_AUDIO
        if (audio_) original = audio_.get();
#endif
        if (!original || !original->enabled() || original->state() != RTCMediaTrack::kLive)
            return false;
        consent_ = GetTickCount64();
#ifdef EASYLINK_LAB_AUDIO
        if (audio_) return feed_.Active();
#endif
        mirror_ = mirror;
        return pipe_.Renew();
    }

#ifdef EASYLINK_LAB_AUDIO
    void OnData(const void* data, int bits, int rate, size_t channels, size_t frames) override {
        if (!Live()) return;
        AudioBlock block;
        if (!ToStereo(data, bits, rate, channels, frames, block)) return;
        sample_ = GetTickCount64();
        if (live_) feed_.Push(block.samples.data(), 480);
    }
#endif

    void OnFrame(scoped_refptr<RTCVideoFrame> frame) override {
        if (!frame || !Live()) return;
        std::unique_lock<std::mutex> guard(frameLock_, std::try_to_lock);
        if (!guard) return;
        // Millisecond ticks on Windows are too coarse to gate 30 Hz video.
        // Keep the cadence across small jitter, without replaying missed frames.
        const auto mark = std::chrono::steady_clock::now();
        if (mark < nextFrame_) return;
        const auto now = GetTickCount64();
        if (!ToNv12({frame->width(), frame->height(), static_cast<int>(frame->rotation()),
                     frame->DataY(), frame->DataU(), frame->DataV(),
                     frame->StrideY(), frame->StrideU(), frame->StrideV()}, *frame_, mirror_.load())) return;
        constexpr auto interval = std::chrono::nanoseconds(1'000'000'000 / camera::kFps);
        nextFrame_ = std::max(nextFrame_ + interval, mark + interval / 2);
        sample_ = now;
        frame_->header.captureTickMs = now;
        if (Live()) pipe_.Submit(frame_.get(), sizeof(*frame_), now);
    }

private:
    bool Live() const {
        const auto sample = sample_.load(), consent = consent_.load(), now = GetTickCount64();
        return live_ && now - sample < camera::kMaxAgeMs && now - consent < 2000;
    }

    std::string receiverId_;
    scoped_refptr<RTCVideoTrack> video_;
    PipeWriter pipe_;
#ifdef EASYLINK_LAB_AUDIO
    scoped_refptr<RTCAudioTrack> audio_;
    AudioFeed feed_;
#endif
    std::unique_ptr<VideoBlock> frame_;
    std::mutex frameLock_;
    std::chrono::steady_clock::time_point nextFrame_{};
    std::atomic<bool> live_{false}, mirror_{false};
    std::atomic<uint64_t> sample_{0}, consent_{0};
};

RemoteOutput::RemoteOutput() = default;
RemoteOutput::~RemoteOutput() = default;

bool RemoteOutput::Command(RTCPeerConnection* pc, const std::string& connection,
                           const std::string& track, const std::string& kind,
                           const std::string& action, bool userConfirmed, bool mirror) {
    if (connection.empty() || connection == "local" || track.empty()) return false;
    auto* selected = &camera_;
#ifdef EASYLINK_LAB_AUDIO
    if (kind == "audio") selected = &mic_;
    else
#endif
    if (kind != "video") return false;
    auto& sink = *selected;
    if (action == "start") {
        if (!userConfirmed || sink) return false;
        std::string receiverId;
        const auto source = Received(pc, track, kind, receiverId);
        if (!source) return false;
        auto pending = std::make_unique<Sink>(connection, track);
        if (!pending->Attach(source, receiverId, mirror)) return false;
        sink = std::move(pending);
        return true;
    }
    if (!sink || connection != sink->connection || track != sink->trackId) return false;
    if (action == "stop") {
        sink.reset();
        return true;
    }
    if (action == "renew" && sink->Renew(pc, kind, mirror)) return true;
    sink.reset();
    return false;
}

void RemoteOutput::Disconnect(const std::string& connection) {
    if (camera_ && camera_->connection == connection) camera_.reset();
#ifdef EASYLINK_LAB_AUDIO
    if (mic_ && mic_->connection == connection) mic_.reset();
#endif
}
void RemoteOutput::Disable(const std::string& track) {
    if (camera_ && camera_->trackId == track) camera_.reset();
#ifdef EASYLINK_LAB_AUDIO
    if (mic_ && mic_->trackId == track) mic_.reset();
#endif
}
} // namespace easylink

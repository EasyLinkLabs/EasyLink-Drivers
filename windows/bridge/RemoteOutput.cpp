#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "RemoteOutput.h"
#ifdef EASYLINK_ENABLE_AUDIO
#include "AudioFeed.h"
#endif
#include "PipeWriter.h"
#include "MediaBlocks.h"
#include "libwebrtc.h"
#include "rtc_peerconnection.h"
#include "rtc_rtp_receiver.h"
#ifdef _WIN32
#include <windows.h>
#endif
#include <condition_variable>
#include <thread>
#include <cmath>
#include <atomic>
#include <chrono>
#include <mutex>

namespace easylink {
using namespace libwebrtc;
namespace {
uint64_t NowMs() {
#ifdef _WIN32
    return GetTickCount64();
#else
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}
// Never use FlutterWebRTCBase::MediaTrackForId. It includes local camera,
// microphone and screen tracks and is not scoped to this approved connection.
scoped_refptr<RTCMediaTrack> Received(RTCPeerConnection* pc,
                                      const std::string& id, const std::string& kind,
                                      std::string& receiverId, bool active = true) {
    if (!pc || (active && pc->peer_connection_state() != RTCPeerConnectionStateConnected)) return {};
    scoped_refptr<RTCMediaTrack> match;
    for (const auto& receiver : pc->receivers().std_vector()) {
        if (!receiver) continue;
        const auto track = receiver->track();
        if (track && track->state() == RTCMediaTrack::kLive &&
            (!active || track->enabled()) && track->id().std_string() == id &&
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
#ifdef EASYLINK_ENABLE_AUDIO
                               , public AudioTrackSink
#endif
{
public:
    Sink(const std::string& owner, const std::string& id)
        : connection(owner), trackId(id) {}
    const std::string connection;
    const std::string trackId;

    bool Attach(const scoped_refptr<RTCMediaTrack>& source, const std::string& receiverId,
                bool mirror, [[maybe_unused]] bool muted) {
        receiverId_ = receiverId;
        if (source->kind().std_string() == "video") {
            frame_ = std::make_unique<VideoBlock>();
            if (!pipe_.Start()) return false;
            mirror_ = mirror;
            video_ = static_cast<RTCVideoTrack*>(source.get());
        }
#ifdef EASYLINK_ENABLE_AUDIO
        else if (source->kind().std_string() == "audio") {
            if (!feed_.Start() || !Mute(muted)) return false;
            audio_ = static_cast<RTCAudioTrack*>(source.get());
        }
#endif
        else return false;
        consent_ = sample_ = NowMs();
        live_ = true;
        if (video_) video_->AddRenderer(this);
#ifdef EASYLINK_ENABLE_AUDIO
        if (audio_) audio_->AddSink(this);
#endif
        return true;
    }

    ~Sink() override {
        live_ = false;
        if (video_) video_->RemoveRenderer(this);
#ifdef EASYLINK_ENABLE_AUDIO
        if (audio_) audio_->RemoveSink(this);
        feed_.Stop();
#endif
        pipe_.Stop();
    }

    bool Renew(RTCPeerConnection* pc, const std::string& kind, bool mirror, [[maybe_unused]] bool muted) {
        // RTCRtpReceiverImpl::track() allocates a new SDK wrapper on each
        // call. Match the receiver identity, not the wrapper address. Never
        // attach to a new track during a renewal.
        std::string receiverId;
        if (!Live() || !Received(pc, trackId, kind, receiverId) ||
            receiverId != receiverId_) return false;
        const RTCMediaTrack* original = video_.get();
#ifdef EASYLINK_ENABLE_AUDIO
        if (audio_) original = audio_.get();
#endif
        if (!original || !original->enabled() || original->state() != RTCMediaTrack::kLive)
            return false;
        consent_ = NowMs();
#ifdef EASYLINK_ENABLE_AUDIO
        if (audio_) return feed_.Active() && Mute(muted);
#endif
        mirror_ = mirror;
        return pipe_.Renew();
    }

#ifdef EASYLINK_ENABLE_AUDIO
    std::string Status() const { return feed_.LastStatus(); }

    bool Mute(bool value) {
        if (value == muted_.load()) return true;
        // Serialize the final Push with muting. A callback queued before a
        // mute must never publish a block into the next unmuted interval.
        std::lock_guard<std::mutex> guard(audioLock_);
        if (!feed_.Mute(value)) return false;
        sample_ = NowMs(); // allow the source to resume after a long mute
        muted_ = value;
        return true;
    }

    void OnData(const void* data, int bits, int rate, size_t channels, size_t frames) override {
        std::unique_lock<std::mutex> guard(audioLock_, std::try_to_lock);
        if (!guard || muted_ || !Live()) return;
        AudioBlock block;
        if (!ToStereo(data, bits, rate, channels, frames, block)) return;
        sample_ = NowMs();
        if (Live()) feed_.Push(block.samples.data(), 480);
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
        const auto now = NowMs();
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
        const auto sample = sample_.load(), consent = consent_.load(), now = NowMs();
        if (!live_ || now - consent >= 2000) return false;
#ifdef EASYLINK_ENABLE_AUDIO
        if (muted_) return true;
#endif
        return now - sample < camera::kMaxAgeMs;
    }

    std::string receiverId_;
    scoped_refptr<RTCVideoTrack> video_;
    PipeWriter pipe_;
#ifdef EASYLINK_ENABLE_AUDIO
    scoped_refptr<RTCAudioTrack> audio_;
    AudioFeed feed_;
    std::atomic<bool> muted_{false};
    std::mutex audioLock_;
#endif
    std::unique_ptr<VideoBlock> frame_;
    std::mutex frameLock_;
    std::chrono::steady_clock::time_point nextFrame_{};
    std::atomic<bool> live_{false}, mirror_{false};
    std::atomic<uint64_t> sample_{0}, consent_{0};
};


#ifdef EASYLINK_DESKTOP_AUDIO
// Playout is an explicit, separate lease. The watchdog runs independently
// of Dart's event loop. Endpoint checks never run in the PCM callback.
// WebRTC inbound stats can measure muted playout. Measure the remote
// track before playout gain, without retaining PCM or opening any device.
class RemoteOutput::Meter final : public AudioTrackSink {
public:
    const std::string connection, trackId;
    Meter(const std::string& owner, const std::string& id, RTCAudioTrack* track)
        : connection(owner), trackId(id), source_(track) { source_->AddSink(this); }
    ~Meter() override { source_->RemoveSink(this); }
    void OnData(const void* data, int bits, int, size_t channels, size_t frames) override {
        if (!data || bits != 16 || !frames || frames > 9600 || !channels || channels > 8) return;
        const auto* pcm = static_cast<const int16_t*>(data);
        const size_t count = channels * frames;
        uint64_t energy = 0;
        for (size_t i = 0; i < count; ++i) {
            const int32_t value = pcm[i];
            energy += static_cast<uint64_t>(value * value);
        }
        // Peak block mean square since the UI last polled. -1 means no samples.
        const auto power = static_cast<int32_t>(energy / count);
        auto old = peak_.load();
        while (power > old && !peak_.compare_exchange_weak(old, power)) {}
    }
    double Read() {
        const auto power = peak_.exchange(-1);
        return power < 0 ? -1.0 : std::sqrt(static_cast<double>(power)) / 32768.0;
    }
private:
    scoped_refptr<RTCAudioTrack> source_;
    std::atomic<int32_t> peak_{-1};
};

double RemoteOutput::ReadLevel(const std::string& connection, const std::string& track) {
    if (!meter_ || meter_->connection != connection || meter_->trackId != track) return -1.0;
    return meter_->Read();
}

class RemoteOutput::Listener final {
public:
    Listener(const std::string& owner, const std::string& id, RTCAudioTrack* track)
        : connection(owner), trackId(id), source_(track) {
        source_->SetVolume(1.0);
        worker_ = std::thread([this] {
            std::unique_lock<std::mutex> guard(lock_);
            while (!cv_.wait_for(guard, std::chrono::milliseconds(400), [this]{ return !live_; })) {
                guard.unlock();
                const bool safe = AudioFeed::MonitorSafe();
                guard.lock();
                if (!safe || NowMs() - last_ >= 2000) break;
            }
            if (live_) {
                live_ = false;
                guard.unlock();
                source_->SetVolume(0.0);
            }
        });
    }

    ~Listener() {
        bool mute;
        {
            std::lock_guard<std::mutex> guard(lock_);
            mute = live_;
            live_ = false;
        }
        // Do not wait on a device query before stopping user playout.
        if (mute) source_->SetVolume(0.0);
        cv_.notify_one();
        worker_.join();
    }

    bool Renew() {
        std::lock_guard<std::mutex> guard(lock_);
        const auto now = NowMs();
        if (!live_ || now - last_ >= 2000) return false;
        last_ = now;
        return true;
    }

    const std::string connection, trackId;
private:
    scoped_refptr<RTCAudioTrack> source_;
    std::mutex lock_;
    std::condition_variable cv_;
    uint64_t last_ = NowMs();
    bool live_ = true;
    std::thread worker_;
};

void RemoteOutput::Silence(RTCMediaTrack* track) {
    if (track && track->kind().std_string() == "audio")
        static_cast<RTCAudioTrack*>(track)->SetVolume(0.0);
}

bool RemoteOutput::Monitor(RTCPeerConnection* pc, const std::string& connection,
                           const std::string& track, bool enabled) {
    if (connection.empty() || connection == "local" || track.empty()) return false;
    const bool same = listener_ && listener_->connection == connection && listener_->trackId == track;
    std::string receiverId;
    auto source = Received(pc, track, "audio", receiverId, enabled);
    if (!enabled) {
        if (same) listener_.reset();
        Silence(source.get());
        if (source && (!meter_ || meter_->connection != connection || meter_->trackId != track))
            meter_ = std::make_unique<Meter>(connection, track, static_cast<RTCAudioTrack*>(source.get()));
        return same || source;
    }
    if (mic_ || !source) {
        if (same) listener_.reset();
        return false;
    }
    if (listener_) {
        if (!same) return false;
        if (listener_->Renew()) return true;
        listener_.reset();
        return false;
    }
    if (!AudioFeed::MonitorSafe()) return false;
    listener_ = std::make_unique<Listener>(connection, track, static_cast<RTCAudioTrack*>(source.get()));
    return true;
}

std::string RemoteOutput::AudioStatus(bool last) const {
    return last ? status_ : AudioFeed::Status();
}
#endif

RemoteOutput::RemoteOutput() = default;
RemoteOutput::~RemoteOutput() = default;

bool RemoteOutput::Command(RTCPeerConnection* pc, const std::string& connection,
                           const std::string& track, const std::string& kind,
                           const std::string& action, bool userConfirmed, bool mirror,
                           std::optional<bool> muted) {
    if (connection.empty() || connection == "local" || track.empty()) return false;
    auto* selected = &camera_;
#ifdef EASYLINK_ENABLE_AUDIO
    if (kind == "audio") selected = &mic_;
    else
#endif
    if (kind != "video") return false;
    auto& sink = *selected;
#ifdef EASYLINK_DESKTOP_AUDIO
    if (kind == "audio" && action != "stop") {
        if (action == "start") status_ = "unavailable";
        if (listener_ || (action == "start" && sink)) {
            status_ = "busy";
            return false;
        }
        if (!muted.has_value()) {
            if (sink && connection == sink->connection && track == sink->trackId) sink.reset();
            status_ = "unavailable";
            return false;
        }
    }
#endif
    if (action == "start") {
        if (!userConfirmed || sink) return false;
        std::string receiverId;
        const auto source = Received(pc, track, kind, receiverId);
        if (!source) return false;
        auto pending = std::make_unique<Sink>(connection, track);
        const bool attached = pending->Attach(source, receiverId, mirror, muted.value_or(false));
#ifdef EASYLINK_ENABLE_AUDIO
        if (kind == "audio") status_ = attached ? "ready" : pending->Status();
#endif
        if (!attached) return false;
        sink = std::move(pending);
        return true;
    }
    if (!sink || connection != sink->connection || track != sink->trackId) return false;
    if (action == "stop") {
        sink.reset();
        return true;
    }
    if (action == "renew" && sink->Renew(pc, kind, mirror, muted.value_or(false))) return true;
#ifdef EASYLINK_ENABLE_AUDIO
    if (kind == "audio") {
        status_ = sink->Status();
        if (status_ == "ready") status_ = "unavailable";
    }
#endif
    sink.reset();
    return false;
}

void RemoteOutput::Disconnect(const std::string& connection) {
    if (camera_ && camera_->connection == connection) camera_.reset();
#ifdef EASYLINK_DESKTOP_AUDIO
    if (listener_ && listener_->connection == connection) listener_.reset();
    if (meter_ && meter_->connection == connection) meter_.reset();
#endif
#ifdef EASYLINK_ENABLE_AUDIO
    if (mic_ && mic_->connection == connection) mic_.reset();
#endif
}
void RemoteOutput::Disable(const std::string& track) {
    if (camera_ && camera_->trackId == track) camera_.reset();
#ifdef EASYLINK_DESKTOP_AUDIO
    if (listener_ && listener_->trackId == track) listener_.reset();
    if (meter_ && meter_->trackId == track) meter_.reset();
#endif
#ifdef EASYLINK_ENABLE_AUDIO
    if (mic_ && mic_->trackId == track) mic_.reset();
#endif
}
} // namespace easylink

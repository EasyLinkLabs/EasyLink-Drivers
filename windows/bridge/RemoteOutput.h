#pragma once

#include <memory>
#include <optional>
#include <string>
namespace libwebrtc { class RTCPeerConnection; class RTCMediaTrack; }

#if defined(EASYLINK_LAB_AUDIO) || defined(EASYLINK_DESKTOP_AUDIO)
#define EASYLINK_ENABLE_AUDIO
#endif

namespace easylink {
// Invoked only on the Flutter plugin's platform thread. The WebRTC callbacks
// never invoke Dart and do not touch the plugin's connection maps.
class RemoteOutput final {
public:
    RemoteOutput();
    ~RemoteOutput();
    bool Command(libwebrtc::RTCPeerConnection* pc, const std::string& connection,
                 const std::string& track, const std::string& kind,
                 const std::string& action, bool userConfirmed, bool mirror = false,
                 std::optional<bool> muted = {});
    void Disconnect(const std::string& connection);
    void Disable(const std::string& track);
#ifdef EASYLINK_DESKTOP_AUDIO
    double ReadLevel(const std::string& connection, const std::string& track);
    static void Silence(libwebrtc::RTCMediaTrack* track);
    bool Monitor(libwebrtc::RTCPeerConnection* pc, const std::string& connection,
                 const std::string& track, bool enabled);
    std::string AudioStatus(bool last) const;
#endif

private:
    class Sink;
    std::unique_ptr<Sink> camera_;
#ifdef EASYLINK_ENABLE_AUDIO
    std::unique_ptr<Sink> mic_;
    std::string status_ = "unavailable";
#endif
#ifdef EASYLINK_DESKTOP_AUDIO
    class Meter;
    std::unique_ptr<Meter> meter_;
    class Listener;
    std::unique_ptr<Listener> listener_;
#endif
};
} // namespace easylink

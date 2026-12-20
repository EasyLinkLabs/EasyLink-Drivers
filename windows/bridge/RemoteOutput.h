#pragma once

#include <memory>
#include <string>
namespace libwebrtc { class RTCPeerConnection; }

namespace easylink {
// Invoked only on the Flutter plugin's platform thread. The WebRTC callbacks
// never invoke Dart and do not touch the plugin's connection maps.
class RemoteOutput final {
public:
    RemoteOutput();
    ~RemoteOutput();
    bool Command(libwebrtc::RTCPeerConnection* pc, const std::string& connection,
                 const std::string& track, const std::string& kind,
                 const std::string& action, bool userConfirmed);
    void Disconnect(const std::string& connection);
    void Disable(const std::string& track);

private:
    class Sink;
    std::unique_ptr<Sink> camera_;
    std::unique_ptr<Sink> mic_;
};
} // namespace easylink

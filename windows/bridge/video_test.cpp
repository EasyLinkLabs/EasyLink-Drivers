// Two real libwebrtc peers in one process, no STUN/TURN, physical devices,
// camera registration, microphone track or changes to Windows settings.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <winsock2.h>
#endif
#include "CameraUser.h"
#include "PipeReader.h"
#include "RemoteOutput.h"
#include "libwebrtc.h"
#include "rtc_peerconnection.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <future>
#include <iostream>
#include <thread>
#include <vector>

namespace {
using namespace libwebrtc;
using namespace std::chrono_literals;

void Require(bool ok, const char* operation) {
    if (ok) return;
    std::cerr << "Failed: " << operation << std::endl;
    std::exit(1);
}

void Exchange(RTCPeerConnection* source, RTCPeerConnection* destination, bool offer) {
    std::promise<std::string> created;
    auto success = [&](const string sdp, const string) { created.set_value(sdp.std_string()); };
    auto fail = [&](const char*) { created.set_value(""); };
    auto constraints = RTCMediaConstraints::Create();
    if (offer) source->CreateOffer(success, fail, constraints);
    else source->CreateAnswer(success, fail, constraints);
    const auto type = offer ? "offer" : "answer";
    const auto sdp = created.get_future().get();
    Require(!sdp.empty(), "create SDP");

    std::promise<bool> configured;
    source->SetLocalDescription(sdp, type, [&]() { configured.set_value(true); },
        [&](const char*) { configured.set_value(false); });
    Require(configured.get_future().get(), "set local description");
    for (int i = 0; i < 80 && source->ice_gathering_state() != RTCIceGatheringStateComplete; ++i)
        std::this_thread::sleep_for(50ms);

    std::promise<std::string> withIce;
    source->GetLocalDescription([&](const char* text, const char*) { withIce.set_value(text); },
        [&](const char*) { withIce.set_value(""); });
    const auto complete = withIce.get_future().get();
    Require(complete.find("a=candidate:") != std::string::npos, "gather local ICE candidate");
    std::promise<bool> accepted;
    destination->SetRemoteDescription(complete, type,
        [&]() { accepted.set_value(true); }, [&](const char*) { accepted.set_value(false); });
    Require(accepted.get_future().get(), "set remote description");
}

void Exercise(const scoped_refptr<RTCPeerConnectionFactory>& factory) {
    namespace camera = easylink::camera;
    auto source = factory->CreateCustomVideoSource("synthetic", RTCMediaConstraints::Create());
    auto track = factory->CreateVideoTrack(source, "synthetic-video");
    RTCConfiguration config{};
    auto tx = factory->Create(config, RTCMediaConstraints::Create());
    auto rx = factory->Create(config, RTCMediaConstraints::Create());
    Require(tx && rx && track, "create peers");
    tx->AddTransceiver(track, RTCRtpTransceiverInit::Create(
        RTCRtpTransceiverDirection::kSendOnly, std::vector<string>{"synthetic"}, {}));
    Exchange(tx.get(), rx.get(), true);
    Exchange(rx.get(), tx.get(), false);
    for (int i = 0; i < 120 && rx->peer_connection_state() != RTCPeerConnectionStateConnected; ++i)
        std::this_thread::sleep_for(50ms);
    if (rx->peer_connection_state() != RTCPeerConnectionStateConnected) {
        std::cerr << "ICE states " << tx->ice_connection_state()
                  << " / " << rx->ice_connection_state() << std::endl;
        Require(false, "connect");
    }
    const auto receivers = rx->receivers().std_vector();
    Require(receivers.size() == 1 && receivers.front()->track(), "one remote track");
    const auto id = receivers.front()->track()->id().std_string();

    camera::OwnerSid sid{};
    auto reader = std::make_unique<camera::PipeReader>();
    Require(SUCCEEDED(camera::CurrentUserSid(sid)) && SUCCEEDED(reader->Reset(sid)), "reader");
    easylink::RemoteOutput output;
    Require(!output.Command(rx.get(), "pc", id, "video", "start", false), "require confirmation");
    Require(!output.Command(rx.get(), "local", id, "video", "start", true), "reject local");
    Require(!output.Command(rx.get(), "pc", id, "audio", "start", true), "reject audio");
    Require(!output.Command(rx.get(), "pc", "missing", "video", "start", true), "reject wrong ID");
    Require(!output.Command(rx.get(), "pc", id, "video", "renew", true), "renew cannot start");
    Require(reader->Latest().front() == 16, "black without approval");

    std::vector<uint8_t> y(1280 * 720, 185), uv(640 * 360, 128);
    for (int row = 0; row < 720; ++row) std::fill_n(&y[row * 1280], 640, 68);
    auto capture = [&] {
        source->OnCapturedFrame(RTCVideoFrame::Create(
            1280, 720, y.data(), 1280, uv.data(), 640, uv.data(), 640));
        std::this_thread::sleep_for(33ms);
    };
    for (int i = 0; i < 15; ++i) capture(); // allow codec startup before the source watchdog
    Require(output.Command(rx.get(), "pc", id, "video", "start", true), "authorized start");
    Require(!output.Command(rx.get(), "pc", id, "video", "start", true), "no duplicate");
    for (int i = 0; i < 36; ++i) {
        capture();
        if (i % 10 == 9)
            Require(output.Command(rx.get(), "pc", id, "video", "renew", false), "no reader needed");
    }
    for (const bool mirror : {false, true, false}) {
        bool delivered = false;
        for (int i = 0; i < 90 && !delivered; ++i) {
            if (i % 10 == 0)
                Require(output.Command(rx.get(), "pc", id, "video", "renew", false, mirror), "renew");
            capture();
            const auto& pixels = reader->Latest();
            const auto left = pixels[1280 * 360 + 320], right = pixels[1280 * 360 + 960];
            delivered = mirror ? left > 145 && right < 100 : left < 100 && right > 145;
        }
        Require(delivered, mirror ? "mirrored NV12" : "original NV12");
    }
    output.Disconnect("pc");
    Require(!output.Command(rx.get(), "pc", id, "video", "renew", false), "cannot revive");
    for (int i = 0; i < 10 && reader->Latest().front() != 16; ++i) capture();
    Require(reader->Latest().front() == 16, "disconnect clears frame before expiry");
    Require(output.Command(rx.get(), "pc", id, "video", "start", true, true), "restart");
    output.Disable(id);
    Require(!output.Command(rx.get(), "pc", id, "video", "renew", false), "disable");
    tx->Close();
    rx->Close();
    factory->Delete(tx);
    factory->Delete(rx);
}
} // namespace

int main() {
#ifdef _WIN32
    // The standalone test has no Dart VM to initialize process-wide Winsock.
    WSADATA sockets{};
    Require(WSAStartup(MAKEWORD(2, 2), &sockets) == 0, "start Winsock");
#endif
    Require(libwebrtc::LibWebRTC::Initialize(), "initialize WebRTC");
    {
        auto factory = libwebrtc::LibWebRTC::CreateRTCPeerConnectionFactory();
        factory->Initialize();
        Exercise(factory);
        factory->Terminate();
    }
    libwebrtc::LibWebRTC::Terminate();
#ifdef _WIN32
    WSACleanup();
#endif
    std::cout << "Remote synthetic WebRTC video -> NV12, mirror, consent and disconnect OK\n";
}

#pragma once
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

} // namespace

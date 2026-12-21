// Link the generated desktop plugin's real WASAPI and WebRTC bridge. Denied
// requests must return before starting a device, worker, or local monitor.
#include "RemoteOutput.h"
#include <iostream>

int main() {
    easylink::RemoteOutput output;
    if (output.Monitor(nullptr, "local", "audio", true) ||
        output.Monitor(nullptr, "pc", "audio", true) ||
        output.Command(nullptr, "local", "audio", "audio", "start", true, false, false) ||
        output.Command(nullptr, "pc", "audio", "audio", "start", false, false, false) ||
        output.Command(nullptr, "pc", "audio", "audio", "start", true, false, true) ||
        output.Command(nullptr, "pc", "audio", "audio", "start", true) ||
        output.Command(nullptr, "pc", "audio", "audio", "renew", true, false, false) ||
        output.Command(nullptr, "pc", "audio", "video", "start", true) ||
        output.AudioStatus(true) == "ready") return 1;
    output.Disconnect("pc");
    std::cout << "Desktop plugin: no authorization, no monitor or device\n";
}

// Adapted from libASPL examples/SinewaveDevice (MIT, see third_party/libASPL).
#include "Microphone.hpp"

namespace {
std::shared_ptr<aspl::Driver> createDriver() {
    auto context = std::make_shared<aspl::Context>(
        std::make_shared<aspl::Tracer>(aspl::Tracer::Mode::Noop));
    auto plugin = std::make_shared<aspl::Plugin>(context);
    plugin->AddDevice(easy::makeMicrophone(context, easy::systemChecks()));
    return std::make_shared<aspl::Driver>(context, plugin);
}
}

extern "C" __attribute__((visibility("default")))
void* EasyLinkMicFactory(CFAllocatorRef, CFUUIDRef type) noexcept {
    if (!type || !CFEqual(type, kAudioServerPlugInTypeUUID))
        return nullptr;
    try {
        static auto driver = createDriver();
        return driver->GetReference();
    } catch (...) {
        return nullptr;
    }
}

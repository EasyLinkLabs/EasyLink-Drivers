// SPDX-License-Identifier: Apache-2.0
#include "Microphone.hpp"
#include <Security/Security.h>
#include <libproc.h>
#include <sys/proc_info.h>

namespace easy {
namespace {

// Called only by non-realtime HAL operations. Do not trust a UID, PID or
// bundle ID supplied as property data. No process information is logged.
std::uint32_t readerUID(pid_t pid) {
    struct proc_bsdinfo info{};
    if (pid <= 0 || proc_pidinfo(pid, PROC_PIDTBSDINFO, 0, &info, sizeof(info)) != sizeof(info))
        return 0;
    return info.pbi_uid;
}

class ClientRequirement {
public:
    SecRequirementRef requirement = nullptr;

    ClientRequirement() {
        if (sizeof(EASYLINK_TEAM_ID) <= 1)
            return;
        auto expression = CFSTR("anchor apple generic and "
            "identifier \"io.easylinklabs.easylink\" and "
            "certificate leaf[subject.OU] = \"" EASYLINK_TEAM_ID "\"");
        if (SecRequirementCreateWithString(expression, kSecCSDefaultFlags, &requirement)
            != errSecSuccess)
            requirement = nullptr;
    }

    ~ClientRequirement() {
        if (requirement)
            CFRelease(requirement);
    }
};

Source verifiedWriter(pid_t pid) {
    static const ClientRequirement client;
    if (!client.requirement || pid <= 0)
        return {};
    CFNumberRef number = CFNumberCreate(nullptr, kCFNumberIntType, &pid);
    if (!number)
        return {};
    const void* keys[] = {kSecGuestAttributePid};
    const void* values[] = {number};
    auto attributes = CFDictionaryCreate(nullptr, keys, values, 1,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFRelease(number);
    if (!attributes)
        return {};

    SecCodeRef code = nullptr;
    const auto result = SecCodeCopyGuestWithAttributes(nullptr, attributes,
                                                       kSecCSDefaultFlags, &code);
    CFRelease(attributes);
    if (result != errSecSuccess || !code)
        return {};
    const auto status = SecCodeCheckValidity(code, kSecCSDefaultFlags, client.requirement);
    CFRelease(code);
    if (status != errSecSuccess)
        return {};
    return {readerUID(pid), pid};
}
}

IdentityChecks systemChecks() {
    return {readerUID, verifiedWriter};
}
} // namespace easy

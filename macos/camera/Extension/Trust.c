#include "Bridge.h"
#include <Security/Security.h>
#include <string.h>

bool ELTrustedProcess(int32_t pid, const char *team) {
    if (!team || strlen(team) != 10 || pid <= 0 ||
        strspn(team, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ") != 10) return false;
    CFNumberRef number = CFNumberCreate(NULL, kCFNumberSInt32Type, &pid);
    if (!number) return false;
    const void *keys[] = {kSecGuestAttributePid};
    const void *values[] = {number};
    CFDictionaryRef attributes = CFDictionaryCreate(NULL, keys, values, 1,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFRelease(number);
    if (!attributes) return false;
    SecCodeRef guest = NULL;
    OSStatus status = SecCodeCopyGuestWithAttributes(NULL, attributes, kSecCSDefaultFlags, &guest);
    CFRelease(attributes);
    if (status != errSecSuccess) return false;
    CFStringRef expression = CFStringCreateWithFormat(NULL, NULL,
        CFSTR("anchor apple generic and certificate leaf[subject.OU] = \"%s\" and "
              "(identifier \"io.easylinklabs.easylink\" or "
              "identifier \"io.easylinklabs.easylink.CameraHost\")"), team);
    SecRequirementRef requirement = NULL;
    if (expression) {
        SecRequirementCreateWithString(expression, kSecCSDefaultFlags, &requirement);
        CFRelease(expression);
    }
    bool trusted = requirement &&
        SecCodeCheckValidity(guest, kSecCSDefaultFlags, requirement) == errSecSuccess;
    if (requirement) CFRelease(requirement);
    CFRelease(guest);
    return trusted;
}

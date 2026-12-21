#include "Writer.h"
#include "../Shared/Frame.h"
#include <CoreMediaIO/CMIOHardware.h>
#include <stdlib.h>

struct ELWriter {
    CMIODeviceID device;
    CMIOStreamID stream;
    CMSimpleQueueRef queue;
};

static bool matches(CMIOObjectID id, bool output) {
    CMIOObjectPropertyAddress addr = {
        output ? kCMIOStreamPropertyDirection : kCMIODevicePropertyDeviceUID,
        kCMIOObjectPropertyScopeGlobal, 0
    };
    UInt32 used = 0;
    if (output) {
        UInt32 input = 1;
        return !CMIOObjectGetPropertyData(id, &addr, 0, NULL, sizeof input, &used, &input)
            && used == sizeof input && input == 0;
    }
    CFStringRef uid = NULL;
    if (CMIOObjectGetPropertyData(id, &addr, 0, NULL, sizeof uid, &used, &uid) || !uid)
        return false;
    bool found = CFEqual(uid, CFSTR("7EE36360-C8A3-43E4-87DD-3278BD3314E3"));
    CFRelease(uid);
    return found;
}

static CMIOObjectID findObject(CMIOObjectID parent, bool output) {
    CMIOObjectPropertyAddress addr = {
        output ? kCMIODevicePropertyStreams : kCMIOHardwarePropertyDevices,
        output ? kCMIODevicePropertyScopeOutput : kCMIOObjectPropertyScopeGlobal, 0
    };
    UInt32 size = 0, used = 0;
    if (CMIOObjectGetPropertyDataSize(parent, &addr, 0, NULL, &size)
        || !size || size > 1024 * sizeof(CMIOObjectID)) return 0;
    CMIOObjectID *ids = malloc(size);
    if (!ids) return 0;
    CMIOObjectID found = 0;
    if (!CMIOObjectGetPropertyData(parent, &addr, 0, NULL, size, &used, ids) && used <= size) {
        for (UInt32 i = 0; i < used / sizeof(*ids); i++) {
            if (!matches(ids[i], output)) continue;
            if (found) { found = 0; break; } // never guess between matches
            found = ids[i];
        }
    }
    free(ids);
    return found;
}

bool ELCameraAvailable(void) {
    CMIODeviceID device = findObject(kCMIOObjectSystemObject, false);
    return device && findObject(device, true) != 0;
}

ELWriter *ELCameraOpen(bool videoSharingApproved) {
    if (!videoSharingApproved) return NULL;
    CMIODeviceID device = findObject(kCMIOObjectSystemObject, false);
    if (!device) return NULL;
    CMIOStreamID stream = findObject(device, true);
    if (!stream) return NULL;
    ELWriter *writer = calloc(1, sizeof *writer);
    if (!writer) return NULL;
    writer->device = device;
    writer->stream = stream;
    if (CMIOStreamCopyBufferQueue(stream, NULL, NULL, &writer->queue)
        || !writer->queue || CMIODeviceStartStream(device, stream)) {
        if (writer->queue) CFRelease(writer->queue);
        free(writer);
        return NULL;
    }
    return writer;
}

bool ELCameraPush(ELWriter *writer, const uint8_t *pixels, size_t stride, size_t length) {
    if (!writer || !pixels || !ELValidLayout(stride, length)
        || CMSimpleQueueGetCount(writer->queue) >= CMSimpleQueueGetCapacity(writer->queue))
        return false;
    CMTime now = CMClockGetTime(CMClockGetHostTimeClock());
    CVPixelBufferRef image = ELNewImage(pixels, stride, length);
    if (!image) return false;
    CMSampleBufferRef sample = ELNewSample(image, now);
    CFRelease(image);
    if (!sample) return false;
    // The stream consumes the +1 reference only if the enqueue succeeds.
    if (CMSimpleQueueEnqueue(writer->queue, sample) != noErr) {
        CFRelease(sample);
        return false;
    }
    return true;
}

void ELCameraClose(ELWriter *writer) {
    if (!writer) return;
    CMIODeviceStopStream(writer->device, writer->stream);
    CFRelease(writer->queue);
    free(writer);
}

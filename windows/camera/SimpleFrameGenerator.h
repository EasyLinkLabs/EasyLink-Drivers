#pragma once
#include "PipeReader.h"

// Replaces Microsoft's synthetic pattern generator. Media Foundation's 2D
// buffer performs the stride-aware copy from a packed NV12 representation.
class SimpleFrameGenerator {
    easylink::camera::PipeReader reader_;

public:
    HRESULT Initialize(IMFMediaType* type, PCWSTR owner, ULONG writer) noexcept {
        using namespace easylink::camera;
        GUID subtype{};
        UINT32 width = 0, height = 0;
        if (!type || FAILED(type->GetGUID(MF_MT_SUBTYPE, &subtype)) ||
            subtype != MFVideoFormat_NV12 ||
            FAILED(MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &width, &height)) ||
            width != kWidth || height != kHeight) return MF_E_INVALIDMEDIATYPE;
        return reader_.Reset(owner, writer);
    }

    HRESULT CreateFrame(IMF2DBuffer2* output) noexcept {
        DWORD size = 0;
        const HRESULT hr = output->GetContiguousLength(&size);
        if (FAILED(hr)) return hr;
        if (size != easylink::camera::kFrameBytes) return MF_E_INVALIDMEDIATYPE;
        return output->ContiguousCopyFrom(reader_.Latest().data(), size);
    }
};

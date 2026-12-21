#pragma once
#include <windows.h>
#include "FrameCache.h"

namespace easylink::camera {
// Serialized by the stream's lock. At most one overlapped read is outstanding.
// No worker threads or pointers to the host application's address space.
class PipeReader {
    FrameCache cache_;
    Packet incoming_{};
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    OVERLAPPED read_{};
    bool pending_ = false;
    DWORD used_ = 0;
    ULONGLONG retry_ = 0;
    ULONG expectedWriter_ = 0;
    PSID expectedOwner_ = nullptr;
    wchar_t pipeName_[384]{};

    void Disconnect() noexcept;
    bool Connect() noexcept;
    void Pump() noexcept;

public:
    PipeReader() = default;
    PipeReader(const PipeReader&) = delete;
    PipeReader& operator=(const PipeReader&) = delete;
    ~PipeReader();
    HRESULT Reset(PCWSTR sid, ULONG writer) noexcept;
#ifdef EL_CAMERA_TEST_PIPE
    HRESULT Reset(PCWSTR sid) noexcept { return Reset(sid, GetCurrentProcessId()); }
#endif
    const Image& Latest() noexcept;
};
} // namespace easylink::camera

#include "PipeReader.h"
#include <aclapi.h>
#include <sddl.h>
#include <strsafe.h>

namespace easylink::camera {
PipeReader::~PipeReader() {
    Disconnect();
    if (read_.hEvent) CloseHandle(read_.hEvent);
    if (expectedOwner_) LocalFree(expectedOwner_);
}

void PipeReader::Disconnect() noexcept {
    if (pipe_ != INVALID_HANDLE_VALUE) {
        if (pending_) {
            // Don't free OVERLAPPED or its buffer until the kernel is done.
            CancelIoEx(pipe_, &read_);
            DWORD ignored = 0;
            GetOverlappedResult(pipe_, &read_, &ignored, TRUE);
        }
        CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
    }
    pending_ = false;
    used_ = 0;
    cache_.Clear();
    SecureZeroMemory(&incoming_, sizeof(incoming_));
}

HRESULT PipeReader::Reset(PCWSTR sid, ULONG writer) noexcept {
    Disconnect();
    if (expectedOwner_) LocalFree(expectedOwner_);
    expectedOwner_ = nullptr;
    expectedWriter_ = writer;
    if (!read_.hEvent) {
        read_.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!read_.hEvent) return HRESULT_FROM_WIN32(GetLastError());
    }
    // Missing activation attributes are never a reason to trust an arbitrary
    // writer. Keep the camera usable, but black, until reactivated correctly.
    if (sid && *sid) {
        PSID owner = nullptr;
        if (ConvertStringSidToSidW(sid, &owner)) {
            LPWSTR canonical = nullptr;
            if (ConvertSidToStringSidW(owner, &canonical)) {
                // Derive the path exclusively from Windows' canonical SID.
                if (lstrcmpW(sid, canonical) == 0 &&
                    SUCCEEDED(StringCchPrintfW(pipeName_, ARRAYSIZE(pipeName_),
                                               L"%ls%ls", kPipeName, canonical)))
                    expectedOwner_ = owner;
                LocalFree(canonical);
            }
            if (!expectedOwner_) LocalFree(owner);
        }
    }
    retry_ = 0;
    return S_OK;
}

bool PipeReader::Connect() noexcept {
    const auto now = GetTickCount64();
    if (!expectedOwner_ || !expectedWriter_ || now < retry_) return false;
    retry_ = now + 200;
#ifdef EL_CAMERA_TEST_PIPE
    constexpr auto name = kTestPipe;
#else
    const auto name = pipeName_;
#endif
    HANDLE candidate = CreateFileW(name, GENERIC_READ, 0, nullptr, OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr);
    if (candidate == INVALID_HANDLE_VALUE) return false;

    // A fixed pipe name does not establish the server's identity. The helper
    // stores the registering user's token SID in the MF activation attributes.
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    PSID owner = nullptr;
    const DWORD result = GetSecurityInfo(candidate, SE_KERNEL_OBJECT,
        OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr, &descriptor);
    ULONG server = 0;
    const bool allowed = result == ERROR_SUCCESS && owner && EqualSid(expectedOwner_, owner) &&
        GetNamedPipeServerProcessId(candidate, &server) && server == expectedWriter_;
    if (descriptor) LocalFree(descriptor);
    if (!allowed) {
        CloseHandle(candidate);
        return false;
    }
    pipe_ = candidate;
    return true;
}

void PipeReader::Pump() noexcept {
    if (pipe_ == INVALID_HANDLE_VALUE && !Connect()) return;
    // Bound work per sample even if a local process sends very small writes.
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        DWORD count = 0;
        if (pending_) {
            if (!GetOverlappedResult(pipe_, &read_, &count, FALSE)) {
                if (GetLastError() == ERROR_IO_INCOMPLETE) return;
                pending_ = false;
                return Disconnect();
            }
            pending_ = false;
        } else {
            HANDLE event = read_.hEvent;
            read_ = {};
            read_.hEvent = event;
            ResetEvent(event);
            if (!ReadFile(pipe_, reinterpret_cast<BYTE*>(&incoming_) + used_,
                          static_cast<DWORD>(sizeof(Packet)) - used_, &count, &read_)) {
                if (GetLastError() != ERROR_IO_PENDING) return Disconnect();
                pending_ = true;
                return;
            }
        }
        if (count == 0 || count > sizeof(Packet) - used_) return Disconnect();
        used_ += count;
        if (used_ == sizeof(Packet)) {
            if (!cache_.Accept(incoming_, GetTickCount64())) return Disconnect();
            used_ = 0;
        }
    }
}

const Image& PipeReader::Latest() noexcept {
    Pump();
    return cache_.At(GetTickCount64());
}
} // namespace easylink::camera

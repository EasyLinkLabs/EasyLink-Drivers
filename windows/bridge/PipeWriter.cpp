#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winsvc.h>
#include "CameraUser.h"
#if !defined(EL_CAMERA_TEST_PIPE) && (defined(EL_BRIDGE_TEST_GRANT) || defined(EL_BRIDGE_TEST_SELF))
#error Test permissions require an isolated test pipe
#endif

#include "PipeWriter.h"
#include "MediaBlocks.h"
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace easylink {
namespace {
HANDLE OpenOutboundPipe() {
    camera::OwnerSid sid{};
    if (FAILED(camera::CurrentUserSid(sid))) return INVALID_HANDLE_VALUE;
#ifdef EL_CAMERA_TEST_PIPE
    const std::wstring name = camera::kTestPipe;
#else
    const std::wstring name = std::wstring(camera::kPipeName) + sid;
#endif
    std::wstring acl = L"O:";
    acl += sid;
#ifdef EL_BRIDGE_TEST_GRANT
    acl += L"D:P(A;;GA;;;";
#else
    // Outbound only. Even processes under this user cannot request read data.
    acl += L"D:P(A;;GW;;;";
#endif
    acl += sid;
    acl += L")(A;;GR;;;S-1-5-19)"; // Local Service; also check the service PID.
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
        acl.c_str(), SDDL_REVISION_1, &descriptor, nullptr)) return INVALID_HANDLE_VALUE;
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
    auto pipe = CreateNamedPipeW(name.c_str(),
        PIPE_ACCESS_OUTBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1, static_cast<DWORD>(sizeof(VideoBlock)), 0, 250, &attributes);
    LocalFree(descriptor);
    return pipe;
}

bool AllowedReader(HANDLE pipe) {
    ULONG pid = 0;
    if (!GetNamedPipeClientProcessId(pipe, &pid) || !pid) return false;
#ifdef EL_BRIDGE_TEST_SELF
    return pid == GetCurrentProcessId();
#else
    // Local Service is shared by many Windows services. Check the actual
    // Frame Server before sending the first byte and after service restarts.
    SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) return false;
    SC_HANDLE service = OpenServiceW(manager, L"FrameServer", SERVICE_QUERY_STATUS);
    CloseServiceHandle(manager);
    if (!service) return false;
    SERVICE_STATUS_PROCESS status{};
    DWORD needed = 0;
    const BOOL ok = QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
        reinterpret_cast<BYTE*>(&status), sizeof(status), &needed);
    CloseServiceHandle(service);
    return ok && status.dwCurrentState == SERVICE_RUNNING && status.dwProcessId == pid;
#endif
}
} // namespace

struct PipeWriter::State {
    HANDLE pipe = OpenOutboundPipe();
    HANDLE cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread io;
    std::mutex lock;
    std::vector<uint8_t> latest;
    std::atomic<uint64_t> lastFrame{GetTickCount64()};
    std::atomic<uint64_t> lastConsent{GetTickCount64()};
    std::atomic<bool> closed{false};

    ~State() {
        closed = true;
        if (cancel) SetEvent(cancel);
        if (io.joinable()) io.join();
        if (pipe != INVALID_HANDLE_VALUE) CloseHandle(pipe);
        if (done) CloseHandle(done);
        if (ready) CloseHandle(ready);
        if (cancel) CloseHandle(cancel);
    }

    bool Live() const {
        const auto sample = lastFrame.load(), consent = lastConsent.load();
        const auto now = GetTickCount64();
        return !closed && now - sample < camera::kMaxAgeMs && now - consent < 2000;
    }

    // A blocked consumer cannot stall a decoder callback or hold up teardown.
    bool Transfer(bool connect, std::vector<uint8_t>& frame) {
        OVERLAPPED ov{};
        ResetEvent(done);
        ov.hEvent = done;
        DWORD count = 0;
        const auto start = GetTickCount64();
        const auto size = static_cast<DWORD>(frame.size());
        const BOOL immediate = connect ? ConnectNamedPipe(pipe, &ov)
            : WriteFile(pipe, frame.data(), size, &count, &ov);
        if (immediate) return connect || count == size;
        const auto error = GetLastError();
        if (connect && error == ERROR_PIPE_CONNECTED) return true;
        if (error != ERROR_IO_PENDING) return false;
        HANDLE events[] = {cancel, done};
        while (Live() && (connect || GetTickCount64() - start < 250)) {
            const DWORD status = WaitForMultipleObjects(2, events, FALSE, 25);
            if (status == WAIT_OBJECT_0 + 1)
                return GetOverlappedResult(pipe, &ov, &count, FALSE) && (connect || count == size);
            if (status != WAIT_TIMEOUT) break;
        }
        CancelIoEx(pipe, &ov);
        // The stack OVERLAPPED and data must outlive cancellation completion.
        GetOverlappedResult(pipe, &ov, &count, TRUE);
        return false;
    }

    void Run() {
        HANDLE events[] = {cancel, ready};
        std::vector<uint8_t> frame;
        while (Live()) {
            if (!Transfer(true, frame) || !AllowedReader(pipe)) {
                DisconnectNamedPipe(pipe);
                if (WaitForSingleObject(cancel, 25) != WAIT_TIMEOUT) break;
                continue;
            }
            auto checked = GetTickCount64();
            while (Live()) {
                const DWORD status = WaitForMultipleObjects(2, events, FALSE, 25);
                if (status == WAIT_TIMEOUT) continue;
                if (status != WAIT_OBJECT_0 + 1 || !Live()) break;
                {
                    std::lock_guard<std::mutex> guard(lock);
                    latest.swap(frame);
                    latest.clear();
                }
                if (GetTickCount64() - checked >= 500) {
                    if (!AllowedReader(pipe)) break;
                    checked = GetTickCount64();
                }
                if (!Live()) break;
                if (!frame.empty() && !Transfer(false, frame)) break;
            }
            DisconnectNamedPipe(pipe);
        }
        closed = true;
    }
};

PipeWriter::PipeWriter() = default;
PipeWriter::~PipeWriter() = default;

bool PipeWriter::Start() {
    if (state_) return false;
    auto s = std::make_unique<State>();
    if (s->pipe == INVALID_HANDLE_VALUE || !s->cancel || !s->ready || !s->done) return false;
    s->io = std::thread(&State::Run, s.get());
    state_ = std::move(s);
    return true;
}

bool PipeWriter::Renew() {
    if (!state_ || !state_->Live()) return false;
    state_->lastConsent = GetTickCount64();
    return true;
}

void PipeWriter::Submit(const void* packet, size_t length, uint64_t timestamp) {
    if (!state_ || !state_->Live() || !packet || length != sizeof(VideoBlock) ||
        !camera::Fresh(timestamp, GetTickCount64())) return;
    auto& s = *state_;
    std::unique_lock<std::mutex> guard(s.lock, std::try_to_lock);
    if (!guard) return;
    s.lastFrame = timestamp;
    const auto* begin = static_cast<const uint8_t*>(packet);
    s.latest.assign(begin, begin + length);
    SetEvent(s.ready);
}

void PipeWriter::Stop() { state_.reset(); }
} // namespace easylink

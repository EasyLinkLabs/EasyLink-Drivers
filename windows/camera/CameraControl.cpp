// asInvoker console child. The owning parent closes stdin when sharing ends.
// No global installation, default selection or privacy changes.
#include "CameraSession.h"
#include <tlhelp32.h>
#include <cstdio>
#include <cstring>
#include <string_view>

// Obtain the direct launcher from the OS, never from untrusted input.
static DWORD ParentProcess() noexcept {
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W item{};
    item.dwSize = sizeof(item);
    DWORD parent = 0;
    if (Process32FirstW(snapshot, &item)) {
        do {
            if (item.th32ProcessID == GetCurrentProcessId()) {
                parent = item.th32ParentProcessID;
                break;
            }
        } while (Process32NextW(snapshot, &item));
    }
    CloseHandle(snapshot);
    return parent;
}

static int Error(const char* category, HRESULT hr) {
    std::printf("ERROR %s 0x%08lX\n", category, static_cast<unsigned long>(hr));
    std::fflush(stdout);
    return 1;
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2 || std::wstring_view(argv[1]) != L"serve")
        return Error("COMMAND", E_INVALIDARG);
    easylink::camera::CameraSession session;
    const HRESULT startup = session.Start(ParentProcess());
    if (FAILED(startup)) {
        const auto category = session.Category(startup);
        session.Close();
        return Error(category, startup);
    }

    // No buffering beyond a single line. Treat EOF (including a dead parent)
    // as stop, and fail closed on malformed or excessively long input.
    const bool ready = std::puts("READY") >= 0 && std::fflush(stdout) == 0;
    char input[16]{};
    const bool valid = ready && (!std::fgets(input, sizeof(input), stdin) ||
        std::strcmp(input, "stop\n") == 0 || std::strcmp(input, "stop") == 0);
    const HRESULT cleanup = session.Close();
    if (FAILED(cleanup)) return Error("CLEANUP", cleanup);
    if (!ready) return Error("STREAM", HRESULT_FROM_WIN32(ERROR_BROKEN_PIPE));
    if (!valid) return Error("COMMAND", E_INVALIDARG);
    return 0;
}

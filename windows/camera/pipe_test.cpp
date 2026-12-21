#include "PipeReader.h"
#include <sddl.h>
#include <memory>

using namespace easylink::camera;

// Real byte-mode loopback with an isolated test name. No COM registration,
// camera, Frame Server, administrator privileges or Media Foundation runtime.
int main() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return 1;
    alignas(TOKEN_OWNER) BYTE buffer[sizeof(TOKEN_OWNER) + SECURITY_MAX_SID_SIZE]{};
    DWORD needed = 0;
    if (!GetTokenInformation(token, TokenOwner, buffer, sizeof(buffer), &needed)) return 2;
    CloseHandle(token);
    LPWSTR owner = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_OWNER*>(buffer)->Owner, &owner)) return 3;

    auto reader = std::make_unique<PipeReader>();
    if (FAILED(reader->Reset(owner))) return 4;
    const auto packetSize = static_cast<DWORD>(sizeof(Packet));
    HANDLE producer = CreateNamedPipeW(kTestPipe, PIPE_ACCESS_OUTBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_REJECT_REMOTE_CLIENTS,
        1, packetSize, 0, 100, nullptr);
    if (producer == INVALID_HANDLE_VALUE) return 5;
    if (reader->Latest()[0] != 16) return 6;
    // The client opened the pipe before ConnectNamedPipe.
    if (!ConnectNamedPipe(producer, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) return 7;

    auto packet = std::make_unique<Packet>();
    packet->pixels.fill(93);
    packet->header.captureTickMs = GetTickCount64();
    DWORD wrote = 0;
    auto bytes = reinterpret_cast<BYTE*>(packet.get());
    if (!WriteFile(producer, bytes, 17, &wrote, nullptr) || wrote != 17) return 8;
    if (reader->Latest()[0] != 16) return 9;
    if (!WriteFile(producer, bytes + 17, packetSize - 17, &wrote, nullptr) || wrote != packetSize - 17)
        return 10;
    for (int i = 0; i < 100 && reader->Latest()[0] != 93; ++i) Sleep(2);
    if (reader->Latest() != packet->pixels) return 11;
    DisconnectNamedPipe(producer);
    CloseHandle(producer);
    for (int i = 0; i < 100 && reader->Latest()[0] != 16; ++i) Sleep(2);
    if (reader->Latest()[0] != 16) return 12;
    // Reject a pipe owned by a different principal. The null SID never
    // matches a legitimate process owner, even on an elevated test host.
    producer = CreateNamedPipeW(kTestPipe, PIPE_ACCESS_OUTBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_REJECT_REMOTE_CLIENTS,
        1, packetSize, 0, 100, nullptr);
    if (producer == INVALID_HANDLE_VALUE || FAILED(reader->Reset(L"S-1-0-0"))) return 13;
    if (reader->Latest()[0] != 16) return 14;
    if (WriteFile(producer, bytes, 1, &wrote, nullptr)) return 15;
    CloseHandle(producer);
    // A same-user process cannot substitute its own pipe for the launcher.
    producer = CreateNamedPipeW(kTestPipe, PIPE_ACCESS_OUTBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_REJECT_REMOTE_CLIENTS,
        1, packetSize, 0, 100, nullptr);
    if (producer == INVALID_HANDLE_VALUE || FAILED(reader->Reset(owner, GetCurrentProcessId() + 1)))
        return 16;
    LocalFree(owner);
    if (reader->Latest()[0] != 16) return 17;
    if (WriteFile(producer, bytes, 1, &wrote, nullptr)) return 18;
    CloseHandle(producer);
    return 0;
}

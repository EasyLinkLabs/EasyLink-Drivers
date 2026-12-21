#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "PipeReader.h"
#include "MediaBlocks.h"
#include "PipeWriter.h"
#include <iostream>
#include <memory>

int main() {
    using namespace easylink;
    PipeWriter writer;
    if (!writer.Start()) return 1;
    auto frame = std::make_unique<VideoBlock>();
    frame->pixels.fill(91);
    const auto now = GetTickCount64();
    frame->header.captureTickMs = now;
    writer.Submit(frame.get(), sizeof(*frame), now);
    const auto client = CreateFileW(camera::kTestPipe, GENERIC_READ, 0, nullptr,
        OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr);
#ifndef EL_BRIDGE_TEST_GRANT
    if (client != INVALID_HANDLE_VALUE) {
        CloseHandle(client);
        return 2;
    }
    if (GetLastError() != ERROR_ACCESS_DENIED) return 3;
    std::cout << "Same-user client denied by production ACL\n";
#else
    if (client == INVALID_HANDLE_VALUE) return 4;
    BYTE first = 0;
    DWORD count = 0;
    const auto success = ReadFile(client, &first, 1, &count, nullptr);
    const auto error = GetLastError();
    CloseHandle(client);
    if (success || count || (error != ERROR_BROKEN_PIPE && error != ERROR_NO_DATA &&
                              error != ERROR_PIPE_NOT_CONNECTED)) return 5;
    if (!writer.Renew()) return 6; // rejection, not a timeout
    std::cout << "Non-Frame Server process disconnected before first byte\n";
#endif
    return 0;
}

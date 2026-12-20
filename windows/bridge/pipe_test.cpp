#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "PipeReader.h"
#include "MediaBlocks.h"
#include "PipeWriter.h"
#include "RemoteOutput.h"
#include <sddl.h>
#include <iostream>
#include <memory>
#include <vector>

int main() {
    using namespace easylink;
    RemoteOutput output;
    if (output.Command(nullptr, "fake", "any", "video", "start", true) ||
        output.Command(nullptr, "fake", "any", "audio", "start", false)) return 1;

    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return 2;
    DWORD count = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &count);
    std::vector<BYTE> identity(count);
    if (!GetTokenInformation(token, TokenUser, identity.data(), count, &count)) return 3;
    CloseHandle(token);
    LPWSTR sid = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(identity.data())->User.Sid, &sid)) return 4;
    auto reader = std::make_unique<camera::PipeReader>();
    const HRESULT init = reader->Reset(sid);
    LocalFree(sid);
    if (FAILED(init)) return 5;
    PipeWriter writer, duplicate;
    if (!writer.Start() || duplicate.Start()) return 6;
    auto sample = std::make_unique<VideoBlock>();
    sample->pixels.fill(177);
    bool delivered = false;
    for (int i = 0; i < 80 && !delivered; ++i) {
        sample->header.captureTickMs = GetTickCount64();
        writer.Submit(sample.get(), sizeof(*sample), sample->header.captureTickMs);
        const auto& image = reader->Latest();
        delivered = image.front() == 177 && image.back() == 177;
        Sleep(20);
    }
    if (!delivered) return 7;
    Sleep(1150); // A lost source must not expose the last user's frame.
    if (writer.Renew() || reader->Latest().front() != 16) return 8;
    writer.Stop();
    if (!writer.Start()) return 9;
    writer.Stop(); // cancellation while awaiting ConnectNamedPipe
    if (!writer.Start()) return 10;
    const auto start = GetTickCount64();
    while (GetTickCount64() - start < 2200) {
        sample->header.captureTickMs = GetTickCount64();
        writer.Submit(sample.get(), sizeof(*sample), sample->header.captureTickMs);
        Sleep(50);
    }
    // Fresh incoming video must not replace explicit foreground renewals.
    if (writer.Renew()) return 11;
    writer.Stop();
    std::cout << "No local fallback, exclusive writer, owner check, consumer, stale frame and stop OK\n";
}

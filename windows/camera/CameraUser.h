#pragma once
#include <windows.h>
#include <sddl.h>
#include <strsafe.h>

namespace easylink::camera {
// Use TokenUser, not the default object owner (which can be Administrators).
using OwnerSid = wchar_t[256];
inline HRESULT CurrentUserSid(OwnerSid& sid) noexcept {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return HRESULT_FROM_WIN32(GetLastError());
    alignas(TOKEN_USER) BYTE storage[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
    DWORD length = 0;
    const BOOL ok = GetTokenInformation(token, TokenUser, storage, sizeof(storage), &length);
    const auto error = GetLastError();
    CloseHandle(token);
    if (!ok) return HRESULT_FROM_WIN32(error);
    auto user = reinterpret_cast<const TOKEN_USER*>(storage);
    LPWSTR text = nullptr;
    if (!ConvertSidToStringSidW(user->User.Sid, &text))
        return HRESULT_FROM_WIN32(GetLastError());
    const auto hr = StringCchCopyW(sid, ARRAYSIZE(sid), text);
    LocalFree(text);
    return hr;
}
} // namespace easylink::camera

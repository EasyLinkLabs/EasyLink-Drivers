// Current-user MF device lifecycle only. Never registers a COM server, requests
// elevation, changes privacy settings, or selects the default camera.
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfvirtualcamera.h>
#include <sddl.h>
#include <wrl/client.h>
#include <cstdio>
#include <cwchar>
#include <string_view>
#include "CameraId.h"

using Microsoft::WRL::ComPtr;

static HRESULT BindOwner(IMFVirtualCamera* camera) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return HRESULT_FROM_WIN32(GetLastError());
    alignas(TOKEN_USER) BYTE storage[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
    DWORD length = 0;
    const BOOL ok = GetTokenInformation(token, TokenUser, storage, sizeof(storage), &length);
    const auto error = GetLastError();
    CloseHandle(token);
    if (!ok) return HRESULT_FROM_WIN32(error);
    const auto user = reinterpret_cast<const TOKEN_USER*>(storage);
    LPWSTR sid = nullptr;
    if (!ConvertSidToStringSidW(user->User.Sid, &sid))
        return HRESULT_FROM_WIN32(GetLastError());
    const auto hr = camera->SetString(kCameraOwner, sid);
    LocalFree(sid);
    return hr;
}

static HRESULT ChangeCamera(std::wstring_view action) {
    ComPtr<IMFVirtualCamera> camera;
    HRESULT hr = MFCreateVirtualCamera(
        MFVirtualCameraType_SoftwareCameraSource, MFVirtualCameraLifetime_System,
        MFVirtualCameraAccess_CurrentUser, kCameraName, kSourceId, nullptr, 0, &camera);
    if (FAILED(hr)) return hr;
    if (action == L"enable") {
        hr = BindOwner(camera.Get());
        if (SUCCEEDED(hr)) hr = camera->Start(nullptr);
    } else if (action == L"disable") {
        hr = camera->Stop();
    } else {
        hr = camera->Remove();
    }
    const HRESULT shutdown = camera->Shutdown();
    return FAILED(hr) ? hr : shutdown;
}

int wmain(int argc, wchar_t** argv) {
    const std::wstring_view action = argc == 2 ? argv[1] : L"";
    if (action != L"enable" && action != L"disable" && action != L"remove") {
        std::fwprintf(stderr, L"Usage: EasyLinkCameraControl.exe enable|disable|remove\n");
        return 2;
    }

    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr)) {
        hr = MFStartup(MF_VERSION);
        if (SUCCEEDED(hr)) {
            hr = ChangeCamera(action);
            MFShutdown();
        }
        CoUninitialize();
    }
    if (FAILED(hr)) {
        std::fwprintf(stderr, L"EasyLink Camera %ls failed, HRESULT 0x%08lX\n", argv[1],
                      static_cast<unsigned long>(hr));
        return 1;
    }
    std::wprintf(L"EasyLink Camera %ls succeeded for this user.\n", argv[1]);
    return 0;
}

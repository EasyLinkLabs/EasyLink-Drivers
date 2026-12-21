#include "CameraSession.h"
#include "CameraId.h"
#include "CameraUser.h"

namespace easylink::camera {
namespace {
HRESULT CheckSource() noexcept {
    wchar_t key[160]{};
    HRESULT hr = StringCchPrintfW(key, ARRAYSIZE(key),
        L"SOFTWARE\\Classes\\CLSID\\%ls\\InprocServer32", kSourceId);
    if (FAILED(hr)) return hr;
    wchar_t path[1024]{};
    DWORD size = sizeof(path);
    const auto result = RegGetValueW(HKEY_LOCAL_MACHINE, key, nullptr,
        RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, path, &size);
    if (result != ERROR_SUCCESS) return HRESULT_FROM_WIN32(result);
    // Never load arbitrary paths from the registry in the controller.
    const DWORD attr = GetFileAttributesW(path);
    if (attr == INVALID_FILE_ATTRIBUTES) return HRESULT_FROM_WIN32(GetLastError());
    return attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)
        ? HRESULT_FROM_WIN32(ERROR_INVALID_DATA) : S_OK;
}
} // namespace

const char* CameraSession::Category(HRESULT hr) const noexcept {
    if (hr == E_ACCESSDENIED || hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DISABLED_BY_POLICY))
        return "ACCESS_DENIED";
    if (hr == HRESULT_FROM_WIN32(ERROR_BUSY) || hr == HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION))
        return "BUSY";
    if (hr == REGDB_E_CLASSNOTREG || hr == CLASS_E_CLASSNOTAVAILABLE)
        return "NOT_INSTALLED";
    if (hr == E_NOTIMPL || hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED))
        return "UNSUPPORTED";
    return stage_;
}

HRESULT CameraSession::Start(DWORD writer) noexcept {
    if (!writer) return E_INVALIDARG;
    if (guard_) return HRESULT_FROM_WIN32(ERROR_BUSY);
    SetLastError(ERROR_SUCCESS);
    guard_ = CreateMutexW(nullptr, FALSE, L"Local\\EasyLinkCamera.Active.v1");
    const auto error = GetLastError();
    if (!guard_) return HRESULT_FROM_WIN32(error);
    if (error == ERROR_ALREADY_EXISTS) return HRESULT_FROM_WIN32(ERROR_BUSY);

    // A Windows 10 or N installation may lack the virtual-camera entry points.
    // Resolve at runtime so the helper still returns machine-readable errors.
    stage_ = "UNSUPPORTED";
    platform_ = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!platform_) return HRESULT_FROM_WIN32(GetLastError());
    sensors_ = LoadLibraryExW(L"mfsensorgroup.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!sensors_) return HRESULT_FROM_WIN32(GetLastError());
    const auto startup = reinterpret_cast<decltype(&MFStartup)>(GetProcAddress(platform_, "MFStartup"));
    const auto shutdown = reinterpret_cast<decltype(&MFShutdown)>(GetProcAddress(platform_, "MFShutdown"));
    const auto supported = reinterpret_cast<decltype(&MFIsVirtualCameraTypeSupported)>(
        GetProcAddress(sensors_, "MFIsVirtualCameraTypeSupported"));
    const auto create = reinterpret_cast<decltype(&MFCreateVirtualCamera)>(
        GetProcAddress(sensors_, "MFCreateVirtualCamera"));
    if (!startup || !shutdown || !supported || !create) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);

    stage_ = "INITIALIZE";
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) return hr;
    com_ = true;
    hr = startup(MF_VERSION, MFSTARTUP_FULL);
    if (FAILED(hr)) return hr;
    shutdown_ = shutdown;
    constexpr auto type = MFVirtualCameraType_SoftwareCameraSource;
    BOOL available = FALSE;
    hr = supported(type, &available);
    if (FAILED(hr)) return hr;
    if (!available) return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);

    stage_ = "NOT_INSTALLED";
    hr = CheckSource();
    if (FAILED(hr)) return hr;

    stage_ = "INITIALIZE";
    OwnerSid sid{};
    hr = CurrentUserSid(sid);
    if (FAILED(hr)) return hr;
    stage_ = "START";
    hr = create(type, MFVirtualCameraLifetime_Session, MFVirtualCameraAccess_CurrentUser,
                kCameraName, kSourceId, nullptr, 0, &camera_);
    if (FAILED(hr)) return hr;
    // Like VCAM_DEVICE_INFO in Microsoft's VirtualCameraRegistrar.cpp:
    // SetString propagates to IMFActivate. AddDeviceSourceInfo is for physical
    // cameras and AddProperty is a separate privileged PnP property API.
    hr = camera_->SetString(kCameraOwner, sid);
    if (FAILED(hr)) return hr;
    hr = camera_->SetUINT32(kCameraWriterPid, writer);
    if (FAILED(hr)) return hr;
    hr = camera_->Start(nullptr);
    started_ = SUCCEEDED(hr);
    return hr;
}

HRESULT CameraSession::Close() noexcept {
    HRESULT status = S_OK;
    auto record = [&](HRESULT hr) {
        if (SUCCEEDED(status) && FAILED(hr)) status = hr;
    };
    if (camera_) {
        if (started_) {
            record(camera_->Stop());
            record(camera_->Remove());
        }
        record(camera_->Shutdown());
        camera_.Reset();
    }
    if (shutdown_) record(shutdown_());
    if (com_) CoUninitialize();
    if (sensors_) FreeLibrary(sensors_);
    if (platform_) FreeLibrary(platform_);
    if (guard_) CloseHandle(guard_);
    started_ = com_ = false;
    shutdown_ = nullptr;
    platform_ = sensors_ = nullptr;
    guard_ = nullptr;
    return status;
}
} // namespace easylink::camera

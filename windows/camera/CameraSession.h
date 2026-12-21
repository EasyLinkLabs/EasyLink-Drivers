#pragma once
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfvirtualcamera.h>
#include <wrl/client.h>

namespace easylink::camera {
// One owning thread. Only the fixed EasyLink source is ever started.
class CameraSession {
    HANDLE guard_ = nullptr;
    HMODULE platform_ = nullptr;
    HMODULE sensors_ = nullptr;
    decltype(&MFShutdown) shutdown_ = nullptr;
    Microsoft::WRL::ComPtr<IMFVirtualCamera> camera_;
    bool com_ = false;
    bool started_ = false;
    const char* stage_ = "INITIALIZE";
public:
    CameraSession() = default;
    CameraSession(const CameraSession&) = delete;
    CameraSession& operator=(const CameraSession&) = delete;
    ~CameraSession() { Close(); }
    HRESULT Start(DWORD writer) noexcept;
    HRESULT Close() noexcept;
    IMFVirtualCamera* Camera() const noexcept { return camera_.Get(); }
    const char* Category(HRESULT hr) const noexcept;
};
} // namespace easylink::camera

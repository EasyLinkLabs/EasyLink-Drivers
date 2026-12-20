// Open our DLL directly: do not write COM registration, open any device, call
// MFCreateVirtualCamera, or require a camera/driver on this build host.
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <wrl/client.h>
#include <cstdio>
#include <initializer_list>
#include "CameraId.h"
#include "CameraPipe.h"

using Microsoft::WRL::ComPtr;

#define CHECK(call) do { const HRESULT hr = (call); if (FAILED(hr)) { \
    std::fprintf(stderr, "%s failed: 0x%08lX\n", #call, (unsigned long)hr); return 1; } } while (0)

static int CheckType(IMFMediaSource* source) {
    ComPtr<IMFPresentationDescriptor> presentation;
    CHECK(source->CreatePresentationDescriptor(&presentation));
    DWORD count = 0;
    CHECK(presentation->GetStreamDescriptorCount(&count));
    if (count != 1) return 2;
    BOOL selected = FALSE;
    ComPtr<IMFStreamDescriptor> stream;
    CHECK(presentation->GetStreamDescriptorByIndex(0, &selected, &stream));
    ComPtr<IMFMediaTypeHandler> handler;
    CHECK(stream->GetMediaTypeHandler(&handler));
    CHECK(handler->GetMediaTypeCount(&count));
    if (count != 1) return 3;
    ComPtr<IMFMediaType> type;
    CHECK(handler->GetCurrentMediaType(&type));
    GUID subtype{};
    CHECK(type->GetGUID(MF_MT_SUBTYPE, &subtype));
    UINT32 w = 0, h = 0;
    CHECK(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h));
    return subtype == MFVideoFormat_NV12 && w == easylink::camera::kWidth &&
           h == easylink::camera::kHeight ? 0 : 4;
}

static int Activate(HMODULE module) {
    using Factory = HRESULT (STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
    auto make = reinterpret_cast<Factory>(GetProcAddress(module, "DllGetClassObject"));
    if (!make || !GetProcAddress(module, "DllCanUnloadNow")) return 5;
    CLSID clsid{};
    CHECK(CLSIDFromString(kSourceId, &clsid));
    ComPtr<IClassFactory> factory;
    CHECK(make(clsid, IID_PPV_ARGS(&factory)));
    ComPtr<IMFActivate> activation;
    CHECK(factory->CreateInstance(nullptr, IID_PPV_ARGS(&activation)));
    ComPtr<IMFMediaSource> source;
    CHECK(activation->ActivateObject(IID_PPV_ARGS(&source)));
    const auto status = CheckType(source.Get());
    CHECK(activation->ShutdownObject());
    return status;
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 6;
    // Some Windows Server runners omit the optional media features. Never
    // install them here. Report an explicit skip on hosts without the runtime.
    for (const auto library : {L"mfplat.dll", L"mf.dll", L"mfsensorgroup.dll"}) {
        if (!LoadLibraryExW(library, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) return 77;
    }
    HMODULE mf = GetModuleHandleW(L"mfplat.dll");
    const auto start = reinterpret_cast<decltype(&MFStartup)>(GetProcAddress(mf, "MFStartup"));
    const auto stop = reinterpret_cast<decltype(&MFShutdown)>(GetProcAddress(mf, "MFShutdown"));
    if (!start || !stop) return 7;
    CHECK(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    CHECK(start(MF_VERSION, MFSTARTUP_FULL));
    HMODULE module = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32 |
                                  LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
    if (!module) { std::fprintf(stderr, "Could not load DLL: %lu\n", GetLastError()); return 8; }
    const auto status = Activate(module);
    CHECK(stop());
    FreeLibrary(module);
    CoUninitialize();
    return status;
}

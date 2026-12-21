// The default path loads our actual DLL without registration. --system is
// reserved for the disposable runner and opens only its own MF symbolic link.
#include "CameraSession.h"
#include "CameraId.h"
#include "CameraUser.h"
#include "FrameCache.h"
#include "../bridge/PipeWriter.h"
#if defined(EL_CAMERA_TEST_PIPE) || defined(EL_BRIDGE_TEST_GRANT) || defined(EL_BRIDGE_TEST_SELF)
#error CameraActivationTest must retain the production writer checks
#endif
#include <mferror.h>
#include <mfreadwrite.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devpkey.h>
#include <cstdio>
#include <memory>
#include <string>

using Microsoft::WRL::ComPtr;
using namespace easylink::camera;

#define CHECK(call) do { const HRESULT checkHr = (call); if (FAILED(checkHr)) { \
    std::fprintf(stderr, "%s failed: 0x%08lX\n", #call, (unsigned long)checkHr); return 1; } } while (0)
#define REQUIRE(value) do { if (!(value)) { \
    std::fprintf(stderr, "Failed: %s at line %d\n", #value, __LINE__); return 1; } } while (0)

// Only for the unregistered, in-process DLL check. The camera service
// is not involved in this path, so the current process must be able to read.
class DirectProducer {
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
public:
    ~DirectProducer() { Close(); }
    void Close() {
        if (pipe_ != INVALID_HANDLE_VALUE) {
            DisconnectNamedPipe(pipe_);
            CloseHandle(pipe_);
            pipe_ = INVALID_HANDLE_VALUE;
        }
    }
    bool Open(PCWSTR sid) {
        const std::wstring name = std::wstring(kPipeName) + sid;
        const std::wstring acl = std::wstring(L"O:") + sid + L"D:P(A;;GA;;;" + sid +
            L")(A;;GR;;;S-1-5-19)";
        PSECURITY_DESCRIPTOR sd = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
                acl.c_str(), SDDL_REVISION_1, &sd, nullptr)) return false;
        SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), sd, FALSE};
        pipe_ = CreateNamedPipeW(name.c_str(),
            PIPE_ACCESS_OUTBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_REJECT_REMOTE_CLIENTS,
            1, 2 * sizeof(Packet), 0, 100, &sa);
        LocalFree(sd);
        return pipe_ != INVALID_HANDLE_VALUE;
    }
    bool Send(Packet& packet) {
        // The first ReadSample normally connects before ConnectNamedPipe.
        if (!ConnectNamedPipe(pipe_, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED)
            return false;
        packet.header.captureTickMs = GetTickCount64();
        DWORD sent = 0;
        return WriteFile(pipe_, &packet, sizeof(packet), &sent, nullptr) &&
               sent == sizeof(packet);
    }
};

static HRESULT Receive(IMFSourceReader* reader, Image& output) {
    ComPtr<IMFSample> sample;
    DWORD stream = 0, flags = 0;
    LONGLONG timestamp = 0;
    HRESULT hr = reader->ReadSample(0, 0, &stream, &flags, &timestamp, &sample);
    if (FAILED(hr)) return hr;
    if (stream != 0 || (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM)))
        return E_UNEXPECTED;
    if (!sample) return S_FALSE;
    ComPtr<IMFMediaBuffer> buffer;
    hr = sample->ConvertToContiguousBuffer(&buffer);
    if (FAILED(hr)) return hr;
    ComPtr<IMF2DBuffer> twoD;
    if (SUCCEEDED(buffer.As(&twoD))) {
        DWORD length = 0;
        hr = twoD->GetContiguousLength(&length);
        if (FAILED(hr)) return hr;
        if (length != kFrameBytes) return MF_E_INVALIDMEDIATYPE;
        return twoD->ContiguousCopyTo(output.data(), length);
    }
    BYTE* data = nullptr;
    DWORD length = 0;
    hr = buffer->Lock(&data, nullptr, &length);
    if (FAILED(hr)) return hr;
    if (length == kFrameBytes) std::memcpy(output.data(), data, length);
    buffer->Unlock();
    return length == kFrameBytes ? S_OK : MF_E_INVALIDMEDIATYPE;
}

static int Expect(IMFSourceReader* reader, const Image& expected) {
    auto output = std::make_unique<Image>();
    const auto until = GetTickCount64() + 4000;
    do {
        const auto hr = Receive(reader, *output);
        CHECK(hr);
        if (hr == S_OK && *output == expected) return 0;
        Sleep(5);
    } while (GetTickCount64() < until);
    std::fputs("Expected NV12 frame did not arrive.\n", stderr);
    return 1;
}

// Real outbound ACL, FrameServer PID check, and periodic revalidation. Keep
// pumping the reader while the service connects. Only the NV12 pixels and
// explicit consent renewals are synthetic. A cached first frame cannot pass.
static int ExerciseWriter(IMFSourceReader* reader, Packet& packet) {
    easylink::PipeWriter writer;
    REQUIRE(writer.Start());
    auto output = std::make_unique<Image>();
    const auto deadline = GetTickCount64() + 6000;
    ULONGLONG next = 0, change = 0;
    bool changed = false;
    while (GetTickCount64() < deadline) {
        const auto now = GetTickCount64();
        if (now >= next) {
            if (change && now >= change && !changed) {
                for (auto& pixel : packet.pixels) pixel = static_cast<BYTE>(240 - pixel);
                changed = true;
            }
            REQUIRE(writer.Renew());
            packet.header.captureTickMs = now;
            writer.Submit(&packet, sizeof(packet), now);
            next = now + (1000 + kFps - 1) / kFps;
        }
        const auto hr = Receive(reader, *output);
        CHECK(hr);
        if (hr == S_OK && *output == packet.pixels) {
            if (changed) {
                writer.Stop();
                std::puts("Production PipeWriter: two distinct NV12 frames through Frame Server passed.");
                return 0;
            }
            if (!change) change = GetTickCount64() + 650; // PID rechecked after 500 ms
        }
        Sleep(5);
    }
    std::fputs("Frame Server did not deliver both production pipe frames.\n", stderr);
    return 1;
}

static int Stream(IMFMediaSource* source, PCWSTR sid, bool direct) {
    DirectProducer producer;
    if (direct) REQUIRE(producer.Open(sid));
    ComPtr<IMFAttributes> attrs;
    CHECK(MFCreateAttributes(&attrs, 1));
    CHECK(attrs->SetUINT32(MF_SOURCE_READER_DISCONNECT_MEDIASOURCE_ON_SHUTDOWN, TRUE));
    ComPtr<IMFSourceReader> reader;
    CHECK(MFCreateSourceReaderFromMediaSource(source, attrs.Get(), &reader));
    if (direct) {
        // Supply the allocator that Frame Server would normally provide.
        ComPtr<IMFSampleAllocatorControl> control;
        CHECK(source->QueryInterface(IID_PPV_ARGS(&control)));
        ComPtr<IMFVideoSampleAllocator> allocator;
        CHECK(MFCreateVideoSampleAllocatorEx(IID_PPV_ARGS(&allocator)));
        CHECK(control->SetDefaultAllocator(0, allocator.Get()));
        ComPtr<IMFPresentationDescriptor> descriptor;
        CHECK(source->CreatePresentationDescriptor(&descriptor));
        DWORD count = 0;
        CHECK(descriptor->GetStreamDescriptorCount(&count));
        REQUIRE(count == 1);
        BOOL selected = FALSE;
        ComPtr<IMFStreamDescriptor> stream;
        CHECK(descriptor->GetStreamDescriptorByIndex(0, &selected, &stream));
        ComPtr<IMFMediaTypeHandler> handler;
        CHECK(stream->GetMediaTypeHandler(&handler));
        CHECK(handler->GetMediaTypeCount(&count));
        REQUIRE(count == 1);
    }
    ComPtr<IMFMediaType> format;
    for (DWORD i = 0; i < 64; ++i) {
        ComPtr<IMFMediaType> candidate;
        const auto hr = reader->GetNativeMediaType(0, i, &candidate);
        if (hr == MF_E_NO_MORE_TYPES) break;
        CHECK(hr);
        GUID subtype{};
        UINT32 w = 0, h = 0, n = 0, d = 0;
        CHECK(candidate->GetGUID(MF_MT_SUBTYPE, &subtype));
        CHECK(MFGetAttributeSize(candidate.Get(), MF_MT_FRAME_SIZE, &w, &h));
        CHECK(MFGetAttributeRatio(candidate.Get(), MF_MT_FRAME_RATE, &n, &d));
        if (subtype == MFVideoFormat_NV12 && w == kWidth && h == kHeight && d && n == d * kFps) {
            format = candidate;
            break;
        }
    }
    REQUIRE(format.Get() != nullptr);
    CHECK(reader->SetStreamSelection(0, TRUE));
    CHECK(reader->SetCurrentMediaType(0, nullptr, format.Get()));
    auto black = std::make_unique<Image>();
    black->fill(128);
    std::memset(black->data(), 16, kWidth * kHeight);
    REQUIRE(Expect(reader.Get(), *black) == 0);

    auto packet = std::make_unique<Packet>();
    for (size_t i = 0; i < packet->pixels.size(); ++i)
        packet->pixels[i] = static_cast<BYTE>(32 + (i * 31 + i / kWidth) % 180);
    if (direct) {
        REQUIRE(producer.Send(*packet));
        REQUIRE(Expect(reader.Get(), packet->pixels) == 0);
        producer.Close();
    } else {
        REQUIRE(ExerciseWriter(reader.Get(), *packet) == 0);
    }
    REQUIRE(Expect(reader.Get(), *black) == 0);
    CHECK(reader->SetStreamSelection(0, FALSE));
    std::puts("IMFSourceReader: 1280x720 NV12, initial black, full pipe packet, disconnect blackout passed.");
    return 0;
}

static int Activate(HMODULE module, PCWSTR sid) {
    using Factory = HRESULT (STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
    auto make = reinterpret_cast<Factory>(GetProcAddress(module, "DllGetClassObject"));
    REQUIRE(make && GetProcAddress(module, "DllCanUnloadNow"));
    CLSID clsid{};
    CHECK(CLSIDFromString(kSourceId, &clsid));
    ComPtr<IClassFactory> factory;
    CHECK(make(clsid, IID_PPV_ARGS(&factory)));
    ComPtr<IMFActivate> activation;
    CHECK(factory->CreateInstance(nullptr, IID_PPV_ARGS(&activation)));
    CHECK(activation->SetString(kCameraOwner, sid));
    CHECK(activation->SetUINT32(kCameraWriterPid, GetCurrentProcessId()));
    ComPtr<IMFMediaSource> source;
    CHECK(activation->ActivateObject(IID_PPV_ARGS(&source)));
    const auto status = Stream(source.Get(), sid, true);
    CHECK(activation->ShutdownObject());
    return status;
}

static bool WaitForRemoval(PCWSTR link) {
    for (int i = 0; i < 100; ++i) {
        BYTE enabled = 1;
        DEVPROPTYPE type = 0;
        ULONG length = sizeof(enabled);
        const auto result = CM_Get_Device_Interface_PropertyW(
            link, &DEVPKEY_DeviceInterface_Enabled, &type, &enabled, &length, 0);
        if (result == CR_NO_SUCH_DEVICE_INTERFACE ||
            (result == CR_SUCCESS && type == DEVPROP_TYPE_BOOLEAN && enabled == DEVPROP_FALSE))
            return true;
        Sleep(100);
    }
    return false;
}

static int ExerciseDevice(PCWSTR link, PCWSTR sid) {
    // Open exactly this newly created device, never enumerate or open a
    // physical camera by index, friendly name or default selection.
    ComPtr<IMFAttributes> attrs;
    CHECK(MFCreateAttributes(&attrs, 2));
    CHECK(attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID));
    CHECK(attrs->SetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, link));
    ComPtr<IMFMediaSource> source;
    CHECK(MFCreateDeviceSource(attrs.Get(), &source));
    const int status = Stream(source.Get(), sid, false);
    CHECK(source->Shutdown());
    return status;
}

// A separate diagnostic, never a fallback for the controller. Probe the
// capability only. Do not create, register, enumerate or open any device.
static int ProbeSupport() {
    CHECK(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    CHECK(MFStartup(MF_VERSION));
    HMODULE sensors = LoadLibraryExW(L"mfsensorgroup.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto supported = sensors ? reinterpret_cast<decltype(&MFIsVirtualCameraTypeSupported)>(
        GetProcAddress(sensors, "MFIsVirtualCameraTypeSupported")) : nullptr;
    if (supported) {
        BOOL available = FALSE;
        const auto hr = supported(MFVirtualCameraType_SoftwareCameraSource, &available);
        std::printf("MFIsVirtualCameraTypeSupported: 0x%08lX, supported=%s\n",
                    static_cast<unsigned long>(hr), FAILED(hr) ? "unknown" : (available ? "yes" : "no"));
    } else {
        std::puts("MFIsVirtualCameraTypeSupported: unavailable");
    }
    CHECK(MFShutdown());
    if (sensors) FreeLibrary(sensors);
    CoUninitialize();
    return 0;
}

int wmain(int argc, wchar_t** argv) {
    REQUIRE(argc == 2);
    OwnerSid sid{};
    CHECK(CurrentUserSid(sid));
    const std::wstring mode = argv[1];
    if (mode == L"--system" || mode == L"--support") {
        wchar_t env[32]{};
        REQUIRE(GetEnvironmentVariableW(L"RUNNER_ENVIRONMENT", env, ARRAYSIZE(env)) &&
                std::wstring(env) == L"github-hosted");
        if (mode == L"--support") return ProbeSupport();
        CameraSession session;
        CHECK(session.Start(GetCurrentProcessId()));
        wchar_t link[2048]{};
        CHECK(session.Camera()->GetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,
                                          link, ARRAYSIZE(link), nullptr));
        REQUIRE(*link);
        const int status = ExerciseDevice(link, sid);
        CHECK(session.Close());
        REQUIRE(WaitForRemoval(link));
        return status;
    }
    CHECK(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    CHECK(MFStartup(MF_VERSION));
    HMODULE module = LoadLibraryExW(argv[1], nullptr,
        LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
    REQUIRE(module != nullptr);
    const auto status = Activate(module, sid);
    CHECK(MFShutdown());
    // No manual FreeLibrary while MF's asynchronous callbacks can hold refs.
    CoUninitialize();
    return status;
}

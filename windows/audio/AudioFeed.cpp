// Copyright EasyLink contributors. Apache-2.0
// WASAPI render only. Never open the default device or a capture stream.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "AudioFeed.h"
#include "EndpointPolicy.h"
#include <windows.h>
#include <audioclient.h>
#include <devicetopology.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <wrl/client.h>
#include <initguid.h>
#include <devpkey.h>
#include <propkeydef.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <cwchar>
#include <map>

#ifdef __MINGW32__
// Older MinGW headers omit this Vista API, exported by SetupAPI.dll.
extern "C" WINSETUPAPI BOOL WINAPI SetupGetInfDriverStoreLocationW(
    PCWSTR, PSP_ALTPLATFORM_INFO, PCWSTR, PWSTR, DWORD, PDWORD);
#endif

using Microsoft::WRL::ComPtr;
namespace easylink {
namespace {
using namespace audio;
bool Supported() {
#ifdef EASYLINK_LAB_AUDIO
  return true;
#else
  using QueryMachine = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
  auto proc = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2");
  QueryMachine query = nullptr;
  static_assert(sizeof(proc) == sizeof(query));
  std::memcpy(&query, &proc, sizeof(query));
  USHORT process = 0, native = 0;
  if (!query || !query(GetCurrentProcess(), &process, &native) ||
      process != IMAGE_FILE_MACHINE_UNKNOWN || native != IMAGE_FILE_MACHINE_AMD64)
    return false;
  OSVERSIONINFOEXW version{};
  version.dwOSVersionInfoSize = sizeof(version);
  version.dwBuildNumber = 22000;
  version.wProductType = VER_NT_WORKSTATION;
  auto mask = VerSetConditionMask(0, VER_BUILDNUMBER, VER_GREATER_EQUAL);
  mask = VerSetConditionMask(mask, VER_PRODUCT_TYPE, VER_EQUAL);
  return VerifyVersionInfoW(&version, VER_BUILDNUMBER | VER_PRODUCT_TYPE, mask) != FALSE;
#endif
}

struct Apartment {
  HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  ~Apartment() { if (SUCCEEDED(hr)) CoUninitialize(); }
  bool Open(ComPtr<IMMDeviceEnumerator>& enumerator) const {
    return (SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE) &&
           SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
               CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&enumerator)));
  }
};

std::wstring StringProperty(IPropertyStore* store, REFPROPERTYKEY key) {
  PROPVARIANT value{};
  std::wstring text;
  if (SUCCEEDED(store->GetValue(key, &value)) && value.vt == VT_LPWSTR && value.pwszVal)
    text = value.pwszVal;
  PropVariantClear(&value);
  return text;
}

std::wstring DeviceId(IMMDevice* device) {
  LPWSTR raw = nullptr;
  if (FAILED(device->GetId(&raw)) || !raw) return {};
  const std::wstring id(raw);
  CoTaskMemFree(raw);
  return id;
}

std::wstring NodeProperty(DEVINST node, const DEVPROPKEY& key) {
  wchar_t data[512]{};
  DEVPROPTYPE type = 0;
  ULONG size = sizeof(data);
  if (CM_Get_DevNode_PropertyW(node, &key, &type, reinterpret_cast<PBYTE>(data), &size, 0)
          != CR_SUCCESS || type != DEVPROP_TYPE_STRING || size < sizeof(wchar_t) ||
      size % sizeof(wchar_t) || data[size / sizeof(wchar_t) - 1]) return {};
  return {data, size / sizeof(wchar_t) - 1};
}

std::wstring HardwareId(DEVINST node) {
  wchar_t data[2048]{};
  DEVPROPTYPE type = 0;
  ULONG size = sizeof(data);
  if (CM_Get_DevNode_PropertyW(node, &DEVPKEY_Device_HardwareIds, &type,
          reinterpret_cast<PBYTE>(data), &size, 0) != CR_SUCCESS ||
      type != DEVPROP_TYPE_STRING_LIST || size < 2 * sizeof(wchar_t) ||
      size % sizeof(wchar_t)) return {};
  const auto n = size / sizeof(wchar_t);
  if (data[n - 1] || data[n - 2]) return {};
  for (size_t i = 0; i < n && data[i]; i += std::wcslen(data + i) + 1) {
    if (Equal(data + i, kCable) || Equal(data + i, kLab)) return data + i;
  }
  return data;
}

// Follow the endpoint's connector to the adapter's PnP instance. Never
// derive an instance from a friendly name or parse a MMDevice endpoint ID.
std::wstring AdapterNode(IMMDevice* endpoint, IMMDeviceEnumerator* enumerator) {
  ComPtr<IDeviceTopology> topology;
  ComPtr<IConnector> connector;
  if (FAILED(endpoint->Activate(__uuidof(IDeviceTopology), CLSCTX_INPROC_SERVER,
                                  nullptr, &topology)) ||
      FAILED(topology->GetConnector(0, &connector))) return {};
  LPWSTR raw = nullptr;
  if (FAILED(connector->GetDeviceIdConnectedTo(&raw)) || !raw) return {};
  std::wstring path(raw);
  CoTaskMemFree(raw);
  ComPtr<IMMDevice> adapter;
  ComPtr<IPropertyStore> props;
  if (SUCCEEDED(enumerator->GetDevice(path.c_str(), &adapter)) &&
      SUCCEEDED(adapter->OpenPropertyStore(STGM_READ, &props))) {
    auto id = StringProperty(props.Get(), PKEY_Device_InstanceId);
    if (!id.empty()) return id;
  }
  // On some drivers the topology exposes the KS interface path instead.
  if (path.compare(0, 4, L"\\??\\") == 0) path[1] = L'\\';
  wchar_t data[MAX_DEVICE_ID_LEN]{};
  DEVPROPTYPE type = 0;
  ULONG size = sizeof(data);
  if (CM_Get_Device_Interface_PropertyW(path.c_str(), &DEVPKEY_Device_InstanceId, &type,
         reinterpret_cast<PBYTE>(data), &size, 0) != CR_SUCCESS ||
      type != DEVPROP_TYPE_STRING || !size || size % sizeof(wchar_t) ||
      data[size / sizeof(wchar_t) - 1]) return {};
  return data;
}

#ifndef EASYLINK_LAB_AUDIO
bool SignedPackage(DEVINST node) {
  // Accept only system-published OEM names. Ask SetupAPI for the actual INF
  // in the local driver store and verify its signature against its catalog.
  const auto inf = NodeProperty(node, DEVPKEY_Device_DriverInfPath);
  if (inf.size() < 8 || !Equal(inf.substr(0, 3), L"oem") ||
      !Equal(inf.substr(inf.size() - 4), L".inf") ||
      inf.find_first_not_of(L"0123456789", 3) != inf.size() - 4) return false;
  wchar_t path[1024]{};
  if (!SetupGetInfDriverStoreLocationW(inf.c_str(), nullptr, nullptr, path,
                                       ARRAYSIZE(path), nullptr)) return false;
  const auto name = std::wcsrchr(path, L'\\');
  if (!name || !Equal(name + 1, L"vbMmeCable64_win10.inf")) return false;
  SP_INF_SIGNER_INFO_W signer{};
  signer.cbSize = sizeof(signer);
  return SetupVerifyInfFileW(path, nullptr, &signer) && signer.DigitalSigner[0];
}
#endif

using Cache = std::map<std::wstring, Adapter>;
Endpoint Inspect(IMMDevice* device, bool render, IMMDeviceEnumerator* enumerator, Cache* cache) {
  Endpoint result;
  result.id = DeviceId(device);
  result.render = render;
  ComPtr<IPropertyStore> props;
  if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
    result.description = StringProperty(props.Get(), PKEY_Device_DeviceDesc);
    PROPVARIANT factor{};
    result.speaker = SUCCEEDED(props->GetValue(PKEY_AudioEndpoint_FormFactor, &factor)) &&
                     factor.vt == VT_UI4 && factor.ulVal == Speakers;
    PropVariantClear(&factor);
  }
  auto id = AdapterNode(device, enumerator);
  if (id.empty()) return result;
  if (cache) {
    auto it = cache->find(id);
    if (it != cache->end()) {
      result.adapter = it->second;
      return result;
    }
  }
  DEVINST node = 0;
  if (CM_Locate_DevNodeW(&node, id.data(), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) return result;
  auto& a = result.adapter;
  a.node = id;
  a.hardware = HardwareId(node);
  if (cache && (Equal(a.hardware, kCable) || Equal(a.hardware, kLab))) {
    a.service = NodeProperty(node, DEVPKEY_Device_Service);
    a.provider = NodeProperty(node, DEVPKEY_Device_DriverProvider);
    a.product = NodeProperty(node, DEVPKEY_Device_DriverDesc);
    a.version = NodeProperty(node, DEVPKEY_Device_DriverVersion);
#ifndef EASYLINK_LAB_AUDIO
    if (Equal(a.hardware, kCable)) a.signedInf = SignedPackage(node);
#endif
  }
  if (cache) cache->emplace(id, a);
  return result;
}

constexpr ERole kRoles[] = {eConsole, eMultimedia, eCommunications};

bool ReadDefaults(IMMDeviceEnumerator* enumerator, Defaults& defaults) {
  for (const auto role : kRoles) {
    ComPtr<IMMDevice> current;
    const auto hr = enumerator->GetDefaultAudioEndpoint(eRender, role, &current);
    if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) continue;
    if (FAILED(hr)) return false;
    defaults[role] = DeviceId(current.Get());
    if (defaults[role].empty()) return false;
  }
  return true;
}

const char* FindFeed(IMMDeviceEnumerator* enumerator, ComPtr<IMMDevice>& feed, Defaults& defaults) {
  std::vector<Endpoint> endpoints;
  std::vector<ComPtr<IMMDevice>> devices;
  Cache cache;
  for (const auto flow : {eRender, eCapture}) {
    ComPtr<IMMDeviceCollection> list;
    UINT count = 0;
    if (FAILED(enumerator->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &list)) ||
        FAILED(list->GetCount(&count))) return "unavailable";
    for (UINT i = 0; i < count; ++i) {
      ComPtr<IMMDevice> device;
      if (FAILED(list->Item(i, &device))) return "changed";
      endpoints.push_back(Inspect(device.Get(), flow == eRender, enumerator, &cache));
      devices.push_back(device);
    }
  }
  if (!ReadDefaults(enumerator, defaults)) return "unavailable";
  const auto selected = Select(endpoints, defaults);
  if (std::strcmp(selected.status, "ready") == 0) feed = devices[selected.output];
  return selected.status;
}

// MMDevice callbacks do not wait on locks, close clients or invoke user code.
class Watch final : public IMMNotificationClient {
  std::atomic<ULONG> refs_{1};
 public:
  std::atomic<bool> changed{false};
  ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
  ULONG STDMETHODCALLTYPE Release() override {
    const auto left = --refs_;
    if (!left) delete this;
    return left;
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (iid != __uuidof(IUnknown) && iid != __uuidof(IMMNotificationClient)) return E_NOINTERFACE;
    *out = static_cast<IMMNotificationClient*>(this);
    AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole, LPCWSTR) override {
    if (flow == eRender || flow == eAll) changed = true;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { changed = true; return S_OK; }
  HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { changed = true; return S_OK; }
  HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { changed = true; return S_OK; }
  HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY key) override {
    if (IsEqualPropertyKey(key, PKEY_Device_DeviceDesc) ||
        IsEqualPropertyKey(key, PKEY_Device_InstanceId) ||
        IsEqualPropertyKey(key, PKEY_AudioEndpoint_FormFactor) ||
        IsEqualPropertyKey(key, PKEY_AudioEngine_DeviceFormat)) changed = true;
    return S_OK;
  }
};

const char* Failure(HRESULT hr) {
  if (hr == AUDCLNT_E_DEVICE_IN_USE || hr == AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED) return "busy";
  if (hr == AUDCLNT_E_UNSUPPORTED_FORMAT || hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED ||
      hr == AUDCLNT_E_INVALID_DEVICE_PERIOD) return "format";
  if (hr == AUDCLNT_E_DEVICE_INVALIDATED) return "changed";
  return "unavailable";
}

constexpr UINT32 kFrames = static_cast<UINT32>(RenderQueue::kFrames);

struct Output {
  ComPtr<IAudioClient> client;
  ComPtr<IAudioRenderClient> render;
  UINT32 capacity = 0;
  bool started = false;

  HRESULT Open(IMMDevice* endpoint) {
    auto hr = endpoint->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr, &client);
    if (FAILED(hr)) return hr;
    // Some drivers require WAVEFORMATEXTENSIBLE even for two-channel PCM.
    WAVEFORMATEX pcm{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
    WAVEFORMATEXTENSIBLE extended{};
    extended.Format = pcm;
    extended.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    extended.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    extended.Samples.wValidBitsPerSample = 16;
    extended.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    extended.SubFormat = {1, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}};
    WAVEFORMATEX* fmt = &pcm;
    hr = client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, fmt, nullptr);
    if (hr == AUDCLNT_E_UNSUPPORTED_FORMAT) {
      fmt = &extended.Format;
      hr = client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, fmt, nullptr);
    }
    if (hr != S_OK) return FAILED(hr) ? hr : AUDCLNT_E_UNSUPPORTED_FORMAT;
    hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, 0, 300000, 100000, fmt, nullptr);
    if (FAILED(hr)) return hr;
    hr = client->GetBufferSize(&capacity);
    if (FAILED(hr)) return hr;
    if (capacity < kFrames) return AUDCLNT_E_INVALID_DEVICE_PERIOD;
    return client->GetService(IID_PPV_ARGS(&render));
  }

  HRESULT Begin() {
    BYTE* data = nullptr;
    auto hr = render->GetBuffer(kFrames, &data);
    if (FAILED(hr)) return hr;
    hr = render->ReleaseBuffer(kFrames, AUDCLNT_BUFFERFLAGS_SILENT);
    if (FAILED(hr)) return hr;
    hr = client->Start();
    started = SUCCEEDED(hr);
    return hr;
  }

  HRESULT Reset() {
    if (!started) return S_OK;
    auto hr = client->Stop();
    if (FAILED(hr)) return hr;
    started = false;
    return client->Reset();
  }

  ~Output() { Reset(); }
};
} // namespace

std::string AudioFeed::Status() {
  if (!Supported()) return "unsupported";
  Apartment apartment;
  ComPtr<IMMDeviceEnumerator> enumerator;
  if (!apartment.Open(enumerator)) return "unavailable";
  ComPtr<IMMDevice> feed;
  Defaults defaults{};
  return FindFeed(enumerator.Get(), feed, defaults);
}

bool AudioFeed::MonitorSafe() {
  Apartment apartment;
  ComPtr<IMMDeviceEnumerator> enumerator;
  if (!apartment.Open(enumerator)) return false;
  std::wstring previous;
  for (const auto role : kRoles) {
    ComPtr<IMMDevice> endpoint;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, role, &endpoint))) return false;
    const auto id = DeviceId(endpoint.Get());
    if (id.empty()) return false;
    if (id == previous) continue;
    if (!MonitorAllowed(Inspect(endpoint.Get(), true, enumerator.Get(), nullptr))) return false;
    previous = id;
  }
  return true;
}

bool AudioFeed::Start() {
  Stop();
  if (!Supported()) {
    status_ = "unsupported";
    return false;
  }
  status_ = "unavailable";
  std::promise<bool> ready;
  auto result = ready.get_future();
  worker_ = std::thread(&AudioFeed::Run, this, std::move(ready));
  if (result.get()) return true;
  Stop();
  return false;
}

bool AudioFeed::Mute(bool muted) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!active_) return false;
  if (muted == muted_) return true;
  muted_ = muted;
  queue_.Clear();
  if (muted) flush_ = true;
  return true;
}

void AudioFeed::Push(const int16_t* stereo, size_t frames) {
  if (!stereo || frames != kFrames || !active_) return;
  std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
  if (!lock.owns_lock() || !active_ || muted_) return;
  queue_.Push(stereo, GetTickCount64());
}

void AudioFeed::Stop() {
  active_ = false;
  if (worker_.joinable()) worker_.join();
  std::lock_guard<std::mutex> lock(mutex_);
  muted_ = false;
  flush_ = false;
  queue_.Clear();
}

void AudioFeed::Run(std::promise<bool> ready) {
  Apartment apartment;
  ComPtr<IMMDeviceEnumerator> enumerator;
  ComPtr<Watch> watch;
  watch.Attach(new Watch);
  if (!apartment.Open(enumerator) ||
      FAILED(enumerator->RegisterEndpointNotificationCallback(watch.Get()))) {
    ready.set_value(false);
    return;
  }
  struct Unregister {
    IMMDeviceEnumerator* enumerator;
    Watch* watch;
    ~Unregister() { enumerator->UnregisterEndpointNotificationCallback(watch); }
  } unregister{enumerator.Get(), watch.Get()};
  ComPtr<IMMDevice> endpoint;
  Defaults defaults{};
  status_ = FindFeed(enumerator.Get(), endpoint, defaults);
  if (!endpoint || watch->changed) {
    if (watch->changed) status_ = "changed";
    ready.set_value(false);
    return;
  }
  Output output;
  auto hr = output.Open(endpoint.Get());
  if (SUCCEEDED(hr) && !watch->changed) hr = output.Begin();
  if (FAILED(hr) || watch->changed) {
    status_ = watch->changed ? "changed" : Failure(hr);
    ready.set_value(false);
    return;
  }
  active_ = true;
  ready.set_value(true);
  auto check = GetTickCount64() + 250;
  while (active_ && !watch->changed) {
    if (GetTickCount64() >= check) {
      Defaults current{};
      if (!ReadDefaults(enumerator.Get(), current) || current != defaults) {
        watch->changed = true;
        break;
      }
      check = GetTickCount64() + 250;
    }
    if (flush_.exchange(false)) {
      hr = output.Reset();
      if (FAILED(hr) || !active_ || watch->changed) break;
      hr = output.Begin();
      if (FAILED(hr)) break;
    }
    UINT32 padding = 0;
    hr = output.client->GetCurrentPadding(&padding);
    if (FAILED(hr)) break;
    if (padding <= kFrames && padding + kFrames <= output.capacity) {
      BYTE* dest = nullptr;
      hr = output.render->GetBuffer(kFrames, &dest);
      if (FAILED(hr)) break;
      bool audio = false;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (active_ && !watch->changed && !muted_ && !flush_)
          audio = queue_.Pop(dest, GetTickCount64());
      }
      hr = output.render->ReleaseBuffer(kFrames,
          audio && active_ && !watch->changed && !flush_ ? 0 : AUDCLNT_BUFFERFLAGS_SILENT);
      if (FAILED(hr)) break;
    }
    Sleep(2);
  }
  if (watch->changed) status_ = "changed";
  else if (FAILED(hr)) status_ = Failure(hr);
  active_ = false;
  output.Reset();
  std::lock_guard<std::mutex> lock(mutex_);
  queue_.Clear();
}
} // namespace easylink

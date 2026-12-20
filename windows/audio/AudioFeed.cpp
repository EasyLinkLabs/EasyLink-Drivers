// Copyright EasyLink contributors. Apache-2.0
// WASAPI render only. Do not replace with a default endpoint or loopback.
#define NOMINMAX
#include "AudioFeed.h"
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <devicetopology.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <algorithm>
#include <string>

using Microsoft::WRL::ComPtr;

namespace {
bool IsFeed(IMMDevice* endpoint, IMMDeviceEnumerator* enumerator) {
  // Check the PnP device behind the endpoint, not just a user-editable name.
  ComPtr<IDeviceTopology> topology;
  ComPtr<IConnector> connector;
  if (FAILED(endpoint->Activate(__uuidof(IDeviceTopology), CLSCTX_ALL,
                               nullptr, &topology)) ||
      FAILED(topology->GetConnector(0, &connector))) return false;
  LPWSTR id = nullptr;
  if (FAILED(connector->GetDeviceIdConnectedTo(&id))) return false;
  ComPtr<IMMDevice> adapter;
  const HRESULT found = enumerator->GetDevice(id, &adapter);
  CoTaskMemFree(id);
  if (FAILED(found)) return false;
  ComPtr<IPropertyStore> properties;
  if (FAILED(adapter->OpenPropertyStore(STGM_READ, &properties))) return false;
  PROPVARIANT value{};
  bool matches = false;
  if (SUCCEEDED(properties->GetValue(PKEY_Device_HardwareIds, &value)) &&
      value.vt == (VT_VECTOR | VT_LPWSTR)) {
    for (ULONG i = 0; i < value.calpwstr.cElems; ++i) {
      if (!_wcsicmp(value.calpwstr.pElems[i], L"ROOT\\EasyLinkAudio")) matches = true;
    }
  }
  PropVariantClear(&value);
  return matches;
}

bool FindFeed(ComPtr<IMMDevice>& feed) {
  ComPtr<IMMDeviceEnumerator> enumerator;
  ComPtr<IMMDeviceCollection> devices;
  UINT count = 0;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                              CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&enumerator))) ||
      FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)) ||
      FAILED(devices->GetCount(&count))) return false;
  for (UINT i = 0; i < count; ++i) {
    ComPtr<IMMDevice> candidate;
    if (SUCCEEDED(devices->Item(i, &candidate)) && IsFeed(candidate.Get(), enumerator.Get())) {
      if (feed) return false;
      feed = candidate;
    }
  }
  if (!feed) return false;
  for (ERole role : {eConsole, eMultimedia, eCommunications}) {
    ComPtr<IMMDevice> current;
    const HRESULT hr = enumerator->GetDefaultAudioEndpoint(eRender, role, &current);
    if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) continue;
    if (FAILED(hr) || IsFeed(current.Get(), enumerator.Get())) return false;
  }
  return true;
}
}

namespace easylink {
bool AudioFeed::Start() {
  Stop();
  std::promise<bool> ready;
  auto result = ready.get_future();
  worker_ = std::thread(&AudioFeed::Run, this, std::move(ready));
  if (result.get()) return true;
  Stop();
  return false;
}

void AudioFeed::Push(const int16_t* stereo, size_t frames) {
  if (!stereo || frames != kFrames || !active_) return;
  std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
  if (!lock.owns_lock() || !active_) return;
  std::copy_n(stereo, block_.size(), block_.begin());
  received_ = GetTickCount64();
  pending_ = true;
}

void AudioFeed::Stop() {
  active_ = false;
  if (worker_.joinable()) worker_.join();
  std::lock_guard<std::mutex> lock(mutex_);
  pending_ = false;
  SecureZeroMemory(block_.data(), sizeof(block_));
}

void AudioFeed::Run(std::promise<bool> ready) {
  if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
    ready.set_value(false);
    return;
  }
  struct Cleanup { ~Cleanup() { CoUninitialize(); } } cleanup;
  ComPtr<IMMDevice> endpoint;
  ComPtr<IAudioClient> client;
  ComPtr<IAudioRenderClient> render;
  WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
  UINT32 capacity = 0;
  // Exclusive mode keeps unrelated application/system playback out of the feed.
  if (!FindFeed(endpoint) ||
      FAILED(endpoint->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)) ||
      FAILED(client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, 0, 300000, 100000,
                                &format, nullptr)) ||
      FAILED(client->GetBufferSize(&capacity)) || capacity < kFrames ||
      FAILED(client->GetService(IID_PPV_ARGS(&render))) ||
      FAILED(client->Start())) {
    ready.set_value(false);
    return;
  }
  active_ = true;
  ready.set_value(true);
  while (active_) {
    UINT32 padding = 0;
    if (FAILED(client->GetCurrentPadding(&padding))) break;
    if (padding <= kFrames && padding+kFrames <= capacity) {
      BYTE* dest = nullptr;
      if (FAILED(render->GetBuffer(kFrames, &dest))) break;
      bool silence = true;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (pending_ && active_ && GetTickCount64()-received_ <= 40) {
          memcpy(dest, block_.data(), sizeof(block_));
          silence = false;
        }
        pending_ = false;
      }
      if (FAILED(render->ReleaseBuffer(kFrames, silence ? AUDCLNT_BUFFERFLAGS_SILENT : 0))) break;
    }
    Sleep(2);
  }
  active_ = false;
  client->Stop();
  client->Reset();
}
}

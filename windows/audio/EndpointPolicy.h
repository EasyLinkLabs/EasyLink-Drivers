// Copyright EasyLink contributors. Apache-2.0
#pragma once
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace easylink::audio {
// Device instance IDs identify the actual PnP node. Render and capture
// topology interfaces can have different paths on the same adapter.
struct Adapter {
  std::wstring node, hardware, service, provider, product, version;
  bool signedInf = false;
};

struct Endpoint {
  std::wstring id, description;
  bool render = false;
  Adapter adapter;
  bool speaker = false;
};

using Defaults = std::array<std::wstring, 3>;
struct Selection {
  const char* status;
  size_t output = 0;
};

inline bool Equal(std::wstring_view a, std::wstring_view b) {
  if (a.size() != b.size()) return false;
  auto upper = [](wchar_t c) { return c >= L'a' && c <= L'z' ? c - 32 : int(c); };
  for (size_t i = 0; i < a.size(); ++i)
    if (upper(a[i]) != upper(b[i])) return false;
  return true;
}

inline constexpr auto kCable = L"VBAudioVACWDM";
inline constexpr auto kLab = LR"(ROOT\EasyLinkAudio)";
inline constexpr auto kInput = L"CABLE Input";
inline constexpr auto kOutput = L"CABLE Output";
inline constexpr auto kWide = L"CABLE In 16 Ch";

// Pack46 INF uses "16 Ch"; Windows may expose the same sibling as "16ch".
// Neither spelling may be selected for playback or local monitoring.
inline bool WidePort(const std::wstring& description) {
  return Equal(description, kWide) || Equal(description, L"CABLE In 16ch");
}

inline bool CableName(const std::wstring& description) {
  return Equal(description, kInput) || Equal(description, kOutput) || WidePort(description);
}

// Never play the local monitor through either virtual route, including a
// disabled/unsupported package version or the 16-channel sibling.
inline bool MonitorAllowed(const Endpoint& endpoint) {
  const auto& d = endpoint.adapter;
  return endpoint.render && !d.node.empty() && !d.hardware.empty() &&
         !Equal(d.hardware, kCable) && !Equal(d.hardware, kLab) &&
         !CableName(endpoint.description) && !Equal(endpoint.description, L"EasyLink Feed");
}

inline Selection Select(const std::vector<Endpoint>& endpoints, const Defaults& defaults) {
  const Endpoint* target = nullptr;
  const Endpoint* capture = nullptr;
  size_t index = 0;
  bool detected = false;
  std::wstring node;
  for (size_t i = 0; i < endpoints.size(); ++i) {
    const auto& e = endpoints[i];
    const auto& a = e.adapter;
#ifdef EASYLINK_LAB_AUDIO
    if (!Equal(a.hardware, kLab)) continue;
    if (a.node.empty() || !Equal(a.service, L"EasyLinkAudio") ||
        !Equal(a.product, L"EasyLink Audio") || !Equal(a.provider, L"EasyLinkLabs"))
      return {"incompatible"};
#else
    if (!Equal(a.hardware, kCable)) {
      if (CableName(e.description)) detected = true;
      continue;
    }
    if (a.node.empty() || !Equal(a.service, L"VBAudioVACMME") ||
        !Equal(a.provider, L"VB-Audio Software") || !Equal(a.product, L"VB-Audio Virtual Cable") ||
        !(a.version == L"3.5.2.0" || a.version == L"3.3.1.7"))
      return {"driver_identity"};
    if (!a.signedInf) return {"driver_catalog"};
#endif
    detected = true;
    if (node.empty()) node = a.node;
    if (!Equal(node, a.node)) return {"ambiguous"};
    if (e.id.empty()) return {"incompatible"};
#ifndef EASYLINK_LAB_AUDIO
    if (e.render && WidePort(e.description)) continue;
    if (!Equal(e.description, e.render ? kInput : kOutput)) return {"port_name"};
    if (e.render && !e.speaker) return {"port_type"};
#endif
    if (e.render) {
      if (target) return {"ambiguous"};
      target = &e;
      index = i;
    } else {
      if (capture) return {"ambiguous"};
      capture = &e;
    }
  }
  if (!detected) return {"missing"};
#ifndef EASYLINK_LAB_AUDIO
  if (node.empty()) return {"driver_identity"};
  if (!target || !capture) return {"pair_missing"};
#endif
  if (!target || !capture || Equal(target->id, capture->id)) return {"incompatible"};
  // All three roles and every endpoint on this adapter, including 16 Ch.
  bool playback = false, communication = false;
  for (size_t role = 0; role < defaults.size(); ++role) {
    const auto& id = defaults[role];
    if (id.empty()) continue; // E_NOTFOUND, no default configured for this role
    bool known = false;
    for (const auto& e : endpoints) {
      if (!e.render || !Equal(e.id, id)) continue;
      if (Equal(e.adapter.node, node)) {
        if (role == 2) communication = true;
        else playback = true;
      }
      if (e.adapter.node.empty()) return {"unavailable"};
      known = true;
    }
    if (!known) return {"changed"};
  }
  if (playback && communication) return {"default_output"};
  if (communication) return {"default_communications"};
  if (playback) return {"default_playback"};
  return {"ready", index};
}
} // namespace easylink::audio

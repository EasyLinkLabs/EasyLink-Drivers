#pragma once
#include <guiddef.h>

// The activation attribute binds the source to the registering user's pipe.
inline constexpr GUID kCameraOwner =
    {0x8e9b2194, 0xe081, 0x435d, {0x99,0x13,0x5a,0xf4,0x85,0xc0,0xb1,0xd3}};
inline constexpr GUID kCameraWriterPid =
    {0xcb4812f8, 0x0aa3, 0x4dae, {0xae,0x02,0x4e,0xbe,0x3f,0x77,0xdb,0x9f}};
inline constexpr wchar_t kSourceId[] = L"{EDB2BB1A-6B42-4EAB-9F85-2A89C8B2E38F}";
inline constexpr wchar_t kCameraName[] = L"EasyLink Camera";

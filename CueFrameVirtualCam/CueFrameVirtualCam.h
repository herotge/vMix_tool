#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <dshow.h>
#include <cstdint>

// Unique CLSID for CueFrame DirectShow Virtual Camera Filter
// {C4E9F1A2-7B3D-4E58-9A21-6D0F8E3B5C01}
static const GUID CLSID_CueFrameVirtualCam = {
    0xc4e9f1a2, 0x7b3d, 0x4e58,
    { 0x9a, 0x21, 0x6d, 0x0f, 0x8e, 0x3b, 0x5c, 0x01 }
};

static const wchar_t* CUEFRAME_FILTER_NAME = L"CueFrame Video Out";
static const wchar_t* CUEFRAME_AUDIO_HINT  = L"CueFrame Audio Out";
static const wchar_t* CUEFRAME_SHM_NAME    = L"Local\\CueFrameVideoFrame_v1";

enum CueFramePixelFormat : uint32_t {
    FMT_RGB32 = 0,
    FMT_YUY2  = 1,
    FMT_NV12  = 2
};

// Default configuration baked from your CueFrame web studio settings
static const int CUEFRAME_DEFAULT_WIDTH        = 1920;
static const int CUEFRAME_DEFAULT_HEIGHT       = 1080;
static const int64_t CUEFRAME_DEFAULT_INTERVAL = 333333LL; // 30 fps in 100ns units
static const uint32_t CUEFRAME_DEFAULT_FORMAT  = FMT_NV12;

#pragma pack(push, 1)
// Shared memory header written by any CueFrame host producer (D3D11/WebView2/desktop app)
struct CueFrameSharedHeader {
    uint32_t magic;        // 'CFRM' = 0x4D524643
    uint32_t version;      // 1
    uint32_t width;        // e.g. 1920
    uint32_t height;       // e.g. 1080
    uint32_t format;       // CueFramePixelFormat
    uint32_t stride;       // bytes per row for RGB32/YUY2, or Y stride for NV12
    uint64_t frameIndex;   // monotonically increasing counter
    uint64_t timestamp100; // 100ns presentation timestamp
    uint32_t dataSize;     // payload byte size immediately after header
};
#pragma pack(pop)

static const uint32_t CUEFRAME_SHM_MAGIC = 0x4D524643u; // "CFRM"

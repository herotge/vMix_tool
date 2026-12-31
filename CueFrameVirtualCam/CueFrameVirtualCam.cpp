// CueFrame DirectShow Virtual Camera Filter (Windows x64)
// Compiles cleanly with Visual Studio 2022 + Windows 10/11 SDK.
// Zero OBS, zero FFmpeg, zero external BaseClasses dependency.
//
// Exposes "CueFrame Video Out" directly under vMix -> Add Input -> Camera.

#include "CueFrameVirtualCam.h"
#include <dvdmedia.h>
#include <strsafe.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#pragma comment(lib, "strmiids.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "winmm.lib")

namespace {

HINSTANCE g_hModule = nullptr;
std::atomic<LONG> g_dllRefCount{0};

const GUID MEDIASUBTYPE_NV12_CF = {
    0x3231564e, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 }
};

void AddDllRef() { g_dllRefCount.fetch_add(1, std::memory_order_relaxed); }
void ReleaseDllRef() { g_dllRefCount.fetch_sub(1, std::memory_order_relaxed); }

size_t CalcFrameSize(int w, int h, uint32_t fmt) {
    if (fmt == FMT_NV12) return static_cast<size_t>(w) * static_cast<size_t>(h) * 3 / 2;
    if (fmt == FMT_YUY2) return static_cast<size_t>(w) * static_cast<size_t>(h) * 2;
    return static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
}

uint16_t CalcBitCount(uint32_t fmt) {
    if (fmt == FMT_NV12) return 12;
    if (fmt == FMT_YUY2) return 16;
    return 32;
}

DWORD CalcCompression(uint32_t fmt) {
    if (fmt == FMT_NV12) return MAKEFOURCC('N', 'V', '1', '2');
    if (fmt == FMT_YUY2) return MAKEFOURCC('Y', 'U', 'Y', '2');
    return BI_RGB;
}

GUID CalcSubtype(uint32_t fmt) {
    if (fmt == FMT_NV12) return MEDIASUBTYPE_NV12_CF;
    if (fmt == FMT_YUY2) return MEDIASUBTYPE_YUY2;
    return MEDIASUBTYPE_RGB32;
}

void InitMediaType(AM_MEDIA_TYPE* pmt, int w, int h, int64_t avgTimePerFrame, uint32_t fmt) {
    ZeroMemory(pmt, sizeof(AM_MEDIA_TYPE));
    auto* pvi = static_cast<VIDEOINFOHEADER*>(CoTaskMemAlloc(sizeof(VIDEOINFOHEADER)));
    if (!pvi) return;
    ZeroMemory(pvi, sizeof(VIDEOINFOHEADER));

    const DWORD frameBytes = static_cast<DWORD>(CalcFrameSize(w, h, fmt));
    pvi->rcSource = { 0, 0, w, h };
    pvi->rcTarget = { 0, 0, w, h };
    pvi->AvgTimePerFrame = avgTimePerFrame;
    pvi->dwBitRate = static_cast<DWORD>(
        (static_cast<double>(frameBytes) * 8.0 * 10000000.0) / static_cast<double>(avgTimePerFrame)
    );
    pvi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    pvi->bmiHeader.biWidth = w;
    pvi->bmiHeader.biHeight = h; // positive height = bottom-up RGB32 (universal DirectShow standard)
    pvi->bmiHeader.biPlanes = 1;
    pvi->bmiHeader.biBitCount = CalcBitCount(fmt);
    pvi->bmiHeader.biCompression = CalcCompression(fmt);
    pvi->bmiHeader.biSizeImage = frameBytes;

    pmt->majortype = MEDIATYPE_Video;
    pmt->subtype = CalcSubtype(fmt);
    pmt->bFixedSizeSamples = TRUE;
    pmt->bTemporalCompression = FALSE;
    pmt->lSampleSize = static_cast<ULONG>(frameBytes);
    pmt->formattype = FORMAT_VideoInfo;
    pmt->cbFormat = sizeof(VIDEOINFOHEADER);
    pmt->pbFormat = reinterpret_cast<BYTE*>(pvi);
}

void FreeMediaTypeContents(AM_MEDIA_TYPE& mt) {
    if (mt.cbFormat != 0 && mt.pbFormat) {
        CoTaskMemFree(mt.pbFormat);
        mt.cbFormat = 0;
        mt.pbFormat = nullptr;
    }
    if (mt.pUnk) {
        mt.pUnk->Release();
        mt.pUnk = nullptr;
    }
}

void CopyMediaType(AM_MEDIA_TYPE* dst, const AM_MEDIA_TYPE* src) {
    *dst = *src;
    if (src->cbFormat != 0 && src->pbFormat) {
        dst->pbFormat = static_cast<BYTE*>(CoTaskMemAlloc(src->cbFormat));
        if (dst->pbFormat) {
            std::memcpy(dst->pbFormat, src->pbFormat, src->cbFormat);
        }
    }
    if (src->pUnk) {
        src->pUnk->AddRef();
    }
}

// Lightweight Rec.709 SMPTE color-bar fallback generator with moving sync bar
// Ensures vMix -> Camera always displays a valid, calibrated 1080p signal immediately after install.
void RenderFallbackSmpteFrame(BYTE* dst, int w, int h, uint32_t fmt, uint64_t frameIndex) {
    static const uint8_t barsRgb[7][3] = {
        { 191, 191, 191 }, // White
        { 191, 191,   0 }, // Yellow
        {   0, 191, 191 }, // Cyan
        {   0, 191,   0 }, // Green
        { 191,   0, 191 }, // Magenta
        { 191,   0,   0 }, // Red
        {   0,   0, 191 }  // Blue
    };

    const int sweepX = static_cast<int>((frameIndex * 14) % static_cast<uint64_t>(w));
    const int sweepW = w / 48;
    const int barEndY = (h * 75) / 100;

    auto sampleRgb = [&](int x, int y, uint8_t& r, uint8_t& g, uint8_t& b) {
        if (y >= barEndY && x >= sweepX && x < sweepX + sweepW) {
            r = 59; g = 130; b = 246; // CueFrame moving sync bar
            return;
        }
        if (y >= barEndY) {
            const int seg = (x * 8) / w;
            const uint8_t v = static_cast<uint8_t>(seg == 1 ? 240 : seg == 4 ? 10 : seg == 5 ? 20 : seg == 6 ? 35 : 22);
            r = v; g = v; b = v;
            return;
        }
        const int idx = (x * 7) / w;
        r = barsRgb[idx][0];
        g = barsRgb[idx][1];
        b = barsRgb[idx][2];
    };

    if (fmt == FMT_RGB32) {
        // Bottom-up BGRA
        for (int y = 0; y < h; ++y) {
            const int srcY = h - 1 - y;
            BYTE* row = dst + static_cast<size_t>(y) * static_cast<size_t>(w) * 4;
            for (int x = 0; x < w; ++x) {
                uint8_t r, g, b;
                sampleRgb(x, srcY, r, g, b);
                row[x * 4 + 0] = b;
                row[x * 4 + 1] = g;
                row[x * 4 + 2] = r;
                row[x * 4 + 3] = 255;
            }
        }
    } else if (fmt == FMT_YUY2) {
        for (int y = 0; y < h; ++y) {
            BYTE* row = dst + static_cast<size_t>(y) * static_cast<size_t>(w) * 2;
            for (int x = 0; x < w; x += 2) {
                uint8_t r0, g0, b0, r1, g1, b1;
                sampleRgb(x, y, r0, g0, b0);
                sampleRgb(x + 1, y, r1, g1, b1);
                const uint8_t y0 = static_cast<uint8_t>(16 + ((66 * r0 + 129 * g0 + 25 * b0 + 128) >> 8));
                const uint8_t y1 = static_cast<uint8_t>(16 + ((66 * r1 + 129 * g1 + 25 * b1 + 128) >> 8));
                const uint8_t u  = static_cast<uint8_t>(128 + ((-38 * r0 - 74 * g0 + 112 * b0 + 128) >> 8));
                const uint8_t v  = static_cast<uint8_t>(128 + ((112 * r0 - 94 * g0 - 18 * b0 + 128) >> 8));
                row[x * 2 + 0] = y0;
                row[x * 2 + 1] = u;
                row[x * 2 + 2] = y1;
                row[x * 2 + 3] = v;
            }
        }
    } else {
        // NV12: Y plane followed by interleaved UV plane
        BYTE* yPlane = dst;
        BYTE* uvPlane = dst + static_cast<size_t>(w) * static_cast<size_t>(h);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                uint8_t r, g, b;
                sampleRgb(x, y, r, g, b);
                yPlane[static_cast<size_t>(y) * w + x] =
                    static_cast<uint8_t>(16 + ((66 * r + 129 * g + 25 * b + 128) >> 8));
                if ((y & 1) == 0 && (x & 1) == 0) {
                    const size_t uvIdx = static_cast<size_t>(y / 2) * w + x;
                    uvPlane[uvIdx + 0] = static_cast<uint8_t>(128 + ((-38 * r - 74 * g + 112 * b + 128) >> 8));
                    uvPlane[uvIdx + 1] = static_cast<uint8_t>(128 + ((112 * r - 94 * g - 18 * b + 128) >> 8));
                }
            }
        }
    }
}

class CueFrameFilter;

// Minimal IEnumMediaTypes implementation
class CueFrameEnumMediaTypes final : public IEnumMediaTypes {
public:
    CueFrameEnumMediaTypes(const std::vector<AM_MEDIA_TYPE>& types, ULONG pos = 0)
        : m_pos(pos) {
        AddDllRef();
        m_types.resize(types.size());
        for (size_t i = 0; i < types.size(); ++i) {
            CopyMediaType(&m_types[i], &types[i]);
        }
    }

    ~CueFrameEnumMediaTypes() {
        for (auto& mt : m_types) FreeMediaTypeContents(mt);
        ReleaseDllRef();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IEnumMediaTypes) {
            *ppv = static_cast<IEnumMediaTypes*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return m_ref.fetch_add(1) + 1; }
    STDMETHODIMP_(ULONG) Release() override {
        LONG r = m_ref.fetch_sub(1) - 1;
        if (r == 0) delete this;
        return r;
    }

    STDMETHODIMP Next(ULONG cMediaTypes, AM_MEDIA_TYPE** ppMediaTypes, ULONG* pcFetched) override {
        if (!ppMediaTypes) return E_POINTER;
        ULONG fetched = 0;
        while (fetched < cMediaTypes && m_pos < m_types.size()) {
            auto* pmt = static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
            if (!pmt) return E_OUTOFMEMORY;
            CopyMediaType(pmt, &m_types[m_pos++]);
            ppMediaTypes[fetched++] = pmt;
        }
        if (pcFetched) *pcFetched = fetched;
        return (fetched == cMediaTypes) ? S_OK : S_FALSE;
    }

    STDMETHODIMP Skip(ULONG cMediaTypes) override {
        if (m_pos + cMediaTypes > m_types.size()) {
            m_pos = static_cast<ULONG>(m_types.size());
            return S_FALSE;
        }
        m_pos += cMediaTypes;
        return S_OK;
    }

    STDMETHODIMP Reset() override { m_pos = 0; return S_OK; }

    STDMETHODIMP Clone(IEnumMediaTypes** ppEnum) override {
        if (!ppEnum) return E_POINTER;
        *ppEnum = new CueFrameEnumMediaTypes(m_types, m_pos);
        return S_OK;
    }

private:
    std::atomic<LONG> m_ref{1};
    std::vector<AM_MEDIA_TYPE> m_types;
    ULONG m_pos = 0;
};

// Minimal IEnumPins implementation
class CueFrameEnumPins final : public IEnumPins {
public:
    CueFrameEnumPins(IPin* pin, ULONG pos = 0) : m_pin(pin), m_pos(pos) {
        AddDllRef();
        if (m_pin) m_pin->AddRef();
    }

    ~CueFrameEnumPins() {
        if (m_pin) m_pin->Release();
        ReleaseDllRef();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IEnumPins) {
            *ppv = static_cast<IEnumPins*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return m_ref.fetch_add(1) + 1; }
    STDMETHODIMP_(ULONG) Release() override {
        LONG r = m_ref.fetch_sub(1) - 1;
        if (r == 0) delete this;
        return r;
    }

    STDMETHODIMP Next(ULONG cPins, IPin** ppPins, ULONG* pcFetched) override {
        if (!ppPins) return E_POINTER;
        ULONG fetched = 0;
        if (fetched < cPins && m_pos == 0 && m_pin) {
            m_pin->AddRef();
            ppPins[fetched++] = m_pin;
            m_pos = 1;
        }
        if (pcFetched) *pcFetched = fetched;
        return (fetched == cPins) ? S_OK : S_FALSE;
    }

    STDMETHODIMP Skip(ULONG cPins) override {
        m_pos = (m_pos + cPins > 1) ? 1 : m_pos + cPins;
        return (m_pos == 1 && cPins > 0) ? S_FALSE : S_OK;
    }

    STDMETHODIMP Reset() override { m_pos = 0; return S_OK; }

    STDMETHODIMP Clone(IEnumPins** ppEnum) override {
        if (!ppEnum) return E_POINTER;
        *ppEnum = new CueFrameEnumPins(m_pin, m_pos);
        return S_OK;
    }

private:
    std::atomic<LONG> m_ref{1};
    IPin* m_pin = nullptr;
    ULONG m_pos = 0;
};

// Output Pin advertising Capture category for vMix Camera enumeration
class CueFrameOutputPin final : public IPin, public IAMStreamConfig, public IKsPropertySet {
public:
    explicit CueFrameOutputPin(CueFrameFilter* owner);
    ~CueFrameOutputPin();

    void StartStreaming();
    void StopStreaming();

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // IPin
    STDMETHODIMP Connect(IPin* pReceivePin, const AM_MEDIA_TYPE* pmt) override;
    STDMETHODIMP ReceiveConnection(IPin* pConnector, const AM_MEDIA_TYPE* pmt) override { return E_UNEXPECTED; }
    STDMETHODIMP Disconnect() override;
    STDMETHODIMP ConnectedTo(IPin** pPin) override;
    STDMETHODIMP ConnectionMediaType(AM_MEDIA_TYPE* pmt) override;
    STDMETHODIMP QueryPinInfo(PIN_INFO* pInfo) override;
    STDMETHODIMP QueryDirection(PIN_DIRECTION* pPinDir) override {
        if (!pPinDir) return E_POINTER;
        *pPinDir = PINDIR_OUTPUT;
        return S_OK;
    }
    STDMETHODIMP QueryId(LPWSTR* Id) override {
        if (!Id) return E_POINTER;
        *Id = static_cast<LPWSTR>(CoTaskMemAlloc(sizeof(L"Capture")));
        if (!*Id) return E_OUTOFMEMORY;
        StringCchCopyW(*Id, 8, L"Capture");
        return S_OK;
    }
    STDMETHODIMP QueryAccept(const AM_MEDIA_TYPE* pmt) override;
    STDMETHODIMP EnumMediaTypes(IEnumMediaTypes** ppEnum) override;
    STDMETHODIMP QueryInternalConnections(IPin** apPin, ULONG* nPin) override { return E_NOTIMPL; }
    STDMETHODIMP EndOfStream() override { return S_OK; }
    STDMETHODIMP BeginFlush() override { return S_OK; }
    STDMETHODIMP EndFlush() override { return S_OK; }
    STDMETHODIMP NewSegment(REFERENCE_TIME tStart, REFERENCE_TIME tStop, double dRate) override { return S_OK; }

    // IAMStreamConfig
    STDMETHODIMP SetFormat(AM_MEDIA_TYPE* pmt) override;
    STDMETHODIMP GetFormat(AM_MEDIA_TYPE** ppmt) override;
    STDMETHODIMP GetNumberOfCapabilities(int* piCount, int* piSize) override;
    STDMETHODIMP GetStreamCaps(int iIndex, AM_MEDIA_TYPE** ppmt, BYTE* pSCC) override;

    // IKsPropertySet (identifies pin as PIN_CATEGORY_CAPTURE for vMix!)
    STDMETHODIMP Set(REFGUID guidPropSet, DWORD dwPropID, LPVOID pInstanceData, DWORD cbInstanceData, LPVOID pPropData, DWORD cbPropData) override {
        return E_NOTIMPL;
    }
    STDMETHODIMP Get(REFGUID guidPropSet, DWORD dwPropID, LPVOID pInstanceData, DWORD cbInstanceData, LPVOID pPropData, DWORD cbPropData, DWORD* pcbReturned) override;
    STDMETHODIMP QuerySupported(REFGUID guidPropSet, DWORD dwPropID, DWORD* pTypeSupport) override;

private:
    void BuildSupportedTypes();
    void StreamingLoop();
    bool TryCopySharedFrame(BYTE* dst, size_t dstSize, int w, int h, uint32_t fmt);

    CueFrameFilter* m_owner = nullptr;
    IPin* m_connectedPin = nullptr;
    IMemInputPin* m_inputPin = nullptr;
    IMemAllocator* m_allocator = nullptr;

    std::vector<AM_MEDIA_TYPE> m_supportedTypes;
    AM_MEDIA_TYPE m_currentType{};
    int m_width = CUEFRAME_DEFAULT_WIDTH;
    int m_height = CUEFRAME_DEFAULT_HEIGHT;
    int64_t m_interval = CUEFRAME_DEFAULT_INTERVAL;
    uint32_t m_format = CUEFRAME_DEFAULT_FORMAT;

    std::atomic<bool> m_streaming{false};
    std::thread m_worker;
    HANDLE m_shmHandle = nullptr;
    const BYTE* m_shmView = nullptr;
    uint64_t m_lastShmFrame = 0;
};

// Main DirectShow Filter Object
class CueFrameFilter final : public IBaseFilter {
public:
    CueFrameFilter() : m_pin(this) {
        AddDllRef();
    }
    ~CueFrameFilter() {
        m_pin.StopStreaming();
        m_pin.Disconnect();
        if (m_clock) m_clock->Release();
        ReleaseDllRef();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IPersist || riid == IID_IMediaFilter || riid == IID_IBaseFilter) {
            *ppv = static_cast<IBaseFilter*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return m_ref.fetch_add(1) + 1; }
    STDMETHODIMP_(ULONG) Release() override {
        LONG r = m_ref.fetch_sub(1) - 1;
        if (r == 0) delete this;
        return r;
    }

    // IPersist
    STDMETHODIMP GetClassID(CLSID* pClsID) override {
        if (!pClsID) return E_POINTER;
        *pClsID = CLSID_CueFrameVirtualCam;
        return S_OK;
    }

    // IMediaFilter
    STDMETHODIMP Stop() override {
        m_state = State_Stopped;
        m_pin.StopStreaming();
        return S_OK;
    }
    STDMETHODIMP Pause() override {
        if (m_state == State_Stopped) {
            m_pin.StartStreaming();
        }
        m_state = State_Paused;
        return S_OK;
    }
    STDMETHODIMP Run(REFERENCE_TIME) override {
        if (m_state == State_Stopped) {
            m_pin.StartStreaming();
        }
        m_state = State_Running;
        return S_OK;
    }
    STDMETHODIMP GetState(DWORD, FILTER_STATE* State) override {
        if (!State) return E_POINTER;
        *State = m_state;
        return S_OK;
    }
    STDMETHODIMP SetSyncSource(IReferenceClock* pClock) override {
        if (m_clock) m_clock->Release();
        m_clock = pClock;
        if (m_clock) m_clock->AddRef();
        return S_OK;
    }
    STDMETHODIMP GetSyncSource(IReferenceClock** pClock) override {
        if (!pClock) return E_POINTER;
        *pClock = m_clock;
        if (m_clock) m_clock->AddRef();
        return S_OK;
    }

    // IBaseFilter
    STDMETHODIMP EnumPins(IEnumPins** ppEnum) override {
        if (!ppEnum) return E_POINTER;
        *ppEnum = new CueFrameEnumPins(&m_pin);
        return S_OK;
    }
    STDMETHODIMP FindPin(LPCWSTR Id, IPin** ppPin) override {
        if (!ppPin) return E_POINTER;
        if (Id && wcscmp(Id, L"Capture") == 0) {
            m_pin.AddRef();
            *ppPin = &m_pin;
            return S_OK;
        }
        *ppPin = nullptr;
        return VFW_E_NOT_FOUND;
    }
    STDMETHODIMP QueryFilterInfo(FILTER_INFO* pInfo) override {
        if (!pInfo) return E_POINTER;
        StringCchCopyW(pInfo->achName, 128, CUEFRAME_FILTER_NAME);
        pInfo->pGraph = m_graph;
        if (m_graph) m_graph->AddRef();
        return S_OK;
    }
    STDMETHODIMP JoinFilterGraph(IFilterGraph* pGraph, LPCWSTR) override {
        m_graph = pGraph; // weak reference per DirectShow contract
        return S_OK;
    }
    STDMETHODIMP QueryVendorInfo(LPWSTR* pVendorInfo) override {
        if (!pVendorInfo) return E_POINTER;
        const wchar_t* vendor = L"CueFrame Broadcast Engine";
        size_t bytes = (wcslen(vendor) + 1) * sizeof(wchar_t);
        *pVendorInfo = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
        if (!*pVendorInfo) return E_OUTOFMEMORY;
        std::memcpy(*pVendorInfo, vendor, bytes);
        return S_OK;
    }

private:
    std::atomic<LONG> m_ref{1};
    FILTER_STATE m_state = State_Stopped;
    IFilterGraph* m_graph = nullptr;
    IReferenceClock* m_clock = nullptr;
    CueFrameOutputPin m_pin;
};

// CueFrameOutputPin implementation
CueFrameOutputPin::CueFrameOutputPin(CueFrameFilter* owner) : m_owner(owner) {
    BuildSupportedTypes();
    CopyMediaType(&m_currentType, &m_supportedTypes[0]);
}

CueFrameOutputPin::~CueFrameOutputPin() {
    StopStreaming();
    FreeMediaTypeContents(m_currentType);
    for (auto& mt : m_supportedTypes) FreeMediaTypeContents(mt);
}

void CueFrameOutputPin::BuildSupportedTypes() {
    m_supportedTypes.clear();
    // Primary configured format first so vMix selects it automatically
    AM_MEDIA_TYPE primary{};
    InitMediaType(&primary, CUEFRAME_DEFAULT_WIDTH, CUEFRAME_DEFAULT_HEIGHT, CUEFRAME_DEFAULT_INTERVAL, CUEFRAME_DEFAULT_FORMAT);
    m_supportedTypes.push_back(primary);

    // Universal fallbacks so any DirectShow graph negotiates cleanly
    const uint32_t fallbacks[] = { FMT_RGB32, FMT_YUY2, FMT_NV12 };
    for (uint32_t f : fallbacks) {
        if (f == CUEFRAME_DEFAULT_FORMAT) continue;
        AM_MEDIA_TYPE mt{};
        InitMediaType(&mt, CUEFRAME_DEFAULT_WIDTH, CUEFRAME_DEFAULT_HEIGHT, CUEFRAME_DEFAULT_INTERVAL, f);
        m_supportedTypes.push_back(mt);
    }

    // 720p60 low-CPU RGB32 option
    AM_MEDIA_TYPE hd720{};
    InitMediaType(&hd720, 1280, 720, 166667LL, FMT_RGB32);
    m_supportedTypes.push_back(hd720);
}

STDMETHODIMP CueFrameOutputPin::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IPin) {
        *ppv = static_cast<IPin*>(this);
        AddRef();
        return S_OK;
    }
    if (riid == IID_IAMStreamConfig) {
        *ppv = static_cast<IAMStreamConfig*>(this);
        AddRef();
        return S_OK;
    }
    if (riid == IID_IKsPropertySet) {
        *ppv = static_cast<IKsPropertySet*>(this);
        AddRef();
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CueFrameOutputPin::AddRef() { return m_owner->AddRef(); }
STDMETHODIMP_(ULONG) CueFrameOutputPin::Release() { return m_owner->Release(); }

STDMETHODIMP CueFrameOutputPin::QueryAccept(const AM_MEDIA_TYPE* pmt) {
    if (!pmt || pmt->majortype != MEDIATYPE_Video || pmt->formattype != FORMAT_VideoInfo) return S_FALSE;
    if (pmt->subtype != MEDIASUBTYPE_RGB32 &&
        pmt->subtype != MEDIASUBTYPE_YUY2 &&
        pmt->subtype != MEDIASUBTYPE_NV12_CF) {
        return S_FALSE;
    }
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::Connect(IPin* pReceivePin, const AM_MEDIA_TYPE* pmt) {
    if (!pReceivePin) return E_POINTER;
    if (m_connectedPin) return VFW_E_ALREADY_CONNECTED;

    AM_MEDIA_TYPE chosen{};
    if (pmt && QueryAccept(pmt) == S_OK) {
        CopyMediaType(&chosen, pmt);
    } else {
        CopyMediaType(&chosen, &m_currentType);
    }

    if (FAILED(pReceivePin->ReceiveConnection(this, &chosen))) {
        FreeMediaTypeContents(chosen);
        // Retry with universal RGB32 fallback
        InitMediaType(&chosen, m_width, m_height, m_interval, FMT_RGB32);
        HRESULT hr = pReceivePin->ReceiveConnection(this, &chosen);
        if (FAILED(hr)) {
            FreeMediaTypeContents(chosen);
            return hr;
        }
    }

    FreeMediaTypeContents(m_currentType);
    CopyMediaType(&m_currentType, &chosen);
    FreeMediaTypeContents(chosen);

    auto* pvi = reinterpret_cast<VIDEOINFOHEADER*>(m_currentType.pbFormat);
    m_width = std::abs(pvi->bmiHeader.biWidth);
    m_height = std::abs(pvi->bmiHeader.biHeight);
    m_interval = pvi->AvgTimePerFrame > 0 ? pvi->AvgTimePerFrame : CUEFRAME_DEFAULT_INTERVAL;
    if (m_currentType.subtype == MEDIASUBTYPE_NV12_CF) m_format = FMT_NV12;
    else if (m_currentType.subtype == MEDIASUBTYPE_YUY2) m_format = FMT_YUY2;
    else m_format = FMT_RGB32;

    m_connectedPin = pReceivePin;
    m_connectedPin->AddRef();

    if (SUCCEEDED(pReceivePin->QueryInterface(IID_IMemInputPin, reinterpret_cast<void**>(&m_inputPin)))) {
        if (FAILED(m_inputPin->GetAllocator(&m_allocator))) {
            CoCreateInstance(CLSID_MemoryAllocator, nullptr, CLSCTX_INPROC_SERVER,
                             IID_IMemAllocator, reinterpret_cast<void**>(&m_allocator));
        }
        if (m_allocator) {
            ALLOCATOR_PROPERTIES req{}, actual{};
            req.cBuffers = 3;
            req.cbBuffer = static_cast<LONG>(CalcFrameSize(m_width, m_height, m_format));
            req.cbAlign = 1;
            req.cbPrefix = 0;
            m_allocator->SetProperties(&req, &actual);
            m_inputPin->NotifyAllocator(m_allocator, FALSE);
        }
    }
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::Disconnect() {
    StopStreaming();
    if (m_allocator) { m_allocator->Release(); m_allocator = nullptr; }
    if (m_inputPin) { m_inputPin->Release(); m_inputPin = nullptr; }
    if (m_connectedPin) { m_connectedPin->Release(); m_connectedPin = nullptr; }
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::ConnectedTo(IPin** pPin) {
    if (!pPin) return E_POINTER;
    if (!m_connectedPin) { *pPin = nullptr; return VFW_E_NOT_CONNECTED; }
    *pPin = m_connectedPin;
    m_connectedPin->AddRef();
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::ConnectionMediaType(AM_MEDIA_TYPE* pmt) {
    if (!pmt) return E_POINTER;
    if (!m_connectedPin) return VFW_E_NOT_CONNECTED;
    CopyMediaType(pmt, &m_currentType);
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::QueryPinInfo(PIN_INFO* pInfo) {
    if (!pInfo) return E_POINTER;
    pInfo->pFilter = m_owner;
    if (m_owner) m_owner->AddRef();
    pInfo->dir = PINDIR_OUTPUT;
    StringCchCopyW(pInfo->achName, 128, L"Capture");
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::EnumMediaTypes(IEnumMediaTypes** ppEnum) {
    if (!ppEnum) return E_POINTER;
    *ppEnum = new CueFrameEnumMediaTypes(m_supportedTypes);
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::SetFormat(AM_MEDIA_TYPE* pmt) {
    if (!pmt || QueryAccept(pmt) != S_OK) return VFW_E_TYPE_NOT_ACCEPTED;
    FreeMediaTypeContents(m_currentType);
    CopyMediaType(&m_currentType, pmt);
    auto* pvi = reinterpret_cast<VIDEOINFOHEADER*>(m_currentType.pbFormat);
    m_width = std::abs(pvi->bmiHeader.biWidth);
    m_height = std::abs(pvi->bmiHeader.biHeight);
    m_interval = pvi->AvgTimePerFrame > 0 ? pvi->AvgTimePerFrame : CUEFRAME_DEFAULT_INTERVAL;
    if (m_currentType.subtype == MEDIASUBTYPE_NV12_CF) m_format = FMT_NV12;
    else if (m_currentType.subtype == MEDIASUBTYPE_YUY2) m_format = FMT_YUY2;
    else m_format = FMT_RGB32;
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::GetFormat(AM_MEDIA_TYPE** ppmt) {
    if (!ppmt) return E_POINTER;
    auto* pmt = static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
    if (!pmt) return E_OUTOFMEMORY;
    CopyMediaType(pmt, &m_currentType);
    *ppmt = pmt;
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::GetNumberOfCapabilities(int* piCount, int* piSize) {
    if (!piCount || !piSize) return E_POINTER;
    *piCount = static_cast<int>(m_supportedTypes.size());
    *piSize = sizeof(VIDEO_STREAM_CONFIG_CAPS);
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::GetStreamCaps(int iIndex, AM_MEDIA_TYPE** ppmt, BYTE* pSCC) {
    if (iIndex < 0 || static_cast<size_t>(iIndex) >= m_supportedTypes.size()) return S_FALSE;
    if (!ppmt || !pSCC) return E_POINTER;

    auto* pmt = static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
    if (!pmt) return E_OUTOFMEMORY;
    CopyMediaType(pmt, &m_supportedTypes[iIndex]);
    *ppmt = pmt;

    auto* pvi = reinterpret_cast<VIDEOINFOHEADER*>(pmt->pbFormat);
    auto* caps = reinterpret_cast<VIDEO_STREAM_CONFIG_CAPS*>(pSCC);
    ZeroMemory(caps, sizeof(VIDEO_STREAM_CONFIG_CAPS));
    caps->guid = FORMAT_VideoInfo;
    caps->InputSize = { pvi->bmiHeader.biWidth, std::abs(pvi->bmiHeader.biHeight) };
    caps->MinOutputSize = caps->InputSize;
    caps->MaxOutputSize = caps->InputSize;
    caps->MinFrameInterval = 166667LL;  // 60 fps
    caps->MaxFrameInterval = 1000000LL; // 10 fps
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::Get(
    REFGUID guidPropSet, DWORD dwPropID, LPVOID, DWORD,
    LPVOID pPropData, DWORD cbPropData, DWORD* pcbReturned) {
    if (guidPropSet != AMPROPSETID_Pin) return E_PROP_SET_UNSUPPORTED;
    if (dwPropID != AMPROPERTY_PIN_CATEGORY) return E_PROP_ID_UNSUPPORTED;
    if (!pPropData || cbPropData < sizeof(GUID)) return E_POINTER;
    *static_cast<GUID*>(pPropData) = PIN_CATEGORY_CAPTURE;
    if (pcbReturned) *pcbReturned = sizeof(GUID);
    return S_OK;
}

STDMETHODIMP CueFrameOutputPin::QuerySupported(REFGUID guidPropSet, DWORD dwPropID, DWORD* pTypeSupport) {
    if (guidPropSet != AMPROPSETID_Pin) return E_PROP_SET_UNSUPPORTED;
    if (dwPropID != AMPROPERTY_PIN_CATEGORY) return E_PROP_ID_UNSUPPORTED;
    if (pTypeSupport) *pTypeSupport = KSPROPERTY_SUPPORT_GET;
    return S_OK;
}

bool CueFrameOutputPin::TryCopySharedFrame(BYTE* dst, size_t dstSize, int w, int h, uint32_t fmt) {
    if (!m_shmHandle) {
        m_shmHandle = OpenFileMappingW(FILE_MAP_READ, FALSE, CUEFRAME_SHM_NAME);
        if (m_shmHandle) {
            m_shmView = static_cast<const BYTE*>(MapViewOfFile(m_shmHandle, FILE_MAP_READ, 0, 0, 0));
        }
    }
    if (!m_shmView) return false;

    const auto* hdr = reinterpret_cast<const CueFrameSharedHeader*>(m_shmView);
    if (hdr->magic != CUEFRAME_SHM_MAGIC || hdr->version != 1) return false;
    if (hdr->width != static_cast<uint32_t>(w) ||
        hdr->height != static_cast<uint32_t>(h) ||
        hdr->format != fmt ||
        hdr->dataSize > dstSize) {
        return false;
    }

    std::memcpy(dst, m_shmView + sizeof(CueFrameSharedHeader), hdr->dataSize);
    m_lastShmFrame = hdr->frameIndex;
    return true;
}

void CueFrameOutputPin::StartStreaming() {
    if (m_streaming.exchange(true)) return;
    if (m_allocator) m_allocator->Commit();
    m_worker = std::thread(&CueFrameOutputPin::StreamingLoop, this);
}

void CueFrameOutputPin::StopStreaming() {
    if (!m_streaming.exchange(false)) return;
    if (m_worker.joinable()) m_worker.join();
    if (m_allocator) m_allocator->Decommit();
    if (m_shmView) { UnmapViewOfFile(m_shmView); m_shmView = nullptr; }
    if (m_shmHandle) { CloseHandle(m_shmHandle); m_shmHandle = nullptr; }
}

void CueFrameOutputPin::StreamingLoop() {
    timeBeginPeriod(1);
    uint64_t frameIdx = 0;
    const DWORD frameMs = static_cast<DWORD>(std::max<int64_t>(1, m_interval / 10000));
    REFERENCE_TIME streamTime = 0;

    while (m_streaming.load(std::memory_order_relaxed)) {
        const DWORD tickStart = timeGetTime();

        if (m_allocator && m_inputPin) {
            IMediaSample* sample = nullptr;
            if (SUCCEEDED(m_allocator->GetBuffer(&sample, nullptr, nullptr, 0)) && sample) {
                BYTE* ptr = nullptr;
                const size_t expectedSize = CalcFrameSize(m_width, m_height, m_format);
                if (SUCCEEDED(sample->GetPointer(&ptr)) && ptr &&
                    static_cast<size_t>(sample->GetSize()) >= expectedSize) {
                    if (!TryCopySharedFrame(ptr, expectedSize, m_width, m_height, m_format)) {
                        RenderFallbackSmpteFrame(ptr, m_width, m_height, m_format, frameIdx);
                    }
                    sample->SetActualDataLength(static_cast<LONG>(expectedSize));
                    REFERENCE_TIME end = streamTime + m_interval;
                    sample->SetTime(&streamTime, &end);
                    sample->SetSyncPoint(TRUE);
                    streamTime = end;
                    m_inputPin->Receive(sample);
                    ++frameIdx;
                }
                sample->Release();
            }
        }

        const DWORD elapsed = timeGetTime() - tickStart;
        if (elapsed < frameMs) {
            Sleep(frameMs - elapsed);
        }
    }
    timeEndPeriod(1);
}

// Standard COM ClassFactory
class CueFrameClassFactory final : public IClassFactory {
public:
    CueFrameClassFactory() { AddDllRef(); }
    ~CueFrameClassFactory() { ReleaseDllRef(); }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return m_ref.fetch_add(1) + 1; }
    STDMETHODIMP_(ULONG) Release() override {
        LONG r = m_ref.fetch_sub(1) - 1;
        if (r == 0) delete this;
        return r;
    }
    STDMETHODIMP CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) override {
        if (pUnkOuter) return CLASS_E_NOAGGREGATION;
        auto* filter = new CueFrameFilter();
        HRESULT hr = filter->QueryInterface(riid, ppv);
        filter->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL fLock) override {
        if (fLock) AddDllRef();
        else ReleaseDllRef();
        return S_OK;
    }

private:
    std::atomic<LONG> m_ref{1};
};

} // namespace

// DLL Entry & COM Registration Exports
BOOL APIENTRY DllMain(HINSTANCE hModule, DWORD ul_reason_for_call, LPVOID) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    if (rclsid != CLSID_CueFrameVirtualCam) return CLASS_E_CLASSNOTAVAILABLE;
    auto* factory = new CueFrameClassFactory();
    HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

STDAPI DllCanUnloadNow() {
    return (g_dllRefCount.load(std::memory_order_relaxed) == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer() {
    wchar_t modulePath[MAX_PATH]{};
    if (!GetModuleFileNameW(g_hModule, modulePath, MAX_PATH)) return HRESULT_FROM_WIN32(GetLastError());

    wchar_t clsidStr[64]{};
    StringFromGUID2(CLSID_CueFrameVirtualCam, clsidStr, 64);

    // 1. Register COM CLSID + InprocServer32
    wchar_t clsidKey[128]{};
    StringCchPrintfW(clsidKey, 128, L"CLSID\\%s", clsidStr);
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, clsidKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return E_ACCESSDENIED;
    }
    RegSetValueExW(hKey, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(CUEFRAME_FILTER_NAME),
                   static_cast<DWORD>((wcslen(CUEFRAME_FILTER_NAME) + 1) * sizeof(wchar_t)));
    HKEY hSub = nullptr;
    if (RegCreateKeyExW(hKey, L"InprocServer32", 0, nullptr, 0, KEY_WRITE, nullptr, &hSub, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(hSub, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(modulePath),
                       static_cast<DWORD>((wcslen(modulePath) + 1) * sizeof(wchar_t)));
        const wchar_t* model = L"Both";
        RegSetValueExW(hSub, L"ThreadingModel", 0, REG_SZ, reinterpret_cast<const BYTE*>(model),
                       static_cast<DWORD>((wcslen(model) + 1) * sizeof(wchar_t)));
        RegCloseKey(hSub);
    }
    RegCloseKey(hKey);

    // 2. Register under DirectShow Video Input Device Category so vMix -> Camera lists it
    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IFilterMapper2* mapper = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FilterMapper2, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IFilterMapper2, reinterpret_cast<void**>(&mapper));
    if (SUCCEEDED(hr) && mapper) {
        REGPINTYPES pinTypes[3] = {
            { &MEDIATYPE_Video, &MEDIASUBTYPE_RGB32 },
            { &MEDIATYPE_Video, &MEDIASUBTYPE_YUY2 },
            { &MEDIATYPE_Video, &MEDIASUBTYPE_NV12_CF }
        };
        REGFILTERPINS2 rfPin{};
        rfPin.dwFlags = REG_PINFLAG_B_OUTPUT;
        rfPin.cInstances = 1;
        rfPin.nMediaTypes = 3;
        rfPin.lpMediaType = pinTypes;
        rfPin.clsPinCategory = &PIN_CATEGORY_CAPTURE;

        REGFILTER2 rf2{};
        rf2.dwVersion = 2;
        rf2.dwMerit = MERIT_DO_NOT_USE;
        rf2.cPins2 = 1;
        rf2.rgPins2 = &rfPin;

        IMoniker* moniker = nullptr;
        hr = mapper->RegisterFilter(CLSID_CueFrameVirtualCam, CUEFRAME_FILTER_NAME,
                                    &moniker, &CLSID_VideoInputDeviceCategory, nullptr, &rf2);
        if (moniker) moniker->Release();
        mapper->Release();
    }
    if (SUCCEEDED(hrCo)) CoUninitialize();
    return hr;
}

STDAPI DllUnregisterServer() {
    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IFilterMapper2* mapper = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FilterMapper2, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_IFilterMapper2, reinterpret_cast<void**>(&mapper))) && mapper) {
        mapper->UnregisterFilter(&CLSID_VideoInputDeviceCategory, nullptr, CLSID_CueFrameVirtualCam);
        mapper->Release();
    }
    if (SUCCEEDED(hrCo)) CoUninitialize();

    wchar_t clsidStr[64]{};
    StringFromGUID2(CLSID_CueFrameVirtualCam, clsidStr, 64);
    wchar_t clsidKey[128]{};
    StringCchPrintfW(clsidKey, 128, L"CLSID\\%s", clsidStr);
    RegDeleteTreeW(HKEY_CLASSES_ROOT, clsidKey);
    return S_OK;
}

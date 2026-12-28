#pragma once

#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>

static constexpr int MAX_MONITORS = 8;

static constexpr UINT WM_WZ_TRAY = WM_APP + 1;

static constexpr UINT_PTR ID_TIMER_DISPLAY_CHANGE = 1;
static constexpr UINT_PTR ID_TIMER_OCCLUSION      = 2;
static constexpr UINT_PTR ID_TIMER_BENCH          = 3;

static constexpr UINT IDM_TRAY_PAUSE        = 1001;
static constexpr UINT IDM_TRAY_MODE_CLONE   = 1002;
static constexpr UINT IDM_TRAY_MODE_SPAN    = 1003;
static constexpr UINT IDM_TRAY_MODE_SINGLE  = 1004;
static constexpr UINT IDM_TRAY_SELECT_VIDEO = 1005;
static constexpr UINT IDM_TRAY_EXIT         = 1006;
static constexpr UINT IDM_TRAY_AUTOSTART    = 1007;

enum class DisplayMode : uint8_t {
    Clone = 0,
    Span = 1,
    Single = 2,
};

enum class SwapchainMode : uint8_t {
    PerMonitor = 0,
    Virtual = 1,
};

enum class SourceKind : uint8_t {
    None = 0,
    MediaFoundation = 1,
    WzvBc1 = 2,
};

struct MonitorEntry {
    HMONITOR hmon;
    RECT rcMonitor;
    RECT rcWork;
    bool primary;
};

struct UvRect {
    float uMin;
    float vMin;
    float uScale;
    float vScale;
};

struct Config {
    WCHAR videoPath[MAX_PATH];
    WCHAR benchOut[MAX_PATH];
    WCHAR probeOut[MAX_PATH];
    DisplayMode mode;
    SwapchainMode swapchainMode;
    int singleMonitor;
    int fpsCap;         // 0 = native source timestamps
    int benchSeconds;   // 0 = disabled
    int tier;           // 1 or 2
    bool floorProbe;
    bool noTray;
    bool noThreadOpt;
    bool minOutputSamples; // Tier 2 knob: MF_SA_MINIMUM_OUTPUT_SAMPLE_COUNT=1
    bool allowMp4;         // If false (default), auto-convert .mp4 inputs to .wzv first
    bool exitOnly;
};

template <typename T>
inline void SafeRelease(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

inline int64_t QpcNow() {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

inline int64_t QpcFreq() {
    static int64_t s_freq = 0;
    if (s_freq == 0) {
        LARGE_INTEGER li{};
        QueryPerformanceFrequency(&li);
        s_freq = (li.QuadPart > 0) ? li.QuadPart : 1;
    }
    return s_freq;
}

inline double QpcTicksToMs(int64_t ticks) {
    return (static_cast<double>(ticks) * 1000.0) / static_cast<double>(QpcFreq());
}

inline int64_t HnsToQpc(int64_t hns) {
    // 100-ns units -> QPC ticks without overflow for multi-hour playback
    const int64_t freq = QpcFreq();
    const int64_t sec = hns / 10000000LL;
    const int64_t rem = hns % 10000000LL;
    return sec * freq + (rem * freq) / 10000000LL;
}

inline int64_t QpcToHns(int64_t ticks) {
    const int64_t freq = QpcFreq();
    const int64_t sec = ticks / freq;
    const int64_t rem = ticks % freq;
    return sec * 10000000LL + (rem * 10000000LL) / freq;
}

inline bool StrEqualsI(const WCHAR* a, const WCHAR* b) {
    if (!a || !b) return false;
    return _wcsicmp(a, b) == 0;
}

inline bool EndsWithI(const WCHAR* s, const WCHAR* suffix) {
    if (!s || !suffix) return false;
    size_t ls = wcslen(s);
    size_t lf = wcslen(suffix);
    if (lf > ls) return false;
    return _wcsicmp(s + (ls - lf), suffix) == 0;
}

inline void CopyWide(WCHAR* dst, size_t dstCap, const WCHAR* src) {
    if (!dst || dstCap == 0) return;
    if (!src) {
        dst[0] = L'\0';
        return;
    }
    size_t i = 0;
    while (i + 1 < dstCap && src[i] != L'\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = L'\0';
}

inline SourceKind DetectSourceKind(const WCHAR* path) {
    if (!path || path[0] == L'\0') return SourceKind::None;
    if (EndsWithI(path, L".wzv")) return SourceKind::WzvBc1;
    return SourceKind::MediaFoundation;
}

inline uint32_t ComputeTargetMask(int monitorCount, DisplayMode mode, int singleIndex) {
    if (monitorCount <= 0) return 0;
    if (mode == DisplayMode::Single) {
        int idx = singleIndex;
        if (idx < 0) idx = 0;
        if (idx >= monitorCount) idx = monitorCount - 1;
        return (1u << idx);
    }
    if (monitorCount >= 32) return 0xFFFFFFFFu;
    return (1u << monitorCount) - 1u;
}

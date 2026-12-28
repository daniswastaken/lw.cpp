#include "occlusion.hpp"
#include <dwmapi.h>

static HWND g_occMainHwnd = nullptr;

static void CALLBACK WinEventProc(
    HWINEVENTHOOK,
    DWORD,
    HWND hwnd,
    LONG idObject,
    LONG idChild,
    DWORD,
    DWORD)
{
    if (!g_occMainHwnd) return;
    if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF || !hwnd) return;
    if (GetAncestor(hwnd, GA_ROOT) != hwnd) return;

    SetTimer(g_occMainHwnd, ID_TIMER_OCCLUSION, 100, nullptr);
}

bool OcclusionTracker::InstallHooks(HWND mainHwnd) {
    UninstallHooks();
    g_occMainHwnd = mainHwnd;

    const DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
    m_hookForeground = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, WinEventProc, 0, 0, flags);
    m_hookMinimize = SetWinEventHook(
        EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, nullptr, WinEventProc, 0, 0, flags);
    m_hookLocation = SetWinEventHook(
        EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, WinEventProc, 0, 0, flags);

    return (m_hookForeground != nullptr) && (m_hookMinimize != nullptr) && (m_hookLocation != nullptr);
}

void OcclusionTracker::UninstallHooks() {
    if (m_hookForeground) {
        UnhookWinEvent(m_hookForeground);
        m_hookForeground = nullptr;
    }
    if (m_hookMinimize) {
        UnhookWinEvent(m_hookMinimize);
        m_hookMinimize = nullptr;
    }
    if (m_hookLocation) {
        UnhookWinEvent(m_hookLocation);
        m_hookLocation = nullptr;
    }
    g_occMainHwnd = nullptr;
}

static bool IsIgnoredShellClass(HWND hwnd) {
    WCHAR cls[64]{};
    if (GetClassNameW(hwnd, cls, 64) == 0) return false;
    return wcscmp(cls, L"Progman") == 0 ||
           wcscmp(cls, L"WorkerW") == 0 ||
           wcscmp(cls, L"Shell_TrayWnd") == 0 ||
           wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0;
}

struct EnumOccState {
    DWORD selfPid;
    const MonitorEntry* monitors;
    int monitorCount;
    uint32_t occludedMask;
};

static BOOL CALLBACK EnumOccProc(HWND hwnd, LPARAM lParam) {
    auto* state = reinterpret_cast<EnumOccState*>(lParam);
    const uint32_t allMask = (state->monitorCount >= 32) ? 0xFFFFFFFFu : ((1u << state->monitorCount) - 1u);
    if ((state->occludedMask & allMask) == allMask) {
        return FALSE;
    }

    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == state->selfPid) return TRUE;

    LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (exStyle & WS_EX_TRANSPARENT) return TRUE;

    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) {
        return TRUE;
    }

    if (IsIgnoredShellClass(hwnd)) return TRUE;

    RECT rc{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rc, sizeof(rc)))) {
        if (!GetWindowRect(hwnd, &rc)) return TRUE;
    }
    if (rc.right <= rc.left || rc.bottom <= rc.top) return TRUE;

    for (int i = 0; i < state->monitorCount; ++i) {
        if (state->occludedMask & (1u << i)) continue;

        const RECT& work = state->monitors[i].rcWork;
        const int64_t workW = static_cast<int64_t>(work.right) - work.left;
        const int64_t workH = static_cast<int64_t>(work.bottom) - work.top;
        const int64_t workArea = workW * workH;
        if (workArea <= 0) continue;

        RECT inter{};
        if (IntersectRect(&inter, &rc, &work)) {
            const int64_t iw = static_cast<int64_t>(inter.right) - inter.left;
            const int64_t ih = static_cast<int64_t>(inter.bottom) - inter.top;
            const int64_t iArea = iw * ih;
            // >= 95% coverage (integer math: iArea * 100 >= workArea * 95)
            if (iArea * 100 >= workArea * 95) {
                state->occludedMask |= (1u << i);
            }
        }
    }

    return TRUE;
}

uint32_t OcclusionTracker::ComputeOccludedMask(const MonitorEntry* monitors, int monitorCount) {
    if (!monitors || monitorCount <= 0) return 0;
    EnumOccState state{};
    state.selfPid = GetCurrentProcessId();
    state.monitors = monitors;
    state.monitorCount = monitorCount;
    state.occludedMask = 0;

    EnumWindows(EnumOccProc, reinterpret_cast<LPARAM>(&state));
    return state.occludedMask;
}

#include "workerw.hpp"

static constexpr WCHAR kChildClassName[] = L"LwCppChild";

static LRESULT CALLBACK ChildWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        ValidateRect(hwnd, nullptr);
        return 0;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

bool WorkerWHost::RegisterChildClass(HINSTANCE hInst) {
    if (m_classRegistered) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = ChildWndProc;
    wc.hInstance = hInst;
    wc.hCursor = nullptr;
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kChildClassName;
    if (!RegisterClassExW(&wc)) {
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }
    }
    m_classRegistered = true;
    return true;
}

struct FindWorkerWState {
    HWND workerW;
};

static BOOL CALLBACK EnumFindWorkerWProc(HWND hwnd, LPARAM lParam) {
    HWND shellView = FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr);
    if (shellView != nullptr) {
        auto* state = reinterpret_cast<FindWorkerWState*>(lParam);
        HWND candidate = FindWindowExW(nullptr, hwnd, L"WorkerW", nullptr);
        if (candidate != nullptr) {
            state->workerW = candidate;
            return FALSE;
        }
    }
    return TRUE;
}

HWND WorkerWHost::FindWorkerW() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (progman) {
        DWORD_PTR result = 0;
        SendMessageTimeoutW(progman, 0x052C, 0xD, 0x1, SMTO_NORMAL, 1000, &result);
    }

    FindWorkerWState state{};
    EnumWindows(EnumFindWorkerWProc, reinterpret_cast<LPARAM>(&state));

    if (state.workerW != nullptr) {
        m_workerW = state.workerW;
    } else {
        m_workerW = progman;
    }
    return m_workerW;
}

struct EnumMonState {
    MonitorEntry* out;
    int count;
};

static BOOL CALLBACK EnumMonProc(HMONITOR hmon, HDC, LPRECT, LPARAM lParam) {
    auto* state = reinterpret_cast<EnumMonState*>(lParam);
    if (state->count >= MAX_MONITORS) return FALSE;

    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hmon, &mi)) {
        MonitorEntry& e = state->out[state->count++];
        e.hmon = hmon;
        e.rcMonitor = mi.rcMonitor;
        e.rcWork = mi.rcWork;
        e.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    }
    return TRUE;
}

static bool MonitorComesBefore(const MonitorEntry& a, const MonitorEntry& b) {
    if (a.primary != b.primary) return a.primary;
    if (a.rcMonitor.left != b.rcMonitor.left) return a.rcMonitor.left < b.rcMonitor.left;
    return a.rcMonitor.top < b.rcMonitor.top;
}

int WorkerWHost::EnumerateMonitors(MonitorEntry out[MAX_MONITORS]) {
    EnumMonState state{ out, 0 };
    EnumDisplayMonitors(nullptr, nullptr, EnumMonProc, reinterpret_cast<LPARAM>(&state));

    // Insertion sort: primary first, then left-to-right, top-to-bottom
    for (int i = 1; i < state.count; ++i) {
        MonitorEntry key = out[i];
        int j = i - 1;
        while (j >= 0 && MonitorComesBefore(key, out[j])) {
            out[j + 1] = out[j];
            --j;
        }
        out[j + 1] = key;
    }

    m_monitorCount = state.count;
    for (int i = 0; i < state.count; ++i) {
        m_monitors[i] = out[i];
    }
    return state.count;
}

static HWND CreateChildForRect(HINSTANCE hInst, HWND workerW, const RECT& rcScreen) {
    RECT rcLocal = rcScreen;
    MapWindowPoints(HWND_DESKTOP, workerW, reinterpret_cast<LPPOINT>(&rcLocal), 2);
    const int w = rcLocal.right - rcLocal.left;
    const int h = rcLocal.bottom - rcLocal.top;
    if (w <= 0 || h <= 0) return nullptr;

    HWND hwnd = CreateWindowExW(
        WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        kChildClassName,
        L"",
        WS_CHILD | WS_VISIBLE,
        rcLocal.left,
        rcLocal.top,
        w,
        h,
        workerW,
        nullptr,
        hInst,
        nullptr);
    return hwnd;
}

bool WorkerWHost::CreateTargets(
    HINSTANCE hInst,
    HWND workerW,
    const MonitorEntry monitors[MAX_MONITORS],
    int monitorCount,
    DisplayMode mode,
    int singleMonitor,
    SwapchainMode swapchainMode)
{
    DestroyTargets();
    if (!workerW || monitorCount <= 0) return false;
    if (!RegisterChildClass(hInst)) return false;

    m_workerW = workerW;
    m_monitorCount = monitorCount;
    for (int i = 0; i < monitorCount; ++i) {
        m_monitors[i] = monitors[i];
    }

    m_targetMonitorMask = ComputeTargetMask(monitorCount, mode, singleMonitor);

    if (swapchainMode == SwapchainMode::Virtual) {
        RECT unionRc{};
        bool first = true;
        for (int i = 0; i < monitorCount; ++i) {
            if ((m_targetMonitorMask & (1u << i)) == 0) continue;
            if (first) {
                unionRc = monitors[i].rcMonitor;
                first = false;
            } else {
                UnionRect(&unionRc, &unionRc, &monitors[i].rcMonitor);
            }
        }
        if (first) return false;

        HWND hwnd = CreateChildForRect(hInst, workerW, unionRc);
        if (!hwnd) return false;

        DesktopTarget& t = m_targets[0];
        t.hwnd = hwnd;
        t.rcScreen = unionRc;
        t.width = unionRc.right - unionRc.left;
        t.height = unionRc.bottom - unionRc.top;
        t.monitorMask = m_targetMonitorMask;
        m_targetCount = 1;
        return true;
    }

    for (int i = 0; i < monitorCount; ++i) {
        if ((m_targetMonitorMask & (1u << i)) == 0) continue;
        const RECT& rc = monitors[i].rcMonitor;
        HWND hwnd = CreateChildForRect(hInst, workerW, rc);
        if (!hwnd) {
            DestroyTargets();
            return false;
        }
        DesktopTarget& t = m_targets[m_targetCount++];
        t.hwnd = hwnd;
        t.rcScreen = rc;
        t.width = rc.right - rc.left;
        t.height = rc.bottom - rc.top;
        t.monitorMask = (1u << i);
    }

    return m_targetCount > 0;
}

void WorkerWHost::DestroyTargets() {
    for (int i = 0; i < m_targetCount; ++i) {
        if (m_targets[i].hwnd) {
            DestroyWindow(m_targets[i].hwnd);
            m_targets[i].hwnd = nullptr;
        }
        m_targets[i] = DesktopTarget{};
    }
    m_targetCount = 0;
    m_targetMonitorMask = 0;
}

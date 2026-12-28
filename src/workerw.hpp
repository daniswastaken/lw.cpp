#pragma once

#include "common.hpp"

struct DesktopTarget {
    HWND hwnd;
    RECT rcScreen;      // Virtual desktop coordinates
    int width;
    int height;
    uint32_t monitorMask; // Bitmask of MonitorEntry indices hosted by this HWND
};

class WorkerWHost {
public:
    bool RegisterChildClass(HINSTANCE hInst);
    HWND FindWorkerW();
    int EnumerateMonitors(MonitorEntry out[MAX_MONITORS]);

    bool CreateTargets(
        HINSTANCE hInst,
        HWND workerW,
        const MonitorEntry monitors[MAX_MONITORS],
        int monitorCount,
        DisplayMode mode,
        int singleMonitor,
        SwapchainMode swapchainMode);

    void DestroyTargets();

    HWND GetWorkerW() const { return m_workerW; }
    int GetMonitorCount() const { return m_monitorCount; }
    const MonitorEntry* GetMonitors() const { return m_monitors; }
    int GetTargetCount() const { return m_targetCount; }
    const DesktopTarget* GetTargets() const { return m_targets; }
    uint32_t GetTargetMonitorMask() const { return m_targetMonitorMask; }

private:
    HWND m_workerW = nullptr;
    bool m_classRegistered = false;
    MonitorEntry m_monitors[MAX_MONITORS]{};
    int m_monitorCount = 0;
    DesktopTarget m_targets[MAX_MONITORS]{};
    int m_targetCount = 0;
    uint32_t m_targetMonitorMask = 0;
};

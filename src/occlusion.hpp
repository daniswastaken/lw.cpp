#pragma once

#include "common.hpp"

class OcclusionTracker {
public:
    bool InstallHooks(HWND mainHwnd);
    void UninstallHooks();

    uint32_t ComputeOccludedMask(const MonitorEntry* monitors, int monitorCount);

private:
    HWINEVENTHOOK m_hookForeground = nullptr;
    HWINEVENTHOOK m_hookMinimize = nullptr;
    HWINEVENTHOOK m_hookLocation = nullptr;
};

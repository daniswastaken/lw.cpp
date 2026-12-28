#include "common.hpp"
#include "workerw.hpp"
#include "renderer.hpp"
#include "decoder.hpp"
#include "occlusion.hpp"
#include "benchmark.hpp"

#include <shellapi.h>
#include <commdlg.h>
#include <wtsapi32.h>
#include <powrprof.h>
#include <objbase.h>

static constexpr WCHAR kMainClassName[] = L"LwCppMain";
static constexpr WCHAR kMutexName[] = L"Local\\LwCpp";

struct AppState {
    HINSTANCE hInst = nullptr;
    HWND mainHwnd = nullptr;
    UINT msgTaskbarCreated = 0;
    HANDLE mutex = nullptr;
    HANDLE frameTimer = nullptr;
    HPOWERNOTIFY powerNotify = nullptr;
    bool wtsRegistered = false;
    bool trayAdded = false;
    bool comInit = false;

    WCHAR savedWallpaper[MAX_PATH]{};

    Config cfg{};
    WorkerWHost host{};
    Renderer renderer{};
    Decoder decoder{};
    OcclusionTracker occlusion{};
    BenchRecorder bench{};
    FloorProbe probe{};

    bool userPaused = false;
    bool sessionLocked = false;
    bool displayOn = true;
    uint32_t occludedMask = 0;
    uint32_t visibleMask = 0;
    bool running = false;
    bool timerArmed = false;
    bool firstPresentTrimDone = false;
    bool deviceHasVideo = false;
    int64_t lastPresentQpc = 0;
    bool exiting = false;
};

static AppState g_app{};
static volatile HWND g_ctrlMainHwnd = nullptr;

static bool ParseNextToken(const WCHAR*& p, WCHAR* out, size_t cap) {
    while (*p == L' ' || *p == L'\t' || *p == L'\r' || *p == L'\n') ++p;
    if (*p == L'\0') return false;

    size_t len = 0;
    bool inQuote = false;
    while (*p != L'\0') {
        if (!inQuote && (*p == L' ' || *p == L'\t' || *p == L'\r' || *p == L'\n')) {
            break;
        }
        if (*p == L'\\') {
            size_t bsCount = 0;
            while (*p == L'\\') {
                ++bsCount;
                ++p;
            }
            if (*p == L'"') {
                for (size_t i = 0; i < bsCount / 2; ++i) {
                    if (len + 1 < cap) out[len++] = L'\\';
                }
                if ((bsCount % 2) == 1) {
                    if (len + 1 < cap) out[len++] = L'"';
                    ++p;
                } else {
                    inQuote = !inQuote;
                    ++p;
                }
            } else {
                for (size_t i = 0; i < bsCount; ++i) {
                    if (len + 1 < cap) out[len++] = L'\\';
                }
            }
            continue;
        }
        if (*p == L'"') {
            inQuote = !inQuote;
            ++p;
            continue;
        }
        if (len + 1 < cap) out[len++] = *p;
        ++p;
    }
    out[len] = L'\0';
    return true;
}

static bool GetAppDataDir(WCHAR outDir[MAX_PATH]) {
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", outDir, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 8) {
        if (outDir[n - 1] != L'\\') {
            wcscat(outDir, L"\\");
        }
        wcscat(outDir, L"lwcpp");
    } else {
        GetModuleFileNameW(nullptr, outDir, MAX_PATH);
        WCHAR* slash = wcsrchr(outDir, L'\\');
        if (slash) *slash = L'\0';
    }
    CreateDirectoryW(outDir, nullptr);
    return outDir[0] != L'\0';
}

static bool GetConfigIniPath(WCHAR outPath[MAX_PATH]) {
    if (!GetAppDataDir(outPath)) return false;
    if (wcslen(outPath) + 12 >= MAX_PATH) return false;
    wcscat(outPath, L"\\config.ini");
    return true;
}

static const WCHAR* ModeToString(DisplayMode mode) {
    if (mode == DisplayMode::Span) return L"span";
    if (mode == DisplayMode::Single) return L"single";
    return L"clone";
}

static DisplayMode StringToMode(const WCHAR* s) {
    if (StrEqualsI(s, L"span")) return DisplayMode::Span;
    if (StrEqualsI(s, L"single")) return DisplayMode::Single;
    return DisplayMode::Clone;
}

static void LoadConfigIni(Config& cfg, bool hasVideo, bool hasMode, bool hasMonitor) {
    WCHAR iniPath[MAX_PATH]{};
    if (!GetConfigIniPath(iniPath)) return;

    if (!hasVideo) {
        GetPrivateProfileStringW(L"lwcpp", L"video", L"", cfg.videoPath, MAX_PATH, iniPath);
    }
    if (!hasMode) {
        WCHAR modeBuf[32]{};
        GetPrivateProfileStringW(L"lwcpp", L"mode", L"clone", modeBuf, 32, iniPath);
        cfg.mode = StringToMode(modeBuf);
    }
    if (!hasMonitor) {
        cfg.singleMonitor = static_cast<int>(GetPrivateProfileIntW(L"lwcpp", L"monitor", 0, iniPath));
    }
}

static void SaveConfigIni(const Config& cfg) {
    WCHAR iniPath[MAX_PATH]{};
    if (!GetConfigIniPath(iniPath)) return;
    WritePrivateProfileStringW(L"lwcpp", L"video", cfg.videoPath, iniPath);
    WritePrivateProfileStringW(L"lwcpp", L"mode", ModeToString(cfg.mode), iniPath);
    WCHAR monBuf[16]{};
    swprintf_s(monBuf, 16, L"%d", cfg.singleMonitor);
    WritePrivateProfileStringW(L"lwcpp", L"monitor", monBuf, iniPath);
}

static constexpr WCHAR kRunRegKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static constexpr WCHAR kRunValueName[] = L"lwcpp";

static bool IsAutoStartEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    LONG rc = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, nullptr, &size);
    RegCloseKey(hKey);
    return (rc == ERROR_SUCCESS) && (type == REG_SZ || type == REG_EXPAND_SZ) && (size > sizeof(WCHAR));
}

static bool SetAutoStartEnabled(bool enable) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegKey, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    LONG rc = ERROR_SUCCESS;
    if (enable) {
        WCHAR exePath[MAX_PATH]{};
        WCHAR quoted[MAX_PATH + 4]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        swprintf_s(quoted, MAX_PATH + 4, L"\"%ls\"", exePath);
        DWORD bytes = static_cast<DWORD>((wcslen(quoted) + 1) * sizeof(WCHAR));
        rc = RegSetValueExW(hKey, kRunValueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(quoted), bytes);
    } else {
        rc = RegDeleteValueW(hKey, kRunValueName);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return rc == ERROR_SUCCESS;
}

static void ParseCommandLine(Config& cfg, bool* outHasVideo) {
    cfg.videoPath[0] = L'\0';
    CopyWide(cfg.benchOut, MAX_PATH, L"bench_results.csv");
    CopyWide(cfg.probeOut, MAX_PATH, L"floor_probe.txt");
    cfg.mode = DisplayMode::Clone;
    cfg.swapchainMode = SwapchainMode::PerMonitor;
    cfg.singleMonitor = 0;
    cfg.fpsCap = 0;
    cfg.benchSeconds = 0;
    cfg.tier = 2;
    cfg.floorProbe = false;
    cfg.noTray = false;
    cfg.noThreadOpt = true;
    cfg.minOutputSamples = true;
    cfg.allowMp4 = false;
    cfg.exitOnly = false;

    bool hasVideo = false;
    bool hasMode = false;
    bool hasMonitor = false;

    const WCHAR* p = GetCommandLineW();
    WCHAR tok[MAX_PATH]{};
    // Skip argv[0]
    ParseNextToken(p, tok, MAX_PATH);

    while (ParseNextToken(p, tok, MAX_PATH)) {
        if (StrEqualsI(tok, L"--video")) {
            if (ParseNextToken(p, cfg.videoPath, MAX_PATH)) hasVideo = true;
        } else if (StrEqualsI(tok, L"--mode")) {
            WCHAR val[32]{};
            if (ParseNextToken(p, val, 32)) {
                cfg.mode = StringToMode(val);
                hasMode = true;
            }
        } else if (StrEqualsI(tok, L"--swapchain")) {
            WCHAR val[32]{};
            if (ParseNextToken(p, val, 32)) {
                if (StrEqualsI(val, L"virtual")) cfg.swapchainMode = SwapchainMode::Virtual;
                else cfg.swapchainMode = SwapchainMode::PerMonitor;
            }
        } else if (StrEqualsI(tok, L"--monitor")) {
            WCHAR val[32]{};
            if (ParseNextToken(p, val, 32)) {
                cfg.singleMonitor = _wtoi(val);
                hasMonitor = true;
            }
        } else if (StrEqualsI(tok, L"--fps")) {
            WCHAR val[32]{};
            if (ParseNextToken(p, val, 32)) cfg.fpsCap = _wtoi(val);
        } else if (StrEqualsI(tok, L"--bench")) {
            WCHAR val[32]{};
            if (ParseNextToken(p, val, 32)) cfg.benchSeconds = _wtoi(val);
        } else if (StrEqualsI(tok, L"--bench-out")) {
            ParseNextToken(p, cfg.benchOut, MAX_PATH);
        } else if (StrEqualsI(tok, L"--probe-out")) {
            ParseNextToken(p, cfg.probeOut, MAX_PATH);
        } else if (StrEqualsI(tok, L"--tier")) {
            WCHAR val[32]{};
            if (ParseNextToken(p, val, 32)) {
                cfg.tier = _wtoi(val);
                if (cfg.tier < 1) cfg.tier = 1;
            }
        } else if (StrEqualsI(tok, L"--floor-probe")) {
            cfg.floorProbe = true;
        } else if (StrEqualsI(tok, L"--no-tray")) {
            cfg.noTray = true;
        } else if (StrEqualsI(tok, L"--devflag-nothreadopt")) {
            cfg.noThreadOpt = true;
        } else if (StrEqualsI(tok, L"--allow-threadopt")) {
            cfg.noThreadOpt = false;
        } else if (StrEqualsI(tok, L"--no-min-output-samples")) {
            cfg.minOutputSamples = false;
        } else if (StrEqualsI(tok, L"--allow-mp4")) {
            cfg.allowMp4 = true;
        } else if (StrEqualsI(tok, L"--exit")) {
            cfg.exitOnly = true;
        }
    }

    if (!cfg.exitOnly && !cfg.floorProbe && cfg.benchSeconds == 0) {
        LoadConfigIni(cfg, hasVideo, hasMode, hasMonitor);
    }
    if (outHasVideo) *outHasVideo = hasVideo;
}

static BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlType) {
    if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_BREAK_EVENT || ctrlType == CTRL_CLOSE_EVENT) {
        HWND hwnd = g_ctrlMainHwnd;
        if (hwnd) {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
        return TRUE;
    }
    return FALSE;
}

static void ArmFrameTimerRelativeQpc(int64_t dueQpc) {
    if (!g_app.frameTimer) return;
    const int64_t now = QpcNow();
    int64_t deltaHns = 0;
    if (dueQpc > now) {
        deltaHns = QpcToHns(dueQpc - now);
        if (deltaHns < 1000) deltaHns = 1000; // at least 0.1 ms
    }
    LARGE_INTEGER li{};
    li.QuadPart = -deltaHns;
    SetWaitableTimer(g_app.frameTimer, &li, 0, nullptr, nullptr, FALSE);
    g_app.timerArmed = true;
}

static void DisarmFrameTimer() {
    if (g_app.frameTimer && g_app.timerArmed) {
        CancelWaitableTimer(g_app.frameTimer);
        g_app.timerArmed = false;
    }
}

static void TrimProcessWorkingSet() {
    if (g_app.cfg.tier >= 2) {
        SetProcessWorkingSetSizeEx(
            GetCurrentProcess(),
            static_cast<SIZE_T>(-1),
            static_cast<SIZE_T>(-1),
            0);
    }
}

static void AddTrayIcon() {
    if (g_app.cfg.noTray || !g_app.mainHwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_app.mainHwnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_WZ_TRAY;
    nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    CopyWide(nid.szTip, sizeof(nid.szTip) / sizeof(nid.szTip[0]), L"lw.cpp");
    if (Shell_NotifyIconW(NIM_ADD, &nid)) {
        g_app.trayAdded = true;
    }
}

static void RemoveTrayIcon() {
    if (!g_app.trayAdded || !g_app.mainHwnd) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_app.mainHwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    g_app.trayAdded = false;
}

static void RecomputeOcclusion() {
    g_app.occludedMask = g_app.occlusion.ComputeOccludedMask(
        g_app.host.GetMonitors(), g_app.host.GetMonitorCount());
    g_app.visibleMask = g_app.host.GetTargetMonitorMask() & ~g_app.occludedMask;
}

static void UpdateRunState() {
    const bool shouldRun =
        (g_app.decoder.GetKind() != SourceKind::None) &&
        !g_app.userPaused &&
        !g_app.sessionLocked &&
        g_app.displayOn &&
        (g_app.visibleMask != 0);

    if (shouldRun == g_app.running) return;
    g_app.running = shouldRun;

    if (!shouldRun) {
        DisarmFrameTimer();
        g_app.renderer.FlushAndClear();
        g_app.renderer.Trim();
        TrimProcessWorkingSet();
    } else {
        g_app.renderer.BindStaticState();
        const int64_t now = QpcNow();
        g_app.decoder.RebaseClock(now);
        ArmFrameTimerRelativeQpc(now);
    }
}

static bool RebuildDisplayTargets() {
    DisarmFrameTimer();
    const bool wasRunning = g_app.running;
    g_app.running = false;

    g_app.renderer.FlushAndClear();
    g_app.renderer.ReleaseSwapTargets();
    g_app.host.DestroyTargets();

    HWND workerW = g_app.host.FindWorkerW();
    MonitorEntry mons[MAX_MONITORS]{};
    int monCount = g_app.host.EnumerateMonitors(mons);
    if (!workerW || monCount <= 0) {
        return false;
    }

    if (!g_app.host.CreateTargets(
            g_app.hInst,
            workerW,
            mons,
            monCount,
            g_app.cfg.mode,
            g_app.cfg.singleMonitor,
            g_app.cfg.swapchainMode)) {
        return false;
    }

    if (!g_app.renderer.CreateSwapTargets(
            g_app.host.GetTargets(),
            g_app.host.GetTargetCount(),
            g_app.host.GetMonitors(),
            g_app.host.GetMonitorCount(),
            g_app.cfg.mode,
            g_app.cfg.tier)) {
        return false;
    }

    g_app.renderer.FlushAndClear();
    g_app.renderer.Trim();
    TrimProcessWorkingSet();
    g_app.renderer.BindStaticState();

    RecomputeOcclusion();
    UpdateRunState();
    if (wasRunning && !g_app.running) {
        // Already trimmed
    }
    return true;
}

static bool FileExistsW(const WCHAR* path) {
    if (!path || path[0] == L'\0') return false;
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

static bool EnsureWzvForInput(const WCHAR* inputPath, WCHAR outPath[MAX_PATH]) {
    if (!inputPath || inputPath[0] == L'\0') return false;
    if (g_app.cfg.allowMp4 || EndsWithI(inputPath, L".wzv")) {
        CopyWide(outPath, MAX_PATH, inputPath);
        return true;
    }

    int targetW = GetSystemMetrics(SM_CXSCREEN);
    int targetH = GetSystemMetrics(SM_CYSCREEN);
    if (targetW <= 0 || targetH <= 0) {
        targetW = 1366;
        targetH = 768;
    }
    if (g_app.cfg.mode == DisplayMode::Span) {
        int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (vw > 0 && vh > 0) {
            targetW = vw;
            targetH = vh;
        }
    }
    // Round UP to a multiple of 4 for BC1 4x4 blocks
    targetW = (targetW + 3) & ~3;
    targetH = (targetH + 3) & ~3;
    const int fps = (g_app.cfg.fpsCap > 0) ? g_app.cfg.fpsCap : 30;

    // Extract file stem from inputPath
    const WCHAR* base = inputPath;
    for (const WCHAR* s = inputPath; *s; ++s) {
        if (*s == L'\\' || *s == L'/') base = s + 1;
    }
    WCHAR stem[MAX_PATH]{};
    CopyWide(stem, MAX_PATH, base);
    WCHAR* dot = wcsrchr(stem, L'.');
    if (dot) *dot = L'\0';

    // Cache under %LOCALAPPDATA%\lwcpp\cache\<stem>_<W>x<H>_<fps>fps.wzv
    WCHAR cacheDir[MAX_PATH]{};
    if (!GetAppDataDir(cacheDir) || wcslen(cacheDir) + 8 >= MAX_PATH) {
        return false;
    }
    wcscat(cacheDir, L"\\cache");
    CreateDirectoryW(cacheDir, nullptr);

    int written = swprintf_s(outPath, MAX_PATH, L"%ls\\%ls_%dx%d_%dfps.wzv", cacheDir, stem, targetW, targetH, fps);
    if (written <= 0 || written >= MAX_PATH) return false;

    if (FileExistsW(outPath)) {
        return true;
    }

    // Locate wzpack.exe alongside lwcpp.exe
    WCHAR wzpackPath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, wzpackPath, MAX_PATH);
    WCHAR* lastSlash = wcsrchr(wzpackPath, L'\\');
    if (lastSlash) {
        *(lastSlash + 1) = L'\0';
        if (wcslen(wzpackPath) + 11 < MAX_PATH) {
            wcscat(wzpackPath, L"wzpack.exe");
        }
    }
    if (!FileExistsW(wzpackPath)) {
        return false;
    }

    // Locate ffmpeg.exe next to lwcpp.exe, on PATH, or in the local tools path
    WCHAR ffmpegPath[MAX_PATH]{};
    {
        WCHAR exeDir[MAX_PATH]{};
        DWORD len = GetModuleFileNameW(nullptr, exeDir, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            WCHAR* slash = wcsrchr(exeDir, L'\\');
            if (slash) {
                slash[1] = L'\0';
                swprintf_s(ffmpegPath, L"%lsffmpeg.exe", exeDir);
            }
        }
    }
    if (ffmpegPath[0] == L'\0' || !FileExistsW(ffmpegPath)) {
        if (SearchPathW(nullptr, L"ffmpeg.exe", nullptr, MAX_PATH, ffmpegPath, nullptr) == 0) {
            CopyWide(ffmpegPath, MAX_PATH, L"C:\\tools\\ffmpeg\\ffmpeg-9.1-essentials_build\\bin\\ffmpeg.exe");
        }
    }
    if (!FileExistsW(ffmpegPath)) {
        return false;
    }

    WCHAR cmdLine[2048]{};
    swprintf_s(
        cmdLine,
        sizeof(cmdLine) / sizeof(cmdLine[0]),
        L"cmd.exe /c \"\"%ls\" -v error -i \"%ls\" -vf \"scale=%d:%d:force_original_aspect_ratio=increase,crop=%d:%d,fps=%d,format=rgba\" -an -sn -dn -f rawvideo -pix_fmt rgba - | \"%ls\" --width %d --height %d --fps %d --out \"%ls\"\"",
        ffmpegPath, inputPath,
        targetW, targetH, targetW, targetH, fps,
        wzpackPath, targetW, targetH, fps, outPath);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmdLine, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    return (exitCode == 0) && FileExistsW(outPath);
}

static bool OpenVideoSource(const WCHAR* path) {
    if (!path || path[0] == L'\0') return false;
    const SourceKind kind = DetectSourceKind(path);
    const bool minOut = (g_app.cfg.tier >= 2) && g_app.cfg.minOutputSamples;

    bool uvChanged = false;
    if (!g_app.decoder.Open(path, kind, g_app.renderer, minOut, &uvChanged)) {
        return false;
    }
    if (uvChanged) {
        g_app.renderer.UpdateMonitorUvBuffers(
            g_app.host.GetTargets(),
            g_app.host.GetTargetCount(),
            g_app.host.GetMonitors(),
            g_app.host.GetMonitorCount(),
            g_app.cfg.mode);
    }
    g_app.renderer.BindStaticState();
    CopyWide(g_app.cfg.videoPath, MAX_PATH, path);
    g_app.firstPresentTrimDone = false;
    g_app.lastPresentQpc = 0;
    return true;
}

static void RenderTick() {
    if (!g_app.running || g_app.decoder.GetKind() == SourceKind::None) return;

    const int64_t now = QpcNow();
    bool allowPresent = true;
    if (g_app.cfg.fpsCap > 0 && g_app.lastPresentQpc > 0) {
        const int64_t minTicks = QpcFreq() / static_cast<int64_t>(g_app.cfg.fpsCap);
        if (now - g_app.lastPresentQpc < minTicks) {
            allowPresent = false;
        }
    }

    if (allowPresent) {
        FramePresentStats stats{};
        g_app.renderer.Render(g_app.visibleMask, &stats);
        g_app.bench.AccumulatePresent(stats);
        if (stats.framesPresented > 0) {
            g_app.lastPresentQpc = now;
            if (!g_app.firstPresentTrimDone && g_app.cfg.tier >= 2) {
                g_app.firstPresentTrimDone = true;
                g_app.renderer.Trim();
                TrimProcessWorkingSet();
                g_app.renderer.BindStaticState();
            }
        }
    }

    double decodeMs = 0.0;
    bool uvChanged = false;
    const bool ok = g_app.decoder.ReadNext(g_app.renderer, &decodeMs, &uvChanged);
    g_app.bench.AccumulateDecode(decodeMs);

    if (uvChanged) {
        g_app.renderer.UpdateMonitorUvBuffers(
            g_app.host.GetTargets(),
            g_app.host.GetTargetCount(),
            g_app.host.GetMonitors(),
            g_app.host.GetMonitorCount(),
            g_app.cfg.mode);
        g_app.renderer.BindStaticState();
    }

    if (!ok) {
        g_app.running = false;
        return;
    }

    const int64_t dueQpc = g_app.decoder.GetNextDueQpc(QpcNow());
    ArmFrameTimerRelativeQpc(dueQpc);
}

static void PumpSleepMs(DWORD ms) {
    const int64_t end = QpcNow() + HnsToQpc(static_cast<int64_t>(ms) * 10000LL);
    for (;;) {
        const int64_t now = QpcNow();
        if (now >= end) break;
        DWORD remainMs = static_cast<DWORD>(QpcTicksToMs(end - now));
        if (remainMs == 0) remainMs = 1;
        DWORD n = g_app.timerArmed ? 1u : 0u;
        HANDLE handles[1] = { g_app.frameTimer };
        DWORD r = MsgWaitForMultipleObjectsEx(n, handles, remainMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (n && r == WAIT_OBJECT_0) {
            g_app.timerArmed = false;
            RenderTick();
        }
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                g_app.exiting = true;
                return;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}

static void ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    HMENU modeMenu = CreatePopupMenu();
    AppendMenuW(modeMenu, MF_STRING, IDM_TRAY_MODE_CLONE, L"Clone All");
    AppendMenuW(modeMenu, MF_STRING, IDM_TRAY_MODE_SPAN, L"Span Across");
    AppendMenuW(modeMenu, MF_STRING, IDM_TRAY_MODE_SINGLE, L"Primary Only");
    UINT activeModeId = IDM_TRAY_MODE_CLONE;
    if (g_app.cfg.mode == DisplayMode::Span) activeModeId = IDM_TRAY_MODE_SPAN;
    else if (g_app.cfg.mode == DisplayMode::Single) activeModeId = IDM_TRAY_MODE_SINGLE;
    CheckMenuRadioItem(modeMenu, IDM_TRAY_MODE_CLONE, IDM_TRAY_MODE_SINGLE, activeModeId, MF_BYCOMMAND);

    AppendMenuW(menu, MF_STRING | (g_app.userPaused ? MF_CHECKED : 0), IDM_TRAY_PAUSE, L"Pause / Resume");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(modeMenu), L"Display Mode");
    AppendMenuW(menu, MF_STRING, IDM_TRAY_SELECT_VIDEO, L"Select Wallpaper...");
    AppendMenuW(menu, MF_STRING | (IsAutoStartEnabled() ? MF_CHECKED : 0), IDM_TRAY_AUTOSTART, L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, L"Exit");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(g_app.mainHwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, g_app.mainHwnd, nullptr);
    PostMessageW(g_app.mainHwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

static void HandleSelectVideo() {
    WCHAR path[MAX_PATH]{};
    CopyWide(path, MAX_PATH, g_app.cfg.videoPath);

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_app.mainHwnd;
    ofn.lpstrFilter = L"Video (*.mp4;*.wzv)\0*.mp4;*.wzv\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetOpenFileNameW(&ofn)) {
        DisarmFrameTimer();
        g_app.running = false;
        WCHAR resolvedPath[MAX_PATH]{};
        if (!EnsureWzvForInput(path, resolvedPath)) {
            return;
        }
        const SourceKind newKind = DetectSourceKind(resolvedPath);
        if (newKind == SourceKind::MediaFoundation && !g_app.deviceHasVideo) {
            g_app.decoder.Close();
            g_app.renderer.Shutdown();
            if (!g_app.renderer.InitDevice(true, g_app.cfg.noThreadOpt, true)) {
                return;
            }
            g_app.deviceHasVideo = true;
            if (!RebuildDisplayTargets()) {
                return;
            }
        }
        if (OpenVideoSource(resolvedPath)) {
            SaveConfigIni(g_app.cfg);
            UpdateRunState();
        }
    }
}

static const char* CurrentDecodeLabel() {
    if (g_app.decoder.GetKind() == SourceKind::WzvBc1) return "WZV_BC1";
    if (g_app.decoder.IsSoftwareDecode()) return "SW_DECODE";
    if (g_app.decoder.GetKind() == SourceKind::MediaFoundation) return "HW_DECODE";
    return "NONE";
}

static void Teardown();

static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_app.msgTaskbarCreated != 0 && msg == g_app.msgTaskbarCreated) {
        if (!g_app.cfg.noTray) {
            g_app.trayAdded = false;
            AddTrayIcon();
        }
        RebuildDisplayTargets();
        return 0;
    }

    switch (msg) {
    case WM_DISPLAYCHANGE:
        SetTimer(hwnd, ID_TIMER_DISPLAY_CHANGE, 500, nullptr);
        return 0;

    case WM_SETTINGCHANGE:
        if (wParam == SPI_SETWORKAREA) {
            SetTimer(hwnd, ID_TIMER_DISPLAY_CHANGE, 500, nullptr);
        }
        return 0;

    case WM_TIMER:
        if (wParam == ID_TIMER_DISPLAY_CHANGE) {
            KillTimer(hwnd, ID_TIMER_DISPLAY_CHANGE);
            RebuildDisplayTargets();
        } else if (wParam == ID_TIMER_OCCLUSION) {
            KillTimer(hwnd, ID_TIMER_OCCLUSION);
            RecomputeOcclusion();
            UpdateRunState();
        } else if (wParam == ID_TIMER_BENCH) {
            if (g_app.bench.IsActive()) {
                bool done = g_app.bench.Tick(
                    g_app.host.GetMonitorCount(),
                    g_app.host.GetTargetMonitorMask(),
                    g_app.visibleMask,
                    g_app.decoder.IsSoftwareDecode());
                if (done) {
                    KillTimer(hwnd, ID_TIMER_BENCH);
                    g_app.bench.WriteOutputs(CurrentDecodeLabel(), g_app.cfg.tier, g_app.cfg);
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                }
            }
        }
        return 0;

    case WM_WTSSESSION_CHANGE:
        if (wParam == WTS_SESSION_LOCK) {
            g_app.sessionLocked = true;
            UpdateRunState();
        } else if (wParam == WTS_SESSION_UNLOCK) {
            g_app.sessionLocked = false;
            UpdateRunState();
        }
        return 0;

    case WM_POWERBROADCAST:
        if (wParam == PBT_POWERSETTINGCHANGE && lParam != 0) {
            const auto* ps = reinterpret_cast<const POWERBROADCAST_SETTING*>(lParam);
            if (IsEqualGUID(ps->PowerSetting, GUID_CONSOLE_DISPLAY_STATE) && ps->DataLength >= sizeof(DWORD)) {
                const DWORD state = *reinterpret_cast<const DWORD*>(ps->Data);
                g_app.displayOn = (state != 0);
                UpdateRunState();
            }
        }
        return TRUE;

    case WM_WZ_TRAY:
        if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
            ShowTrayMenu();
        }
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDM_TRAY_PAUSE:
            g_app.userPaused = !g_app.userPaused;
            UpdateRunState();
            break;
        case IDM_TRAY_MODE_CLONE:
            g_app.cfg.mode = DisplayMode::Clone;
            SaveConfigIni(g_app.cfg);
            RebuildDisplayTargets();
            break;
        case IDM_TRAY_MODE_SPAN:
            g_app.cfg.mode = DisplayMode::Span;
            SaveConfigIni(g_app.cfg);
            RebuildDisplayTargets();
            break;
        case IDM_TRAY_MODE_SINGLE:
            g_app.cfg.mode = DisplayMode::Single;
            g_app.cfg.singleMonitor = 0;
            SaveConfigIni(g_app.cfg);
            RebuildDisplayTargets();
            break;
        case IDM_TRAY_SELECT_VIDEO:
            HandleSelectVideo();
            break;
        case IDM_TRAY_AUTOSTART:
            SetAutoStartEnabled(!IsAutoStartEnabled());
            break;
        case IDM_TRAY_EXIT:
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            break;
        }
        return 0;

    case WM_QUERYENDSESSION:
        return TRUE;

    case WM_ENDSESSION:
        if (wParam) {
            Teardown();
            ExitProcess(0);
        }
        return 0;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        g_app.exiting = true;
        PostQuitMessage(0);
        return 0;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

static bool CreateMainWindow(HINSTANCE hInst) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = kMainClassName;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    g_app.mainHwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        kMainClassName,
        L"lw.cpp",
        WS_POPUP,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        hInst,
        nullptr);
    g_ctrlMainHwnd = g_app.mainHwnd;
    return g_app.mainHwnd != nullptr;
}

static void Teardown() {
    DisarmFrameTimer();
    g_app.running = false;
    g_app.occlusion.UninstallHooks();

    if (g_app.mainHwnd) {
        KillTimer(g_app.mainHwnd, ID_TIMER_DISPLAY_CHANGE);
        KillTimer(g_app.mainHwnd, ID_TIMER_OCCLUSION);
        KillTimer(g_app.mainHwnd, ID_TIMER_BENCH);
    }

    if (g_app.powerNotify) {
        UnregisterPowerSettingNotification(g_app.powerNotify);
        g_app.powerNotify = nullptr;
    }
    if (g_app.wtsRegistered && g_app.mainHwnd) {
        WTSUnRegisterSessionNotification(g_app.mainHwnd);
        g_app.wtsRegistered = false;
    }

    g_app.decoder.Close();
    g_app.renderer.Shutdown();
    g_app.host.DestroyTargets();
    RemoveTrayIcon();

    if (g_app.mainHwnd) {
        DestroyWindow(g_app.mainHwnd);
        g_app.mainHwnd = nullptr;
        g_ctrlMainHwnd = nullptr;
    }

    if (g_app.frameTimer) {
        CloseHandle(g_app.frameTimer);
        g_app.frameTimer = nullptr;
    }

    // Deviation from PRD: restore the exact saved wallpaper path instead of nullptr
    // so Windows does not fall back to the default system wallpaper.
    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, g_app.savedWallpaper, SPIF_SENDCHANGE);

    g_app.decoder.ShutdownMfIfStarted();
    g_app.bench.Reset();
    g_app.probe.End();

    if (g_app.comInit) {
        CoUninitialize();
        g_app.comInit = false;
    }
    if (g_app.mutex) {
        CloseHandle(g_app.mutex);
        g_app.mutex = nullptr;
    }
}

static int RunFloorProbe() {
    g_app.probe.Begin(g_app.cfg.probeOut);
    PumpSleepMs(2000);
    g_app.probe.RecordStage("S0_START", "process start");

    if (!CreateMainWindow(g_app.hInst)) return 1;
    HWND workerW = g_app.host.FindWorkerW();
    MonitorEntry mons[MAX_MONITORS]{};
    int monCount = g_app.host.EnumerateMonitors(mons);
    if (!workerW || monCount <= 0) return 1;

    if (!g_app.host.CreateTargets(
            g_app.hInst, workerW, mons, monCount,
            g_app.cfg.mode, g_app.cfg.singleMonitor, g_app.cfg.swapchainMode)) {
        return 1;
    }
    PumpSleepMs(2000);
    g_app.probe.RecordStage("F0_WIN32", "main window + WorkerW + child HWNDs");

    if (g_app.cfg.videoPath[0] != L'\0') {
        WCHAR resolved[MAX_PATH]{};
        if (!EnsureWzvForInput(g_app.cfg.videoPath, resolved)) {
            return 1;
        }
        CopyWide(g_app.cfg.videoPath, MAX_PATH, resolved);
    }

    const SourceKind kind = DetectSourceKind(g_app.cfg.videoPath);
    const bool needVideo = (kind == SourceKind::MediaFoundation);
    if (!g_app.renderer.InitDevice(needVideo, g_app.cfg.noThreadOpt, needVideo)) {
        return 1;
    }
    g_app.deviceHasVideo = needVideo;
    if (!g_app.renderer.CreatePipelineObjects()) {
        return 1;
    }
    PumpSleepMs(2000);
    g_app.probe.RecordStage("F1_D3D11", needVideo ? "D3D11 device (VIDEO_SUPPORT) + factory + shaders" : "D3D11 device (no VIDEO_SUPPORT) + factory + shaders");

    const int tc = g_app.host.GetTargetCount();
    const DesktopTarget* targets = g_app.host.GetTargets();
    if (tc >= 1) {
        if (!g_app.renderer.CreateSwapTargetSingle(targets[0], g_app.cfg.tier)) return 1;
        g_app.renderer.ClearTargetAndPresent(0, 0.05f, 0.08f, 0.12f);
        PumpSleepMs(2000);
        g_app.probe.RecordStage("F1A_SWAPCHAIN1", "1st swapchain + clear + present");
    }
    if (tc >= 2) {
        if (!g_app.renderer.CreateSwapTargetSingle(targets[1], g_app.cfg.tier)) return 1;
        g_app.renderer.ClearTargetAndPresent(1, 0.05f, 0.08f, 0.12f);
        PumpSleepMs(2000);
        g_app.probe.RecordStage("F1B_SWAPCHAIN2", "2nd swapchain + clear + present");
    }
    g_app.renderer.ConfigureMonitorSlots(targets, tc, g_app.host.GetMonitors(), monCount, g_app.cfg.mode);

    if (g_app.cfg.videoPath[0] != L'\0') {
        if (!OpenVideoSource(g_app.cfg.videoPath)) {
            char note[160];
            snprintf(note, sizeof(note), "failed step=%s hr=0x%08lx",
                g_app.decoder.GetLastErrorStep(),
                static_cast<unsigned long>(g_app.decoder.GetLastHr()));
            g_app.probe.RecordStage("F2_DECODER_FAIL", note);
            g_app.probe.WriteFinalReport(CurrentDecodeLabel(), g_app.cfg);
            return 1;
        }
        RecomputeOcclusion();
        g_app.renderer.Render(g_app.host.GetTargetMonitorMask(), nullptr);
        if (g_app.cfg.tier >= 2) {
            g_app.renderer.Trim();
            TrimProcessWorkingSet();
            g_app.renderer.BindStaticState();
        }
        PumpSleepMs(2000);
        g_app.probe.RecordStage("F2_DECODER",
            g_app.decoder.IsSoftwareDecode() ? "SW_DECODE + first frame presented"
            : (kind == SourceKind::WzvBc1 ? "WZV_BC1 + first frame presented" : "HW_DECODE (MF DXGI) + first frame presented"));

        g_app.running = true;
        g_app.decoder.RebaseClock(QpcNow());
        ArmFrameTimerRelativeQpc(QpcNow());
        PumpSleepMs(10000);
        g_app.probe.RecordStage("F3_PLAYING_10S", "after 10s playback");
    }

    g_app.probe.WriteFinalReport(CurrentDecodeLabel(), g_app.cfg);
    return 0;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    bool hasVideoArg = false;
    ParseCommandLine(g_app.cfg, &hasVideoArg);
    if (g_app.cfg.exitOnly) {
        HWND existing = FindWindowW(kMainClassName, nullptr);
        if (existing) {
            PostMessageW(existing, WM_CLOSE, 0, 0);
        }
        return 0;
    }

    g_app.hInst = hInst;
    g_app.mutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (!g_app.mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (g_app.mutex) CloseHandle(g_app.mutex);
        return 1;
    }

    if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
        g_app.comInit = true;
    }

    SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, g_app.savedWallpaper, 0);
    g_app.msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);

    g_app.frameTimer = CreateWaitableTimerExW(
        nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!g_app.frameTimer) {
        g_app.frameTimer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    }

    if (g_app.cfg.floorProbe) {
        int rc = RunFloorProbe();
        Teardown();
        return rc;
    }

    if (!CreateMainWindow(hInst)) {
        Teardown();
        return 1;
    }

    g_app.wtsRegistered = (WTSRegisterSessionNotification(g_app.mainHwnd, NOTIFY_FOR_THIS_SESSION) == TRUE);
    g_app.powerNotify = RegisterPowerSettingNotification(
        g_app.mainHwnd, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);

    AddTrayIcon();

    if (g_app.cfg.videoPath[0] != L'\0') {
        WCHAR resolved[MAX_PATH]{};
        if (!EnsureWzvForInput(g_app.cfg.videoPath, resolved)) {
            return 1;
        }
        CopyWide(g_app.cfg.videoPath, MAX_PATH, resolved);
    }

    const SourceKind initKind = DetectSourceKind(g_app.cfg.videoPath);
    const bool needVideo = (initKind == SourceKind::MediaFoundation);
    if (!g_app.renderer.InitDevice(needVideo, g_app.cfg.noThreadOpt, needVideo)) {
        Teardown();
        return 1;
    }
    g_app.deviceHasVideo = needVideo;

    HWND workerW = g_app.host.FindWorkerW();
    MonitorEntry mons[MAX_MONITORS]{};
    int monCount = g_app.host.EnumerateMonitors(mons);
    if (!workerW || monCount <= 0) {
        Teardown();
        return 1;
    }

    if (!g_app.host.CreateTargets(
            hInst, workerW, mons, monCount,
            g_app.cfg.mode, g_app.cfg.singleMonitor, g_app.cfg.swapchainMode)) {
        Teardown();
        return 1;
    }

    if (!g_app.renderer.CreateSwapTargets(
            g_app.host.GetTargets(),
            g_app.host.GetTargetCount(),
            g_app.host.GetMonitors(),
            g_app.host.GetMonitorCount(),
            g_app.cfg.mode,
            g_app.cfg.tier)) {
        Teardown();
        return 1;
    }

    g_app.occlusion.InstallHooks(g_app.mainHwnd);

    if (g_app.cfg.videoPath[0] != L'\0') {
        if (!OpenVideoSource(g_app.cfg.videoPath)) {
            Teardown();
            return 1;
        }
        if (hasVideoArg && !g_app.cfg.floorProbe && g_app.cfg.benchSeconds == 0) {
            SaveConfigIni(g_app.cfg);
        }
    }

    RecomputeOcclusion();
    UpdateRunState();

    if (g_app.cfg.benchSeconds > 0) {
        g_app.bench.Start(g_app.cfg.benchSeconds, g_app.cfg.benchOut);
        SetTimer(g_app.mainHwnd, ID_TIMER_BENCH, 1000, nullptr);
    }

    for (;;) {
        const DWORD n = g_app.timerArmed ? 1u : 0u;
        HANDLE handles[1] = { g_app.frameTimer };
        const DWORD r = MsgWaitForMultipleObjectsEx(n, handles, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (n && r == WAIT_OBJECT_0) {
            g_app.timerArmed = false;
            RenderTick();
        }
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                Teardown();
                return 0;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (g_app.exiting) {
            Teardown();
            return 0;
        }
    }
}

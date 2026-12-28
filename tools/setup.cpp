// lwcpp-setup.exe — Single-file per-user Windows installer for lw.cpp
// Extracts embedded payloads to %LOCALAPPDATA%\lwcpp, always enables logon
// autostart, creates a Start Menu shortcut, registers an Uninstall entry,
// auto-downloads portable ffmpeg.exe if missing, opens a native file picker
// on first install so the user just picks an .mp4/.wzv, and launches lwcpp.exe.
// Supports /S (silent) and /NO_LAUNCH.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <objbase.h>
#include <tlhelp32.h>
#include <shellapi.h>

#include <cwchar>

#define IDR_LWCPP_EXE     101
#define IDR_WZPACK_EXE    102
#define IDR_README_MD     103
#define IDR_LICENSE       104
#define IDR_PREPARE_PS1   105
#define IDR_UNINSTALL_PS1 106

static bool FileExistsW(const wchar_t* path) {
    DWORD attr = GetFileAttributesW(path);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static bool ExtractResourceToFile(HMODULE hMod, int resId, const wchar_t* outPath) {
    HRSRC hRes = FindResourceW(hMod, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!hRes) return false;

    HGLOBAL hData = LoadResource(hMod, hRes);
    if (!hData) return false;

    DWORD size = SizeofResource(hMod, hRes);
    const void* ptr = LockResource(hData);
    if (!ptr || size == 0) return false;

    HANDLE hFile = CreateFileW(
        outPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    DWORD written = 0;
    BOOL ok = WriteFile(hFile, ptr, size, &written, nullptr);
    CloseHandle(hFile);
    return ok && written == size;
}

static bool EnsureDir(const wchar_t* path) {
    if (CreateDirectoryW(path, nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

static void StopRunningLwCpp(const wchar_t* installedExe) {
    if (FileExistsW(installedExe)) {
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        wchar_t cmd[MAX_PATH * 2]{};
        swprintf_s(cmd, L"\"%s\" --exit", installedExe);
        if (CreateProcessW(installedExe, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 10000);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"lwcpp.exe") == 0) {
                HANDLE hProc = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                if (hProc) {
                    if (WaitForSingleObject(hProc, 3000) == WAIT_TIMEOUT) {
                        TerminateProcess(hProc, 0);
                    }
                    CloseHandle(hProc);
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

static bool HasFfmpeg(const wchar_t* installDir) {
    wchar_t localFfmpeg[MAX_PATH]{};
    swprintf_s(localFfmpeg, L"%s\\ffmpeg.exe", installDir);
    if (FileExistsW(localFfmpeg)) return true;

    wchar_t found[MAX_PATH]{};
    if (SearchPathW(nullptr, L"ffmpeg.exe", nullptr, MAX_PATH, found, nullptr) > 0) {
        return true;
    }

    return FileExistsW(L"C:\\tools\\ffmpeg\\ffmpeg-9.1-essentials_build\\bin\\ffmpeg.exe");
}

static bool DownloadPortableFfmpeg(const wchar_t* installDir) {
    // Download official Windows essentials ffmpeg build and extract only bin\ffmpeg.exe
    wchar_t cmd[2048]{};
    swprintf_s(
        cmd,
        L"powershell.exe -NoProfile -ExecutionPolicy Bypass -Command \""
        L"$ErrorActionPreference='Stop'; "
        L"$ProgressPreference='SilentlyContinue'; "
        L"$zip=Join-Path $env:TEMP 'lwcpp_ffmpeg.zip'; "
        L"$dir=Join-Path $env:TEMP 'lwcpp_ffmpeg_extract'; "
        L"Write-Host 'Downloading ffmpeg (one-time setup for MP4 conversion)...'; "
        L"Invoke-WebRequest -Uri 'https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip' -OutFile $zip -UseBasicParsing; "
        L"Remove-Item -Recurse -Force $dir -ErrorAction SilentlyContinue; "
        L"Write-Host 'Extracting ffmpeg.exe...'; "
        L"Expand-Archive -Path $zip -DestinationPath $dir -Force; "
        L"$bin=Get-ChildItem -Path $dir -Recurse -Filter 'ffmpeg.exe' | Select-Object -First 1; "
        L"if (-not $bin) { throw 'ffmpeg.exe not found in archive'; } "
        L"Copy-Item -LiteralPath $bin.FullName -Destination '%s\\ffmpeg.exe' -Force; "
        L"Remove-Item -Recurse -Force $zip,$dir -ErrorAction SilentlyContinue; "
        L"Write-Host 'Done!'\"",
        installDir);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        return false;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    wchar_t outExe[MAX_PATH]{};
    swprintf_s(outExe, L"%s\\ffmpeg.exe", installDir);
    return (exitCode == 0) && FileExistsW(outExe);
}

static bool PickWallpaperFile(wchar_t* outPath, DWORD outCap) {
    outPath[0] = L'\0';
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = L"Wallpaper Videos (*.mp4;*.wzv)\0*.mp4;*.wzv\0MP4 Video (*.mp4)\0*.mp4\0WZV Wallpaper (*.wzv)\0*.wzv\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = outPath;
    ofn.nMaxFile = outCap;
    ofn.lpstrTitle = L"lw.cpp Setup - Pick your live wallpaper (.mp4 or .wzv)";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&ofn) == TRUE;
}

static bool SetRunAutostart(const wchar_t* exePath) {
    HKEY hKey = nullptr;
    LSTATUS st = RegCreateKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
        0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr);
    if (st != ERROR_SUCCESS) return false;

    wchar_t value[MAX_PATH + 4]{};
    swprintf_s(value, L"\"%s\"", exePath);
    DWORD bytes = static_cast<DWORD>((wcslen(value) + 1) * sizeof(wchar_t));
    st = RegSetValueExW(hKey, L"lwcpp", 0, REG_SZ, reinterpret_cast<const BYTE*>(value), bytes);
    RegCloseKey(hKey);
    return st == ERROR_SUCCESS;
}

static bool RegisterUninstallEntry(const wchar_t* installDir, const wchar_t* uninstallPs1) {
    HKEY hKey = nullptr;
    LSTATUS st = RegCreateKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\lwcpp",
        0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr);
    if (st != ERROR_SUCCESS) return false;

    auto setStr = [&](const wchar_t* name, const wchar_t* val) {
        DWORD bytes = static_cast<DWORD>((wcslen(val) + 1) * sizeof(wchar_t));
        RegSetValueExW(hKey, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val), bytes);
    };

    wchar_t uninstallCmd[MAX_PATH * 2]{};
    swprintf_s(
        uninstallCmd,
        L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"%s\" -InstallDir \"%s\"",
        uninstallPs1,
        installDir);

    wchar_t iconPath[MAX_PATH + 8]{};
    swprintf_s(iconPath, L"%s\\lwcpp.exe,0", installDir);

    setStr(L"DisplayName", L"lw.cpp");
    setStr(L"DisplayVersion", L"1.0.0");
    setStr(L"Publisher", L"Handaru Daniswara");
    setStr(L"InstallLocation", installDir);
    setStr(L"DisplayIcon", iconPath);
    setStr(L"UninstallString", uninstallCmd);
    setStr(L"URLInfoAbout", L"https://github.com/daniswastaken/lw.cpp");

    DWORD one = 1;
    RegSetValueExW(hKey, L"NoModify", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&one), sizeof(one));
    RegSetValueExW(hKey, L"NoRepair", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&one), sizeof(one));

    RegCloseKey(hKey);
    return true;
}

static bool CreateStartMenuShortcut(const wchar_t* exePath, const wchar_t* workDir) {
    PWSTR programsDir = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &programsDir))) {
        return false;
    }

    wchar_t lnkPath[MAX_PATH]{};
    swprintf_s(lnkPath, L"%s\\lw.cpp.lnk", programsDir);
    CoTaskMemFree(programsDir);

    HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    IShellLinkW* pLink = nullptr;
    HRESULT hr = CoCreateInstance(
        CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&pLink));
    bool ok = false;
    if (SUCCEEDED(hr) && pLink) {
        pLink->SetPath(exePath);
        pLink->SetWorkingDirectory(workDir);
        pLink->SetDescription(L"lw.cpp - Ultra-lightweight live wallpaper engine");

        IPersistFile* pPersist = nullptr;
        if (SUCCEEDED(pLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pPersist))) && pPersist) {
            ok = SUCCEEDED(pPersist->Save(lnkPath, TRUE));
            pPersist->Release();
        }
        pLink->Release();
    }

    if (SUCCEEDED(hrInit)) {
        CoUninitialize();
    }
    return ok;
}

static bool HasFlag(const wchar_t* cmdLine, const wchar_t* flag) {
    return cmdLine && wcsstr(cmdLine, flag) != nullptr;
}

static bool EndsWithI(const wchar_t* s, const wchar_t* suffix) {
    size_t sl = wcslen(s);
    size_t xl = wcslen(suffix);
    if (xl > sl) return false;
    return _wcsicmp(s + (sl - xl), suffix) == 0;
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR pCmdLine, int) {
    const bool silent = HasFlag(pCmdLine, L"/S") || HasFlag(pCmdLine, L"/s");
    const bool noLaunch = HasFlag(pCmdLine, L"/NO_LAUNCH") || HasFlag(pCmdLine, L"/no_launch");

    PWSTR localAppData = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData))) {
        if (!silent) {
            MessageBoxW(nullptr, L"Failed to resolve %LOCALAPPDATA%.", L"lw.cpp Setup", MB_ICONERROR | MB_OK);
        }
        return 1;
    }

    wchar_t installDir[MAX_PATH]{};
    wchar_t wallpapersDir[MAX_PATH]{};
    wchar_t toolsDir[MAX_PATH]{};
    wchar_t lwcppExe[MAX_PATH]{};
    wchar_t wzpackExe[MAX_PATH]{};
    wchar_t readmePath[MAX_PATH]{};
    wchar_t licensePath[MAX_PATH]{};
    wchar_t preparePath[MAX_PATH]{};
    wchar_t uninstallPath[MAX_PATH]{};
    wchar_t configPath[MAX_PATH]{};

    swprintf_s(installDir, L"%s\\lwcpp", localAppData);
    CoTaskMemFree(localAppData);

    swprintf_s(wallpapersDir, L"%s\\wallpapers", installDir);
    swprintf_s(toolsDir, L"%s\\tools", installDir);
    swprintf_s(lwcppExe, L"%s\\lwcpp.exe", installDir);
    swprintf_s(wzpackExe, L"%s\\wzpack.exe", installDir);
    swprintf_s(readmePath, L"%s\\README.md", installDir);
    swprintf_s(licensePath, L"%s\\LICENSE", installDir);
    swprintf_s(preparePath, L"%s\\prepare_wallpaper.ps1", toolsDir);
    swprintf_s(uninstallPath, L"%s\\uninstall.ps1", toolsDir);
    swprintf_s(configPath, L"%s\\config.ini", installDir);

    StopRunningLwCpp(lwcppExe);

    if (!EnsureDir(installDir) || !EnsureDir(wallpapersDir) || !EnsureDir(toolsDir)) {
        if (!silent) {
            MessageBoxW(nullptr, L"Failed to create install directory.", L"lw.cpp Setup", MB_ICONERROR | MB_OK);
        }
        return 2;
    }

    const bool extracted =
        ExtractResourceToFile(hInstance, IDR_LWCPP_EXE, lwcppExe) &&
        ExtractResourceToFile(hInstance, IDR_WZPACK_EXE, wzpackExe) &&
        ExtractResourceToFile(hInstance, IDR_README_MD, readmePath) &&
        ExtractResourceToFile(hInstance, IDR_LICENSE, licensePath) &&
        ExtractResourceToFile(hInstance, IDR_PREPARE_PS1, preparePath) &&
        ExtractResourceToFile(hInstance, IDR_UNINSTALL_PS1, uninstallPath);

    if (!extracted) {
        if (!silent) {
            MessageBoxW(nullptr, L"Failed to extract embedded files.", L"lw.cpp Setup", MB_ICONERROR | MB_OK);
        }
        return 3;
    }

    // Autostart is always enabled by default (not optional).
    SetRunAutostart(lwcppExe);
    CreateStartMenuShortcut(lwcppExe, installDir);
    RegisterUninstallEntry(installDir, uninstallPath);

    wchar_t pickedVideo[MAX_PATH]{};
    bool hasPickedVideo = false;
    bool ffmpegOk = HasFfmpeg(installDir);

    if (!silent && !noLaunch && !FileExistsW(configPath)) {
        hasPickedVideo = PickWallpaperFile(pickedVideo, MAX_PATH);
        if (hasPickedVideo && !EndsWithI(pickedVideo, L".wzv") && !ffmpegOk) {
            ffmpegOk = DownloadPortableFfmpeg(installDir);
            if (!ffmpegOk) {
                MessageBoxW(
                    nullptr,
                    L"Could not download ffmpeg automatically.\n\n"
                    L"Install ffmpeg and add it to PATH, or place ffmpeg.exe inside:\n"
                    L"%LOCALAPPDATA%\\lwcpp\\ffmpeg.exe",
                    L"lw.cpp Setup",
                    MB_ICONWARNING | MB_OK);
            }
        }
    }

    if (!noLaunch) {
        if (hasPickedVideo && (EndsWithI(pickedVideo, L".wzv") || ffmpegOk)) {
            wchar_t args[MAX_PATH + 64]{};
            swprintf_s(args, L"--video \"%s\" --mode clone", pickedVideo);
            ShellExecuteW(nullptr, L"open", lwcppExe, args, installDir, SW_SHOWNORMAL);
        } else {
            ShellExecuteW(nullptr, L"open", lwcppExe, nullptr, installDir, SW_SHOWNORMAL);
        }
    }

    if (!silent) {
        wchar_t msg[MAX_PATH + 320]{};
        if (hasPickedVideo && (EndsWithI(pickedVideo, L".wzv") || ffmpegOk)) {
            swprintf_s(
                msg,
                L"lw.cpp is all set!\n\n"
                L"Your wallpaper is being prepared and will appear behind your desktop icons shortly.\n"
                L"(First-time MP4 conversion takes a few seconds.)\n\n"
                L"Autostart: Enabled (starts with Windows)\n"
                L"Location: %s",
                installDir);
        } else {
            swprintf_s(
                msg,
                L"lw.cpp installed successfully!\n\n"
                L"Location: %s\n"
                L"Autostart: Enabled (starts with Windows)\n"
                L"Start Menu: lw.cpp\n\n"
                L"Right-click the system tray icon to select a wallpaper or change display mode.",
                installDir);
        }
        MessageBoxW(nullptr, msg, L"lw.cpp Setup", MB_ICONINFORMATION | MB_OK);
    }

    return 0;
}

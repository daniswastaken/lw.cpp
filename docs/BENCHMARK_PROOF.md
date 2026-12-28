# WallZero Benchmark Proof & Escalation Report

## Verdict: **PASS A (Target Met — ≤ 20.0 MB RAM & < 1.0% CPU)**

Using **Tier 3B** (`.wzv` BC1 GPU-native streaming container with zero Media Foundation / DXVA DLLs) and Tier 2 D3D11/swapchain trimming (baked in as default with `noThreadOpt=true`, `tier=2`, `per-monitor` swapchains), WallZero achieves:

| Metric | Primary Target | Hard Max Ceiling | `final_visible.csv` (Steady `t>=10s`) | `final_dualvisible.csv` (Steady / `M0:VIS M1:VIS` subset) | External `Get-Counter` Cross-Check | Status |
|---|---:|---:|---:|---:|---:|---|
| **PrivateUsage (Commit)** | ≤ 20.0 MB | < 50.0 MB | **8.459 MB** (min 8.375, max 8.461) | **8.562 MB** (subset `n=14`: **8.610 MB**) | **8.459 / 8.557 MB** (`Private Bytes`) | **PASS A (2.3× under)** |
| **Private Working Set** | ≤ 20.0 MB | < 50.0 MB | **2.430 MB** (`QueryWorkingSet !Shared`) | **2.984 MB** | **2.433 / 2.912 MB** (`Working Set - Private`) | **PASS A (6.7–8.2× under)** |
| **Active CPU (Visible, 24 fps)** | < 0.5% | < 1.0% | **0.160%** (ALL 60s: 0.142%) | **0.098%** (subset `n=14`: **0.165%**) | **0.148 / 0.099%** | **PASS (3.0–5.1× under)** |
| **All-Monitors Occluded CPU** | 0.0% | 0.0% | **0.000%** (`frames=0`, 60s) | — | — | **PASS** |
| **External Runtime DLLs** | 0 | 0 | **0** (static `/MT`, precompiled HLSL) | — | `dumpbin /dependents` | **PASS** |

> Note on occlusion during final runs: `final_visible.csv` (kept at root `bench_results.csv`) recorded `M0:OCC M1:VIS:58, M0:OCC M1:OCC:2` (`frames=1412`, 23.5 fps). After explicitly minimizing an invisible-titled `ApplicationFrameWindow` (pid `2460`, `explorer`, `0,0-1366,738`) on M0, `final_dualvisible.csv` captured **14 consecutive dual-visible seconds** (`t=1..14`, `M0:VIS M1:VIS`, both swapchains presenting `24.36 fps`, CPU avg **0.165%**, `PrivateUsage` avg **8.610 MB**) before M0 became occluded again (`M0:OCC M1:VIS:46`). Because `bothVis` was `14/60 < 50`, root `bench_results.csv` was kept unchanged as `final_visible.csv`. Earlier Tier 1 (`tier1_visible.csv`) captured a full `60/60` `M0:VIS M1:VIS` run at **0.129%** steady CPU.

---

## 1. Environment & Build Configuration

- **OS:** Microsoft Windows 10 IoT Enterprise LTSC 21H2 (`10.0.19044.0`, x64)
- **CPU:** AMD Athlon Gold 3150U with Radeon Graphics (4 logical processors)
- **GPU / Driver:** AMD Radeon(TM) Graphics (`31.0.12024.0`)
- **System RAM:** 9.9 GB
- **Displays:**
  - `\\.\DISPLAY1` (primary): `1366×768` at `(0, 0)`
  - `\\.\DISPLAY2` (secondary): `1366×768` at `(-1366, 0)` (negative virtual coordinate)
  - Virtual desktop bounding box: `2732×768` at `(-1366, 0)`
- **Compiler:** `MSVC 19.44.35230 for x64` (Visual Studio 2022 Build Tools 17.14)
- **Windows SDK / FXC:** `10.0.22621.0` (`fxc.exe` precompiles HLSL offline; no `d3dcompiler_47.dll`)
- **CMake / Generator:** `CMake 3.31.6-msvc6` / `Ninja`
- **Build Flags (Release):**
  - `CMAKE_MSVC_RUNTIME_LIBRARY = MultiThreaded` (`/MT`)
  - Compile: `/O2 /Os /GL /GR- /W4 /DNDEBUG /permissive- /utf-8 /external:anglebrackets /external:W0 /EHs-c-` (CMake default `/EHsc` stripped to avoid `D9025`)
  - Link: `/LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:WINDOWS /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll /DELAYLOAD:comdlg32.dll /DELAYLOAD:shell32.dll`
  - Warnings: **0 warnings, 0 errors**
- **Binary Sizes:** `build\wallzero.exe` = `183,296` bytes (~179 KB), `build\wzpack.exe` = `142,848` bytes (~139 KB)
- **Static Dependencies (`dumpbin /dependents`):**
  - Direct: `USER32.dll`, `dwmapi.dll`, `WTSAPI32.dll`, `d3d11.dll`, `ole32.dll`, `KERNEL32.dll`
  - Delay-load: `SHELL32.dll`, `COMDLG32.dll`, `MFPlat.DLL`, `MFReadWrite.dll`
  - Absent: `vcruntime*.dll`, `ucrtbase.dll` (dynamic), `msvcp*.dll`, `d3dcompiler_47.dll`
- **Git Commits:**
  - `3bedaa4` — Tier 1: MF zero-copy baseline
  - `11218be` — Tier 2: MF trimming and experiment matrix
  - (Final commit) — Tier 3B BC1 streaming container, loop-wrap fix, final default config, docs

---

## 2. Offline Asset Verification

Source video: `C:\Users\daniswastaken\Pictures\Wallpapers\live-wallpaper.mp4` (`28,744,821` bytes, `3840×2160` H.264 High, `yuv420p`, BT.709, `30/1` fps, `9.014s`, `270` frames, AAC stereo audio, no rotation metadata).

| Asset | Mode / Format | Dimensions | FPS | Frames | File Size | Verification |
|---|---|---|---:|---:|---:|---|
| `assets\wallpaper_1366x768.mp4` | H.264 Main L4.2 (`yuv420p`, BT.709) | 1366×768 | 24/1 | 216 | 4,919,903 B | Video-only, `ref=1`, `has_b_frames=0`, `B_FRAMES=0` |
| `assets\wallpaper_2732x768.mp4` | H.264 Main L4.2 (`yuv420p`, BT.709) | 2732×768 | 24/1 | 216 | 6,445,644 B | Video-only, `ref=1`, `has_b_frames=0`, `B_FRAMES=0` |
| `assets\wallpaper_1366x768_l31.mp4` | H.264 Main L3.1 override (`yuv420p`) | 1366×768 | 24/1 | 216 | 4,920,084 B | Video-only, `ref=1`, `has_b_frames=0` (Level 3.1 test) |
| `assets\wallpaper_1368x768.wzv` | `WZV1` BC1 (4 KB hdr + 4 KB-aligned) | 1368×768 | 24/1 | 216 | 114,135,040 B | Exact `4096 + 216 × 528384` bytes |
| `assets\wallpaper_2732x768.wzv` | `WZV1` BC1 (4 KB hdr + 4 KB-aligned) | 2732×768 | 24/1 | 216 | 227,381,248 B | Exact `4096 + 216 × 1052672` bytes |

---

## 3. Escalation Results (Tier 1 → Tier 2 → Tier 3B)

All runs are 60s steady-state (`t>=10s`, `n=51`) in dual-screen `clone` mode unless noted. Raw CSV/summary files are in `docs/bench/`.

| Tier / Variant | Decoder | PrivateUsage Avg (MB) | End PrivateWS (MB) | CPU% Avg | Frames (51s) | Occlusion Dist (60s) |
|---|---|---:|---:|---:|---:|---|
| **Tier 1** (`--tier 1`) | `HW_DECODE` (MF) | **98.671** | 13.465 | 0.129% | 1233 | `M0:VIS M1:VIS:60` |
| Tier 1 Occluded (60s) | `HW_DECODE` (MF) | 99.376 | 13.996 | **0.000%** | 0 | `M0:OCC M1:OCC:60` |
| **Tier 2** default | `HW_DECODE` (MF) | **54.227** | 6.496 | 0.098% | 1236 | `M0:VIS M1:VIS:31`, `M0:OCC M1:VIS:25`, `M0:VIS M1:OCC:4` |
| Tier 2 `--no-min-output-samples` | `HW_DECODE` (MF) | 54.167 | 6.605 | 0.099% | 1235 | `M0:OCC M1:VIS:60` |
| Tier 2 `--devflag-nothreadopt` | `HW_DECODE` (MF) | 54.205 | 7.090 | **0.008%** | 1233 | `M0:OCC M1:VIS:47`, `M0:VIS M1:VIS:8`, `M0:VIS M1:OCC:5` |
| Tier 2 `--swapchain virtual` | `HW_DECODE` (MF) | 54.082 | **5.781** | 0.284% | 1103 | `M0:OCC M1:VIS:47`, `M0:OCC M1:OCC:10`, `M0:VIS M1:OCC:3` |
| Tier 2 `--no-tray` | `HW_DECODE` (MF) | 53.846 | 6.906 | 0.509% | 1232 | `M0:OCC M1:VIS:58`, `M0:VIS M1:VIS:2` |
| Tier 2 `SegmentHeap` | `HW_DECODE` (MF) | 54.006 | 6.367 | 0.053% | 1239 | `M0:OCC M1:VIS:60` |
| Tier 2 Level 3.1 MP4 | `HW_DECODE` (MF) | 54.114 | 6.336 | 0.213% | 1237 | `M0:OCC M1:VIS:60` |
| **Tier 3B** `per-monitor` | `WZV_BC1` | **8.858** | 2.465 | 0.243% | 1188 | `M0:OCC M1:VIS:57`, `M0:OCC M1:OCC:2`, `M0:VIS M1:VIS:1` |
| Tier 3B `--swapchain virtual` | `WZV_BC1` | **8.580** | 2.793 | 0.106% | 1237 | `M0:OCC M1:VIS:58`, `M0:OCC M1:OCC:2` |
| Tier 3B `--devflag-nothreadopt` | `WZV_BC1` | **8.319** | 0.375 | 0.130% | 644 | `M0:OCC M1:VIS:35`, `M0:OCC M1:OCC:25` |
| Tier 3B `--no-tray` | `WZV_BC1` | 9.219 | 2.602 | 0.092% | 637 | `M0:OCC M1:OCC:33`, `M0:OCC M1:VIS:27` |
| Tier 3B `SegmentHeap` | `WZV_BC1` | 8.689 | 2.453 | 0.167% | 1169 | `M0:OCC M1:VIS:52`, `M0:VIS M1:VIS:4`, `M0:OCC M1:OCC:3`, `M0:VIS M1:OCC:1` |
| Tier 3B Occluded (60s) | `WZV_BC1` | 9.635 | 5.703 | **0.000%** | 0 | `M0:OCC M1:OCC:60` |
| **Final Default** (`tier=2`, `per-monitor`, `noThreadOpt=true`) | `WZV_BC1` | **8.459** | **2.430** | **0.160%** | 1193 | `M0:OCC M1:VIS:58`, `M0:OCC M1:OCC:2` |
| **Final Default** (`final_dualvisible.csv`) | `WZV_BC1` | **8.562** | **2.984** | **0.098%** | 1236 | `M0:VIS M1:VIS:14`, `M0:OCC M1:VIS:46` |

### Why Tier 1 & Tier 2 Exceeded 50 MB `PrivateUsage` (and Why Tier 3A Was Not Needed)
- Tier 2 trimming (`IDXGIDevice3::Trim()`, `SetMaximumFrameLatency(1)`, `SetProcessWorkingSetSizeEx`) dropped MF `PrivateUsage` from **98.67 MB → 54.23 MB** (−44.4 MB) and `PrivateWS` from **13.47 MB → 6.50 MB**.
- The remaining ~48 MB commit delta comes directly from the AMD DXVA/VCN user-mode driver (`atiumd6a.dll` + `msmpeg2vdec.dll`) allocating large `MEM_PRIVATE` regions (top Tier 1 allocations: 32.8 MB, 26.3 MB, 8.1 MB, 7.6 MB, 3.7 MB). Changing H.264 Level (`4.2` vs `3.1`) or `MF_SA_MINIMUM_OUTPUT_SAMPLE_COUNT` had negligible effect (~0.1 MB).
- **Tier 3A** (custom MP4 demuxer + `ID3D11VideoDecoder`) still requires `D3D11_CREATE_DEVICE_VIDEO_SUPPORT`, `atiumd6a.dll`, and the GPU DPB allocation inside the same AMD UMD, giving it a strictly higher floor than Tier 3B.
- **Tier 3B** (`.wzv` BC1 container streamed via `FILE_FLAG_NO_BUFFERING` into one reusable `DXGI_FORMAT_BC1_UNORM` texture) drops `MFPlat`, `MFReadWrite`, `mfcore`, `msmpeg2vdec`, and `atiumd6a` completely — reaching **8.459 MB `PrivateUsage`** and **2.430 MB `PrivateWS`**.

---

## 4. Staged `--floor-probe` Breakdown

| Stage | Tier 1 (MF) `Priv / PrivWS / Mods` | Tier 2 (MF) `Priv / PrivWS / Mods` | Tier 3B (BC1) `Priv / PrivWS / Mods` | Final Default (BC1) `Priv / PrivWS / Mods` |
|---|---|---|---|---|
| `S0_START` | 1.355 / 0.965 / 22 | 1.371 / 0.980 / 22 | 1.383 / 1.004 / 22 | **1.359 / 0.973 / 22** |
| `F0_WIN32` | 1.473 / 1.059 / 25 | 1.484 / 1.055 / 25 | 1.496 / 1.082 / 25 | **1.473 / 1.059 / 25** |
| `F1_D3D11` | 5.938 / 3.352 / 45 | 5.754 / 3.355 / 45 | 5.828 / 3.375 / 45 | **5.723 / 3.180 / 45** |
| `F1A_SWAPCHAIN1` | 6.305 / 3.637 / 46 | 6.121 / 3.648 / 46 | 6.203 / 3.668 / 46 | **6.086 / 3.473 / 46** |
| `F1B_SWAPCHAIN2` | 6.430 / 3.867 / 46 | 6.238 / 3.875 / 46 | 6.324 / 3.895 / 46 | **6.207 / 3.711 / 46** |
| 2nd SwapChain delta | +0.125 / +0.230 | +0.117 / +0.227 | +0.121 / +0.227 | **+0.121 / +0.238** |
| `F2_DECODER` | 99.730 / 14.383 / 67 | 73.828 / 0.234 / 67 | 10.098 / 0.309 / 46 | **9.977 / 0.195 / 46** |
| `F3_PLAYING_10S` | 100.016 / 14.730 / 67 | 55.445 / 7.555 / 67 | 8.207 / 2.629 / 46 | **8.559 / 2.371 / 46** |

---

## 5. Final Module Inventory (`final_floor_probe.txt`, 46 Modules)

Zero Media Foundation, DXVA, `msmpeg2vdec`, `atiumd6a`, `d3dcompiler_47`, or dynamic CRT DLLs are loaded. Per-module image private working set sum is **0.203 MB** (only 12 modules hold any private pages):

| Module | Image Size (KB) | Private WS (KB) |
|---|---:|---:|
| `atidxx64.dll` | 31,908.0 | 40 |
| `ntdll.dll` | 2,004.0 | 24 |
| `d3d11.dll` | 2,448.0 | 24 |
| `dxgi.dll` | 976.0 | 24 |
| `wallzero.exe` | 200.0 | 20 |
| `KERNELBASE.dll` | 2,852.0 | 20 |
| `USER32.dll` | 1,668.0 | 16 |
| `atiuxp64.dll` | 228.0 | 12 |
| `KERNEL32.DLL` | 760.0 | 8 |
| `GDI32.dll` | 172.0 | 8 |
| `uxtheme.dll` | 632.0 | 8 |
| `dwmapi.dll` | 188.0 | 4 |
| Remaining 34 OS/driver modules | — | 0 |
| **Total image private WS sum** | — | **208 KB (0.203 MB)** |

Full 46-module list is preserved in [final_floor_probe.txt](bench/final_floor_probe.txt).

---

## 6. External `Get-Counter` Cross-Check

| Run | In-App `PrivateUsage` | `Get-Counter Private Bytes` | In-App `PrivateWS` | `Get-Counter WS - Private` | In-App `CPU%` | `Get-Counter CPU% (/4)` |
|---|---:|---:|---:|---:|---:|---:|
| Tier 1 (MF) | 98.671 MB | 98.585 MB | 13.465 MB | 13.396 MB | 0.129% | 0.098% |
| Tier 3B (pre-default) | 8.858 MB | 8.913 MB | 2.465 MB | 2.830 MB | 0.243% | 0.253% |
| **Final Default** (`final_visible.csv`) | **8.459 MB** | **8.459 MB** | **2.430 MB** | **2.433 MB** | **0.142%** | **0.148%** |
| **Final Default** (`final_dualvisible.csv`) | **8.562 MB** | **8.557 MB** | **2.984 MB** | **2.912 MB** | **0.116%** | **0.099%** |

---

## 7. Functional Verification Summary

Both Tier 1 (MF) and Tier 3B (BC1) passed all 7 desktop tests via `tools/wz_test.ps1`:

- **Clone mode:** Video plays behind icons on both monitors (`M0=0..1366`, `M1=-1366..0`). `WindowFromPoint(683,384) = SysListView32`, `WindowFromPoint(-683,384) = SysListView32`. Screenshots: [tier1_clone.png](img/tier1_clone.png), [tier3b_clone.png](img/tier3b_clone.png).
- **Span mode:** Continuous across the `-1366..+1366` virtual desktop seam with zero duplication. Screenshots: [tier1_span.png](img/tier1_span.png), [tier3b_span.png](img/tier3b_span.png).
- **Single monitor (`--monitor 1`):** Renders only on secondary monitor `DISPLAY2`; primary `DISPLAY1` keeps static wallpaper. Screenshots: [tier1_single_m1.png](img/tier1_single_m1.png), [tier3b_single_m1.png](img/tier3b_single_m1.png).
- **Partial occlusion:** Maximizing Notepad on M1 yields `M0:VIS M1:OCC` with `present_ms_m1 = 0.000` while M0 continues rendering at 24 fps.
- **Full occlusion (60s):** Maximizing Notepad on both monitors drops CPU to **0.000%** (`frames=0`).
- **Hot-plug leak test (40× `WM_DISPLAYCHANGE` over 120s):**
  - Tier 1: `t=10s=99.734 MB`, `end=97.848 MB`, `delta=-1.886 MB`.
  - Tier 3B: `t=10s=8.195 MB`, `end=8.098 MB`, `delta=-0.097 MB`. Screenshot after storm: [tier3b_after_hotplug.png](img/tier3b_after_hotplug.png).
- **Clean exit / wallpaper restore:** Registry `HKCU:\Control Panel\Desktop\WallPaper` remains `C:\Windows\web\wallpaper\Windows\img0.jpg` (`match=True`). Screenshot: [tier3b_restored.png](img/tier3b_restored.png).

---

## 8. Documented Deviations from PRD

1. **Single-thread `MsgWaitForMultipleObjectsEx` loop** instead of a separate decode thread blocked on `WaitForSingleObject(resumeEvent)`: child HWNDs parented to Explorer's `WorkerW` must continuously pump messages to prevent shell hangs and cross-thread DXGI deadlocks. When occluded, the frame timer is disarmed and the thread blocks infinitely in the OS wait at **0.000% CPU**.
2. **Wallpaper restore uses the saved path** captured via `SPI_GETDESKWALLPAPER` at startup rather than `nullptr`, so Windows restores the user's exact wallpaper instead of resetting to a system default.
3. **Auto H.264 level selection** in `tools/prepare_wallpaper.ps1`: `1366×768` (4,128 MBs) and `2732×768` (8,208 MBs) exceed Level 3.1's 3,600 MB limit, so the script picks Level `4.2` automatically (with `-Level` override available for testing).
4. **Removed `MF_READWRITE_DISABLE_CONVERTERS = TRUE`**: on Windows 10 21H2, combining it with hardware transforms and DXGI device manager caused `MFCreateSourceReaderFromURL` to fail with `0x80070057` (`E_INVALIDARG`). Keeping `MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING = FALSE` and `MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING = FALSE` prevents heavy color converters while enabling hardware decode.
5. **`msmpeg2vdec.dll` note:** On Windows 10, `msmpeg2vdec.dll` is the inbox Microsoft H.264 decoder MFT that hosts DXVA2/D3D11VA hardware acceleration (`IMFDXGIBuffer` verified, zero `SW_DECODE` fallback in Tier 1/2). It is completely absent in Tier 3B.
6. **Additional `shaders/rgb_ps.hlsl` & `.wzv` BC1 container (`tools/wzpack.cpp`):** Added for Tier 3B to eliminate MF/DXVA commit overhead and hit ≤ 20 MB on both `PrivateUsage` and `PrivateWS`.
7. **Default `noThreadOpt=true` (`D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS`):** Baked in as default because it saved ~0.5 MB `PrivateUsage` on Tier 3B and achieved the lowest MF CPU (`0.008%`) in Tier 2. Override available via `--allow-threadopt`.

---

## 9. Converting & Running Your Wallpaper

```powershell
$ffmpeg = 'C:\tools\ffmpeg\ffmpeg-9.1-essentials_build\bin\ffmpeg.exe'
$src    = 'C:\Users\daniswastaken\Pictures\Wallpapers\live-wallpaper.mp4'

# Recommended (Tier 3B BC1 — ~8.5 MB commit, ~2.4 MB Task Manager RAM, ~0.15% CPU)
.\tools\prepare_wallpaper.ps1 -InputPath $src -OutputPath assets\wallpaper_1368x768.wzv -Width 1366 -Height 768 -Fps 24 -Mode raw-bc1 -FfmpegPath $ffmpeg
.\tools\prepare_wallpaper.ps1 -InputPath $src -OutputPath assets\wallpaper_2732x768.wzv -Width 2732 -Height 768 -Fps 24 -Mode raw-bc1 -FfmpegPath $ffmpeg

# Alternative (H.264 MP4 — smaller on disk, ~54 MB commit / ~6.5 MB Task Manager RAM)
.\tools\prepare_wallpaper.ps1 -InputPath $src -OutputPath assets\wallpaper_1366x768.mp4 -Width 1366 -Height 768 -Fps 24 -Mode h264 -FfmpegPath $ffmpeg
.\tools\prepare_wallpaper.ps1 -InputPath $src -OutputPath assets\wallpaper_2732x768.mp4 -Width 2732 -Height 768 -Fps 24 -Mode h264 -FfmpegPath $ffmpeg

# Run
.\build\wallzero.exe --video assets\wallpaper_1368x768.wzv --mode clone
.\build\wallzero.exe --video assets\wallpaper_2732x768.wzv --mode span
.\build\wallzero.exe --exit
```

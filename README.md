<p align="center">
  <img src="docs/img/tier3b_clone.png" alt="lw.cpp dual-screen live wallpaper engine" width="100%" />
</p>

<h1 align="center">lw.cpp</h1>

<p align="center">
  <strong>Live Wallpaper written in C++</strong> — an ultra-lightweight native Windows 10 dual-screen live wallpaper engine that renders behind desktop icons at <strong>&lt; 10 MB RAM</strong> and <strong>&lt; 0.2% CPU</strong>, with zero external runtime DLLs.
</p>

<p align="center">
  [<a href="#benchmarks">Benchmarks</a>]
  [<a href="#quick-start">Quick Start</a>]
  [<a href="#architecture">Architecture</a>]
  [<a href="#cli-reference">CLI Reference</a>]
  [<a href="docs/BENCHMARK_PROOF.md">Benchmark Proof</a>]
  [<a href="LICENSE">License</a>]
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-1fa669?style=flat-square" alt="MIT License" /></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%20x64-0078D4?style=flat-square&logo=windows&logoColor=white" alt="Windows 10 x64" />
  <img src="https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square&logo=cplusplus&logoColor=white" alt="C++20" />
  <img src="https://img.shields.io/badge/graphics-D3D11%20%2F%20DXGI-107C10?style=flat-square" alt="Direct3D 11 / DXGI" />
  <img src="https://img.shields.io/badge/RAM-2.43%20MB%20WS%20%7C%208.46%20MB%20commit-1fa669?style=flat-square" alt="RAM usage" />
  <img src="https://img.shields.io/badge/CPU-0.14%E2%80%930.16%25%20%7C%200.00%25%20occluded-1fa669?style=flat-square" alt="CPU usage" />
  <img src="https://img.shields.io/badge/binary-194%20KB-555?style=flat-square" alt="Binary size" />
  <img src="https://img.shields.io/badge/dependencies-zero%20DLLs-6A7EC2?style=flat-square" alt="Zero external DLLs" />
</p>

---

**lw.cpp** is built for people who want animated wallpapers on Windows without dedicating hundreds of megabytes of RAM or a background browser engine to the desktop. It compiles down to a single **194 KB** static-CRT executable using only Win32, Direct3D 11, and DXGI, and ships with a GPU-native BC1 streaming container (`.wzv`) so video decoder drivers never bloat your memory footprint.

## Highlights

- **Tiny memory footprint** — Default `.wzv` (BC1) mode uses **8.46 MB** `PrivateUsage` (commit) and **2.43 MB** Private Working Set (Task Manager) across dual `1366×768` monitors, with **46 loaded modules** (no Media Foundation, DXVA, `d3dcompiler_47`, or dynamic CRT DLLs).
- **Near-zero CPU** — **0.14–0.16%** steady-state visible CPU (`0.165%` dual-visible) and **0.000%** (`frames=0`) when all monitors are occluded, locked, or powered off.
- **Zero external dependencies** — Static CRT (`/MT`), OS-native Win32 + D3D11 + DXGI, and HLSL shaders precompiled offline with `fxc.exe`.
- **Full multi-monitor support** — `clone`, `span` (seamless across negative virtual coordinates), and `single` modes with dynamic `WM_DISPLAYCHANGE` hot-plug recovery and clean wallpaper restore on exit.
- **Per-monitor event-driven occlusion** — Uses WinEvent hooks (`EVENT_SYSTEM_FOREGROUND`, `EVENT_OBJECT_LOCATIONCHANGE`, minimize/restore), session lock, and display power state notifications. Skips `Present()` per occluded monitor; sleeps completely when all monitors are covered.
- **Always-on `.wzv` default** — Pass any `.mp4` and `lwcpp.exe` automatically converts it once via `ffmpeg | wzpack.exe` into `%LOCALAPPDATA%\lwcpp\cache\` so the low-RAM BC1 streaming path is always active (`--allow-mp4` overrides).
- **Daily-driver ready** — Persists wallpaper, mode, and monitor in `%LOCALAPPDATA%\lwcpp\config.ini`, includes a `Start with Windows` tray toggle (`HKCU\...\Run\lwcpp`), handles `WM_QUERYENDSESSION`/`WM_ENDSESSION`, and ships with `tools/install.ps1` and `tools/uninstall.ps1`.

## Screenshots

| Clone (`1368×768.wzv`) | Span (`2732×768.wzv`) | Single (`--monitor 1`) |
| :---: | :---: | :---: |
| <img src="docs/img/tier3b_clone.png" alt="Clone mode" /> | <img src="docs/img/tier3b_span.png" alt="Span mode" /> | <img src="docs/img/tier3b_single_m1.png" alt="Single monitor mode" /> |

| After Hot-Plug (`WM_DISPLAYCHANGE`) | Wallpaper Restored on Exit |
| :---: | :---: |
| <img src="docs/img/tier3b_after_hotplug.png" alt="After hot-plug recovery" /> | <img src="docs/img/tier3b_restored.png" alt="Wallpaper restored on exit" /> |

## Benchmarks

Measured on Windows 10 IoT Enterprise LTSC 21H2 (`19044`, x64), AMD Athlon Gold 3150U (4 logical cores), Radeon Vega iGPU (`31.0.12024.0`), dual `1366×768` monitors (`DISPLAY2` at `-1366,0`). Full methodology, staged `--floor-probe` results, module inventory, and `Get-Counter` cross-checks live in [`docs/BENCHMARK_PROOF.md`](docs/BENCHMARK_PROOF.md).

| Tier / Mode | Decoder | `PrivateUsage` (Commit) | Private Working Set | CPU (Visible) | CPU (Occluded) | Disk (9s clip) |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: |
| **Tier 3B (Default)** | `WZV_BC1` (`.wzv`) | **8.46 MB** | **2.43 MB** | **0.14–0.16%** | **0.000%** | 114 MB |
| Tier 3B (`final_dualvisible`) | `WZV_BC1` (`.wzv`) | **8.56 MB** | **2.98 MB** | **0.10%** (`n=14`: **0.165%**) | **0.000%** | 114 MB |
| Tier 2 (MF trimmed) | `HW_DECODE` (`.mp4`) | 54.23 MB | 6.50 MB | 0.10% | 0.000% | 4.9 MB |
| Tier 1 (MF baseline) | `HW_DECODE` (`.mp4`) | 98.67 MB | 13.47 MB | 0.13% | 0.000% | 4.9 MB |

> **Why `.wzv` is the default:** On Windows 10 with AMD's driver (`atiumd6a.dll`), Media Foundation hardware decode commits ~48 MB of virtual memory even when idle. Streaming pre-compressed 4×4 BC1 blocks straight into a single reusable `DXGI_FORMAT_BC1_UNORM` texture bypasses every video decoder DLL and keeps both commit and working set under 10 MB.

<details>
<summary><strong>Post-restart live check (30 fps, installed daily driver)</strong></summary>

- `Private Bytes`: **7.92 MB**
- `Working Set - Private`: **0.61 MB** (trimmed idle physical RAM; faults back to ~2.4–2.9 MB when actively rendering both screens)
- CPU: **0.038%**
- Startup time to both `LwCppChild` windows under `WorkerW`: **517 ms** (~0.5 s)

</details>

## Architecture

`lw.cpp` decodes/streams once onto a shared `ID3D11Device` and samples the same texture across every visible monitor using a per-monitor 16-byte `float4 uvRect` constant buffer (`clone` aspect-fill or `span` virtual-desktop slice).

```mermaid
flowchart LR
  subgraph Offline["Offline (once)"]
    MP4["Source MP4"] --> FF["ffmpeg\n(scale, crop, fps, rgba)"]
    FF --> WZP["wzpack.exe\n(BC1 4×4 encoder)"]
    WZP --> WZV[".wzv container\n(4 KB header + aligned frames)"]
  end

  subgraph Runtime["lwcpp.exe (194 KB, zero external DLLs)"]
    WZV --> IO["CreateFileW\nFILE_FLAG_NO_BUFFERING"]
    IO --> TEX["Reusable BC1\nID3D11Texture2D"]
    TEX --> D3D["Shared ID3D11Device\n(no VIDEO_SUPPORT, no worker threads)"]
    D3D --> SC0["IDXGISwapChain1\nFLIP_DISCARD (2 buffers)"]
    D3D --> SC1["IDXGISwapChain1\nFLIP_DISCARD (2 buffers)"]
    SC0 --> W0["WorkerW child HWND 0"]
    SC1 --> W1["WorkerW child HWND 1"]
  end
```

## Quick Start

### Prerequisites

- **OS:** Windows 10/11 (x64)
- **Build:** Visual Studio 2022 Build Tools (VC++ x64 workload, Windows SDK with `fxc.exe`, CMake 3.25+, Ninja)
- **Asset conversion:** `ffmpeg` in `PATH` (or passed via `-FfmpegPath`)

### 1. Build

```bat
build.cmd
```

Outputs `build\lwcpp.exe` (~194 KB), `build\wzpack.exe` (~139 KB), and `build\lwcpp-setup.exe` (~488 KB) with zero `/W4` warnings.

Optional SegmentHeap build:

```bat
build.cmd build_seg "-DWZ_SEGMENT_HEAP=ON"
```

### 2. Install as Daily Driver

Download and run **`lwcpp-setup.exe`** (single-file per-user installer, ~490 KB, no admin required):

1. Installs `lwcpp.exe`, `wzpack.exe`, and helper scripts to `%LOCALAPPDATA%\lwcpp`.
2. Enables **Start with Windows** by default, creates a Start Menu shortcut (`lw.cpp`), and registers a Windows Uninstall entry.
3. On first install, opens a file picker — **just select your `.mp4` (or `.wzv`)**.
4. If `ffmpeg` isn't installed yet, downloads portable `ffmpeg.exe` automatically into `%LOCALAPPDATA%\lwcpp\ffmpeg.exe`, converts the MP4 once, and starts playing behind your desktop icons.

Or install from source with a wallpaper pre-configured:

```powershell
.\tools\install.ps1 -SourceVideo "C:\path\to\live-wallpaper.mp4" -Fps 30 -Mode clone -Launch
```

Uninstall from Windows Settings → Apps, or via:

```powershell
.\tools\uninstall.ps1
```

### 3. Prepare Wallpaper Assets (Manual)

```powershell
# Recommended: GPU-native BC1 streaming container (.wzv) — < 10 MB commit
.\tools\prepare_wallpaper.ps1 -InputPath "path\to\source.mp4" -OutputPath "assets\wallpaper_1368x768.wzv" -Width 1366 -Height 768 -Fps 24 -Mode raw-bc1
.\tools\prepare_wallpaper.ps1 -InputPath "path\to\source.mp4" -OutputPath "assets\wallpaper_2732x768.wzv" -Width 2732 -Height 768 -Fps 24 -Mode raw-bc1

# Smooth 30 fps (no extra RAM, +25% disk size)
.\tools\prepare_wallpaper.ps1 -InputPath "path\to\source.mp4" -OutputPath "assets\wallpaper_1368x768.wzv" -Width 1366 -Height 768 -Fps 30 -Mode raw-bc1

# Optional: Optimized H.264 MP4 (small on disk, ~54 MB commit on AMD DXVA)
.\tools\prepare_wallpaper.ps1 -InputPath "path\to\source.mp4" -OutputPath "assets\wallpaper_1366x768.mp4" -Width 1366 -Height 768 -Fps 24 -Mode h264
```

### 4. Run

```powershell
# Launch using saved %LOCALAPPDATA%\lwcpp\config.ini
.\build\lwcpp.exe

# Clone across all monitors (default)
.\build\lwcpp.exe --video "assets\wallpaper_1368x768.wzv" --mode clone

# Span seamlessly across dual monitors
.\build\lwcpp.exe --video "assets\wallpaper_2732x768.wzv" --mode span

# Single monitor (0 = primary, 1 = secondary)
.\build\lwcpp.exe --video "assets\wallpaper_1368x768.wzv" --mode single --monitor 1

# Pass an .mp4 directly — auto-converts once to %LOCALAPPDATA%\lwcpp\cache\
.\build\lwcpp.exe --video "path\to\wallpaper.mp4" --mode clone --fps 30

# Graceful exit (restores saved static wallpaper)
.\build\lwcpp.exe --exit
```

## System Tray

Right-click the tray icon for minimal, zero-framework controls:

1. **Pause / Resume**
2. **Display Mode** (`Clone All` / `Span Across` / `Primary Only`)
3. **Select Wallpaper...** (`GetOpenFileNameW`)
4. **Start with Windows** (`HKCU\Software\Microsoft\Windows\CurrentVersion\Run\lwcpp`)
5. **Exit** (clean teardown + restores static wallpaper)

## CLI Reference

| Flag | Default | Description |
| :--- | :--- | :--- |
| `--video <path>` | `config.ini` | `.wzv` or `.mp4` (`.mp4` auto-converts to `%LOCALAPPDATA%\lwcpp\cache\` unless `--allow-mp4`) |
| `--mode clone\|span\|single` | `clone` | Multi-monitor layout mode |
| `--monitor <index>` | `0` | 0-based monitor index for `single` mode (`0` = primary) |
| `--fps <N>` | `0` | Optional present-rate cap (`0` = native timestamps; auto-convert defaults to `30` fps) |
| `--swapchain per-monitor\|virtual` | `per-monitor` | One swap chain per monitor or one virtual-desktop swap chain |
| `--tier 1\|2` | `2` | `1` = baseline, `2` = aggressive working-set and frame-latency trimming |
| `--allow-mp4` | off | Open `.mp4` via Media Foundation DXVA instead of converting to `.wzv` |
| `--allow-threadopt` | off | Re-enable D3D11 internal worker threads |
| `--no-min-output-samples` | off | Skip `MF_SA_MINIMUM_OUTPUT_SAMPLE_COUNT=1` on MF path |
| `--no-tray` | off | Disable system tray icon |
| `--bench <sec>` / `--bench-out <path>` | off | Export 1 Hz telemetry CSV and `.summary.txt` |
| `--floor-probe` / `--probe-out <path>` | off | Staged memory + loaded DLL inventory probe |
| `--exit` | off | Gracefully terminate running instance and restore static wallpaper |

## Project Structure

```text
lw.cpp/
├── CMakeLists.txt
├── build.cmd
├── lwcpp.manifest
├── lwcpp_segheap.manifest
├── shaders/
│   ├── fullscreen_vs.hlsl
│   ├── nv12_to_rgb_ps.hlsl
│   └── rgb_ps.hlsl
├── src/
│   ├── main.cpp            # Entry point, CLI, auto-WZV conversion, message loop, tray
│   ├── workerw.hpp/.cpp    # Progman/WorkerW discovery, EnumDisplayMonitors, child HWNDs
│   ├── renderer.hpp/.cpp   # Shared D3D11 device, SwapChains, UV-rect shaders
│   ├── decoder.hpp/.cpp    # WZV1 BC1 streamer + optional MF zero-copy decoder
│   ├── occlusion.hpp/.cpp  # Per-monitor WinEvent occlusion hooks
│   └── benchmark.hpp/.cpp  # --bench sampler, --floor-probe, module inventory
├── tools/
│   ├── install.ps1         # Local daily-driver installer + Start Menu shortcut + autostart
│   ├── uninstall.ps1       # Clean uninstaller
│   ├── prepare_wallpaper.ps1
│   ├── wzpack.cpp          # BC1 encoder + WZV1 container packer
│   └── wz_test.ps1         # Automated dual-monitor functional & leak tests
└── docs/
    ├── BENCHMARK_PROOF.md  # Full Tier 1 -> 2 -> 3B proof and module breakdown
    ├── bench/              # Raw CSV telemetry and floor probes
    └── img/                # Verification screenshots
```

## Verification

Run the automated dual-monitor functional, occlusion, hot-plug leak, and wallpaper-restore suite:

```powershell
.\tools\wz_test.ps1
```

## Documentation

- [`docs/BENCHMARK_PROOF.md`](docs/BENCHMARK_PROOF.md) — Empirical floor probes, per-DLL private working set breakdown, and Tier 1 → Tier 2 → Tier 3B escalation telemetry.
- [`docs/bench/`](docs/bench/) — Raw 1 Hz CSV logs and `Get-Counter` cross-check outputs.

## License

[MIT](LICENSE) © 2026 Handaru Daniswara

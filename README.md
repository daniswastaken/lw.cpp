<p align="center">
  <img src="docs/img/banner.png" alt="lw.cpp" width="100%" />
</p>

<h1 align="center">lw.cpp</h1>

<p align="center">
  Animated desktop wallpapers for Windows 10/11.<br/>
  <strong>Under 10 MB RAM. Almost zero CPU. No bloat.</strong>
</p>

<p align="center">
  <a href="https://github.com/daniswastaken/lw.cpp/releases/latest"><strong>Download Installer</strong></a>
  ·
  <a href="#install">Install</a>
  ·
  <a href="#preview">Preview</a>
  ·
  <a href="#benchmarks">Benchmarks</a>
  ·
  <a href="LICENSE">MIT License</a>
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-1fa669?style=flat-square&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCIgZmlsbD0ibm9uZSIgc3Ryb2tlPSJ3aGl0ZSIgc3Ryb2tlLXdpZHRoPSIyLjIiIHN0cm9rZS1saW5lY2FwPSJyb3VuZCIgc3Ryb2tlLWxpbmVqb2luPSJyb3VuZCI%2BPHBhdGggZD0ibTE2IDE2IDMtOCAzIDhjLS44Ny42NS0xLjkyIDEtMyAxcy0yLjEzLS4zNS0zLTFaIi8%2BPHBhdGggZD0ibTIgMTYgMy04IDMgOGMtLjg3LjY1LTEuOTIgMS0zIDFzLTIuMTMtLjM1LTMtMVoiLz48cGF0aCBkPSJNNyAyMWgxMCIvPjxwYXRoIGQ9Ik0xMiAzdjE4Ii8%2BPHBhdGggZD0iTTMgN2gyYzIgMCA1LTEgNy0yIDIgMSA1IDIgNyAyaDIiLz48L3N2Zz4%3D" alt="MIT License" /></a>
  <img src="https://img.shields.io/badge/Windows-10%20%2F%2011%20x64-0078D4?style=flat-square&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCIgZmlsbD0id2hpdGUiPjxwYXRoIGQ9Ik0yIDMuNWg5djhIMnpNMTMgMy41aDl2OGgtOXpNMiAxM2g5djhIMnpNMTMgMTNoOXY4aC05eiIvPjwvc3ZnPg%3D%3D" alt="Windows x64" />
  <img src="https://img.shields.io/badge/RAM-2.4%20MB-1fa669?style=flat-square&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCIgZmlsbD0ibm9uZSIgc3Ryb2tlPSJ3aGl0ZSIgc3Ryb2tlLXdpZHRoPSIyLjIiIHN0cm9rZS1saW5lY2FwPSJyb3VuZCIgc3Ryb2tlLWxpbmVqb2luPSJyb3VuZCI%2BPHBhdGggZD0iTTYgMTl2LTNNMTAgMTl2LTNNMTQgMTl2LTNNMTggMTl2LTNNOCAxMVY5TTE2IDExVjlNMTIgMTFWOU0yIDE1aDIwIi8%2BPHJlY3Qgd2lkdGg9IjIwIiBoZWlnaHQ9IjEwIiB4PSIyIiB5PSI1IiByeD0iMiIvPjwvc3ZnPg%3D%3D" alt="RAM usage" />
  <img src="https://img.shields.io/badge/CPU-0.15%25-1fa669?style=flat-square&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCIgZmlsbD0ibm9uZSIgc3Ryb2tlPSJ3aGl0ZSIgc3Ryb2tlLXdpZHRoPSIyLjIiIHN0cm9rZS1saW5lY2FwPSJyb3VuZCIgc3Ryb2tlLWxpbmVqb2luPSJyb3VuZCI%2BPHJlY3Qgd2lkdGg9IjEyIiBoZWlnaHQ9IjEyIiB4PSI2IiB5PSI2IiByeD0iMiIvPjxwYXRoIGQ9Ik05IDJ2NE0xNSAydjRNOSAxOHY0TTE1IDE4djRNMiA5aDRNMiAxNWg0TTE4IDloNE0xOCAxNWg0Ii8%2BPC9zdmc%2B" alt="CPU usage" />
  <img src="https://img.shields.io/badge/app%20size-194%20KB-555?style=flat-square&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCIgZmlsbD0ibm9uZSIgc3Ryb2tlPSJ3aGl0ZSIgc3Ryb2tlLXdpZHRoPSIyLjIiIHN0cm9rZS1saW5lY2FwPSJyb3VuZCIgc3Ryb2tlLWxpbmVqb2luPSJyb3VuZCI%2BPHBhdGggZD0ibTcuNSA0LjI3IDkgNS4xNSIvPjxwYXRoIGQ9Ik0yMSA4YTIgMiAwIDAgMC0xLTEuNzNsLTctNGEyIDIgMCAwIDAtMiAwbC03IDRBMiAyIDAgMCAwIDMgOHY4YTIgMiAwIDAgMCAxIDEuNzNsNyA0YTIgMiAwIDAgMCAyIDBsNy00QTIgMiAwIDAgMCAyMSAxNloiLz48cGF0aCBkPSJtMy4zIDcgOC43IDUgOC43LTUiLz48cGF0aCBkPSJNMTIgMjJWMTIiLz48L3N2Zz4%3D" alt="App size" />
</p>

<p align="center">
  <img src="docs/img/tier3b_clone.png" alt="lw.cpp running on dual monitors" width="100%" />
</p>

## Why lw.cpp?

- **Stupidly light** — ~2.4 MB RAM (Task Manager) and ~0.15% CPU on two monitors.
- **Auto-pauses** — Drops to **0% CPU** when games or fullscreen apps cover your screens.
- **Multi-monitor ready** — Clone across screens, span one wide video, or pick one monitor.
- **One-file setup** — No account, no store, no browser engine, no admin prompt.
- **Starts with Windows** — Set your wallpaper once and forget it.

## Install

1. Download **`lwcpp-setup.exe`** from [**Releases**](https://github.com/daniswastaken/lw.cpp/releases/latest).
2. Run it and **pick your `.mp4` video**.
3. Done. Wait a few seconds while it prepares your wallpaper — it starts automatically behind your icons and on every Windows boot.

> Change wallpaper, pause, switch between Clone / Span / Single, or exit from the **system tray icon**.  
> Uninstall anytime from **Windows Settings → Apps → lw.cpp**.

## Preview

| Clone | Span | Single Monitor |
| :---: | :---: | :---: |
| <img src="docs/img/tier3b_clone.png" alt="Clone mode" /> | <img src="docs/img/tier3b_span.png" alt="Span mode" /> | <img src="docs/img/tier3b_single_m1.png" alt="Single monitor mode" /> |

## Benchmarks

Tested on dual `1366×768` monitors (Windows 10, AMD Athlon Gold 3150U, Radeon Vega iGPU).

| Mode | RAM (Task Manager) | RAM (Commit) | CPU (Visible) | CPU (Covered) |
| :--- | ---: | ---: | ---: | ---: |
| **Default (`.wzv`)** | **2.43 MB** | **8.46 MB** | **0.14–0.16%** | **0.000%** |
| Direct `.mp4` (trimmed) | 6.50 MB | 54.23 MB | 0.10% | 0.000% |
| Direct `.mp4` (baseline) | 13.47 MB | 98.67 MB | 0.13% | 0.000% |

Full test logs and proof: [`docs/BENCHMARK_PROOF.md`](docs/BENCHMARK_PROOF.md).

<details>
<summary><strong>For developers (build, CLI & manual asset prep)</strong></summary>

### Build (Windows x64, VS 2022 Build Tools, CMake 3.25+, Ninja)

```bat
build.cmd
```

Produces `build\lwcpp.exe` (~194 KB), `build\wzpack.exe` (~139 KB), and `build\lwcpp-setup.exe` (~493 KB).

### Manual CLI Usage

```powershell
.\lwcpp.exe --video "path\to\wallpaper.mp4" --mode clone --fps 30
.\lwcpp.exe --video "path\to\wallpaper.wzv" --mode span
.\lwcpp.exe --video "path\to\wallpaper.wzv" --mode single --monitor 1
.\lwcpp.exe --exit
```

### Flags

| Flag | Default | Description |
| :--- | :--- | :--- |
| `--video <path>` | `config.ini` | `.wzv` or `.mp4` (auto-converts `.mp4` to `.wzv`) |
| `--mode clone\|span\|single` | `clone` | Multi-monitor layout |
| `--monitor <index>` | `0` | Target monitor for `single` mode |
| `--fps <N>` | `0` | Present cap (`0` = native) |
| `--allow-mp4` | off | Play `.mp4` directly via Media Foundation |
| `--bench <sec>` | off | Export 1 Hz telemetry CSV |
| `--floor-probe` | off | Dump staged memory + DLL inventory |
| `--exit` | off | Stop running instance and restore wallpaper |

</details>

## License

[MIT](LICENSE) © 2026 Handaru Daniswara

#include "benchmark.hpp"
#include <psapi.h>
#include <cstdarg>

static uint64_t FileTimeToU64(const FILETIME& ft) {
    ULARGE_INTEGER uli{};
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    return uli.QuadPart;
}

static void WriteAll(HANDLE h, const char* buf, size_t len) {
    if (h == INVALID_HANDLE_VALUE || !buf || len == 0) return;
    size_t sent = 0;
    while (sent < len) {
        DWORD chunk = (len - sent > 0x10000000u) ? 0x10000000u : static_cast<DWORD>(len - sent);
        DWORD wrote = 0;
        if (!WriteFile(h, buf + sent, chunk, &wrote, nullptr) || wrote == 0) break;
        sent += wrote;
    }
}

static void FilePrintf(HANDLE h, const char* fmt, ...) {
    if (h == INVALID_HANDLE_VALUE) return;
    char line[2048];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    if (n > 0) {
        size_t len = (static_cast<size_t>(n) < sizeof(line)) ? static_cast<size_t>(n) : (sizeof(line) - 1);
        WriteAll(h, line, len);
    }
}

static void MakeDerivedPath(WCHAR* dst, size_t cap, const WCHAR* base, const WCHAR* suffix) {
    CopyWide(dst, cap, base);
    size_t len = wcslen(dst);
    const size_t sLen = wcslen(suffix);
    if (len + sLen + 1 <= cap) {
        wcscat(dst, suffix);
    }
}

static void MakeCsvPathFromTxt(WCHAR* dst, size_t cap, const WCHAR* txtPath) {
    CopyWide(dst, cap, txtPath);
    size_t len = wcslen(dst);
    if (len >= 4 && _wcsicmp(dst + len - 4, L".txt") == 0) {
        wcscpy(dst + len - 4, L".csv");
    } else if (len + 5 <= cap) {
        wcscat(dst, L".csv");
    }
}

static double QueryPrivateWorkingSetMb() {
    HANDLE proc = GetCurrentProcess();
    size_t entryCount = 4096;
    for (int attempt = 0; attempt < 6; ++attempt) {
        const size_t bytes = sizeof(ULONG_PTR) + entryCount * sizeof(PSAPI_WORKING_SET_BLOCK);
        auto* ws = static_cast<PSAPI_WORKING_SET_INFORMATION*>(HeapAlloc(GetProcessHeap(), 0, bytes));
        if (!ws) return 0.0;
        if (QueryWorkingSet(proc, ws, static_cast<DWORD>(bytes))) {
            size_t privPages = 0;
            for (ULONG_PTR i = 0; i < ws->NumberOfEntries; ++i) {
                if (!ws->WorkingSetInfo[i].Shared) {
                    ++privPages;
                }
            }
            HeapFree(GetProcessHeap(), 0, ws);
            return (static_cast<double>(privPages) * 4096.0) / (1024.0 * 1024.0);
        }
        DWORD err = GetLastError();
        ULONG_PTR needed = ws->NumberOfEntries;
        HeapFree(GetProcessHeap(), 0, ws);
        if (err != ERROR_BAD_LENGTH) return 0.0;
        entryCount = static_cast<size_t>(needed) + 1024;
    }
    return 0.0;
}

static size_t QueryModulePrivateKb(HANDLE proc, uintptr_t base, size_t imageSize) {
    if (base == 0 || imageSize == 0) return 0;
    const size_t pages = (imageSize + 4095u) / 4096u;
    static constexpr size_t CHUNK = 512;
    PSAPI_WORKING_SET_EX_INFORMATION info[CHUNK]{};

    size_t privPages = 0;
    for (size_t offset = 0; offset < pages; offset += CHUNK) {
        size_t count = pages - offset;
        if (count > CHUNK) count = CHUNK;
        for (size_t i = 0; i < count; ++i) {
            info[i].VirtualAddress = reinterpret_cast<PVOID>(base + (offset + i) * 4096u);
            info[i].VirtualAttributes.Flags = 0;
        }
        if (!QueryWorkingSetEx(proc, info, static_cast<DWORD>(count * sizeof(PSAPI_WORKING_SET_EX_INFORMATION)))) {
            break;
        }
        for (size_t i = 0; i < count; ++i) {
            if (info[i].VirtualAttributes.Valid && !info[i].VirtualAttributes.Shared) {
                ++privPages;
            }
        }
    }
    return privPages * 4u;
}

static void FormatOcclusionMask(char* out, size_t cap, int monitorCount, uint32_t targetMask, uint32_t visibleMask) {
    size_t pos = 0;
    out[0] = '\0';
    for (int i = 0; i < monitorCount && i < MAX_MONITORS; ++i) {
        const char* tag = ((targetMask & (1u << i)) == 0) ? "OFF"
                        : ((visibleMask & (1u << i)) != 0) ? "VIS"
                        : "OCC";
        int n = snprintf(out + pos, cap - pos, "%sM%d:%s", (pos > 0) ? " " : "", i, tag);
        if (n <= 0 || pos + static_cast<size_t>(n) >= cap) break;
        pos += static_cast<size_t>(n);
    }
}

bool BenchRecorder::Start(int durationSec, const WCHAR* outPath) {
    Reset();
    if (durationSec <= 0) return false;

    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    m_logicalCores = (si.dwNumberOfProcessors > 0) ? si.dwNumberOfProcessors : 1;

    m_samples = static_cast<BenchSample*>(
        HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(BenchSample) * static_cast<size_t>(durationSec)));
    if (!m_samples) return false;

    m_capacity = durationSec;
    m_count = 0;
    CopyWide(m_outPath, MAX_PATH, (outPath && outPath[0]) ? outPath : L"bench_results.csv");

    FILETIME ct{}, et{}, kt{}, ut{};
    GetProcessTimes(GetCurrentProcess(), &ct, &et, &kt, &ut);
    m_prevKernel = FileTimeToU64(kt);
    m_prevUser = FileTimeToU64(ut);
    m_prevQpc = QpcNow();
    m_active = true;
    return true;
}

void BenchRecorder::AccumulateDecode(double decodeMs) {
    if (!m_active) return;
    m_decodeSumMs += decodeMs;
    m_decodeCount += 1;
}

void BenchRecorder::AccumulatePresent(const FramePresentStats& stats) {
    if (!m_active) return;
    for (int i = 0; i < MAX_MONITORS; ++i) {
        m_presentSumMs[i] += stats.presentMsByMonitor[i];
        m_presentCount[i] += stats.presentCountByMonitor[i];
    }
    m_framesInSec += stats.framesPresented;
}

bool BenchRecorder::Tick(int monitorCount, uint32_t targetMask, uint32_t visibleMask, bool) {
    if (!m_active || m_count >= m_capacity) return true;

    FILETIME ct{}, et{}, kt{}, ut{};
    GetProcessTimes(GetCurrentProcess(), &ct, &et, &kt, &ut);
    const uint64_t curKernel = FileTimeToU64(kt);
    const uint64_t curUser = FileTimeToU64(ut);
    const int64_t curQpc = QpcNow();

    const int64_t wallHns = QpcToHns(curQpc - m_prevQpc);
    double cpuPct = 0.0;
    if (wallHns > 0) {
        const double dCpu = static_cast<double>((curKernel - m_prevKernel) + (curUser - m_prevUser));
        cpuPct = (dCpu * 100.0) / (static_cast<double>(wallHns) * static_cast<double>(m_logicalCores));
    }

    m_prevKernel = curKernel;
    m_prevUser = curUser;
    m_prevQpc = curQpc;

    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc));

    BenchSample& s = m_samples[m_count];
    s.tSec = m_count + 1;
    s.privateMb = static_cast<double>(pmc.PrivateUsage) / (1024.0 * 1024.0);
    s.wsMb = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    s.cpuPct = cpuPct;
    s.decodeMs = (m_decodeCount > 0) ? (m_decodeSumMs / static_cast<double>(m_decodeCount)) : 0.0;
    for (int i = 0; i < MAX_MONITORS; ++i) {
        s.presentMs[i] = (m_presentCount[i] > 0)
            ? (m_presentSumMs[i] / static_cast<double>(m_presentCount[i]))
            : 0.0;
        m_presentSumMs[i] = 0.0;
        m_presentCount[i] = 0;
    }
    s.frames = m_framesInSec;
    s.monitorCount = monitorCount;
    s.targetMask = targetMask;
    s.visibleMask = visibleMask;

    m_decodeSumMs = 0.0;
    m_decodeCount = 0;
    m_framesInSec = 0;
    m_count += 1;

    return m_count >= m_capacity;
}

bool BenchRecorder::WriteOutputs(const char* decodeLabel, int tier, const Config& cfg) {
    if (!m_samples || m_count <= 0) return false;

    HANDLE hCsv = CreateFileW(m_outPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hCsv != INVALID_HANDLE_VALUE) {
        FilePrintf(hCsv, "t_s,private_mb,ws_mb,cpu_pct,decode_ms,present_ms_m0,present_ms_m1,present_ms_m2,present_ms_m3,present_ms_m4,present_ms_m5,present_ms_m6,present_ms_m7,frames,monitors,occlusion\n");
        for (int i = 0; i < m_count; ++i) {
            const BenchSample& s = m_samples[i];
            char occ[128];
            FormatOcclusionMask(occ, sizeof(occ), s.monitorCount, s.targetMask, s.visibleMask);
            FilePrintf(hCsv,
                "%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%u,%d,%s\n",
                s.tSec, s.privateMb, s.wsMb, s.cpuPct, s.decodeMs,
                s.presentMs[0], s.presentMs[1], s.presentMs[2], s.presentMs[3],
                s.presentMs[4], s.presentMs[5], s.presentMs[6], s.presentMs[7],
                s.frames, s.monitorCount, occ);
        }
        CloseHandle(hCsv);
    }

    WCHAR sumPath[MAX_PATH];
    MakeDerivedPath(sumPath, MAX_PATH, m_outPath, L".summary.txt");
    HANDLE hSum = CreateFileW(sumPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    auto writeStats = [&](const char* label, int startIdx) {
        if (startIdx >= m_count) return;
        double minPriv = 1e9, maxPriv = 0.0, sumPriv = 0.0;
        double minWs = 1e9, maxWs = 0.0, sumWs = 0.0;
        double minCpu = 1e9, maxCpu = 0.0, sumCpu = 0.0;
        double sumDec = 0.0;
        uint64_t sumFrames = 0;
        int n = 0;
        for (int i = startIdx; i < m_count; ++i) {
            const BenchSample& s = m_samples[i];
            if (s.privateMb < minPriv) minPriv = s.privateMb;
            if (s.privateMb > maxPriv) maxPriv = s.privateMb;
            sumPriv += s.privateMb;
            if (s.wsMb < minWs) minWs = s.wsMb;
            if (s.wsMb > maxWs) maxWs = s.wsMb;
            sumWs += s.wsMb;
            if (s.cpuPct < minCpu) minCpu = s.cpuPct;
            if (s.cpuPct > maxCpu) maxCpu = s.cpuPct;
            sumCpu += s.cpuPct;
            sumDec += s.decodeMs;
            sumFrames += s.frames;
            ++n;
        }
        FilePrintf(hSum,
            "[%s] n=%d | PrivateUsage MB: min=%.3f avg=%.3f max=%.3f | WorkingSet MB: min=%.3f avg=%.3f max=%.3f | CPU%%: min=%.3f avg=%.3f max=%.3f | decode_ms avg=%.3f | frames=%llu\n",
            label, n,
            minPriv, sumPriv / n, maxPriv,
            minWs, sumWs / n, maxWs,
            minCpu, sumCpu / n, maxCpu,
            sumDec / n,
            static_cast<unsigned long long>(sumFrames));
    };

    if (hSum != INVALID_HANDLE_VALUE) {
        const double privWsMb = QueryPrivateWorkingSetMb();
        FilePrintf(hSum, "lw.cpp bench summary | tier=%d | swapchain=%s | mode=%s | decode=%s | logical_cores=%lu\n",
            tier,
            (cfg.swapchainMode == SwapchainMode::Virtual) ? "virtual" : "per-monitor",
            (cfg.mode == DisplayMode::Clone) ? "clone" : (cfg.mode == DisplayMode::Span ? "span" : "single"),
            decodeLabel ? decodeLabel : "UNKNOWN",
            m_logicalCores);
        FilePrintf(hSum, "End Private Working Set (QueryWorkingSet !Shared): %.3f MB\n", privWsMb);
        writeStats("ALL", 0);
        writeStats("STEADY t>=10", (m_count >= 10) ? 9 : 0);
        CloseHandle(hSum);
    }

    return true;
}

void BenchRecorder::Reset() {
    if (m_samples) {
        HeapFree(GetProcessHeap(), 0, m_samples);
        m_samples = nullptr;
    }
    m_active = false;
    m_capacity = 0;
    m_count = 0;
    m_decodeSumMs = 0.0;
    m_decodeCount = 0;
    m_framesInSec = 0;
    for (int i = 0; i < MAX_MONITORS; ++i) {
        m_presentSumMs[i] = 0.0;
        m_presentCount[i] = 0;
    }
}

bool FloorProbe::Begin(const WCHAR* outPath) {
    End();
    CopyWide(m_txtPath, MAX_PATH, (outPath && outPath[0]) ? outPath : L"floor_probe.txt");
    MakeCsvPathFromTxt(m_csvPath, MAX_PATH, m_txtPath);

    m_prevMods = static_cast<ModSnap*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ModSnap) * MAX_MODULES));
    m_curMods = static_cast<ModSnap*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ModSnap) * MAX_MODULES));
    if (!m_prevMods || !m_curMods) {
        End();
        return false;
    }

    m_txtFile = CreateFileW(m_txtPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    m_csvFile = CreateFileW(m_csvPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (m_csvFile != INVALID_HANDLE_VALUE) {
        FilePrintf(m_csvFile, "stage,private_mb,delta_private_mb,ws_mb,private_ws_mb,delta_private_ws_mb,mem_private_mb,mem_image_mb,mem_mapped_mb,module_count,note\n");
    }

    m_prevModCount = 0;
    m_curModCount = 0;
    m_prevPrivateMb = 0.0;
    m_prevWsMb = 0.0;
    m_prevPrivWsMb = 0.0;
    m_active = true;
    return true;
}

struct PrivAlloc {
    uintptr_t base;
    size_t committed;
};

static void WalkVirtualMemory(
    size_t* outPrivate,
    size_t* outImage,
    size_t* outMapped,
    PrivAlloc top10[10])
{
    *outPrivate = 0;
    *outImage = 0;
    *outMapped = 0;
    for (int i = 0; i < 10; ++i) {
        top10[i] = PrivAlloc{};
    }

    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t addr = 0;
    uintptr_t curAllocBase = 0;
    size_t curAllocBytes = 0;

    auto flushAlloc = [&]() {
        if (curAllocBase == 0 || curAllocBytes == 0) return;
        int minIdx = -1;
        for (int i = 0; i < 10; ++i) {
            if (top10[i].committed < curAllocBytes) {
                if (minIdx < 0 || top10[i].committed < top10[minIdx].committed) {
                    minIdx = i;
                }
            }
        }
        if (minIdx >= 0) {
            top10[minIdx].base = curAllocBase;
            top10[minIdx].committed = curAllocBytes;
        }
        curAllocBase = 0;
        curAllocBytes = 0;
    };

    while (VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) == sizeof(mbi)) {
        if (mbi.State == MEM_COMMIT) {
            if (mbi.Type == MEM_PRIVATE) {
                *outPrivate += mbi.RegionSize;
                uintptr_t ab = reinterpret_cast<uintptr_t>(mbi.AllocationBase);
                if (ab != curAllocBase) {
                    flushAlloc();
                    curAllocBase = ab;
                }
                curAllocBytes += mbi.RegionSize;
            } else {
                flushAlloc();
                if (mbi.Type == MEM_IMAGE) {
                    *outImage += mbi.RegionSize;
                } else if (mbi.Type == MEM_MAPPED) {
                    *outMapped += mbi.RegionSize;
                }
            }
        } else {
            flushAlloc();
        }
        const uintptr_t next = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (next <= addr) break;
        addr = next;
    }
    flushAlloc();

    // Sort descending
    for (int i = 0; i < 10; ++i) {
        for (int j = i + 1; j < 10; ++j) {
            if (top10[j].committed > top10[i].committed) {
                PrivAlloc tmp = top10[i];
                top10[i] = top10[j];
                top10[j] = tmp;
            }
        }
    }
}

void FloorProbe::RecordStage(const char* stageName, const char* note) {
    if (!m_active) return;

    HANDLE proc = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    GetProcessMemoryInfo(proc, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc));

    const double privMb = static_cast<double>(pmc.PrivateUsage) / (1024.0 * 1024.0);
    const double wsMb = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    const double privWsMb = QueryPrivateWorkingSetMb();

    const double dPriv = privMb - m_prevPrivateMb;
    const double dPrivWs = privWsMb - m_prevPrivWsMb;

    size_t vmPriv = 0, vmImg = 0, vmMap = 0;
    PrivAlloc top10[10]{};
    WalkVirtualMemory(&vmPriv, &vmImg, &vmMap, top10);

    HMODULE rawMods[MAX_MODULES]{};
    DWORD cbNeeded = 0;
    m_curModCount = 0;
    if (EnumProcessModulesEx(proc, rawMods, sizeof(rawMods), &cbNeeded, LIST_MODULES_ALL)) {
        int count = static_cast<int>(cbNeeded / sizeof(HMODULE));
        if (count > MAX_MODULES) count = MAX_MODULES;
        for (int i = 0; i < count; ++i) {
            MODULEINFO mi{};
            GetModuleInformation(proc, rawMods[i], &mi, sizeof(mi));
            ModSnap& ms = m_curMods[m_curModCount++];
            ms.mod = rawMods[i];
            ms.base = reinterpret_cast<uintptr_t>(mi.lpBaseOfDll);
            ms.imageSize = mi.SizeOfImage;
            ms.privateKb = QueryModulePrivateKb(proc, ms.base, ms.imageSize);
            if (GetModuleBaseNameA(proc, rawMods[i], ms.name, sizeof(ms.name)) == 0) {
                snprintf(ms.name, sizeof(ms.name), "<unknown>");
            }
        }
    }

    FilePrintf(m_txtFile,
        "\n=== Stage: %s %s===\n"
        "  PrivateUsage: %.3f MB (delta %+.3f MB)\n"
        "  WorkingSet:   %.3f MB\n"
        "  PrivateWS:    %.3f MB (delta %+.3f MB)\n"
        "  VirtualQuery: MEM_PRIVATE=%.3f MB | MEM_IMAGE=%.3f MB | MEM_MAPPED=%.3f MB\n"
        "  Modules:      %d\n",
        stageName,
        (note && note[0]) ? note : "",
        privMb, dPriv,
        wsMb,
        privWsMb, dPrivWs,
        static_cast<double>(vmPriv) / (1024.0 * 1024.0),
        static_cast<double>(vmImg) / (1024.0 * 1024.0),
        static_cast<double>(vmMap) / (1024.0 * 1024.0),
        m_curModCount);

    FilePrintf(m_csvFile,
        "%s,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%s\n",
        stageName, privMb, dPriv, wsMb, privWsMb, dPrivWs,
        static_cast<double>(vmPriv) / (1024.0 * 1024.0),
        static_cast<double>(vmImg) / (1024.0 * 1024.0),
        static_cast<double>(vmMap) / (1024.0 * 1024.0),
        m_curModCount,
        (note && note[0]) ? note : "");

    int newModCount = 0;
    for (int i = 0; i < m_curModCount; ++i) {
        bool seen = false;
        for (int j = 0; j < m_prevModCount; ++j) {
            if (m_curMods[i].mod == m_prevMods[j].mod) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            if (newModCount == 0) {
                FilePrintf(m_txtFile, "  New modules:\n");
            }
            FilePrintf(m_txtFile, "    + %-36s size=%6.1f KB  privWS=%6zu KB\n",
                m_curMods[i].name,
                static_cast<double>(m_curMods[i].imageSize) / 1024.0,
                m_curMods[i].privateKb);
            ++newModCount;
        }
    }

    FilePrintf(m_txtFile, "  Top MEM_PRIVATE committed allocations:\n");
    for (int i = 0; i < 10; ++i) {
        if (top10[i].committed == 0) break;
        const char* owner = "";
        for (int m = 0; m < m_curModCount; ++m) {
            if (top10[i].base >= m_curMods[m].base &&
                top10[i].base < m_curMods[m].base + m_curMods[m].imageSize) {
                owner = m_curMods[m].name;
                break;
            }
        }
        FilePrintf(m_txtFile, "    #%d  base=0x%016llx  size=%7.1f KB  %s\n",
            i + 1,
            static_cast<unsigned long long>(top10[i].base),
            static_cast<double>(top10[i].committed) / 1024.0,
            owner);
    }

    memcpy(m_prevMods, m_curMods, sizeof(ModSnap) * static_cast<size_t>(m_curModCount));
    m_prevModCount = m_curModCount;
    m_prevPrivateMb = privMb;
    m_prevWsMb = wsMb;
    m_prevPrivWsMb = privWsMb;
}

void FloorProbe::WriteFinalReport(const char* decodeLabel, const Config& cfg) {
    if (!m_active || m_txtFile == INVALID_HANDLE_VALUE) return;

    FilePrintf(m_txtFile,
        "\n=== Final Module Inventory (%d modules, tier=%d, swapchain=%s, mode=%s, decode=%s) ===\n",
        m_curModCount,
        cfg.tier,
        (cfg.swapchainMode == SwapchainMode::Virtual) ? "virtual" : "per-monitor",
        (cfg.mode == DisplayMode::Clone) ? "clone" : (cfg.mode == DisplayMode::Span ? "span" : "single"),
        decodeLabel ? decodeLabel : "UNKNOWN");

    // Sort a copy by privateKb descending (insertion sort)
    for (int i = 1; i < m_curModCount; ++i) {
        ModSnap key = m_curMods[i];
        int j = i - 1;
        while (j >= 0 && m_curMods[j].privateKb < key.privateKb) {
            m_curMods[j + 1] = m_curMods[j];
            --j;
        }
        m_curMods[j + 1] = key;
    }

    size_t totalModPrivKb = 0;
    for (int i = 0; i < m_curModCount; ++i) {
        totalModPrivKb += m_curMods[i].privateKb;
        FilePrintf(m_txtFile, "  %-40s base=0x%016llx  image=%7.1f KB  privWS=%6zu KB\n",
            m_curMods[i].name,
            static_cast<unsigned long long>(m_curMods[i].base),
            static_cast<double>(m_curMods[i].imageSize) / 1024.0,
            m_curMods[i].privateKb);
    }
    FilePrintf(m_txtFile, "Total per-module image privWS sum: %.3f MB\n",
        static_cast<double>(totalModPrivKb) / 1024.0);
}

void FloorProbe::End() {
    if (m_txtFile != INVALID_HANDLE_VALUE) {
        CloseHandle(m_txtFile);
        m_txtFile = INVALID_HANDLE_VALUE;
    }
    if (m_csvFile != INVALID_HANDLE_VALUE) {
        CloseHandle(m_csvFile);
        m_csvFile = INVALID_HANDLE_VALUE;
    }
    if (m_prevMods) {
        HeapFree(GetProcessHeap(), 0, m_prevMods);
        m_prevMods = nullptr;
    }
    if (m_curMods) {
        HeapFree(GetProcessHeap(), 0, m_curMods);
        m_curMods = nullptr;
    }
    m_prevModCount = 0;
    m_curModCount = 0;
    m_active = false;
}

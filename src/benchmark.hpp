#pragma once

#include "common.hpp"
#include "renderer.hpp"

struct BenchSample {
    int tSec;
    double privateMb;
    double wsMb;
    double cpuPct;
    double decodeMs;
    double presentMs[MAX_MONITORS];
    uint32_t frames;
    int monitorCount;
    uint32_t visibleMask;
    uint32_t targetMask;
};

class BenchRecorder {
public:
    bool Start(int durationSec, const WCHAR* outPath);
    void AccumulateDecode(double decodeMs);
    void AccumulatePresent(const FramePresentStats& stats);
    bool Tick(int monitorCount, uint32_t targetMask, uint32_t visibleMask, bool swDecode);
    bool WriteOutputs(const char* decodeLabel, int tier, const Config& cfg);
    void Reset();

    bool IsActive() const { return m_active; }
    int GetElapsed() const { return m_count; }

private:
    bool m_active = false;
    int m_capacity = 0;
    int m_count = 0;
    DWORD m_logicalCores = 1;
    WCHAR m_outPath[MAX_PATH]{};
    BenchSample* m_samples = nullptr;

    uint64_t m_prevKernel = 0;
    uint64_t m_prevUser = 0;
    int64_t m_prevQpc = 0;

    double m_decodeSumMs = 0.0;
    uint32_t m_decodeCount = 0;
    double m_presentSumMs[MAX_MONITORS]{};
    uint32_t m_presentCount[MAX_MONITORS]{};
    uint32_t m_framesInSec = 0;
};

class FloorProbe {
public:
    bool Begin(const WCHAR* outPath);
    void RecordStage(const char* stageName, const char* note = nullptr);
    void WriteFinalReport(const char* decodeLabel, const Config& cfg);
    void End();

    bool IsActive() const { return m_active; }

private:
    static constexpr int MAX_MODULES = 512;

    struct ModSnap {
        HMODULE mod;
        uintptr_t base;
        size_t imageSize;
        size_t privateKb;
        char name[128];
    };

    bool m_active = false;
    WCHAR m_txtPath[MAX_PATH]{};
    WCHAR m_csvPath[MAX_PATH]{};
    HANDLE m_txtFile = INVALID_HANDLE_VALUE;
    HANDLE m_csvFile = INVALID_HANDLE_VALUE;

    ModSnap* m_prevMods = nullptr;
    int m_prevModCount = 0;
    ModSnap* m_curMods = nullptr;
    int m_curModCount = 0;

    double m_prevPrivateMb = 0.0;
    double m_prevWsMb = 0.0;
    double m_prevPrivWsMb = 0.0;
};

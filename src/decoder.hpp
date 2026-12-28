#pragma once

#include "common.hpp"
#include "renderer.hpp"

struct IMFDXGIDeviceManager;
struct IMFSourceReader;

class Decoder {
public:
    bool Open(
        const WCHAR* path,
        SourceKind kind,
        Renderer& renderer,
        bool minOutputSamples,
        bool* outUvChanged);

    bool ReadNext(Renderer& renderer, double* outDecodeMs, bool* outUvChanged);
    void RebaseClock(int64_t nowQpc);
    void Close();

    SourceKind GetKind() const { return m_kind; }
    uint32_t GetWidth() const { return m_width; }
    uint32_t GetHeight() const { return m_height; }
    uint32_t GetFpsNum() const { return m_fpsNum; }
    uint32_t GetFpsDen() const { return m_fpsDen; }
    int64_t GetCurrentPtsHns() const { return m_ptsOffsetHns + m_lastPtsHns; }
    int64_t GetFrameDurationHns() const { return m_frameDurationHns; }
    bool IsSoftwareDecode() const { return m_swDecode; }
    bool IsMfStarted() const { return m_mfStarted; }
    bool HasFirstFrame() const { return m_hasFirstFrame; }
    HRESULT GetLastHr() const { return m_lastHr; }
    const char* GetLastErrorStep() const { return m_lastErrStep; }

    int64_t GetNextDueQpc(int64_t nowQpc);

    void ShutdownMfIfStarted();

private:
    bool OpenMF(const WCHAR* path, Renderer& renderer, bool minOutputSamples, bool* outUvChanged);
    bool ReadNextMF(Renderer& renderer, bool* outUvChanged);

    bool OpenWZV(const WCHAR* path, Renderer& renderer, bool* outUvChanged);
    bool ReadNextWZV(Renderer& renderer);

    SourceKind m_kind = SourceKind::None;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
    uint32_t m_fpsNum = 24;
    uint32_t m_fpsDen = 1;
    int64_t m_frameDurationHns = 416667;
    int64_t m_durationHns = 0;
    int64_t m_lastPtsHns = 0;
    int64_t m_ptsOffsetHns = 0;
    int64_t m_clockBaseQpc = 0;
    bool m_clockValid = false;
    bool m_hasFirstFrame = false;
    bool m_swDecode = false;
    HRESULT m_lastHr = S_OK;
    const char* m_lastErrStep = "";

    // MF state
    bool m_mfStarted = false;
    UINT m_dxgiResetToken = 0;
    IMFDXGIDeviceManager* m_dxgiManager = nullptr;
    IMFSourceReader* m_reader = nullptr;
    uint8_t* m_swStaging = nullptr;
    size_t m_swStagingSize = 0;

    // WZV state
    HANDLE m_wzvFile = INVALID_HANDLE_VALUE;
    uint8_t* m_wzvBuf = nullptr;
    uint32_t m_wzvFrameCount = 0;
    uint32_t m_wzvFrameBytes = 0;
    uint32_t m_wzvFrameStride = 0;
    uint32_t m_wzvIndex = 0;
};

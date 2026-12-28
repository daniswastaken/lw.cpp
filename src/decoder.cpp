#include "decoder.hpp"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

static constexpr uint32_t WZV_MAGIC = 0x31565A57u; // "WZV1"
static constexpr uint32_t WZV_HEADER_BYTES = 4096u;
static constexpr uint32_t WZV_FORMAT_BC1 = 1u;

struct WzvHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t width;
    uint32_t height;
    uint32_t fpsNum;
    uint32_t fpsDen;
    uint32_t frameCount;
    uint32_t frameBytes;
    uint32_t frameStride;
    uint32_t format;
};

static inline uint32_t HiU32(UINT64 v) { return static_cast<uint32_t>(v >> 32); }
static inline uint32_t LoU32(UINT64 v) { return static_cast<uint32_t>(v & 0xFFFFFFFFu); }

bool Decoder::Open(
    const WCHAR* path,
    SourceKind kind,
    Renderer& renderer,
    bool minOutputSamples,
    bool* outUvChanged)
{
    Close();
    if (outUvChanged) *outUvChanged = false;
    if (!path || path[0] == L'\0' || kind == SourceKind::None) return false;

    m_width = 0;
    m_height = 0;
    m_fpsNum = 24;
    m_fpsDen = 1;
    m_frameDurationHns = 416667;
    m_durationHns = 0;
    m_lastPtsHns = 0;
    m_ptsOffsetHns = 0;
    m_clockBaseQpc = 0;
    m_clockValid = false;
    m_hasFirstFrame = false;
    m_swDecode = false;
    m_lastHr = S_OK;
    m_lastErrStep = "";

    if (kind == SourceKind::WzvBc1) {
        return OpenWZV(path, renderer, outUvChanged);
    }
    return OpenMF(path, renderer, minOutputSamples, outUvChanged);
}

bool Decoder::OpenMF(const WCHAR* path, Renderer& renderer, bool minOutputSamples, bool* outUvChanged) {
    if (!m_mfStarted) {
        HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
        if (FAILED(hr)) { m_lastHr = hr; m_lastErrStep = "MFStartup"; return false; }
        m_mfStarted = true;
    }

    HRESULT hr = MFCreateDXGIDeviceManager(&m_dxgiResetToken, &m_dxgiManager);
    if (FAILED(hr) || !m_dxgiManager) {
        m_lastHr = hr; m_lastErrStep = "MFCreateDXGIDeviceManager";
        Close();
        return false;
    }

    hr = m_dxgiManager->ResetDevice(renderer.GetDevice(), m_dxgiResetToken);
    if (FAILED(hr)) {
        m_lastHr = hr; m_lastErrStep = "ResetDevice";
        Close();
        return false;
    }

    IMFAttributes* attrs = nullptr;
    hr = MFCreateAttributes(&attrs, 6);
    if (FAILED(hr) || !attrs) {
        m_lastHr = hr; m_lastErrStep = "MFCreateAttributes";
        Close();
        return false;
    }

    attrs->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, m_dxgiManager);
    attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    attrs->SetUINT32(MF_LOW_LATENCY, TRUE);
    attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, FALSE);
    attrs->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, FALSE);

    hr = MFCreateSourceReaderFromURL(path, attrs, &m_reader);
    attrs->Release();
    if (FAILED(hr) || !m_reader) {
        m_lastHr = hr; m_lastErrStep = "MFCreateSourceReaderFromURL";
        Close();
        return false;
    }

    m_reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    hr = m_reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE);
    if (FAILED(hr)) {
        m_lastHr = hr; m_lastErrStep = "SetStreamSelection";
        Close();
        return false;
    }

    IMFMediaType* partialType = nullptr;
    hr = MFCreateMediaType(&partialType);
    if (FAILED(hr) || !partialType) {
        m_lastHr = hr; m_lastErrStep = "MFCreateMediaType";
        Close();
        return false;
    }
    partialType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    partialType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    hr = m_reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, partialType);
    partialType->Release();
    if (FAILED(hr)) {
        m_lastHr = hr; m_lastErrStep = "SetCurrentMediaType(NV12)";
        Close();
        return false;
    }

    if (minOutputSamples) {
        IMFSourceReaderEx* readerEx = nullptr;
        if (SUCCEEDED(m_reader->QueryInterface(IID_PPV_ARGS(&readerEx))) && readerEx) {
            GUID category{};
            IMFTransform* transform = nullptr;
            if (SUCCEEDED(readerEx->GetTransformForStream(
                    static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM),
                    0,
                    &category,
                    &transform)) && transform) {
                IMFAttributes* outAttrs = nullptr;
                if (SUCCEEDED(transform->GetOutputStreamAttributes(0, &outAttrs)) && outAttrs) {
                    outAttrs->SetUINT32(MF_SA_MINIMUM_OUTPUT_SAMPLE_COUNT, 1);
                    outAttrs->Release();
                }
                transform->Release();
            }
            readerEx->Release();
        }
    }

    IMFMediaType* actualType = nullptr;
    hr = m_reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &actualType);
    if (FAILED(hr) || !actualType) {
        Close();
        return false;
    }

    UINT64 frameSize = 0;
    if (SUCCEEDED(actualType->GetUINT64(MF_MT_FRAME_SIZE, &frameSize))) {
        m_width = HiU32(frameSize);
        m_height = LoU32(frameSize);
    }

    UINT64 frameRate = 0;
    if (SUCCEEDED(actualType->GetUINT64(MF_MT_FRAME_RATE, &frameRate))) {
        uint32_t num = HiU32(frameRate);
        uint32_t den = LoU32(frameRate);
        if (num > 0 && den > 0) {
            m_fpsNum = num;
            m_fpsDen = den;
            m_frameDurationHns = (10000000LL * static_cast<int64_t>(den)) / static_cast<int64_t>(num);
        }
    }
    actualType->Release();

    if (m_width == 0 || m_height == 0) {
        Close();
        return false;
    }

    PROPVARIANT durVar{};
    PropVariantInit(&durVar);
    if (SUCCEEDED(m_reader->GetPresentationAttribute(
            static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE),
            MF_PD_DURATION,
            &durVar))) {
        if (durVar.vt == VT_UI8) {
            m_durationHns = static_cast<int64_t>(durVar.uhVal.QuadPart);
        } else if (durVar.vt == VT_I8) {
            m_durationHns = durVar.hVal.QuadPart;
        }
        PropVariantClear(&durVar);
    }

    if (!renderer.CreateVideoTexture(VideoTextureFormat::NV12, m_width, m_height, m_width, m_height)) {
        Close();
        return false;
    }
    if (outUvChanged) *outUvChanged = true;

    m_kind = SourceKind::MediaFoundation;

    // Decode first frame immediately so the renderer has content ready
    bool uvChangedFrame = false;
    if (!ReadNextMF(renderer, &uvChangedFrame)) {
        Close();
        return false;
    }
    if (uvChangedFrame && outUvChanged) *outUvChanged = true;
    m_hasFirstFrame = true;
    return true;
}

bool Decoder::ReadNextMF(Renderer& renderer, bool* outUvChanged) {
    if (!m_reader) return false;
    if (outUvChanged) *outUvChanged = false;

    for (int attempt = 0; attempt < 2; ++attempt) {
        DWORD streamIndex = 0;
        DWORD flags = 0;
        LONGLONG timestamp = 0;
        IMFSample* sample = nullptr;

        HRESULT hr = m_reader->ReadSample(
            static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM),
            0,
            &streamIndex,
            &flags,
            &timestamp,
            &sample);
        if (FAILED(hr)) {
            SafeRelease(sample);
            return false;
        }

        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            SafeRelease(sample);
            const int64_t loopLen = (m_durationHns > 0) ? m_durationHns : (m_lastPtsHns + m_frameDurationHns);
            m_ptsOffsetHns += loopLen;
            m_lastPtsHns = 0;

            PROPVARIANT zeroVar{};
            PropVariantInit(&zeroVar);
            zeroVar.vt = VT_I8;
            zeroVar.hVal.QuadPart = 0;
            m_reader->SetCurrentPosition(GUID_NULL, zeroVar);
            PropVariantClear(&zeroVar);
            continue;
        }

        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0) {
            IMFMediaType* newType = nullptr;
            if (SUCCEEDED(m_reader->GetCurrentMediaType(
                    static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &newType)) && newType) {
                UINT64 frameSize = 0;
                if (SUCCEEDED(newType->GetUINT64(MF_MT_FRAME_SIZE, &frameSize))) {
                    uint32_t nw = HiU32(frameSize);
                    uint32_t nh = LoU32(frameSize);
                    if (nw > 0 && nh > 0 && (nw != m_width || nh != m_height)) {
                        m_width = nw;
                        m_height = nh;
                        if (outUvChanged) *outUvChanged = true;
                    }
                }
                newType->Release();
            }
        }

        if (!sample) {
            continue;
        }

        m_lastPtsHns = timestamp;

        IMFMediaBuffer* buf = nullptr;
        hr = sample->GetBufferByIndex(0, &buf);
        if (FAILED(hr) || !buf) {
            sample->Release();
            return false;
        }

        IMFDXGIBuffer* dxgiBuf = nullptr;
        if (SUCCEEDED(buf->QueryInterface(IID_PPV_ARGS(&dxgiBuf))) && dxgiBuf) {
            ID3D11Texture2D* srcTex = nullptr;
            hr = dxgiBuf->GetResource(IID_PPV_ARGS(&srcTex));
            UINT subresource = 0;
            if (SUCCEEDED(hr) && srcTex) {
                dxgiBuf->GetSubresourceIndex(&subresource);

                D3D11_TEXTURE2D_DESC srcDesc{};
                srcTex->GetDesc(&srcDesc);

                if (srcDesc.Format == DXGI_FORMAT_NV12) {
                    if (srcDesc.Width != renderer.GetTexWidth() || srcDesc.Height != renderer.GetTexHeight()) {
                        renderer.CreateVideoTexture(
                            VideoTextureFormat::NV12,
                            srcDesc.Width,
                            srcDesc.Height,
                            m_width,
                            m_height);
                        if (outUvChanged) *outUvChanged = true;
                    }
                    ID3D11Texture2D* dstTex = renderer.GetVideoTexture();
                    if (dstTex) {
                        renderer.GetContext()->CopySubresourceRegion(
                            dstTex, 0, 0, 0, 0, srcTex, subresource, nullptr);
                    }
                }
                srcTex->Release();
            }
            dxgiBuf->Release();
            buf->Release();
            sample->Release();
            return SUCCEEDED(hr);
        }

        // Software decode fallback (no IMFDXGIBuffer)
        m_swDecode = true;
        BYTE* data = nullptr;
        DWORD maxLen = 0;
        DWORD curLen = 0;
        hr = buf->Lock(&data, &maxLen, &curLen);
        if (SUCCEEDED(hr) && data) {
            const uint32_t texW = renderer.GetTexWidth();
            const uint32_t texH = renderer.GetTexHeight();
            const size_t yPitch = texW;
            const size_t needed = yPitch * texH * 3 / 2;
            if (m_width == texW && m_height == texH && curLen >= needed) {
                ID3D11Texture2D* dstTex = renderer.GetVideoTexture();
                if (dstTex) {
                    renderer.GetContext()->UpdateSubresource(dstTex, 0, nullptr, data, static_cast<UINT>(yPitch), 0);
                }
            } else if (curLen >= static_cast<DWORD>(m_width) * m_height * 3 / 2) {
                if (m_swStagingSize < needed) {
                    if (m_swStaging) HeapFree(GetProcessHeap(), 0, m_swStaging);
                    m_swStaging = static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, needed));
                    m_swStagingSize = m_swStaging ? needed : 0;
                }
                if (m_swStaging) {
                    for (uint32_t y = 0; y < m_height && y < texH; ++y) {
                        memcpy(m_swStaging + y * yPitch, data + y * m_width, m_width);
                    }
                    const uint8_t* srcUV = data + static_cast<size_t>(m_width) * m_height;
                    uint8_t* dstUV = m_swStaging + yPitch * texH;
                    for (uint32_t y = 0; y < m_height / 2 && y < texH / 2; ++y) {
                        memcpy(dstUV + y * yPitch, srcUV + y * m_width, m_width);
                    }
                    ID3D11Texture2D* dstTex = renderer.GetVideoTexture();
                    if (dstTex) {
                        renderer.GetContext()->UpdateSubresource(dstTex, 0, nullptr, m_swStaging, static_cast<UINT>(yPitch), 0);
                    }
                }
            }
            buf->Unlock();
        }
        buf->Release();
        sample->Release();
        return SUCCEEDED(hr);
    }

    return false;
}

bool Decoder::OpenWZV(const WCHAR* path, Renderer& renderer, bool* outUvChanged) {
    m_wzvFile = CreateFileW(
        path,
        GENERIC_READ,
        FILE_SHARE_READ,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_NO_BUFFERING | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr);
    if (m_wzvFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    uint8_t* hdrPage = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, WZV_HEADER_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!hdrPage) {
        Close();
        return false;
    }

    DWORD got = 0;
    BOOL ok = ReadFile(m_wzvFile, hdrPage, WZV_HEADER_BYTES, &got, nullptr);
    WzvHeader hdr{};
    if (ok && got >= sizeof(WzvHeader)) {
        memcpy(&hdr, hdrPage, sizeof(hdr));
    }
    VirtualFree(hdrPage, 0, MEM_RELEASE);

    if (!ok || got != WZV_HEADER_BYTES ||
        hdr.magic != WZV_MAGIC ||
        hdr.version != 1 ||
        hdr.format != WZV_FORMAT_BC1 ||
        hdr.width == 0 || hdr.height == 0 ||
        (hdr.width % 4) != 0 || (hdr.height % 4) != 0 ||
        hdr.fpsNum == 0 || hdr.fpsDen == 0 ||
        hdr.frameCount == 0 ||
        hdr.frameBytes == 0 ||
        hdr.frameStride < hdr.frameBytes ||
        (hdr.frameStride % 4096u) != 0) {
        Close();
        return false;
    }

    m_width = hdr.width;
    m_height = hdr.height;
    m_fpsNum = hdr.fpsNum;
    m_fpsDen = hdr.fpsDen;
    m_frameDurationHns = (10000000LL * static_cast<int64_t>(m_fpsDen)) / static_cast<int64_t>(m_fpsNum);
    m_durationHns = m_frameDurationHns * static_cast<int64_t>(hdr.frameCount);
    m_wzvFrameCount = hdr.frameCount;
    m_wzvFrameBytes = hdr.frameBytes;
    m_wzvFrameStride = hdr.frameStride;
    m_wzvIndex = 0;

    m_wzvBuf = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, m_wzvFrameStride, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!m_wzvBuf) {
        Close();
        return false;
    }

    if (!renderer.CreateVideoTexture(VideoTextureFormat::BC1, m_width, m_height, m_width, m_height)) {
        Close();
        return false;
    }
    if (outUvChanged) *outUvChanged = true;

    m_kind = SourceKind::WzvBc1;

    if (!ReadNextWZV(renderer)) {
        Close();
        return false;
    }
    m_hasFirstFrame = true;
    return true;
}

bool Decoder::ReadNextWZV(Renderer& renderer) {
    if (m_wzvFile == INVALID_HANDLE_VALUE || !m_wzvBuf || m_wzvFrameCount == 0) {
        return false;
    }

    const uint32_t frameIdx = m_wzvIndex;
    const uint64_t offset = static_cast<uint64_t>(WZV_HEADER_BYTES) +
                            static_cast<uint64_t>(frameIdx) * static_cast<uint64_t>(m_wzvFrameStride);
    OVERLAPPED ov{};
    ov.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFu);
    ov.OffsetHigh = static_cast<DWORD>(offset >> 32);

    DWORD got = 0;
    if (!ReadFile(m_wzvFile, m_wzvBuf, m_wzvFrameStride, &got, &ov) || got < m_wzvFrameBytes) {
        return false;
    }

    ID3D11Texture2D* tex = renderer.GetVideoTexture();
    ID3D11DeviceContext* ctx = renderer.GetContext();
    if (!tex || !ctx) return false;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(ctx->Map(tex, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return false;
    }

    const uint32_t blocksX = m_width / 4u;
    const uint32_t blocksY = m_height / 4u;
    const size_t rowBytes = static_cast<size_t>(blocksX) * 8u;
    uint8_t* dst = static_cast<uint8_t*>(mapped.pData);
    const uint8_t* src = m_wzvBuf;

    for (uint32_t by = 0; by < blocksY; ++by) {
        memcpy(dst + static_cast<size_t>(by) * mapped.RowPitch, src + static_cast<size_t>(by) * rowBytes, rowBytes);
    }

    ctx->Unmap(tex, 0);

    // Advance offset ONLY on wrap to frame 0 so frame (count-1) keeps its own PTS.
    if (frameIdx == 0 && m_hasFirstFrame) {
        m_ptsOffsetHns += m_durationHns;
    }
    m_lastPtsHns = (static_cast<int64_t>(frameIdx) * 10000000LL * static_cast<int64_t>(m_fpsDen)) /
                   static_cast<int64_t>(m_fpsNum);

    m_wzvIndex = frameIdx + 1;
    if (m_wzvIndex >= m_wzvFrameCount) {
        m_wzvIndex = 0;
    }

    return true;
}

bool Decoder::ReadNext(Renderer& renderer, double* outDecodeMs, bool* outUvChanged) {
    if (outUvChanged) *outUvChanged = false;
    const int64_t t0 = QpcNow();
    bool ok = false;
    if (m_kind == SourceKind::MediaFoundation) {
        ok = ReadNextMF(renderer, outUvChanged);
    } else if (m_kind == SourceKind::WzvBc1) {
        ok = ReadNextWZV(renderer);
    }
    if (outDecodeMs) {
        *outDecodeMs = QpcTicksToMs(QpcNow() - t0);
    }
    return ok;
}

void Decoder::RebaseClock(int64_t nowQpc) {
    m_clockBaseQpc = nowQpc - HnsToQpc(GetCurrentPtsHns());
    m_clockValid = true;
}

int64_t Decoder::GetNextDueQpc(int64_t nowQpc) {
    if (!m_clockValid) {
        RebaseClock(nowQpc);
    }
    int64_t due = m_clockBaseQpc + HnsToQpc(GetCurrentPtsHns());
    const int64_t oneFrame = HnsToQpc(m_frameDurationHns);
    if (due < nowQpc - oneFrame) {
        RebaseClock(nowQpc);
        due = nowQpc;
    }
    return due;
}

void Decoder::Close() {
    SafeRelease(m_reader);
    SafeRelease(m_dxgiManager);
    if (m_swStaging) {
        HeapFree(GetProcessHeap(), 0, m_swStaging);
        m_swStaging = nullptr;
        m_swStagingSize = 0;
    }
    if (m_wzvFile != INVALID_HANDLE_VALUE) {
        CloseHandle(m_wzvFile);
        m_wzvFile = INVALID_HANDLE_VALUE;
    }
    if (m_wzvBuf) {
        VirtualFree(m_wzvBuf, 0, MEM_RELEASE);
        m_wzvBuf = nullptr;
    }
    m_wzvFrameCount = 0;
    m_wzvFrameBytes = 0;
    m_wzvFrameStride = 0;
    m_wzvIndex = 0;
    m_kind = SourceKind::None;
    m_hasFirstFrame = false;
    m_clockValid = false;
}

void Decoder::ShutdownMfIfStarted() {
    Close();
    if (m_mfStarted) {
        MFShutdown();
        m_mfStarted = false;
    }
}

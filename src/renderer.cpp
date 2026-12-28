#include "renderer.hpp"
#include "fullscreen_vs.h"
#include "nv12_to_rgb_ps.h"
#include "rgb_ps.h"
#include <d3d11_4.h>
#include <dxgi1_3.h>

bool Renderer::InitDevice(bool needVideoSupport, bool noThreadOpt, bool enableMultithreadProtect) {
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (needVideoSupport) {
        flags |= D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    }
    if (noThreadOpt) {
        flags |= D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
    }

    const D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };

    D3D_FEATURE_LEVEL createdLevel{};
    HRESULT hr = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        flags,
        levels,
        static_cast<UINT>(sizeof(levels) / sizeof(levels[0])),
        D3D11_SDK_VERSION,
        &m_device,
        &createdLevel,
        &m_context);
    if (FAILED(hr)) {
        return false;
    }

    if (enableMultithreadProtect) {
        ID3D11Multithread* mt = nullptr;
        if (SUCCEEDED(m_device->QueryInterface(IID_PPV_ARGS(&mt))) && mt) {
            mt->SetMultithreadProtected(TRUE);
            mt->Release();
        }
    }

    if (FAILED(m_device->QueryInterface(IID_PPV_ARGS(&m_dxgiDevice3)))) {
        m_dxgiDevice3 = nullptr;
    }

    IDXGIDevice* dxgiDev = nullptr;
    hr = m_device->QueryInterface(IID_PPV_ARGS(&dxgiDev));
    if (FAILED(hr)) return false;

    IDXGIAdapter* adapter = nullptr;
    hr = dxgiDev->GetAdapter(&adapter);
    dxgiDev->Release();
    if (FAILED(hr)) return false;

    hr = adapter->GetParent(IID_PPV_ARGS(&m_factory));
    adapter->Release();
    if (FAILED(hr)) return false;

    m_allowTearing = false;
    IDXGIFactory5* factory5 = nullptr;
    if (SUCCEEDED(m_factory->QueryInterface(IID_PPV_ARGS(&factory5))) && factory5) {
        BOOL tearing = FALSE;
        if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing)))) {
            m_allowTearing = (tearing == TRUE);
        }
        factory5->Release();
    }

    return true;
}

bool Renderer::CreatePipelineObjects() {
    if (!m_device) return false;
    if (!m_vs) {
        if (FAILED(m_device->CreateVertexShader(g_fullscreen_vs, sizeof(g_fullscreen_vs), nullptr, &m_vs))) {
            return false;
        }
    }
    if (!m_psNv12) {
        if (FAILED(m_device->CreatePixelShader(g_nv12_to_rgb_ps, sizeof(g_nv12_to_rgb_ps), nullptr, &m_psNv12))) {
            return false;
        }
    }
    if (!m_psRgb) {
        if (FAILED(m_device->CreatePixelShader(g_rgb_ps, sizeof(g_rgb_ps), nullptr, &m_psRgb))) {
            return false;
        }
    }
    if (!m_sampler) {
        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(m_device->CreateSamplerState(&sd, &m_sampler))) {
            return false;
        }
    }
    return true;
}

bool Renderer::CreateSwapTargetSingle(const DesktopTarget& target, int tier) {
    if (!m_factory || !m_device || !target.hwnd || m_swapTargetCount >= MAX_MONITORS) {
        return false;
    }

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = static_cast<UINT>(target.width);
    desc.Height = static_cast<UINT>(target.height);
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Scaling = DXGI_SCALING_NONE;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    desc.Flags = 0;
    if (m_allowTearing) {
        desc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    }
    if (tier >= 2) {
        desc.Flags |= DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    }

    IDXGISwapChain1* sc = nullptr;
    HRESULT hr = m_factory->CreateSwapChainForHwnd(m_device, target.hwnd, &desc, nullptr, nullptr, &sc);
    if (FAILED(hr) && (desc.Flags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)) {
        desc.Flags &= ~DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        hr = m_factory->CreateSwapChainForHwnd(m_device, target.hwnd, &desc, nullptr, nullptr, &sc);
    }
    if (FAILED(hr)) {
        return false;
    }

    m_factory->MakeWindowAssociation(target.hwnd, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER);

    if (tier >= 2) {
        IDXGISwapChain2* sc2 = nullptr;
        if (SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(&sc2))) && sc2) {
            sc2->SetMaximumFrameLatency(1);
            sc2->Release();
        }
    }

    ID3D11Texture2D* backBuffer = nullptr;
    hr = sc->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr)) {
        sc->Release();
        return false;
    }

    ID3D11RenderTargetView* rtv = nullptr;
    hr = m_device->CreateRenderTargetView(backBuffer, nullptr, &rtv);
    backBuffer->Release();
    if (FAILED(hr)) {
        sc->Release();
        return false;
    }

    SwapTarget& st = m_swapTargets[m_swapTargetCount++];
    st.swapChain = sc;
    st.rtv = rtv;
    st.monitorMask = target.monitorMask;
    st.width = target.width;
    st.height = target.height;
    return true;
}

UvRect Renderer::ComputeAspectFill(float videoAspect, float dstAspect) {
    UvRect r{ 0.0f, 0.0f, 1.0f, 1.0f };
    if (videoAspect <= 0.0f || dstAspect <= 0.0f) return r;
    if (videoAspect > dstAspect) {
        r.uScale = dstAspect / videoAspect;
        r.uMin = (1.0f - r.uScale) * 0.5f;
    } else if (videoAspect < dstAspect) {
        r.vScale = videoAspect / dstAspect;
        r.vMin = (1.0f - r.vScale) * 0.5f;
    }
    return r;
}

void Renderer::ComputeUvForMonitor(
    int monitorIndex,
    const MonitorEntry* monitors,
    int monitorCount,
    uint32_t targetMonitorMask,
    DisplayMode mode,
    UvRect& outUv) const
{
    const float cw = (m_contentW > 0) ? static_cast<float>(m_contentW) : 16.0f;
    const float ch = (m_contentH > 0) ? static_cast<float>(m_contentH) : 9.0f;
    const float videoAspect = cw / ch;

    const RECT& mr = monitors[monitorIndex].rcMonitor;
    const float mw = static_cast<float>(mr.right - mr.left);
    const float mh = static_cast<float>(mr.bottom - mr.top);

    if (mode == DisplayMode::Span) {
        RECT bbox{};
        bool first = true;
        for (int i = 0; i < monitorCount; ++i) {
            if ((targetMonitorMask & (1u << i)) == 0) continue;
            if (first) {
                bbox = monitors[i].rcMonitor;
                first = false;
            } else {
                UnionRect(&bbox, &bbox, &monitors[i].rcMonitor);
            }
        }
        const float bw = static_cast<float>(bbox.right - bbox.left);
        const float bh = static_cast<float>(bbox.bottom - bbox.top);
        const UvRect full = ComputeAspectFill(videoAspect, (bh > 0.0f) ? (bw / bh) : 1.0f);
        outUv.uMin = full.uMin + ((static_cast<float>(mr.left - bbox.left) / bw) * full.uScale);
        outUv.vMin = full.vMin + ((static_cast<float>(mr.top - bbox.top) / bh) * full.vScale);
        outUv.uScale = (mw / bw) * full.uScale;
        outUv.vScale = (mh / bh) * full.vScale;
    } else {
        outUv = ComputeAspectFill(videoAspect, (mh > 0.0f) ? (mw / mh) : 1.0f);
    }

    // Scale UV rectangle if the backing texture is padded larger than video content
    if (m_texW > 0 && m_texH > 0 && m_contentW > 0 && m_contentH > 0) {
        const float sx = static_cast<float>(m_contentW) / static_cast<float>(m_texW);
        const float sy = static_cast<float>(m_contentH) / static_cast<float>(m_texH);
        outUv.uMin *= sx;
        outUv.uScale *= sx;
        outUv.vMin *= sy;
        outUv.vScale *= sy;
    }
}

bool Renderer::ConfigureMonitorSlots(
    const DesktopTarget* targets,
    int targetCount,
    const MonitorEntry* monitors,
    int monitorCount,
    DisplayMode mode)
{
    for (int i = 0; i < MAX_MONITORS; ++i) {
        SafeRelease(m_slots[i].cbUv);
        m_slots[i] = MonitorSlot{};
        m_slots[i].targetIndex = -1;
    }

    uint32_t allTargetMask = 0;
    for (int ti = 0; ti < targetCount; ++ti) {
        allTargetMask |= targets[ti].monitorMask;
    }

    for (int mi = 0; mi < monitorCount; ++mi) {
        int foundTarget = -1;
        for (int ti = 0; ti < targetCount; ++ti) {
            if ((targets[ti].monitorMask & (1u << mi)) != 0) {
                foundTarget = ti;
                break;
            }
        }
        if (foundTarget < 0) continue;

        UvRect uv{};
        ComputeUvForMonitor(mi, monitors, monitorCount, allTargetMask, mode, uv);

        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(UvRect);
        bd.Usage = D3D11_USAGE_IMMUTABLE;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;

        D3D11_SUBRESOURCE_DATA init{};
        init.pSysMem = &uv;

        ID3D11Buffer* cb = nullptr;
        if (FAILED(m_device->CreateBuffer(&bd, &init, &cb))) {
            return false;
        }

        const RECT& mr = monitors[mi].rcMonitor;
        const RECT& tr = targets[foundTarget].rcScreen;

        MonitorSlot& slot = m_slots[mi];
        slot.targetIndex = foundTarget;
        slot.cbUv = cb;
        slot.vp.TopLeftX = static_cast<float>(mr.left - tr.left);
        slot.vp.TopLeftY = static_cast<float>(mr.top - tr.top);
        slot.vp.Width = static_cast<float>(mr.right - mr.left);
        slot.vp.Height = static_cast<float>(mr.bottom - mr.top);
        slot.vp.MinDepth = 0.0f;
        slot.vp.MaxDepth = 1.0f;
        slot.active = true;
    }

    return true;
}

bool Renderer::CreateSwapTargets(
    const DesktopTarget* targets,
    int targetCount,
    const MonitorEntry* monitors,
    int monitorCount,
    DisplayMode mode,
    int tier)
{
    ReleaseSwapTargets();
    if (!CreatePipelineObjects()) return false;

    for (int i = 0; i < targetCount; ++i) {
        if (!CreateSwapTargetSingle(targets[i], tier)) {
            ReleaseSwapTargets();
            return false;
        }
    }

    return ConfigureMonitorSlots(targets, targetCount, monitors, monitorCount, mode);
}

void Renderer::UpdateMonitorUvBuffers(
    const DesktopTarget* targets,
    int targetCount,
    const MonitorEntry* monitors,
    int monitorCount,
    DisplayMode mode)
{
    if (!m_device) return;
    ConfigureMonitorSlots(targets, targetCount, monitors, monitorCount, mode);
}

bool Renderer::CreateVideoTexture(VideoTextureFormat fmt, uint32_t texW, uint32_t texH, uint32_t contentW, uint32_t contentH) {
    ReleaseVideoTexture();
    if (!m_device || fmt == VideoTextureFormat::None || texW == 0 || texH == 0) {
        return false;
    }

    if (fmt == VideoTextureFormat::NV12) {
        UINT support = 0;
        if (FAILED(m_device->CheckFormatSupport(DXGI_FORMAT_NV12, &support)) ||
            (support & D3D11_FORMAT_SUPPORT_TEXTURE2D) == 0) {
            return false;
        }

        D3D11_TEXTURE2D_DESC td{};
        td.Width = texW;
        td.Height = texH;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_NV12;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        if (FAILED(m_device->CreateTexture2D(&td, nullptr, &m_videoTex))) {
            return false;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;
        srvDesc.Format = DXGI_FORMAT_R8_UNORM;
        if (FAILED(m_device->CreateShaderResourceView(m_videoTex, &srvDesc, &m_srvY))) {
            ReleaseVideoTexture();
            return false;
        }

        srvDesc.Format = DXGI_FORMAT_R8G8_UNORM;
        if (FAILED(m_device->CreateShaderResourceView(m_videoTex, &srvDesc, &m_srvUV))) {
            ReleaseVideoTexture();
            return false;
        }
    } else if (fmt == VideoTextureFormat::BC1) {
        D3D11_TEXTURE2D_DESC td{};
        td.Width = texW;
        td.Height = texH;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_BC1_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DYNAMIC;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

        if (FAILED(m_device->CreateTexture2D(&td, nullptr, &m_videoTex))) {
            return false;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;
        srvDesc.Format = DXGI_FORMAT_BC1_UNORM;
        if (FAILED(m_device->CreateShaderResourceView(m_videoTex, &srvDesc, &m_srvRgb))) {
            ReleaseVideoTexture();
            return false;
        }
    } else {
        return false;
    }

    m_videoFmt = fmt;
    m_texW = texW;
    m_texH = texH;
    m_contentW = contentW;
    m_contentH = contentH;
    return true;
}

void Renderer::UpdateContentScale(uint32_t texW, uint32_t texH, uint32_t contentW, uint32_t contentH) {
    m_texW = texW;
    m_texH = texH;
    m_contentW = contentW;
    m_contentH = contentH;
}

void Renderer::ReleaseVideoTexture() {
    SafeRelease(m_srvY);
    SafeRelease(m_srvUV);
    SafeRelease(m_srvRgb);
    SafeRelease(m_videoTex);
    m_videoFmt = VideoTextureFormat::None;
    m_texW = 0;
    m_texH = 0;
    m_contentW = 0;
    m_contentH = 0;
}

void Renderer::BindStaticState() {
    if (!m_context || !m_vs || !m_sampler) return;

    m_context->IASetInputLayout(nullptr);
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->VSSetShader(m_vs, nullptr, 0);
    m_context->PSSetSamplers(0, 1, &m_sampler);

    if (m_videoFmt == VideoTextureFormat::NV12) {
        m_context->PSSetShader(m_psNv12, nullptr, 0);
        ID3D11ShaderResourceView* srvs[2] = { m_srvY, m_srvUV };
        m_context->PSSetShaderResources(0, 2, srvs);
    } else if (m_videoFmt == VideoTextureFormat::BC1) {
        m_context->PSSetShader(m_psRgb, nullptr, 0);
        ID3D11ShaderResourceView* srvs[2] = { m_srvRgb, nullptr };
        m_context->PSSetShaderResources(0, 2, srvs);
    }
}

void Renderer::ClearTargetAndPresent(int targetIndex, float r, float g, float b) {
    if (!m_context || targetIndex < 0 || targetIndex >= m_swapTargetCount) return;
    SwapTarget& st = m_swapTargets[targetIndex];
    if (!st.swapChain || !st.rtv) return;
    const float color[4] = { r, g, b, 1.0f };
    m_context->ClearRenderTargetView(st.rtv, color);
    const UINT flags = m_allowTearing ? DXGI_PRESENT_ALLOW_TEARING : 0;
    st.swapChain->Present(0, flags);
}

void Renderer::Render(uint32_t visibleMask, FramePresentStats* stats) {
    if (!m_context || !m_videoTex || m_swapTargetCount == 0) return;

    const UINT presentFlags = m_allowTearing ? DXGI_PRESENT_ALLOW_TEARING : 0;
    bool anyPresented = false;

    for (int ti = 0; ti < m_swapTargetCount; ++ti) {
        SwapTarget& st = m_swapTargets[ti];
        const uint32_t targetVisible = st.monitorMask & visibleMask;
        if (targetVisible == 0 || !st.swapChain || !st.rtv) {
            continue;
        }

        m_context->OMSetRenderTargets(1, &st.rtv, nullptr);
        bool drew = false;
        int firstMon = -1;

        for (int mi = 0; mi < MAX_MONITORS; ++mi) {
            if ((targetVisible & (1u << mi)) == 0) continue;
            const MonitorSlot& slot = m_slots[mi];
            if (!slot.active || slot.targetIndex != ti || !slot.cbUv) continue;

            m_context->RSSetViewports(1, &slot.vp);
            m_context->VSSetConstantBuffers(0, 1, &slot.cbUv);
            m_context->Draw(3, 0);
            drew = true;
            if (firstMon < 0) firstMon = mi;
        }

        if (!drew) continue;

        const int64_t t0 = QpcNow();
        st.swapChain->Present(0, presentFlags);
        const double ms = QpcTicksToMs(QpcNow() - t0);
        anyPresented = true;

        if (stats) {
            if (firstMon >= 0) {
                for (int mi = 0; mi < MAX_MONITORS; ++mi) {
                    if ((targetVisible & (1u << mi)) != 0 && m_slots[mi].targetIndex == ti) {
                        stats->presentMsByMonitor[mi] += ms;
                        stats->presentCountByMonitor[mi] += 1;
                    }
                }
            }
        }
    }

    if (anyPresented && stats) {
        stats->framesPresented += 1;
    }
}

void Renderer::ReleaseSwapTargets() {
    if (m_context) {
        m_context->OMSetRenderTargets(0, nullptr, nullptr);
    }
    for (int i = 0; i < MAX_MONITORS; ++i) {
        SafeRelease(m_slots[i].cbUv);
        m_slots[i] = MonitorSlot{};
        m_slots[i].targetIndex = -1;
    }
    for (int i = 0; i < m_swapTargetCount; ++i) {
        SafeRelease(m_swapTargets[i].rtv);
        SafeRelease(m_swapTargets[i].swapChain);
        m_swapTargets[i] = SwapTarget{};
    }
    m_swapTargetCount = 0;
}

void Renderer::FlushAndClear() {
    if (m_context) {
        m_context->ClearState();
        m_context->Flush();
    }
}

void Renderer::Trim() {
    if (m_dxgiDevice3) {
        m_dxgiDevice3->Trim();
    }
}

void Renderer::Shutdown() {
    FlushAndClear();
    ReleaseSwapTargets();
    ReleaseVideoTexture();
    SafeRelease(m_sampler);
    SafeRelease(m_psRgb);
    SafeRelease(m_psNv12);
    SafeRelease(m_vs);
    SafeRelease(m_factory);
    SafeRelease(m_dxgiDevice3);
    SafeRelease(m_context);
    SafeRelease(m_device);
}

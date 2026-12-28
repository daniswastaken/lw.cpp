#pragma once

#include "common.hpp"
#include "workerw.hpp"
#include <d3d11.h>
#include <dxgi1_5.h>

enum class VideoTextureFormat : uint8_t {
    None = 0,
    NV12 = 1,
    BC1 = 2,
};

struct SwapTarget {
    IDXGISwapChain1* swapChain;
    ID3D11RenderTargetView* rtv;
    uint32_t monitorMask;
    int width;
    int height;
};

struct MonitorSlot {
    int targetIndex;
    ID3D11Buffer* cbUv;
    D3D11_VIEWPORT vp;
    bool active;
};

struct FramePresentStats {
    double presentMsByMonitor[MAX_MONITORS];
    uint32_t presentCountByMonitor[MAX_MONITORS];
    uint32_t framesPresented;
};

class Renderer {
public:
    bool InitDevice(bool needVideoSupport, bool noThreadOpt, bool enableMultithreadProtect);
    bool CreatePipelineObjects();
    bool CreateSwapTargets(
        const DesktopTarget* targets,
        int targetCount,
        const MonitorEntry* monitors,
        int monitorCount,
        DisplayMode mode,
        int tier);
    bool CreateSwapTargetSingle(const DesktopTarget& target, int tier);
    bool ConfigureMonitorSlots(
        const DesktopTarget* targets,
        int targetCount,
        const MonitorEntry* monitors,
        int monitorCount,
        DisplayMode mode);

    bool CreateVideoTexture(VideoTextureFormat fmt, uint32_t texW, uint32_t texH, uint32_t contentW, uint32_t contentH);
    void ReleaseVideoTexture();
    void UpdateContentScale(uint32_t texW, uint32_t texH, uint32_t contentW, uint32_t contentH);
    void UpdateMonitorUvBuffers(
        const DesktopTarget* targets,
        int targetCount,
        const MonitorEntry* monitors,
        int monitorCount,
        DisplayMode mode);

    void BindStaticState();
    void ClearTargetAndPresent(int targetIndex, float r, float g, float b);
    void Render(uint32_t visibleMask, FramePresentStats* stats);

    void ReleaseSwapTargets();
    void FlushAndClear();
    void Trim();
    void Shutdown();

    ID3D11Device* GetDevice() const { return m_device; }
    ID3D11DeviceContext* GetContext() const { return m_context; }
    ID3D11Texture2D* GetVideoTexture() const { return m_videoTex; }
    VideoTextureFormat GetVideoFormat() const { return m_videoFmt; }
    uint32_t GetTexWidth() const { return m_texW; }
    uint32_t GetTexHeight() const { return m_texH; }
    int GetSwapTargetCount() const { return m_swapTargetCount; }
    bool IsTearingSupported() const { return m_allowTearing; }

private:
    static UvRect ComputeAspectFill(float videoAspect, float dstAspect);
    void ComputeUvForMonitor(
        int monitorIndex,
        const MonitorEntry* monitors,
        int monitorCount,
        uint32_t targetMonitorMask,
        DisplayMode mode,
        UvRect& outUv) const;

    ID3D11Device* m_device = nullptr;
    ID3D11DeviceContext* m_context = nullptr;
    IDXGIFactory2* m_factory = nullptr;
    IDXGIDevice3* m_dxgiDevice3 = nullptr;
    bool m_allowTearing = false;

    ID3D11VertexShader* m_vs = nullptr;
    ID3D11PixelShader* m_psNv12 = nullptr;
    ID3D11PixelShader* m_psRgb = nullptr;
    ID3D11SamplerState* m_sampler = nullptr;

    ID3D11Texture2D* m_videoTex = nullptr;
    ID3D11ShaderResourceView* m_srvY = nullptr;
    ID3D11ShaderResourceView* m_srvUV = nullptr;
    ID3D11ShaderResourceView* m_srvRgb = nullptr;
    VideoTextureFormat m_videoFmt = VideoTextureFormat::None;
    uint32_t m_texW = 0;
    uint32_t m_texH = 0;
    uint32_t m_contentW = 0;
    uint32_t m_contentH = 0;

    SwapTarget m_swapTargets[MAX_MONITORS]{};
    int m_swapTargetCount = 0;
    MonitorSlot m_slots[MAX_MONITORS]{};
};

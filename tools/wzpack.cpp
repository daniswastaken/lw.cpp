#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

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

static uint16_t Pack565(int r, int g, int b) {
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static void Unpack565(uint16_t c, int& r, int& g, int& b) {
    int r5 = (c >> 11) & 31;
    int g6 = (c >> 5) & 63;
    int b5 = c & 31;
    r = (r5 << 3) | (r5 >> 2);
    g = (g6 << 2) | (g6 >> 4);
    b = (b5 << 3) | (b5 >> 2);
}

static void EncodeBC1Block(const uint8_t* rgba, int stride, uint8_t out[8]) {
    int minR = 255, minG = 255, minB = 255;
    int maxR = 0, maxG = 0, maxB = 0;
    int px[16][3];

    for (int y = 0; y < 4; ++y) {
        const uint8_t* row = rgba + y * stride;
        for (int x = 0; x < 4; ++x) {
            int r = row[x * 4 + 0];
            int g = row[x * 4 + 1];
            int b = row[x * 4 + 2];
            int i = y * 4 + x;
            px[i][0] = r;
            px[i][1] = g;
            px[i][2] = b;
            if (r < minR) minR = r; if (r > maxR) maxR = r;
            if (g < minG) minG = g; if (g > maxG) maxG = g;
            if (b < minB) minB = b; if (b > maxB) maxB = b;
        }
    }

    int insetR = (maxR - minR) >> 4;
    int insetG = (maxG - minG) >> 4;
    int insetB = (maxB - minB) >> 4;
    minR += insetR; maxR -= insetR;
    minG += insetG; maxG -= insetG;
    minB += insetB; maxB -= insetB;

    uint16_t c0 = Pack565(maxR, maxG, maxB);
    uint16_t c1 = Pack565(minR, minG, minB);

    if (c0 < c1) {
        uint16_t tmp = c0;
        c0 = c1;
        c1 = tmp;
    }

    uint32_t indices = 0;
    if (c0 != c1) {
        int pal[4][3];
        Unpack565(c0, pal[0][0], pal[0][1], pal[0][2]);
        Unpack565(c1, pal[1][0], pal[1][1], pal[1][2]);
        for (int k = 0; k < 3; ++k) {
            pal[2][k] = (2 * pal[0][k] + pal[1][k] + 1) / 3;
            pal[3][k] = (pal[0][k] + 2 * pal[1][k] + 1) / 3;
        }

        for (int i = 0; i < 16; ++i) {
            int bestIdx = 0;
            int bestDist = 0x7fffffff;
            for (int p = 0; p < 4; ++p) {
                int dr = px[i][0] - pal[p][0];
                int dg = px[i][1] - pal[p][1];
                int db = px[i][2] - pal[p][2];
                int d = dr * dr + dg * dg + db * db;
                if (d < bestDist) {
                    bestDist = d;
                    bestIdx = p;
                }
            }
            indices |= static_cast<uint32_t>(bestIdx) << (i * 2);
        }
    }

    out[0] = static_cast<uint8_t>(c0 & 0xFF);
    out[1] = static_cast<uint8_t>((c0 >> 8) & 0xFF);
    out[2] = static_cast<uint8_t>(c1 & 0xFF);
    out[3] = static_cast<uint8_t>((c1 >> 8) & 0xFF);
    out[4] = static_cast<uint8_t>(indices & 0xFF);
    out[5] = static_cast<uint8_t>((indices >> 8) & 0xFF);
    out[6] = static_cast<uint8_t>((indices >> 16) & 0xFF);
    out[7] = static_cast<uint8_t>((indices >> 24) & 0xFF);
}

static bool ReadExact(HANDLE h, uint8_t* dst, size_t bytes, size_t* gotOut) {
    size_t total = 0;
    while (total < bytes) {
        DWORD chunk = (bytes - total > 0x10000000u) ? 0x10000000u : static_cast<DWORD>(bytes - total);
        DWORD got = 0;
        BOOL ok = ReadFile(h, dst + total, chunk, &got, nullptr);
        if (!ok || got == 0) {
            break;
        }
        total += got;
    }
    if (gotOut) *gotOut = total;
    return total == bytes;
}

static bool WriteExact(HANDLE h, const uint8_t* src, size_t bytes) {
    size_t total = 0;
    while (total < bytes) {
        DWORD chunk = (bytes - total > 0x10000000u) ? 0x10000000u : static_cast<DWORD>(bytes - total);
        DWORD wrote = 0;
        if (!WriteFile(h, src + total, chunk, &wrote, nullptr) || wrote == 0) {
            return false;
        }
        total += wrote;
    }
    return true;
}

int wmain(int argc, wchar_t** argv) {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t fpsNum = 24;
    uint32_t fpsDen = 1;
    const wchar_t* outPath = nullptr;

    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--width") == 0 && i + 1 < argc) {
            width = static_cast<uint32_t>(_wtoi(argv[++i]));
        } else if (wcscmp(argv[i], L"--height") == 0 && i + 1 < argc) {
            height = static_cast<uint32_t>(_wtoi(argv[++i]));
        } else if (wcscmp(argv[i], L"--fps") == 0 && i + 1 < argc) {
            fpsNum = static_cast<uint32_t>(_wtoi(argv[++i]));
        } else if (wcscmp(argv[i], L"--fps-den") == 0 && i + 1 < argc) {
            fpsDen = static_cast<uint32_t>(_wtoi(argv[++i]));
        } else if (wcscmp(argv[i], L"--out") == 0 && i + 1 < argc) {
            outPath = argv[++i];
        }
    }

    if (width == 0 || height == 0 || (width % 4) != 0 || (height % 4) != 0 || fpsNum == 0 || fpsDen == 0 || !outPath) {
        fwprintf(stderr, L"Usage: wzpack --width W --height H --fps N --out file.wzv (W,H must be multiples of 4)\n");
        return 1;
    }

    const size_t rgbaBytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    const uint32_t blocksX = width / 4u;
    const uint32_t blocksY = height / 4u;
    const uint32_t frameBytes = blocksX * blocksY * 8u;
    const uint32_t frameStride = (frameBytes + 4095u) & ~4095u;

    uint8_t* rgbaBuf = static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), 0, rgbaBytes));
    uint8_t* bc1Buf = static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, frameStride));
    uint8_t* hdrBuf = static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, WZV_HEADER_BYTES));
    if (!rgbaBuf || !bc1Buf || !hdrBuf) {
        fwprintf(stderr, L"Out of memory\n");
        return 1;
    }

    HANDLE hOut = CreateFileW(outPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hOut == INVALID_HANDLE_VALUE) {
        fwprintf(stderr, L"Failed to open output: %ls (err=%lu)\n", outPath, GetLastError());
        return 1;
    }

    if (!WriteExact(hOut, hdrBuf, WZV_HEADER_BYTES)) {
        fwprintf(stderr, L"Failed to write header placeholder\n");
        CloseHandle(hOut);
        return 1;
    }

    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    uint32_t frameCount = 0;
    const int rowStride = static_cast<int>(width) * 4;

    for (;;) {
        size_t got = 0;
        bool full = ReadExact(hIn, rgbaBuf, rgbaBytes, &got);
        if (!full) {
            if (got != 0) {
                fwprintf(stderr, L"Warning: truncated trailing frame (%zu/%zu bytes)\n", got, rgbaBytes);
            }
            break;
        }

        for (uint32_t by = 0; by < blocksY; ++by) {
            for (uint32_t bx = 0; bx < blocksX; ++bx) {
                const uint8_t* src = rgbaBuf + (by * 4u) * rowStride + (bx * 4u) * 4u;
                uint8_t* dst = bc1Buf + (by * blocksX + bx) * 8u;
                EncodeBC1Block(src, rowStride, dst);
            }
        }

        if (!WriteExact(hOut, bc1Buf, frameStride)) {
            fwprintf(stderr, L"Failed writing frame %u\n", frameCount);
            CloseHandle(hOut);
            return 1;
        }
        ++frameCount;
    }

    WzvHeader hdr{};
    hdr.magic = WZV_MAGIC;
    hdr.version = 1;
    hdr.width = width;
    hdr.height = height;
    hdr.fpsNum = fpsNum;
    hdr.fpsDen = fpsDen;
    hdr.frameCount = frameCount;
    hdr.frameBytes = frameBytes;
    hdr.frameStride = frameStride;
    hdr.format = WZV_FORMAT_BC1;
    memcpy(hdrBuf, &hdr, sizeof(hdr));

    LARGE_INTEGER zero{};
    if (!SetFilePointerEx(hOut, zero, nullptr, FILE_BEGIN) || !WriteExact(hOut, hdrBuf, WZV_HEADER_BYTES)) {
        fwprintf(stderr, L"Failed updating header\n");
        CloseHandle(hOut);
        return 1;
    }

    CloseHandle(hOut);
    HeapFree(GetProcessHeap(), 0, rgbaBuf);
    HeapFree(GetProcessHeap(), 0, bc1Buf);
    HeapFree(GetProcessHeap(), 0, hdrBuf);

    wprintf(L"Wrote %u frames (%ux%u, %u/%u fps, frameBytes=%u, stride=%u) to %ls\n",
            frameCount, width, height, fpsNum, fpsDen, frameBytes, frameStride, outPath);
    return (frameCount > 0) ? 0 : 1;
}

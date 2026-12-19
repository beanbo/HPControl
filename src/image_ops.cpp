#include "image_ops.h"

#include "winzero/images.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace hpc {

wz::RgbaImage Rotate90Cw(const wz::RgbaImage& src) {
    if (src.Empty()) return {};
    wz::RgbaImage dst;
    dst.w = src.h;
    dst.h = src.w;
    dst.premultiplied = src.premultiplied;
    dst.opaque = src.opaque;
    dst.bgra.resize((size_t)dst.w * dst.h * 4);
    for (int y = 0; y < src.h; ++y) {
        const uint32_t* srow = reinterpret_cast<const uint32_t*>(src.bgra.data() + (size_t)y * src.w * 4);
        int dx = src.h - 1 - y;
        for (int x = 0; x < src.w; ++x) {
            int dy = x;
            uint32_t* dpx = reinterpret_cast<uint32_t*>(dst.bgra.data() + ((size_t)dy * dst.w + dx) * 4);
            *dpx = srow[x];
        }
    }
    return dst;
}

wz::RgbaImage Rotate90Ccw(const wz::RgbaImage& src) {
    if (src.Empty()) return {};
    wz::RgbaImage dst;
    dst.w = src.h;
    dst.h = src.w;
    dst.premultiplied = src.premultiplied;
    dst.opaque = src.opaque;
    dst.bgra.resize((size_t)dst.w * dst.h * 4);
    for (int y = 0; y < src.h; ++y) {
        const uint32_t* srow = reinterpret_cast<const uint32_t*>(src.bgra.data() + (size_t)y * src.w * 4);
        int dx = y;
        for (int x = 0; x < src.w; ++x) {
            int dy = src.w - 1 - x;
            uint32_t* dpx = reinterpret_cast<uint32_t*>(dst.bgra.data() + ((size_t)dy * dst.w + dx) * 4);
            *dpx = srow[x];
        }
    }
    return dst;
}

wz::RgbaImage FlipHorizontal(const wz::RgbaImage& src) {
    if (src.Empty()) return {};
    wz::RgbaImage dst = src;
    for (int y = 0; y < src.h; ++y) {
        uint32_t* row = reinterpret_cast<uint32_t*>(dst.bgra.data() + (size_t)y * dst.w * 4);
        std::reverse(row, row + dst.w);
    }
    return dst;
}

wz::RgbaImage CropImage(const wz::RgbaImage& src, float l, float t, float r, float b) {
    if (src.Empty()) return {};
    l = std::clamp(l, 0.0f, 0.99f);
    t = std::clamp(t, 0.0f, 0.99f);
    r = std::clamp(r, l + 0.01f, 1.0f);
    b = std::clamp(b, t + 0.01f, 1.0f);

    int x0 = std::clamp((int)std::lround(l * src.w), 0, src.w - 1);
    int y0 = std::clamp((int)std::lround(t * src.h), 0, src.h - 1);
    int x1 = std::clamp((int)std::lround(r * src.w), x0 + 1, src.w);
    int y1 = std::clamp((int)std::lround(b * src.h), y0 + 1, src.h);

    wz::RgbaImage dst;
    dst.w = x1 - x0;
    dst.h = y1 - y0;
    dst.premultiplied = src.premultiplied;
    dst.opaque = src.opaque;
    dst.bgra.resize((size_t)dst.w * dst.h * 4);
    for (int y = 0; y < dst.h; ++y) {
        std::memcpy(dst.bgra.data() + (size_t)y * dst.w * 4,
                    src.bgra.data() + ((size_t)(y0 + y) * src.w + x0) * 4,
                    (size_t)dst.w * 4);
    }
    return dst;
}

wz::RgbaImage AutoEnhanceDocument(const wz::RgbaImage& src) {
    if (src.Empty()) return {};
    wz::RgbaImage dst = src;
    const size_t n = (size_t)dst.w * dst.h;

    std::array<uint64_t, 256> hist{};
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* p = dst.bgra.data() + i * 4;
        uint32_t lum = (p[2] * 77u + p[1] * 150u + p[0] * 29u) >> 8;
        hist[lum]++;
    }

    uint64_t loTarget = n * 2 / 100;
    uint64_t hiTarget = n * 95 / 100;
    uint64_t acc = 0;
    int lo = 0, hi = 255;
    for (int i = 0; i < 256; ++i) {
        acc += hist[(size_t)i];
        if (acc >= loTarget) { lo = i; break; }
    }
    acc = 0;
    for (int i = 0; i < 256; ++i) {
        acc += hist[(size_t)i];
        if (acc >= hiTarget) { hi = i; break; }
    }
    if (hi - lo < 24) return dst;

    std::array<uint8_t, 256> lut{};
    const float invSpan = 1.0f / (float)(hi - lo);
    for (int i = 0; i < 256; ++i) {
        float norm = std::clamp(((float)i - (float)lo) * invSpan, 0.0f, 1.0f);
        // Gentle gamma push brightens near-white paper cleanly without clipping midtones
        norm = std::pow(norm, 0.90f);
        lut[(size_t)i] = (uint8_t)std::clamp((int)std::lround(norm * 255.0f), 0, 255);
    }

    for (size_t i = 0; i < n; ++i) {
        uint8_t* p = dst.bgra.data() + i * 4;
        p[0] = lut[p[0]];
        p[1] = lut[p[1]];
        p[2] = lut[p[2]];
        p[3] = 255;
    }
    dst.opaque = true;
    return dst;
}

std::array<float,4> DetectMargins(const wz::RgbaImage& src) {
    if (src.Empty() || src.w < 16 || src.h < 16) return {0,0,1,1};

    auto lumAt = [&](int x, int y) -> int {
        const uint8_t* p = src.bgra.data() + ((size_t)y * src.w + x) * 4;
        return (p[2] * 77 + p[1] * 150 + p[0] * 29) >> 8;
    };

    // Estimate flatbed border brightness from the 4 corners
    int borderLum = (lumAt(2, 2) + lumAt(src.w - 3, 2) + lumAt(2, src.h - 3) + lumAt(src.w - 3, src.h - 3)) / 4;
    const int diffThresh = 20;

    auto isContentRow = [&](int y) {
        int hit = 0;
        int step = std::max(1, src.w / 160);
        int total = 0;
        for (int x = 0; x < src.w; x += step) {
            ++total;
            if (std::abs(lumAt(x, y) - borderLum) > diffThresh) ++hit;
        }
        return hit > std::max(2, total / 50);
    };

    auto isContentCol = [&](int x) {
        int hit = 0;
        int step = std::max(1, src.h / 160);
        int total = 0;
        for (int y = 0; y < src.h; y += step) {
            ++total;
            if (std::abs(lumAt(x, y) - borderLum) > diffThresh) ++hit;
        }
        return hit > std::max(2, total / 50);
    };

    int top = 0, bot = src.h - 1, left = 0, right = src.w - 1;
    while (top < src.h - 1 && !isContentRow(top)) ++top;
    while (bot > top && !isContentRow(bot)) --bot;
    while (left < src.w - 1 && !isContentCol(left)) ++left;
    while (right > left && !isContentCol(right)) --right;

    // Add generous 1.5% safety margin
    int padX = std::max(4, src.w / 66);
    int padY = std::max(4, src.h / 66);
    left = std::max(0, left - padX);
    top = std::max(0, top - padY);
    right = std::min(src.w - 1, right + padX);
    bot = std::min(src.h - 1, bot + padY);

    if (right - left < src.w / 8 || bot - top < src.h / 8) return {0,0,1,1};
    return {         (float)left / (float)src.w,
                     (float)top / (float)src.h,
                     (float)(right + 1) / (float)src.w,
                     (float)(bot + 1) / (float)src.h};
}

wz::RgbaImage AutoCropMargins(const wz::RgbaImage& src) {
    auto [l,t,r,b] = DetectMargins(src);
    return CropImage(src,l,t,r,b);
}

bool CopyImageToClipboard(HWND hwnd, const wz::RgbaImage& img) {
    if (img.Empty()) return false;
    const size_t rowBytes = (size_t)img.w * 4;
    const size_t imgBytes = rowBytes * (size_t)img.h;
    const size_t total = sizeof(BITMAPINFOHEADER) + imgBytes;

    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, total);
    if (!hMem) return false;
    void* ptr = GlobalLock(hMem);
    if (!ptr) {
        GlobalFree(hMem);
        return false;
    }

    auto* bi = reinterpret_cast<BITMAPINFOHEADER*>(ptr);
    std::memset(bi, 0, sizeof(*bi));
    bi->biSize = sizeof(BITMAPINFOHEADER);
    bi->biWidth = img.w;
    bi->biHeight = -img.h;  // top-down
    bi->biPlanes = 1;
    bi->biBitCount = 32;
    bi->biCompression = BI_RGB;
    bi->biSizeImage = (DWORD)imgBytes;
    std::memcpy(reinterpret_cast<uint8_t*>(ptr) + sizeof(BITMAPINFOHEADER), img.bgra.data(), imgBytes);
    GlobalUnlock(hMem);

    if (!OpenClipboard(hwnd)) {
        GlobalFree(hMem);
        return false;
    }
    EmptyClipboard();
    bool ok = (SetClipboardData(CF_DIB, hMem) != nullptr);
    CloseClipboard();
    if (!ok) GlobalFree(hMem);
    return ok;
}

wz::RgbaImage MakeThumbnail(const wz::RgbaImage& src, int maxW, int maxH) {
    if (src.Empty() || maxW <= 0 || maxH <= 0) return {};
    float scale = std::min((float)maxW / (float)src.w, (float)maxH / (float)src.h);
    int dw = std::max(1, (int)std::lround((float)src.w * scale));
    int dh = std::max(1, (int)std::lround((float)src.h * scale));
    return wz::ResizeBgra(src, dw, dh);
}

}  // namespace hpc

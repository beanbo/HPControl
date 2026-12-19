#pragma once

#include "winzero/canvas.h"
#include <array>

namespace hpc {

wz::RgbaImage Rotate90Cw(const wz::RgbaImage& src);
wz::RgbaImage Rotate90Ccw(const wz::RgbaImage& src);
wz::RgbaImage FlipHorizontal(const wz::RgbaImage& src);
wz::RgbaImage CropImage(const wz::RgbaImage& src, float l, float t, float r, float b);

// Document cleanup: histogram 2%/95% stretch + slight contrast boost for crisp paper & dark text
wz::RgbaImage AutoEnhanceDocument(const wz::RgbaImage& src);

// Auto-detects uniform scanner flatbed margins and returns a trimmed copy (with safety padding)
wz::RgbaImage AutoCropMargins(const wz::RgbaImage& src);
std::array<float,4> DetectMargins(const wz::RgbaImage& src);

// Copies an RGBA/BGRA image onto the Windows clipboard as CF_DIB
bool CopyImageToClipboard(HWND hwnd, const wz::RgbaImage& img);

// Generates a thumbnail keeping aspect ratio within maxW x maxH
wz::RgbaImage MakeThumbnail(const wz::RgbaImage& src, int maxW, int maxH);

}  // namespace hpc

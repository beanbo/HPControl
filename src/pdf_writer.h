#pragma once

#include "models.h"

#include <filesystem>
#include <string>
#include <vector>

namespace hpc {

// Writes a standards-compliant multi-page PDF 1.4 directly from memory using JPEG (/DCTDecode) streams.
// Uses exact physical dimensions: width_pt = width_px * 72 / dpi, height_pt = height_px * 72 / dpi.
bool WriteMultiPagePdf(const std::filesystem::path& path,
                       const std::vector<ScanPage>& pages,
                       int jpegQuality,
                       std::string& outError);

// Helper that builds PDF bytes directly (exposed for unit tests)
bool BuildMultiPagePdfBytes(const std::vector<std::pair<wz::RgbaImage, int>>& imagesAndDpis,
                            int jpegQuality,
                            std::vector<uint8_t>& outPdf,
                            std::string& outError);

}  // namespace hpc

#pragma once

#include "models.h"
#include "http_client.h"

#include <functional>
#include <stop_token>
#include <string>

namespace hpc {

// Probes eSCL (HTTP/HTTPS) first, then WIA 2.0 fallback (for USB-connected scanners).
ScanCapabilities ProbeScanner(const PrinterInfo& printer, std::stop_token stop = {});

// Builds eSCL ScanSettings XML (exposed for unit tests)
std::string BuildEsclScanSettingsXml(const ScanCapabilities& caps,
                                     const ScanOptions& opts,
                                     bool isPreview);

// Computes normalized scan area preset bounds (0..1)
void ComputePresetCrop(ScanAreaPreset preset,
                       const ScanCapabilities& caps,
                       float& l, float& t, float& r, float& b);

struct ScanResult {
    bool ok = false;
    int pages_scanned = 0;
    std::string error;
};

// Executes a scan (or low-res fast preview) invoking onPage for each acquired page.
// Always deletes the remote eSCL ScanJob on error or cancellation so the scanner never hangs.
ScanResult ExecuteScan(const ScanCapabilities& caps,
                       const PrinterInfo& printer,
                       const ScanOptions& opts,
                       bool isPreview,
                       std::function<void(wz::RgbaImage&& img, int dpi, const std::string& source)> onPage,
                       std::function<void(const std::string& statusText, float progress)> onStatus,
                       std::stop_token stop = {},
                       std::function<HttpResponse(const HttpRequest&,std::stop_token)> send = HttpSend);

}  // namespace hpc

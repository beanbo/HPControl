#pragma once

#include "models.h"

#include <string>
#include <vector>

namespace hpc {

// Discovers all installed Windows printers enriched with PnP SWD\IPP & SWD\ESCL metadata,
// TCP/IP port hostnames/IPs, and DNS resolution. HP/Samsung physical printers are ranked first.
std::vector<PrinterInfo> DiscoverPrinters(const std::string& manualIpOverride = {});

// Builds a synthetic PrinterInfo for a manually entered IP address.
PrinterInfo MakeManualPrinter(const std::string& ip);

// Helper: extract IPv4 literal from a URL like "http://192.0.2.10:631/ipp/print".
std::string ExtractHostFromUrl(const std::string& url);

// Helper: returns true if string is a dotted-quad IPv4 address.
bool IsIpv4Address(const std::string& s);

}  // namespace hpc

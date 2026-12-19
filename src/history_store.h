#pragma once

#include "models.h"

#include <filesystem>
#include <vector>

namespace hpc {

std::vector<TonerHistoryEntry> LoadTonerHistory(const std::filesystem::path& csvPath);

// Appends a snapshot only if any toner % or total page count changed from the last entry for this printer.
// Automatically trims to last 200 entries.
bool AppendTonerHistoryIfChanged(const std::filesystem::path& csvPath,
                                 const std::string& printerName,
                                 const DeviceTelemetry& tel,
                                 std::vector<TonerHistoryEntry>& inOutHistory);

std::filesystem::path DefaultHistoryCsvPath();

}  // namespace hpc

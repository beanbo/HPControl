#pragma once

#include "models.h"

#include <string>
#include <vector>

namespace hpc {

// Reads current per-user Windows DEVMODEW + HP/Samsung PrintTicket extensions (prntvpt.dll)
PrintSettings ReadPrintSettings(const std::string& printerName);

// Validates via DocumentPropertiesW + merges PrintTicket XML + saves per-user defaults via SetPrinterW(9).
// Falls back cleanly without crashing if driver refuses a field or admin rights are required.
bool ApplyPrintSettings(HWND hwnd, const PrintSettings& settings, std::string& outError);

// Sets the active printer as the Windows default printer.
bool SetAsDefaultPrinter(const std::string& printerName, std::string& outError);

// Opens the native Windows driver DocumentPropertiesW dialog for advanced vendor options.
bool OpenNativeDriverDialog(HWND hwnd, const std::string& printerName);

// Live Windows print queue inspection & control
std::vector<PrintJobItem> EnumPrintJobs(const std::string& printerName, Lang lang);
bool ControlPrintJob(const std::string& printerName, DWORD jobId, DWORD command, std::string& outError);
bool ControlPrinterQueue(const std::string& printerName, DWORD command, std::string& outError);

}  // namespace hpc

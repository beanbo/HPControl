#pragma once

#include "models.h"

#include <filesystem>
#include <stop_token>
#include <string>

namespace hpc {

// Prints an RGBA/BGRA image directly via Windows GDI (zero external apps, instant Photocopier!).
bool PrintImageGdi(const std::string& printerName,
                   const wz::RgbaImage& img,
                   int copies,
                   bool color,
                   bool fitToPage,
                   bool landscape,
                   const std::string& jobTitle,
                   std::string& outError,
                   bool forceA4 = false,
                   const wchar_t* outputFile = nullptr);

// Prints a UTF-8 text file paginated cleanly via Windows GDI.
bool PrintTextFileGdi(const std::string& printerName,
                      const std::filesystem::path& filePath,
                      int copies,
                      std::string& outError);

// Smart router for drag-and-drop & file picker printing:
// - .jpg/.jpeg/.png/.bmp/.tif/.tiff -> WIC decode -> PrintImageGdi
// - .txt/.log/.md/.csv -> PrintTextFileGdi
// - .pdf -> direct IPP Print-Job (if supported) or ShellExecuteW("printto")
// - other -> ShellExecuteW("printto")
bool PrintDocumentFile(const std::string& printerName,
                       const std::string& ippUri,
                       bool supportsPdfIpp,
                       const std::filesystem::path& filePath,
                       int copies,
                       bool color,
                       bool fitToPage,
                       bool landscape,
                       std::string& outError,
                       std::stop_token stop = {});

// Launches standard Windows Printer Test Page.
bool PrintWindowsTestPage(HWND hwnd, const std::string& printerName, std::string& outError);

// Prints HPControl's crisp, low-toner CMYK calibration & sharpness sheet directly via GDI.
bool PrintCmykTestSheet(const std::string& printerName, std::string& outError);

}  // namespace hpc

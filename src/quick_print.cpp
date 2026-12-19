#include "quick_print.h"

#include "ipp_client.h"
#include "winzero/base.h"
#include "winzero/images.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winspool.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>

namespace hpc {

namespace {

HDC CreatePrinterDcWithOptions(const std::string& printerName,
                               int copies,
                               bool color,
                               bool landscape,
                               std::string& outError,
                               bool forceA4 = false) {
    if (printerName.empty()) {
        outError = "No printer selected";
        return nullptr;
    }
    std::wstring nameW = wz::Utf8ToWide(printerName);
    HANDLE hPrinter = nullptr;
    if (!OpenPrinterW(nameW.data(), &hPrinter, nullptr)) {
        outError = "Cannot open printer";
        return nullptr;
    }
    LONG dmSize = DocumentPropertiesW(nullptr, hPrinter, nameW.data(), nullptr, nullptr, 0);
    std::vector<BYTE> dmBuf;
    DEVMODEW* dm = nullptr;
    if (dmSize > 0) {
        dmBuf.resize((size_t)dmSize, 0);
        dm = reinterpret_cast<DEVMODEW*>(dmBuf.data());
        if (DocumentPropertiesW(nullptr, hPrinter, nameW.data(), dm, nullptr, DM_OUT_BUFFER) == IDOK) {
            dm->dmCopies = (short)std::clamp(copies, 1, 99);
            dm->dmColor = color ? DMCOLOR_COLOR : DMCOLOR_MONOCHROME;
            dm->dmOrientation = landscape ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
            dm->dmFields |= DM_COPIES | DM_COLOR | DM_ORIENTATION;
            if (forceA4) {
                dm->dmFields &= ~(DM_PAPERLENGTH|DM_PAPERWIDTH|DM_FORMNAME);
                dm->dmFields |= DM_PAPERSIZE;
                dm->dmPaperSize = DMPAPER_A4;
            }
            if (DocumentPropertiesW(nullptr,hPrinter,nameW.data(),dm,dm,DM_IN_BUFFER|DM_OUT_BUFFER)!=IDOK && forceA4)
                dm=nullptr;
        } else {
            dm = nullptr;
        }
    }
    ClosePrinter(hPrinter);
    if (forceA4 && (!dm || dm->dmPaperSize!=DMPAPER_A4 || dm->dmOrientation!=DMORIENT_PORTRAIT)) {
        outError="Printer driver did not accept portrait A4";
        return nullptr;
    }

    HDC hdc = CreateDCW(L"WINSPOOL", nameW.c_str(), nullptr, dm);
    if (!hdc) outError = "CreateDCW failed for printer";
    return hdc;
}

void DrawRectColor(HDC hdc, int x0, int y0, int x1, int y1, COLORREF col) {
    HBRUSH br = CreateSolidBrush(col);
    RECT rc{x0, y0, x1, y1};
    FillRect(hdc, &rc, br);
    DeleteObject(br);
}

}  // namespace

bool PrintImageGdi(const std::string& printerName,
                   const wz::RgbaImage& img,
                   int copies,
                   bool color,
                   bool fitToPage,
                   bool landscape,
                   const std::string& jobTitle,
                   std::string& outError,
                   bool forceA4,
                   const wchar_t* outputFile) {
    if (img.Empty()) {
        outError = "Empty image";
        return false;
    }
    HDC hdc = CreatePrinterDcWithOptions(printerName, copies, color, landscape, outError,forceA4);
    if (!hdc) return false;

    std::wstring titleW = wz::Utf8ToWide(jobTitle.empty() ? "HPControl Image" : jobTitle);
    DOCINFOW di{};
    di.cbSize = sizeof(di);
    di.lpszDocName = titleW.c_str();
    di.lpszOutput = outputFile;

    bool ok = false;
    if (StartDocW(hdc, &di) > 0) {
        if (StartPage(hdc) > 0) {
            int pageW = GetDeviceCaps(hdc, HORZRES);
            int pageH = GetDeviceCaps(hdc, VERTRES);
            int marginX = pageW / 32;
            int marginY = pageH / 32;
            int availW = std::max(1, pageW - marginX * 2);
            int availH = std::max(1, pageH - marginY * 2);

            float sx = (float)availW / (float)img.w;
            float sy = (float)availH / (float)img.h;
            float scale = fitToPage ? std::min(sx, sy) : std::max(sx, sy);
            int dstW = std::max(1, (int)((float)img.w * scale));
            int dstH = std::max(1, (int)((float)img.h * scale));
            int dstX = marginX + (availW - dstW) / 2;
            int dstY = marginY + (availH - dstH) / 2;
            if (forceA4) {
                // The composed page already has physical margins.
                dstW=GetDeviceCaps(hdc,PHYSICALWIDTH);
                dstH=GetDeviceCaps(hdc,PHYSICALHEIGHT);
                dstX=-GetDeviceCaps(hdc,PHYSICALOFFSETX);
                dstY=-GetDeviceCaps(hdc,PHYSICALOFFSETY);
            }

            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = img.w;
            bmi.bmiHeader.biHeight = -img.h;  // top-down
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            SetStretchBltMode(hdc, HALFTONE);
            SetBrushOrgEx(hdc, 0, 0, nullptr);
            int drawn=StretchDIBits(hdc, dstX, dstY, dstW, dstH,
                          0, 0, img.w, img.h,
                          img.bgra.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
            ok=drawn>0 && EndPage(hdc)>0;
        }
        if (ok) ok=EndDoc(hdc)>0;
        else AbortDoc(hdc);
        if (!ok) outError="Image print failed";
    } else {
        outError = "StartDocW failed";
    }
    DeleteDC(hdc);
    return ok;
}

bool PrintTextFileGdi(const std::string& printerName,
                      const std::filesystem::path& filePath,
                      int copies,
                      std::string& outError) {
    std::string text;
    if (!wz::ReadFileString(filePath, text)) {
        outError = "Failed to read text file";
        return false;
    }
    HDC hdc = CreatePrinterDcWithOptions(printerName, copies, false, false, outError);
    if (!hdc) return false;

    int dpiY = GetDeviceCaps(hdc, LOGPIXELSY);
    int pageW = GetDeviceCaps(hdc, HORZRES);
    int pageH = GetDeviceCaps(hdc, VERTRES);
    int margin = std::max(40, dpiY / 2);
    int fontPx = -MulDiv(10, dpiY, 72);
    HFONT font = CreateFontW(fontPx, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                             FIXED_PITCH | FF_MODERN, L"Consolas");
    HGDIOBJ oldFont = SelectObject(hdc, font);

    TEXTMETRICW tm{};
    GetTextMetricsW(hdc, &tm);
    int lineH = std::max(1, (int)(tm.tmHeight + tm.tmExternalLeading));
    int linesPerPage = std::max(1, (pageH - margin * 2) / lineH);

    // Split text into lines
    std::vector<std::wstring> lines;
    std::wstring all = wz::Utf8ToWide(text);
    size_t pos = 0;
    while (pos <= all.size()) {
        size_t nl = all.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? all.substr(pos) : all.substr(pos, nl - pos);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        lines.push_back(std::move(line));
        if (nl == std::wstring::npos) break;
        pos = nl + 1;
    }

    std::wstring docName = filePath.filename().wstring();
    DOCINFOW di{};
    di.cbSize = sizeof(di);
    di.lpszDocName = docName.c_str();

    bool ok = false;
    if (StartDocW(hdc, &di) > 0) {
        for (size_t i = 0; i < lines.size(); ) {
            if (StartPage(hdc) <= 0) break;
            for (int row = 0; row < linesPerPage && i < lines.size(); ++row, ++i) {
                RECT rc{margin, margin + row * lineH, pageW - margin, margin + (row + 1) * lineH};
                DrawTextW(hdc, lines[i].c_str(), (int)lines[i].size(), &rc, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
            }
            EndPage(hdc);
        }
        EndDoc(hdc);
        ok = true;
    } else {
        outError = "StartDocW failed";
    }

    SelectObject(hdc, oldFont);
    DeleteObject(font);
    DeleteDC(hdc);
    return ok;
}

bool PrintDocumentFile(const std::string& printerName,
                       const std::string& ippUri,
                       bool supportsPdfIpp,
                       const std::filesystem::path& filePath,
                       int copies,
                       bool color,
                       bool fitToPage,
                       bool landscape,
                       std::string& outError,
                       std::stop_token stop) {
    if (!std::filesystem::exists(filePath)) {
        outError = "File not found";
        return false;
    }
    std::string ext = wz::ToLowerAscii(wz::WideToUtf8(filePath.extension().wstring()));

    if (ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".bmp" || ext == ".tif" || ext == ".tiff") {
        wz::RgbaImage img;
        if (!wz::DecodeImageFile(filePath, img, true)) {
            outError = "Failed to decode image";
            return false;
        }
        return PrintImageGdi(printerName, img, copies, color, fitToPage, landscape,
                             wz::WideToUtf8(filePath.filename().wstring()), outError);
    }
    if (ext == ".txt" || ext == ".log" || ext == ".md" || ext == ".csv" || ext == ".ini") {
        return PrintTextFileGdi(printerName, filePath, copies, outError);
    }
    if (ext == ".pdf" && supportsPdfIpp && !ippUri.empty()) {
        std::vector<uint8_t> bytes;
        if (wz::ReadFileBytes(filePath, bytes) && !bytes.empty()) {
            std::string ippErr;
            if (IppPrintJob(ippUri, wz::WideToUtf8(filePath.filename().wstring()), "application/pdf", bytes, copies, ippErr, stop)) {
                return true;
            }
            // Fall through to ShellExecute printto if direct IPP failed
        }
    }

    std::wstring printerArg = L"\"" + wz::Utf8ToWide(printerName) + L"\"";
    HINSTANCE r = ShellExecuteW(nullptr, L"printto", filePath.c_str(), printerArg.c_str(), nullptr, SW_HIDE);
    if ((INT_PTR)r <= 32) {
        outError = "No Windows app registered to print " + ext + " files";
        return false;
    }
    return true;
}

bool PrintWindowsTestPage(HWND hwnd, const std::string& printerName, std::string& outError) {
    if (printerName.empty()) {
        outError = "No printer selected";
        return false;
    }
    std::wstring args = L"printui.dll,PrintUIEntry /k /n \"" + wz::Utf8ToWide(printerName) + L"\"";
    HINSTANCE r = ShellExecuteW(hwnd, L"open", L"rundll32.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)r <= 32) {
        outError = "Failed to trigger Windows test page";
        return false;
    }
    return true;
}

bool PrintCmykTestSheet(const std::string& printerName, std::string& outError) {
    HDC hdc = CreatePrinterDcWithOptions(printerName, 1, true, false, outError);
    if (!hdc) return false;

    int dpiX = GetDeviceCaps(hdc, LOGPIXELSX);
    int dpiY = GetDeviceCaps(hdc, LOGPIXELSY);
    int pw = GetDeviceCaps(hdc, HORZRES);
    int ph = GetDeviceCaps(hdc, VERTRES);
    int m = std::max(40, dpiX / 2);
    int cw = std::max(200, pw - m * 2);

    auto pt = [&](int p) { return -MulDiv(p, dpiY, 72); };

    DOCINFOW di{};
    di.cbSize = sizeof(di);
    di.lpszDocName = L"HPControl CMYK Calibration Sheet";

    bool ok = false;
    if (StartDocW(hdc, &di) > 0 && StartPage(hdc) > 0) {
        SetBkMode(hdc, TRANSPARENT);
        HFONT fTitle = CreateFontW(pt(18), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                   OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FF_SWISS, L"Segoe UI");
        HFONT fSub = CreateFontW(pt(10), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FF_SWISS, L"Segoe UI");

        SelectObject(hdc, fTitle);
        SetTextColor(hdc, RGB(15, 23, 42));
        std::wstring hdr = L"HPControl — CMYK Test & Alignment Sheet";
        TextOutW(hdc, m, m, hdr.c_str(), (int)hdr.size());

        SelectObject(hdc, fSub);
        SetTextColor(hdc, RGB(71, 85, 105));
        std::wstring sub = L"Printer: " + wz::Utf8ToWide(printerName) + L"   |   Low-toner diagnostic pattern";
        TextOutW(hdc, m, m + MulDiv(24, dpiY, 72), sub.c_str(), (int)sub.size());

        // Thin border line
        DrawRectColor(hdc, m, m + MulDiv(44, dpiY, 72), m + cw, m + MulDiv(45, dpiY, 72), RGB(148, 163, 184));

        // 4 CMYK 10%-100% density ramps (compact height to minimize toner use!)
        struct Band { const wchar_t* label; int r, g, b; };
        const Band bands[] = {
            {L"C — Cyan",    6, 182, 212},
            {L"M — Magenta", 236, 72, 153},
            {L"Y — Yellow",  234, 179, 8},
            {L"K — Black",   15, 23, 42},
        };
        int y = m + MulDiv(64, dpiY, 72);
        int barH = MulDiv(26, dpiY, 72);
        int gapY = MulDiv(16, dpiY, 72);
        int labelW = MulDiv(92, dpiX, 72);
        int stepW = (cw - labelW) / 10;

        for (const auto& band : bands) {
            SelectObject(hdc, fSub);
            SetTextColor(hdc, RGB(15, 23, 42));
            TextOutW(hdc, m, y + barH / 4, band.label, (int)wcslen(band.label));
            for (int step = 1; step <= 10; ++step) {
                float f = (float)step / 10.0f;
                int cr = (int)(255.0f - (255.0f - (float)band.r) * f);
                int cg = (int)(255.0f - (255.0f - (float)band.g) * f);
                int cb = (int)(255.0f - (255.0f - (float)band.b) * f);
                int bx = m + labelW + (step - 1) * stepW;
                DrawRectColor(hdc, bx, y, bx + stepW - 2, y + barH, RGB(cr, cg, cb));
            }
            y += barH + gapY;
        }

        // Sharpness text ramp: 6pt -> 16pt
        y += MulDiv(18, dpiY, 72);
        for (int sz : {6, 8, 10, 12, 14, 16}) {
            HFONT f = CreateFontW(pt(sz), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FF_SWISS, L"Segoe UI");
            SelectObject(hdc, f);
            SetTextColor(hdc, RGB(15, 23, 42));
            wchar_t line[128];
            std::swprintf(line, std::size(line), L"%d pt — The quick brown fox jumps over the lazy dog / 0123456789 АБВГД", sz);
            TextOutW(hdc, m, y, line, (int)wcslen(line));
            y += MulDiv(sz + 8, dpiY, 72);
            DeleteObject(f);
        }

        // Alignment crosshairs at bottom corners
        HPEN pen = CreatePen(PS_SOLID, std::max(1, dpiX / 150), RGB(15, 23, 42));
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        int chSz = MulDiv(18, dpiX, 72);
        int cy = ph - m - chSz;
        for (int cx : {m + chSz, pw / 2, pw - m - chSz}) {
            MoveToEx(hdc, cx - chSz, cy, nullptr);
            LineTo(hdc, cx + chSz, cy);
            MoveToEx(hdc, cx, cy - chSz, nullptr);
            LineTo(hdc, cx, cy + chSz);
            SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Ellipse(hdc, cx - chSz / 2, cy - chSz / 2, cx + chSz / 2, cy + chSz / 2);
        }
        SelectObject(hdc, oldPen);
        DeleteObject(pen);

        DeleteObject(fTitle);
        DeleteObject(fSub);
        EndPage(hdc);
        EndDoc(hdc);
        ok = true;
    } else {
        outError = "StartDocW failed";
    }
    DeleteDC(hdc);
    return ok;
}

}  // namespace hpc

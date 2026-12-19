#include "spooler_control.h"

#include "i18n.h"
#include "winzero/base.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winspool.h>
#include <objbase.h>
#include <prntvpt.h>

#include <algorithm>
#include <cstdio>

namespace hpc {

namespace {

struct PrinterHandle {
    HANDLE h = nullptr;
    ~PrinterHandle() {
        if (h) ClosePrinter(h);
    }
    operator HANDLE() const { return h; }
    explicit operator bool() const { return h != nullptr; }
};

std::string ReadStreamToString(IStream* stm) {
    if (!stm) return {};
    LARGE_INTEGER zero{};
    stm->Seek(zero, STREAM_SEEK_SET, nullptr);
    std::string out;
    char buf[4096];
    ULONG read = 0;
    while (SUCCEEDED(stm->Read(buf, sizeof(buf), &read)) && read > 0) {
        out.append(buf, read);
    }
    return out;
}

bool WriteStringToStream(IStream* stm, const std::string& s) {
    if (!stm) return false;
    ULONG written = 0;
    if (FAILED(stm->Write(s.data(), (ULONG)s.size(), &written))) return false;
    LARGE_INTEGER zero{};
    stm->Seek(zero, STREAM_SEEK_SET, nullptr);
    return true;
}

short PaperSizeToDm(PaperSize p) {
    switch (p) {
        case PaperSize::A4: return DMPAPER_A4;
        case PaperSize::A5: return DMPAPER_A5;
        case PaperSize::Letter: return DMPAPER_LETTER;
        case PaperSize::Legal: return DMPAPER_LEGAL;
        case PaperSize::B5: return DMPAPER_B5;
        case PaperSize::Env10: return DMPAPER_ENV_10;
    }
    return DMPAPER_A4;
}

PaperSize DmToPaperSize(short dm) {
    switch (dm) {
        case DMPAPER_A5: return PaperSize::A5;
        case DMPAPER_LETTER: return PaperSize::Letter;
        case DMPAPER_LEGAL: return PaperSize::Legal;
        case DMPAPER_B5: return PaperSize::B5;
        case DMPAPER_ENV_10: return PaperSize::Env10;
        default: return PaperSize::A4;
    }
}

std::string ExtractTicketOption(const std::string& xml, const std::string& featureSuffix) {
    std::string needle = featureSuffix + "\"";
    size_t pos = xml.find(needle);
    if (pos == std::string::npos) return {};
    size_t optPos = xml.find("Option name=\"", pos);
    size_t endFeat = xml.find("</psf:Feature>", pos);
    if (optPos == std::string::npos || (endFeat != std::string::npos && optPos > endFeat)) return {};
    size_t valStart = optPos + 13;
    size_t valEnd = xml.find('"', valStart);
    if (valEnd == std::string::npos) return {};
    return xml.substr(valStart, valEnd - valStart);
}

std::string MediaTypeToTicketOption(MediaType m) {
    switch (m) {
        case MediaType::Plain: return "psk:Plain";
        case MediaType::Thick: return "ns0000:THICK";
        case MediaType::Thin: return "ns0000:THIN";
        case MediaType::Recycled: return "ns0000:RECYCLED";
        case MediaType::Labels: return "psk:Label";
        case MediaType::Cardstock: return "psk:CardStock";
        case MediaType::Glossy: return "ns0000:GLOSSY";
    }
    return "psk:Plain";
}

MediaType TicketOptionToMediaType(const std::string& opt) {
    std::string lo = wz::ToLowerAscii(opt);
    if (lo.find("thick") != std::string::npos) return MediaType::Thick;
    if (lo.find("thin") != std::string::npos) return MediaType::Thin;
    if (lo.find("recyc") != std::string::npos) return MediaType::Recycled;
    if (lo.find("label") != std::string::npos) return MediaType::Labels;
    if (lo.find("card") != std::string::npos) return MediaType::Cardstock;
    if (lo.find("gloss") != std::string::npos) return MediaType::Glossy;
    return MediaType::Plain;
}

std::string BuildDeltaTicketXml(const PrintSettings& s) {
    std::string xml =
        "<?xml version=\"1.0\"?>"
        "<psf:PrintTicket xmlns:psf=\"http://schemas.microsoft.com/windows/2003/08/printing/printschemaframework\" "
        "xmlns:psk=\"http://schemas.microsoft.com/windows/2003/08/printing/printschemakeywords\" "
        "xmlns:ns0000=\"http://schemas.microsoft.com/windows/2003/08/printing/SAMSUNGPRINTER\" "
        "version=\"1\">";
    xml += std::string("<psf:Feature name=\"ns0000:DocumentTonerSave\"><psf:Option name=\"") +
           (s.toner_save ? "ns0000:On" : "ns0000:Off") + "\"/></psf:Feature>";
    xml += std::string("<psf:Feature name=\"ns0000:DocumentSkipBlankPages\"><psf:Option name=\"") +
           (s.skip_blank_pages ? "ns0000:On" : "ns0000:Off") + "\"/></psf:Feature>";
    xml += std::string("<psf:Feature name=\"ns0000:DocumentDarkenText\"><psf:Option name=\"") +
           (s.darken_text ? "ns0000:On" : "ns0000:Off") + "\"/></psf:Feature>";
    xml += std::string("<psf:Feature name=\"ns0000:DocumentAllTextToBlack\"><psf:Option name=\"") +
           (s.all_text_black ? "ns0000:On" : "ns0000:Off") + "\"/></psf:Feature>";
    if (s.media_type != MediaType::Plain) {
        xml += "<psf:Feature name=\"psk:PageMediaType\"><psf:Option name=\"" +
               MediaTypeToTicketOption(s.media_type) + "\"/></psf:Feature>";
    }
    xml += "</psf:PrintTicket>";
    return xml;
}

std::string FormatJobStatus(DWORD st, Lang lang) {
    if (st == 0) return Tr(lang, "В очереди", "Queued");
    std::string out;
    auto add = [&](const char* ru, const char* en) {
        if (!out.empty()) out += " · ";
        out += Tr(lang, ru, en);
    };
    if (st & JOB_STATUS_ERROR) add("Ошибка", "Error");
    if (st & JOB_STATUS_PRINTING) add("Печать", "Printing");
    if (st & JOB_STATUS_PAUSED) add("Пауза", "Paused");
    if (st & JOB_STATUS_DELETING) add("Удаление", "Deleting");
    if (st & JOB_STATUS_SPOOLING) add("Буферизация", "Spooling");
    if (st & JOB_STATUS_PAPEROUT) add("Нет бумаги", "Paper out");
    if (st & JOB_STATUS_OFFLINE) add("Не в сети", "Offline");
    if (st & JOB_STATUS_PRINTED) add("Напечатано", "Printed");
    if (st & JOB_STATUS_RESTART) add("Перезапуск", "Restart");
    if (out.empty()) out = Tr(lang, "В очереди", "Queued");
    return out;
}

}  // namespace

PrintSettings ReadPrintSettings(const std::string& printerName) {
    PrintSettings s;
    s.printer_name = printerName;
    if (printerName.empty()) return s;

    wchar_t defBuf[512]{};
    DWORD defLen = (DWORD)std::size(defBuf);
    if (GetDefaultPrinterW(defBuf, &defLen)) {
        s.is_default = (wz::WideToUtf8(defBuf) == printerName);
    }

    std::wstring nameW = wz::Utf8ToWide(printerName);
    PrinterHandle hp;
    if (!OpenPrinterW(nameW.data(), &hp.h, nullptr)) {
        s.last_error = "OpenPrinter failed";
        return s;
    }

    LONG dmSize = DocumentPropertiesW(nullptr, hp, nameW.data(), nullptr, nullptr, 0);
    if (dmSize <= 0) {
        s.last_error = "DocumentProperties size query failed";
        return s;
    }

    std::vector<BYTE> dmBuf((size_t)dmSize, 0);
    auto* dm = reinterpret_cast<DEVMODEW*>(dmBuf.data());
    if (DocumentPropertiesW(nullptr, hp, nameW.data(), dm, nullptr, DM_OUT_BUFFER) != IDOK) {
        s.last_error = "DocumentProperties read failed";
        return s;
    }

    s.loaded = true;
    s.color = (dm->dmColor != DMCOLOR_MONOCHROME);
    s.paper_size = DmToPaperSize(dm->dmPaperSize);
    s.orientation = (dm->dmOrientation == DMORIENT_LANDSCAPE) ? Orientation::Landscape : Orientation::Portrait;
    if (dm->dmDuplex == DMDUP_VERTICAL) s.duplex = DuplexMode::LongEdge;
    else if (dm->dmDuplex == DMDUP_HORIZONTAL) s.duplex = DuplexMode::ShortEdge;
    else s.duplex = DuplexMode::Simplex;
    s.copies = std::clamp<int>(dm->dmCopies > 0 ? dm->dmCopies : 1, 1, 99);
    s.collate = (dm->dmCollate != DMCOLLATE_FALSE);
    if (dm->dmPrintQuality == DMRES_DRAFT || (dm->dmPrintQuality > 0 && dm->dmPrintQuality <= 300)) {
        s.quality = PrintQuality::Draft;
    } else if (dm->dmPrintQuality == DMRES_HIGH || dm->dmPrintQuality >= 1200) {
        s.quality = PrintQuality::High;
    } else {
        s.quality = PrintQuality::Normal;
    }

    // Read HP/Samsung PrintTicket extensions via prntvpt.dll (delay-loaded)
    HPTPROVIDER provider = nullptr;
    if (SUCCEEDED(PTOpenProvider(nameW.c_str(), 1, &provider)) && provider) {
        IStream* ptStream = nullptr;
        if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &ptStream)) && ptStream) {
            if (SUCCEEDED(PTConvertDevModeToPrintTicket(provider, (ULONG)dmSize, dm, kPTJobScope, ptStream))) {
                std::string xml = ReadStreamToString(ptStream);
                if (!xml.empty()) {
                    s.supports_print_ticket = true;
                    auto ts = ExtractTicketOption(xml, "DocumentTonerSave");
                    if (!ts.empty()) s.toner_save = (ts.find(":On") != std::string::npos);
                    auto sb = ExtractTicketOption(xml, "DocumentSkipBlankPages");
                    if (!sb.empty()) s.skip_blank_pages = (sb.find(":On") != std::string::npos);
                    auto dt = ExtractTicketOption(xml, "DocumentDarkenText");
                    if (!dt.empty()) s.darken_text = (dt.find(":On") != std::string::npos);
                    auto tb = ExtractTicketOption(xml, "DocumentAllTextToBlack");
                    if (!tb.empty()) s.all_text_black = (tb.find(":On") != std::string::npos);
                    auto mt = ExtractTicketOption(xml, "PageMediaType");
                    if (!mt.empty()) s.media_type = TicketOptionToMediaType(mt);
                }
            }
            ptStream->Release();
        }
        PTCloseProvider(provider);
    }

    return s;
}

bool ApplyPrintSettings(HWND hwnd, const PrintSettings& s, std::string& outError) {
    if (s.printer_name.empty()) {
        outError = "No printer selected";
        return false;
    }
    std::wstring nameW = wz::Utf8ToWide(s.printer_name);

    PRINTER_DEFAULTSW pd{};
    pd.DesiredAccess = PRINTER_ACCESS_USE;
    PrinterHandle hp;
    if (!OpenPrinterW(nameW.data(), &hp.h, &pd)) {
        outError = "Cannot open printer handle";
        return false;
    }

    LONG dmSize = DocumentPropertiesW(hwnd, hp, nameW.data(), nullptr, nullptr, 0);
    if (dmSize <= 0) {
        outError = "Cannot query DEVMODE size";
        return false;
    }

    std::vector<BYTE> dmBuf((size_t)dmSize, 0);
    auto* dm = reinterpret_cast<DEVMODEW*>(dmBuf.data());
    if (DocumentPropertiesW(hwnd, hp, nameW.data(), dm, nullptr, DM_OUT_BUFFER) != IDOK) {
        outError = "Cannot read current DEVMODE";
        return false;
    }

    dm->dmColor = s.color ? DMCOLOR_COLOR : DMCOLOR_MONOCHROME;
    dm->dmFields |= DM_COLOR;
    dm->dmPaperSize = PaperSizeToDm(s.paper_size);
    dm->dmFields |= DM_PAPERSIZE;
    dm->dmOrientation = (s.orientation == Orientation::Landscape) ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
    dm->dmFields |= DM_ORIENTATION;
    dm->dmDuplex = (s.duplex == DuplexMode::LongEdge) ? DMDUP_VERTICAL
                  : (s.duplex == DuplexMode::ShortEdge) ? DMDUP_HORIZONTAL
                  : DMDUP_SIMPLEX;
    dm->dmFields |= DM_DUPLEX;
    dm->dmCopies = (short)std::clamp(s.copies, 1, 99);
    dm->dmFields |= DM_COPIES;
    dm->dmCollate = s.collate ? DMCOLLATE_TRUE : DMCOLLATE_FALSE;
    dm->dmFields |= DM_COLLATE;

    if (s.quality == PrintQuality::Draft) dm->dmPrintQuality = DMRES_DRAFT;
    else if (s.quality == PrintQuality::High) dm->dmPrintQuality = DMRES_HIGH;
    else dm->dmPrintQuality = DMRES_MEDIUM;
    dm->dmFields |= DM_PRINTQUALITY;

    // Validate through driver
    if (DocumentPropertiesW(hwnd, hp, nameW.data(), dm, dm, DM_IN_BUFFER | DM_OUT_BUFFER) != IDOK) {
        outError = "Driver rejected DEVMODE settings";
        return false;
    }

    // Merge HP/Samsung PrintTicket extensions if supported
    std::vector<BYTE> finalDmBuf = dmBuf;
    if (s.supports_print_ticket) {
        HPTPROVIDER provider = nullptr;
        if (SUCCEEDED(PTOpenProvider(nameW.c_str(), 1, &provider)) && provider) {
            IStream* baseStm = nullptr;
            IStream* deltaStm = nullptr;
            IStream* mergedStm = nullptr;
            if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &baseStm)) &&
                SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &deltaStm)) &&
                SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &mergedStm))) {
                if (SUCCEEDED(PTConvertDevModeToPrintTicket(provider, (ULONG)dmBuf.size(), dm, kPTJobScope, baseStm))) {
                    std::string deltaXml = BuildDeltaTicketXml(s);
                    WriteStringToStream(deltaStm, deltaXml);
                    BSTR errMsg = nullptr;
                    if (SUCCEEDED(PTMergeAndValidatePrintTicket(provider, baseStm, deltaStm, kPTJobScope, mergedStm, &errMsg))) {
                        ULONG outSize = 0;
                        PDEVMODEW outDm = nullptr;
                        if (SUCCEEDED(PTConvertPrintTicketToDevMode(provider, mergedStm, kUserDefaultDevmode,
                                                                    kPTJobScope, &outSize, &outDm, &errMsg)) && outDm) {
                            finalDmBuf.assign(reinterpret_cast<BYTE*>(outDm), reinterpret_cast<BYTE*>(outDm) + outSize);
                            PTReleaseMemory(outDm);
                        }
                    }
                    if (errMsg) SysFreeString(errMsg);
                }
            }
            if (baseStm) baseStm->Release();
            if (deltaStm) deltaStm->Release();
            if (mergedStm) mergedStm->Release();
            PTCloseProvider(provider);
        }
    }

    // Write per-user printer defaults (level 9, zero UAC required!)
    PRINTER_INFO_9W pi9{};
    pi9.pDevMode = reinterpret_cast<DEVMODEW*>(finalDmBuf.data());
    if (!SetPrinterW(hp, 9, reinterpret_cast<LPBYTE>(&pi9), 0)) {
        DWORD err = GetLastError();
        char buf[96];
        std::snprintf(buf, sizeof(buf), "SetPrinterW(9) failed (error %lu)", (unsigned long)err);
        outError = buf;
        return false;
    }

    // Also attempt machine-wide update silently if user happens to have admin rights
    PRINTER_DEFAULTSW adminPd{};
    adminPd.DesiredAccess = PRINTER_ALL_ACCESS;
    PrinterHandle adminHp;
    if (OpenPrinterW(nameW.data(), &adminHp.h, &adminPd)) {
        DWORD need = 0;
        GetPrinterW(adminHp, 2, nullptr, 0, &need);
        if (need > 0) {
            std::vector<BYTE> info2(need);
            if (GetPrinterW(adminHp, 2, info2.data(), need, &need)) {
                auto* pi2 = reinterpret_cast<PRINTER_INFO_2W*>(info2.data());
                pi2->pDevMode = reinterpret_cast<DEVMODEW*>(finalDmBuf.data());
                pi2->pSecurityDescriptor = nullptr;
                SetPrinterW(adminHp, 2, info2.data(), 0);
            }
        }
    }

    return true;
}

bool SetAsDefaultPrinter(const std::string& printerName, std::string& outError) {
    if (printerName.empty()) {
        outError = "No printer selected";
        return false;
    }
    std::wstring nameW = wz::Utf8ToWide(printerName);
    if (!SetDefaultPrinterW(nameW.c_str())) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "SetDefaultPrinter failed (%lu)", (unsigned long)GetLastError());
        outError = buf;
        return false;
    }
    return true;
}

bool OpenNativeDriverDialog(HWND hwnd, const std::string& printerName) {
    if (printerName.empty()) return false;
    std::wstring nameW = wz::Utf8ToWide(printerName);
    PrinterHandle hp;
    if (!OpenPrinterW(nameW.data(), &hp.h, nullptr)) return false;

    LONG dmSize = DocumentPropertiesW(hwnd, hp, nameW.data(), nullptr, nullptr, 0);
    if (dmSize <= 0) return false;
    std::vector<BYTE> dmBuf((size_t)dmSize, 0);
    auto* dm = reinterpret_cast<DEVMODEW*>(dmBuf.data());
    if (DocumentPropertiesW(hwnd, hp, nameW.data(), dm, nullptr, DM_OUT_BUFFER) != IDOK) return false;

    LONG r = DocumentPropertiesW(hwnd, hp, nameW.data(), dm, dm, DM_IN_PROMPT | DM_IN_BUFFER | DM_OUT_BUFFER);
    if (r == IDOK) {
        PRINTER_INFO_9W pi9{};
        pi9.pDevMode = dm;
        SetPrinterW(hp, 9, reinterpret_cast<LPBYTE>(&pi9), 0);
        return true;
    }
    return false;
}

std::vector<PrintJobItem> EnumPrintJobs(const std::string& printerName, Lang lang) {
    std::vector<PrintJobItem> out;
    if (printerName.empty()) return out;
    std::wstring nameW = wz::Utf8ToWide(printerName);
    PrinterHandle hp;
    if (!OpenPrinterW(nameW.data(), &hp.h, nullptr)) return out;

    DWORD needed = 0, returned = 0;
    EnumJobsW(hp, 0, 64, 2, nullptr, 0, &needed, &returned);
    if (needed == 0) return out;
    std::vector<BYTE> buf(needed);
    if (!EnumJobsW(hp, 0, 64, 2, buf.data(), needed, &needed, &returned)) return out;

    auto* jobs = reinterpret_cast<const JOB_INFO_2W*>(buf.data());
    for (DWORD i = 0; i < returned; ++i) {
        const auto& j = jobs[i];
        PrintJobItem item;
        item.job_id = j.JobId;
        item.document = j.pDocument ? wz::WideToUtf8(j.pDocument) : "Untitled";
        item.user = j.pUserName ? wz::WideToUtf8(j.pUserName) : "";
        item.status_flags = j.Status;
        item.status_text = FormatJobStatus(j.Status, lang);
        item.pages_printed = (int)j.PagesPrinted;
        item.total_pages = (int)j.TotalPages;
        item.size_bytes = j.Size;
        char tbuf[32];
        std::snprintf(tbuf, sizeof(tbuf), "%02u:%02u", j.Submitted.wHour, j.Submitted.wMinute);
        item.submitted_str = tbuf;
        out.push_back(std::move(item));
    }
    return out;
}

bool ControlPrintJob(const std::string& printerName, DWORD jobId, DWORD command, std::string& outError) {
    std::wstring nameW = wz::Utf8ToWide(printerName);
    PRINTER_DEFAULTSW pd{};
    pd.DesiredAccess = PRINTER_ALL_ACCESS;
    PrinterHandle hp;
    if (!OpenPrinterW(nameW.data(), &hp.h, &pd)) {
        pd.DesiredAccess = PRINTER_ACCESS_USE;
        if (!OpenPrinterW(nameW.data(), &hp.h, &pd)) {
            outError = "Cannot open printer";
            return false;
        }
    }
    if (!SetJobW(hp, jobId, 0, nullptr, command)) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "SetJob failed (%lu)", (unsigned long)GetLastError());
        outError = buf;
        return false;
    }
    return true;
}

bool ControlPrinterQueue(const std::string& printerName, DWORD command, std::string& outError) {
    std::wstring nameW = wz::Utf8ToWide(printerName);
    PRINTER_DEFAULTSW pd{};
    pd.DesiredAccess = PRINTER_ALL_ACCESS;
    PrinterHandle hp;
    if (!OpenPrinterW(nameW.data(), &hp.h, &pd)) {
        outError = "Access denied (try running elevated to pause/purge queue)";
        return false;
    }
    if (!SetPrinterW(hp, 0, nullptr, command)) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "SetPrinter failed (%lu)", (unsigned long)GetLastError());
        outError = buf;
        return false;
    }
    return true;
}

}  // namespace hpc

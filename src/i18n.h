#pragma once

#include "models.h"

#include <string>

namespace hpc {

inline const char* Tr(Lang lang, const char* ru, const char* en) {
    return lang == Lang::Ru ? ru : en;
}

std::string FormatBytes(uint64_t bytes, Lang lang);
std::string FormatUptime(int64_t seconds, Lang lang);
const char* PaperSizeName(PaperSize p);
const char* OrientationName(Orientation o, Lang lang);
const char* DuplexModeName(DuplexMode d, Lang lang);
const char* QualityName(PrintQuality q, Lang lang);
const char* MediaTypeName(MediaType m, Lang lang);
std::string LocalizeStateCode(const std::string& code, Lang lang);
std::string LocalizeSupplyName(const SupplyItem& item, Lang lang);
std::string TranslateSpoolerStatus(DWORD status, Lang lang);

}  // namespace hpc

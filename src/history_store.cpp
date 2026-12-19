#include "history_store.h"

#include "winzero/base.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace hpc {

namespace {

std::vector<std::string> SplitCsv(const std::string& line) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos <= line.size()) {
        size_t c = line.find(',', pos);
        if (c == std::string::npos) {
            out.push_back(line.substr(pos));
            break;
        }
        out.push_back(line.substr(pos, c - pos));
        pos = c + 1;
    }
    return out;
}

std::string CurrentTimestamp() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    return buf;
}

std::string SanitizeCsvField(std::string s) {
    for (char& c : s) {
        if (c == ',' || c == '\r' || c == '\n') c = ' ';
    }
    return s;
}

}  // namespace

std::filesystem::path DefaultHistoryCsvPath() {
    return wz::UserDataDir(L"HPControl") / L"history.csv";
}

std::vector<TonerHistoryEntry> LoadTonerHistory(const std::filesystem::path& csvPath) {
    std::vector<TonerHistoryEntry> out;
    std::string content;
    if (!wz::ReadFileString(csvPath, content) || content.empty()) return out;

    size_t pos = 0;
    while (pos < content.size()) {
        size_t nl = content.find('\n', pos);
        std::string line = (nl == std::string::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && !line.starts_with("timestamp,")) {
            auto cols = SplitCsv(line);
            if (cols.size() >= 7) {
                TonerHistoryEntry e;
                e.timestamp = cols[0];
                e.printer = cols[1];
                e.total_pages = std::atoi(cols[2].c_str());
                e.k_pct = std::atoi(cols[3].c_str());
                e.c_pct = std::atoi(cols[4].c_str());
                e.m_pct = std::atoi(cols[5].c_str());
                e.y_pct = std::atoi(cols[6].c_str());
                out.push_back(std::move(e));
            }
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return out;
}

bool AppendTonerHistoryIfChanged(const std::filesystem::path& csvPath,
                                 const std::string& printerName,
                                 const DeviceTelemetry& tel,
                                 std::vector<TonerHistoryEntry>& inOutHistory) {
    if (!tel.online || tel.supplies.empty()) return false;

    TonerHistoryEntry e;
    e.timestamp = CurrentTimestamp();
    e.printer = SanitizeCsvField(printerName);
    e.total_pages = tel.counters.total;
    for (const auto& s : tel.supplies) {
        if (s.kind != SupplyKind::Toner && s.kind != SupplyKind::Ink) continue;
        if (s.color_key == "K") e.k_pct = s.level_pct;
        else if (s.color_key == "C") e.c_pct = s.level_pct;
        else if (s.color_key == "M") e.m_pct = s.level_pct;
        else if (s.color_key == "Y") e.y_pct = s.level_pct;
    }

    // Check last entry for this printer
    for (auto it = inOutHistory.rbegin(); it != inOutHistory.rend(); ++it) {
        if (it->printer == e.printer) {
            if (it->total_pages == e.total_pages &&
                it->k_pct == e.k_pct && it->c_pct == e.c_pct &&
                it->m_pct == e.m_pct && it->y_pct == e.y_pct) {
                return false;
            }
            break;
        }
    }

    inOutHistory.push_back(e);
    if (inOutHistory.size() > 200) {
        inOutHistory.erase(inOutHistory.begin(), inOutHistory.begin() + (ptrdiff_t)(inOutHistory.size() - 200));
    }

    std::string csv = "timestamp,printer,total_pages,k_pct,c_pct,m_pct,y_pct\n";
    for (const auto& row : inOutHistory) {
        char line[256];
        std::snprintf(line, sizeof(line), "%s,%s,%d,%d,%d,%d,%d\n",
                      row.timestamp.c_str(), row.printer.c_str(),
                      row.total_pages, row.k_pct, row.c_pct, row.m_pct, row.y_pct);
        csv += line;
    }
    return wz::WriteFileString(csvPath, csv);
}

}  // namespace hpc

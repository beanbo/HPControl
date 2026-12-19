#pragma once

#include <cstdint>
#include <map>
#include <stop_token>
#include <string>
#include <vector>

namespace hpc {

struct IppAttrValue {
    uint8_t tag = 0;
    int32_t int_val = 0;
    bool bool_val = false;
    std::string str_val;
};

struct IppResponse {
    bool ok = false;
    uint16_t status_code = 0;
    std::string error;
    std::map<std::string, std::vector<IppAttrValue>> attrs;

    std::string FirstString(const std::string& name, const std::string& fallback = "") const;
    int FirstInt(const std::string& name, int fallback = -1) const;
    std::vector<std::string> AllStrings(const std::string& name) const;
    std::vector<int> AllInts(const std::string& name) const;
};

struct IppPrinterInfo {
    bool ok = false;
    std::string error;
    std::string make_and_model;
    std::string name;
    std::string info;
    std::string location;
    std::string more_info_url;
    std::string firmware;
    std::string uuid;
    std::string state;  // "idle", "printing", "stopped"
    std::vector<std::string> state_reasons;
    std::string state_message;
    int64_t uptime_sec = -1;
    int queued_jobs = 0;
    int total_impressions = -1;
    std::vector<std::string> marker_names;
    std::vector<std::string> marker_colors;
    std::vector<std::string> marker_types;
    std::vector<int> marker_levels;
    std::vector<int> marker_low_levels;
    std::vector<int> marker_high_levels;
    std::vector<std::string> input_trays;
    std::vector<std::string> media_ready;
    std::vector<std::string> doc_formats;
    bool supports_pdf = false;
    bool supports_jpeg = false;
    bool is_accepting_jobs = true;
};

// Low-level RFC 8010/8011 encoder/decoder (exposed for unit tests)
std::vector<uint8_t> IppEncodeGetAttributes(const std::string& printerUri,
                                            uint8_t majorVer = 2,
                                            uint8_t minorVer = 0,
                                            uint32_t requestId = 1);
IppResponse IppParseResponse(const uint8_t* data, size_t len);
IppPrinterInfo IppExtractPrinterInfo(const IppResponse& resp);

// High-level network operations (automatic IPP 2.0 -> 1.1 fallback)
IppPrinterInfo IppGetPrinterAttributes(const std::string& ippUri, std::stop_token stop = {});
bool IppPrintJob(const std::string& ippUri,
                 const std::string& docName,
                 const std::string& mimeType,
                 const std::vector<uint8_t>& payload,
                 int copies,
                 std::string& outError,
                 std::stop_token stop = {});

}  // namespace hpc

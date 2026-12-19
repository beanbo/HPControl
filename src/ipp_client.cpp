#include "ipp_client.h"

#include "http_client.h"
#include "winzero/base.h"

#include <algorithm>
#include <cstdio>

namespace hpc {

namespace {

void WriteBe16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back((uint8_t)((v >> 8) & 0xFF));
    b.push_back((uint8_t)(v & 0xFF));
}

void WriteBe32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back((uint8_t)((v >> 24) & 0xFF));
    b.push_back((uint8_t)((v >> 16) & 0xFF));
    b.push_back((uint8_t)((v >> 8) & 0xFF));
    b.push_back((uint8_t)(v & 0xFF));
}

void WriteAttrString(std::vector<uint8_t>& b, uint8_t tag,
                     const std::string& name, const std::string& val) {
    b.push_back(tag);
    WriteBe16(b, (uint16_t)name.size());
    b.insert(b.end(), name.begin(), name.end());
    WriteBe16(b, (uint16_t)val.size());
    b.insert(b.end(), val.begin(), val.end());
}

void WriteAttrInt(std::vector<uint8_t>& b, uint8_t tag,
                  const std::string& name, int32_t val) {
    b.push_back(tag);
    WriteBe16(b, (uint16_t)name.size());
    b.insert(b.end(), name.begin(), name.end());
    WriteBe16(b, 4);
    WriteBe32(b, (uint32_t)val);
}

uint16_t ReadBe16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

uint32_t ReadBe32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

// Parse RFC 8011 printer-input-tray octet-string (semicolon-delimited key=val)
std::string CleanTrayString(const std::string& s) {
    return wz::Trim(s);
}

}  // namespace

std::string IppResponse::FirstString(const std::string& name, const std::string& fallback) const {
    auto it = attrs.find(name);
    if (it == attrs.end() || it->second.empty()) return fallback;
    return it->second.front().str_val.empty() ? fallback : it->second.front().str_val;
}

int IppResponse::FirstInt(const std::string& name, int fallback) const {
    auto it = attrs.find(name);
    if (it == attrs.end() || it->second.empty()) return fallback;
    const auto& v = it->second.front();
    if (v.tag == 0x21 || v.tag == 0x23) return v.int_val;
    if (v.tag == 0x22) return v.bool_val ? 1 : 0;
    return fallback;
}

std::vector<std::string> IppResponse::AllStrings(const std::string& name) const {
    std::vector<std::string> out;
    auto it = attrs.find(name);
    if (it == attrs.end()) return out;
    for (const auto& v : it->second) out.push_back(v.str_val);
    return out;
}

std::vector<int> IppResponse::AllInts(const std::string& name) const {
    std::vector<int> out;
    auto it = attrs.find(name);
    if (it == attrs.end()) return out;
    for (const auto& v : it->second) {
        if (v.tag == 0x21 || v.tag == 0x23) out.push_back(v.int_val);
        else if (v.tag == 0x22) out.push_back(v.bool_val ? 1 : 0);
        else out.push_back(-1);
    }
    return out;
}

std::vector<uint8_t> IppEncodeGetAttributes(const std::string& printerUri,
                                            uint8_t majorVer,
                                            uint8_t minorVer,
                                            uint32_t requestId) {
    std::vector<uint8_t> buf;
    buf.reserve(512);
    buf.push_back(majorVer);
    buf.push_back(minorVer);
    WriteBe16(buf, 0x000B);  // Get-Printer-Attributes
    WriteBe32(buf, requestId);

    buf.push_back(0x01);  // operation-attributes-tag
    WriteAttrString(buf, 0x47, "attributes-charset", "utf-8");
    WriteAttrString(buf, 0x48, "attributes-natural-language", "en-us");
    WriteAttrString(buf, 0x45, "printer-uri", printerUri);
    WriteAttrString(buf, 0x42, "requesting-user-name", "HPControl");

    static const char* kRequestedAttrs[] = {
        "printer-name",
        "printer-make-and-model",
        "printer-info",
        "printer-location",
        "printer-more-info",
        "printer-uuid",
        "printer-firmware-string-version",
        "printer-state",
        "printer-state-reasons",
        "printer-state-message",
        "printer-up-time",
        "printer-is-accepting-jobs",
        "queued-job-count",
        "printer-impressions-completed",
        "marker-names",
        "marker-colors",
        "marker-types",
        "marker-levels",
        "marker-low-levels",
        "marker-high-levels",
        "printer-input-tray",
        "media-ready",
        "document-format-supported",
    };
    bool first = true;
    for (const char* attr : kRequestedAttrs) {
        WriteAttrString(buf, 0x44, first ? "requested-attributes" : "", attr);
        first = false;
    }

    buf.push_back(0x03);  // end-of-attributes-tag
    return buf;
}

IppResponse IppParseResponse(const uint8_t* data, size_t len) {
    IppResponse resp;
    if (!data || len < 9) {
        resp.error = "IPP response too short";
        return resp;
    }
    resp.status_code = ReadBe16(data + 2);
    size_t pos = 8;
    std::string lastName;

    while (pos < len) {
        uint8_t tag = data[pos++];
        if (tag == 0x03) {  // end-of-attributes-tag
            resp.ok = true;
            return resp;
        }
        // Delimiter tags (0x00..0x0F) start a new attribute group
        if (tag < 0x10) {
            lastName.clear();
            continue;
        }
        if (pos + 2 > len) break;
        uint16_t nameLen = ReadBe16(data + pos);
        pos += 2;
        if (pos + nameLen > len) break;
        std::string name(reinterpret_cast<const char*>(data + pos), nameLen);
        pos += nameLen;

        if (pos + 2 > len) break;
        uint16_t valLen = ReadBe16(data + pos);
        pos += 2;
        if (pos + valLen > len) break;
        const uint8_t* vp = data + pos;
        pos += valLen;

        if (name.empty()) name = lastName;
        else lastName = name;

        if (name.empty()) continue;

        IppAttrValue av;
        av.tag = tag;
        if ((tag == 0x21 || tag == 0x23) && valLen == 4) {
            av.int_val = (int32_t)ReadBe32(vp);
        } else if (tag == 0x22 && valLen == 1) {
            av.bool_val = (vp[0] != 0);
        } else if (tag == 0x41 || tag == 0x42 || tag == 0x44 || tag == 0x45 ||
                   tag == 0x46 || tag == 0x47 || tag == 0x48 || tag == 0x49 || tag == 0x30) {
            // Text/name/keyword/uri/uriScheme/charset/naturalLanguage/mimeMediaType/octetString
            av.str_val.assign(reinterpret_cast<const char*>(vp), valLen);
        } else if (tag == 0x36 && valLen > 4) {
            // nameWithLanguage / textWithLanguage: skip langLen+lang, take textLen+text
            uint16_t langLen = ReadBe16(vp);
            if (4 + langLen <= valLen) {
                uint16_t txtLen = ReadBe16(vp + 2 + langLen);
                if (4 + langLen + txtLen <= valLen) {
                    av.str_val.assign(reinterpret_cast<const char*>(vp + 4 + langLen), txtLen);
                }
            }
        } else if (tag == 0x35 && valLen > 4) {
            uint16_t langLen = ReadBe16(vp);
            if (4 + langLen <= valLen) {
                uint16_t txtLen = ReadBe16(vp + 2 + langLen);
                if (4 + langLen + txtLen <= valLen) {
                    av.str_val.assign(reinterpret_cast<const char*>(vp + 4 + langLen), txtLen);
                }
            }
        } else if (tag == 0x32 && valLen == 9) {
            // resolution: cross-feed, feed, units
            uint32_t x = ReadBe32(vp);
            uint32_t y = ReadBe32(vp + 4);
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%ux%u%s", x, y, vp[8] == 3 ? "dpi" : "dpcm");
            av.str_val = buf;
        }
        // Ignore beginCollection/endCollection/memberAttrName nesting gracefully
        if (tag != 0x34 && tag != 0x37 && tag != 0x4A) {
            resp.attrs[name].push_back(std::move(av));
        }
    }

    resp.ok = (pos <= len && !resp.attrs.empty());
    if (!resp.ok) resp.error = "Malformed IPP response";
    return resp;
}

IppPrinterInfo IppExtractPrinterInfo(const IppResponse& resp) {
    IppPrinterInfo info;
    if (!resp.ok) {
        info.error = resp.error;
        return info;
    }
    if (resp.status_code >= 0x0400) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "IPP status 0x%04X", resp.status_code);
        info.error = buf;
        return info;
    }

    info.ok = true;
    info.make_and_model = resp.FirstString("printer-make-and-model");
    info.name = resp.FirstString("printer-name");
    info.info = resp.FirstString("printer-info");
    info.location = resp.FirstString("printer-location");
    info.more_info_url = resp.FirstString("printer-more-info");
    info.firmware = resp.FirstString("printer-firmware-string-version");
    info.uuid = resp.FirstString("printer-uuid");

    int st = resp.FirstInt("printer-state", 3);
    if (st == 3) info.state = "idle";
    else if (st == 4) info.state = "printing";
    else if (st == 5) info.state = "stopped";
    else info.state = "idle";

    info.state_reasons = resp.AllStrings("printer-state-reasons");
    info.state_message = resp.FirstString("printer-state-message");
    info.uptime_sec = resp.FirstInt("printer-up-time", -1);
    info.queued_jobs = std::max(0, resp.FirstInt("queued-job-count", 0));
    info.total_impressions = resp.FirstInt("printer-impressions-completed", -1);
    info.is_accepting_jobs = resp.FirstInt("printer-is-accepting-jobs", 1) != 0;

    info.marker_names = resp.AllStrings("marker-names");
    info.marker_colors = resp.AllStrings("marker-colors");
    info.marker_types = resp.AllStrings("marker-types");
    info.marker_levels = resp.AllInts("marker-levels");
    info.marker_low_levels = resp.AllInts("marker-low-levels");
    info.marker_high_levels = resp.AllInts("marker-high-levels");

    for (const auto& t : resp.AllStrings("printer-input-tray")) {
        info.input_trays.push_back(CleanTrayString(t));
    }
    info.media_ready = resp.AllStrings("media-ready");
    info.doc_formats = resp.AllStrings("document-format-supported");
    for (const auto& fmt : info.doc_formats) {
        std::string lf = wz::ToLowerAscii(fmt);
        if (lf == "application/pdf") info.supports_pdf = true;
        if (lf == "image/jpeg") info.supports_jpeg = true;
    }

    return info;
}

IppPrinterInfo IppGetPrinterAttributes(const std::string& ippUri, std::stop_token stop) {
    IppPrinterInfo out;
    if (ippUri.empty()) {
        out.error = "Empty IPP URI";
        return out;
    }
    // Convert ipp:// -> http:// and ipps:// -> https:// for WinHTTP
    std::string httpUrl = ippUri;
    if (httpUrl.starts_with("ipp://")) httpUrl = "http://" + httpUrl.substr(6);
    else if (httpUrl.starts_with("ipps://")) httpUrl = "https://" + httpUrl.substr(7);

    std::string canonicalIpp = ippUri;
    if (canonicalIpp.starts_with("http://")) canonicalIpp = "ipp://" + canonicalIpp.substr(7);
    else if (canonicalIpp.starts_with("https://")) canonicalIpp = "ipps://" + canonicalIpp.substr(8);

    const std::pair<uint8_t, uint8_t> versions[] = {{2, 0}, {1, 1}};
    for (auto [maj, min] : versions) {
        if (stop.stop_requested()) {
            out.error = "Cancelled";
            return out;
        }
        auto body = IppEncodeGetAttributes(canonicalIpp, maj, min, 1);
        HttpRequest req;
        req.method = "POST";
        req.url = httpUrl;
        req.content_type = "application/ipp";
        req.body.assign(reinterpret_cast<const char*>(body.data()), body.size());
        req.connect_timeout_ms = 1800;
        req.receive_timeout_ms = 3000;

        auto res = HttpSend(req, stop);
        if (!res.ok) {
            out.error = res.error;
            return out;
        }
        if (res.status_code != 200) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "HTTP %d", res.status_code);
            out.error = buf;
            return out;
        }
        auto parsed = IppParseResponse(reinterpret_cast<const uint8_t*>(res.body.data()), res.body.size());
        // Retry with IPP 1.1 if version not supported (0x0503)
        if (parsed.ok && parsed.status_code == 0x0503 && maj == 2) {
            continue;
        }
        return IppExtractPrinterInfo(parsed);
    }
    return out;
}

bool IppPrintJob(const std::string& ippUri,
                 const std::string& docName,
                 const std::string& mimeType,
                 const std::vector<uint8_t>& payload,
                 int copies,
                 std::string& outError,
                 std::stop_token stop) {
    if (ippUri.empty() || payload.empty()) {
        outError = "Invalid IPP job parameters";
        return false;
    }
    std::string httpUrl = ippUri;
    if (httpUrl.starts_with("ipp://")) httpUrl = "http://" + httpUrl.substr(6);
    else if (httpUrl.starts_with("ipps://")) httpUrl = "https://" + httpUrl.substr(7);

    std::string canonicalIpp = ippUri;
    if (canonicalIpp.starts_with("http://")) canonicalIpp = "ipp://" + canonicalIpp.substr(7);
    else if (canonicalIpp.starts_with("https://")) canonicalIpp = "ipps://" + canonicalIpp.substr(8);

    std::vector<uint8_t> reqBytes;
    reqBytes.reserve(256 + payload.size());
    reqBytes.push_back(2);
    reqBytes.push_back(0);
    WriteBe16(reqBytes, 0x0002);  // Print-Job
    WriteBe32(reqBytes, 42);
    reqBytes.push_back(0x01);  // operation-attributes-tag
    WriteAttrString(reqBytes, 0x47, "attributes-charset", "utf-8");
    WriteAttrString(reqBytes, 0x48, "attributes-natural-language", "en-us");
    WriteAttrString(reqBytes, 0x45, "printer-uri", canonicalIpp);
    WriteAttrString(reqBytes, 0x42, "requesting-user-name", "HPControl");
    if (!docName.empty()) WriteAttrString(reqBytes, 0x42, "job-name", docName);
    WriteAttrString(reqBytes, 0x49, "document-format", mimeType);
    if (copies > 1) {
        reqBytes.push_back(0x02);  // job-attributes-tag
        WriteAttrInt(reqBytes, 0x21, "copies", copies);
    }
    reqBytes.push_back(0x03);  // end-of-attributes-tag
    reqBytes.insert(reqBytes.end(), payload.begin(), payload.end());

    HttpRequest req;
    req.method = "POST";
    req.url = httpUrl;
    req.content_type = "application/ipp";
    req.body.assign(reinterpret_cast<const char*>(reqBytes.data()), reqBytes.size());
    req.connect_timeout_ms = 3000;
    req.receive_timeout_ms = 15000;

    auto res = HttpSend(req, stop);
    if (!res.ok) {
        outError = res.error;
        return false;
    }
    if (res.status_code != 200) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "IPP HTTP %d", res.status_code);
        outError = buf;
        return false;
    }
    auto parsed = IppParseResponse(reinterpret_cast<const uint8_t*>(res.body.data()), res.body.size());
    if (!parsed.ok || parsed.status_code >= 0x0400) {
        outError = parsed.error.empty() ? "IPP Print-Job rejected" : parsed.error;
        return false;
    }
    return true;
}

}  // namespace hpc

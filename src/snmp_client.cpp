#include "snmp_client.h"

#include "winzero/base.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <sstream>

namespace hpc {

namespace {

struct WsaScope {
    bool ok = false;
    WsaScope() {
        WSADATA d{};
        ok = (WSAStartup(MAKEWORD(2, 2), &d) == 0);
    }
    ~WsaScope() {
        if (ok) WSACleanup();
    }
};

void WriteBerLength(std::vector<uint8_t>& out, size_t len) {
    if (len < 0x80) {
        out.push_back((uint8_t)len);
    } else if (len <= 0xFF) {
        out.push_back(0x81);
        out.push_back((uint8_t)len);
    } else {
        out.push_back(0x82);
        out.push_back((uint8_t)((len >> 8) & 0xFF));
        out.push_back((uint8_t)(len & 0xFF));
    }
}

void WrapTlv(std::vector<uint8_t>& out, uint8_t tag, const std::vector<uint8_t>& body) {
    out.push_back(tag);
    WriteBerLength(out, body.size());
    out.insert(out.end(), body.begin(), body.end());
}

void AppendBerInt(std::vector<uint8_t>& out, int32_t v) {
    std::vector<uint8_t> b;
    uint32_t u = (uint32_t)v;
    int shift = 24;
    while (shift > 0) {
        uint8_t cur = (uint8_t)((u >> shift) & 0xFF);
        uint8_t next = (uint8_t)((u >> (shift - 8)) & 0xFF);
        if ((cur == 0 && !(next & 0x80)) || (cur == 0xFF && (next & 0x80))) {
            shift -= 8;
        } else {
            break;
        }
    }
    while (shift >= 0) {
        b.push_back((uint8_t)((u >> shift) & 0xFF));
        shift -= 8;
    }
    WrapTlv(out, 0x02, b);
}

void AppendBerOctetString(std::vector<uint8_t>& out, const std::string& s) {
    out.push_back(0x04);
    WriteBerLength(out, s.size());
    out.insert(out.end(), s.begin(), s.end());
}

void AppendBerOid(std::vector<uint8_t>& out, const std::string& oidStr) {
    std::vector<uint32_t> arcs;
    size_t pos = 0;
    while (pos < oidStr.size()) {
        size_t dot = oidStr.find('.', pos);
        std::string part = (dot == std::string::npos) ? oidStr.substr(pos) : oidStr.substr(pos, dot - pos);
        if (!part.empty()) arcs.push_back((uint32_t)std::strtoul(part.c_str(), nullptr, 10));
        if (dot == std::string::npos) break;
        pos = dot + 1;
    }
    std::vector<uint8_t> b;
    if (arcs.size() >= 2) {
        b.push_back((uint8_t)(arcs[0] * 40 + arcs[1]));
        for (size_t i = 2; i < arcs.size(); ++i) {
            uint32_t v = arcs[i];
            uint8_t tmp[6];
            int cnt = 0;
            tmp[cnt++] = (uint8_t)(v & 0x7F);
            v >>= 7;
            while (v > 0 && cnt < 6) {
                tmp[cnt++] = (uint8_t)((v & 0x7F) | 0x80);
                v >>= 7;
            }
            for (int k = cnt - 1; k >= 0; --k) b.push_back(tmp[k]);
        }
    }
    WrapTlv(out, 0x06, b);
}

bool ReadBerLength(const uint8_t* data, size_t len, size_t& pos, size_t& outLen) {
    if (pos >= len) return false;
    uint8_t first = data[pos++];
    if (!(first & 0x80)) {
        outLen = first;
        return pos + outLen <= len;
    }
    int nBytes = first & 0x7F;
    if (nBytes <= 0 || nBytes > 4 || pos + nBytes > len) return false;
    size_t v = 0;
    for (int i = 0; i < nBytes; ++i) v = (v << 8) | data[pos++];
    if (pos + v > len) return false;
    outLen = v;
    return true;
}

bool ReadBerInt(const uint8_t* data, size_t len, int64_t& out, bool isUnsigned) {
    if (len == 0 || len > 8) return false;
    int64_t v = (!isUnsigned && (data[0] & 0x80)) ? -1 : 0;
    for (size_t i = 0; i < len; ++i) {
        v = (v << 8) | data[i];
    }
    out = v;
    return true;
}

std::string ReadBerOid(const uint8_t* data, size_t len) {
    if (len == 0) return {};
    std::string out;
    uint32_t first = data[0];
    uint32_t a0 = std::min<uint32_t>(2, first / 40);
    uint32_t a1 = first - a0 * 40;
    out = std::to_string(a0) + "." + std::to_string(a1);
    size_t pos = 1;
    while (pos < len) {
        uint32_t sub = 0;
        for (int i = 0; i < 6 && pos < len; ++i) {
            uint8_t b = data[pos++];
            sub = (sub << 7) | (b & 0x7F);
            if (!(b & 0x80)) break;
        }
        out += "." + std::to_string(sub);
    }
    return out;
}

bool IsSubOid(const std::string& oid, const std::string& prefix) {
    if (oid.size() <= prefix.size()) return false;
    return oid.compare(0, prefix.size(), prefix) == 0 && oid[prefix.size()] == '.';
}

std::string ExtractOidSuffix(const std::string& oid, const std::string& prefix) {
    if (!IsSubOid(oid, prefix)) return {};
    return oid.substr(prefix.size() + 1);
}

std::pair<std::string, uint32_t> GuessColorFromText(const std::string& text) {
    std::string lo = wz::ToLowerAscii(text);
    if (lo.find("black") != std::string::npos || lo.find("bk") != std::string::npos) return {"K", 0x94a3b8};
    if (lo.find("cyan") != std::string::npos) return {"C", 0x06b6d4};
    if (lo.find("magenta") != std::string::npos) return {"M", 0xec4899};
    if (lo.find("yellow") != std::string::npos) return {"Y", 0xeab308};
    return {"", 0x64748b};
}

class UdpSnmpSession {
public:
    UdpSnmpSession(const std::string& ip, int timeoutMs = 1100) {
        sock_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (sock_ == INVALID_SOCKET) return;
        DWORD tv = (DWORD)timeoutMs;
        setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
        addr_.sin_family = AF_INET;
        addr_.sin_port = htons(161);
        if (inet_pton(AF_INET, ip.c_str(), &addr_.sin_addr) != 1) {
            closesocket(sock_);
            sock_ = INVALID_SOCKET;
        }
    }
    ~UdpSnmpSession() {
        if (sock_ != INVALID_SOCKET) closesocket(sock_);
    }
    bool Valid() const { return sock_ != INVALID_SOCKET; }

    SnmpMessage Exchange(uint8_t pduType, const std::vector<std::string>& oids) {
        SnmpMessage empty;
        if (!Valid()) return empty;
        auto pkt = SnmpEncodeRequest(pduType, ++req_id_, "public", oids, 1);
        int sent = sendto(sock_, reinterpret_cast<const char*>(pkt.data()), (int)pkt.size(), 0,
                          reinterpret_cast<const sockaddr*>(&addr_), sizeof(addr_));
        if (sent <= 0) return empty;
        uint8_t rx[4096];
        int n = recvfrom(sock_, reinterpret_cast<char*>(rx), sizeof(rx), 0, nullptr, nullptr);
        if (n <= 0) return empty;
        return SnmpDecodeResponse(rx, (size_t)n);
    }

    std::vector<SnmpVarBind> Walk(const std::string& baseOid, int maxSteps, std::stop_token stop) {
        std::vector<SnmpVarBind> out;
        std::string cur = baseOid;
        for (int i = 0; i < maxSteps; ++i) {
            if (stop.stop_requested()) break;
            auto resp = Exchange(0xA1 /*GetNextRequest*/, {cur});
            if (!resp.ok || resp.error_status != 0 || resp.varbinds.empty()) break;
            const auto& vb = resp.varbinds.front();
            if (vb.value_type == 0x80 || vb.value_type == 0x81 || vb.value_type == 0x82) break;
            if (!IsSubOid(vb.oid, baseOid) || vb.oid == cur) break;
            out.push_back(vb);
            cur = vb.oid;
        }
        return out;
    }

private:
    SOCKET sock_ = INVALID_SOCKET;
    sockaddr_in addr_{};
    int32_t req_id_ = 100;
};

}  // namespace

std::vector<uint8_t> SnmpEncodeRequest(uint8_t pduType,
                                       int32_t requestId,
                                       const std::string& community,
                                       const std::vector<std::string>& oids,
                                       int version) {
    std::vector<uint8_t> vbList;
    for (const auto& oid : oids) {
        std::vector<uint8_t> vb;
        AppendBerOid(vb, oid);
        vb.push_back(0x05);  // NULL
        vb.push_back(0x00);
        WrapTlv(vbList, 0x30, vb);
    }

    std::vector<uint8_t> pdu;
    AppendBerInt(pdu, requestId);
    AppendBerInt(pdu, 0);  // error-status
    AppendBerInt(pdu, 0);  // error-index
    WrapTlv(pdu, 0x30, vbList);

    std::vector<uint8_t> msg;
    AppendBerInt(msg, version);
    AppendBerOctetString(msg, community);
    WrapTlv(msg, pduType, pdu);

    std::vector<uint8_t> out;
    WrapTlv(out, 0x30, msg);
    return out;
}

SnmpMessage SnmpDecodeResponse(const uint8_t* data, size_t len) {
    SnmpMessage msg;
    if (!data || len < 12) return msg;
    size_t pos = 0;
    if (data[pos++] != 0x30) return msg;
    size_t msgLen = 0;
    if (!ReadBerLength(data, len, pos, msgLen)) return msg;
    size_t msgEnd = pos + msgLen;

    // version
    if (pos >= msgEnd || data[pos++] != 0x02) return msg;
    size_t vLen = 0;
    int64_t ver = 0;
    if (!ReadBerLength(data, msgEnd, pos, vLen) || !ReadBerInt(data + pos, vLen, ver, false)) return msg;
    pos += vLen;
    msg.version = (int)ver;

    // community
    if (pos >= msgEnd || data[pos++] != 0x04) return msg;
    size_t cLen = 0;
    if (!ReadBerLength(data, msgEnd, pos, cLen)) return msg;
    pos += cLen;

    // PDU (GetResponse = 0xA2)
    if (pos >= msgEnd || data[pos++] != 0xA2) return msg;
    size_t pduLen = 0;
    if (!ReadBerLength(data, msgEnd, pos, pduLen)) return msg;
    size_t pduEnd = pos + pduLen;

    // request-id
    if (pos >= pduEnd || data[pos++] != 0x02) return msg;
    size_t idLen = 0;
    int64_t reqId = 0;
    if (!ReadBerLength(data, pduEnd, pos, idLen) || !ReadBerInt(data + pos, idLen, reqId, false)) return msg;
    pos += idLen;
    msg.request_id = (int32_t)reqId;

    // error-status
    if (pos >= pduEnd || data[pos++] != 0x02) return msg;
    size_t esLen = 0;
    int64_t es = 0;
    if (!ReadBerLength(data, pduEnd, pos, esLen) || !ReadBerInt(data + pos, esLen, es, false)) return msg;
    pos += esLen;
    msg.error_status = (int)es;

    // error-index
    if (pos >= pduEnd || data[pos++] != 0x02) return msg;
    size_t eiLen = 0;
    if (!ReadBerLength(data, pduEnd, pos, eiLen)) return msg;
    pos += eiLen;

    // varbind list
    if (pos >= pduEnd || data[pos++] != 0x30) return msg;
    size_t vlLen = 0;
    if (!ReadBerLength(data, pduEnd, pos, vlLen)) return msg;
    size_t vlEnd = pos + vlLen;

    while (pos < vlEnd) {
        if (data[pos++] != 0x30) break;
        size_t vbLen = 0;
        if (!ReadBerLength(data, vlEnd, pos, vbLen)) break;
        size_t vbEnd = pos + vbLen;
        if (pos >= vbEnd || data[pos++] != 0x06) break;
        size_t oidLen = 0;
        if (!ReadBerLength(data, vbEnd, pos, oidLen)) break;
        SnmpVarBind vb;
        vb.oid = ReadBerOid(data + pos, oidLen);
        pos += oidLen;
        if (pos >= vbEnd) break;
        vb.value_type = data[pos++];
        size_t valLen = 0;
        if (!ReadBerLength(data, vbEnd, pos, valLen)) break;
        if (vb.value_type == 0x02) {
            ReadBerInt(data + pos, valLen, vb.int_val, false);
        } else if (vb.value_type == 0x41 || vb.value_type == 0x42 || vb.value_type == 0x43) {
            ReadBerInt(data + pos, valLen, vb.int_val, true);
        } else if (vb.value_type == 0x04) {
            vb.str_val.assign(reinterpret_cast<const char*>(data + pos), valLen);
        }
        pos = vbEnd;
        msg.varbinds.push_back(std::move(vb));
    }

    msg.ok = true;
    return msg;
}

SnmpPrinterData SnmpQueryPrinterMib(const std::string& ip, std::stop_token stop) {
    SnmpPrinterData out;
    if (ip.empty() || stop.stop_requested()) return out;

    WsaScope wsa;
    if (!wsa.ok) return out;

    UdpSnmpSession snmp(ip, 900);
    if (!snmp.Valid()) return out;

    // Basic scalar probe first (if SNMP port 161 is closed/filtered, return quickly)
    auto sys = snmp.Exchange(0xA0 /*GetRequest*/, {
        "1.3.6.1.2.1.1.1.0",             // sysDescr
        "1.3.6.1.2.1.1.3.0",             // sysUpTime (TimeTicks, 1/100s)
        "1.3.6.1.2.1.1.5.0",             // sysName
        "1.3.6.1.2.1.43.10.2.1.4.1.1",   // prtMarkerLifeCount
    });
    if (!sys.ok || sys.varbinds.empty()) return out;

    out.ok = true;
    for (const auto& vb : sys.varbinds) {
        if (vb.oid == "1.3.6.1.2.1.1.1.0") out.sys_descr = wz::Trim(vb.str_val);
        else if (vb.oid == "1.3.6.1.2.1.1.3.0" && vb.value_type == 0x43) out.sys_uptime_sec = vb.int_val / 100;
        else if (vb.oid == "1.3.6.1.2.1.1.5.0") out.sys_name = wz::Trim(vb.str_val);
        else if (vb.oid == "1.3.6.1.2.1.43.10.2.1.4.1.1" && vb.value_type == 0x41) out.total_pages = (int)vb.int_val;
    }

    if (stop.stop_requested()) return out;

    // Walk supplies table: 43.11.1.1.{4=type, 6=desc, 8=maxCap, 9=level}
    std::map<std::string, int> sType, sMax, sLvl;
    std::map<std::string, std::string> sDesc;
    for (const auto& vb : snmp.Walk("1.3.6.1.2.1.43.11.1.1.6", 16, stop)) {
        sDesc[ExtractOidSuffix(vb.oid, "1.3.6.1.2.1.43.11.1.1.6")] = wz::Trim(vb.str_val);
    }
    for (const auto& vb : snmp.Walk("1.3.6.1.2.1.43.11.1.1.5", 16, stop)) {
        sType[ExtractOidSuffix(vb.oid, "1.3.6.1.2.1.43.11.1.1.5")] = (int)vb.int_val;
    }
    for (const auto& vb : snmp.Walk("1.3.6.1.2.1.43.11.1.1.8", 16, stop)) {
        sMax[ExtractOidSuffix(vb.oid, "1.3.6.1.2.1.43.11.1.1.8")] = (int)vb.int_val;
    }
    for (const auto& vb : snmp.Walk("1.3.6.1.2.1.43.11.1.1.9", 16, stop)) {
        sLvl[ExtractOidSuffix(vb.oid, "1.3.6.1.2.1.43.11.1.1.9")] = (int)vb.int_val;
    }

    for (const auto& [idx, desc] : sDesc) {
        if (desc.empty()) continue;
        SupplyItem item;
        item.name = desc;
        int maxC = sMax.count(idx) ? sMax[idx] : -1;
        int lvl = sLvl.count(idx) ? sLvl[idx] : -1;
        if (maxC > 0 && lvl >= 0) {
            item.level_pct = std::clamp((int)((int64_t)lvl * 100 / maxC), 0, 100);
        } else if (lvl == -3) {
            item.level_pct = 100;
            item.status_text = "OK";
        } else if (lvl == -2) {
            item.level_pct = -1;
        }
        std::string lo = wz::ToLowerAscii(desc);
        int st = sType.count(idx) ? sType[idx] : 0;
        if (lo.find("waste") != std::string::npos || st == 4) item.kind = SupplyKind::WasteToner;
        else if (lo.find("drum") != std::string::npos || lo.find("opc") != std::string::npos || st == 9 || st == 10) item.kind = SupplyKind::Drum;
        else if (lo.find("fuser") != std::string::npos || st == 15) item.kind = SupplyKind::Fuser;
        else if (lo.find("belt") != std::string::npos || lo.find("transfer") != std::string::npos || st == 18 || st == 20) item.kind = SupplyKind::TransferBelt;
        else if (lo.find("ink") != std::string::npos || st == 6) item.kind = SupplyKind::Ink;
        else item.kind = SupplyKind::Toner;

        auto [ck, rgb] = GuessColorFromText(desc);
        item.color_key = ck;
        item.color_rgb = rgb;
        item.is_warning = (item.level_pct >= 0 && item.level_pct <= item.low_threshold);
        item.is_critical = (item.level_pct >= 0 && item.level_pct <= 5);
        out.supplies.push_back(std::move(item));
    }

    // LCD display lines
    for (const auto& vb : snmp.Walk("1.3.6.1.2.1.43.16.5.1.2", 8, stop)) {
        std::string line = wz::Trim(vb.str_val);
        if (!line.empty()) out.lcd_lines.push_back(line);
    }

    // Active alerts
    for (const auto& vb : snmp.Walk("1.3.6.1.2.1.43.18.1.1.8", 8, stop)) {
        std::string a = wz::Trim(vb.str_val);
        if (!a.empty()) out.alerts.push_back(a);
    }

    return out;
}

}  // namespace hpc

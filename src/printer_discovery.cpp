#include "printer_discovery.h"

#include "winzero/base.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winspool.h>
#include <cfgmgr32.h>
#include <devpkey.h>

#include <algorithm>
#include <cstdio>

namespace hpc {

namespace {

// Explicit DEVPROPKEY constants for Windows SWD\IPP and SWD\ESCL discovery records
const DEVPROPKEY kKeyEwsUrl = {
    {0x656A3BB3, 0xECC0, 0x43FD, {0x84, 0x77, 0x4A, 0xE0, 0x40, 0x4A, 0x96, 0xCD}}, 8198};
const DEVPROPKEY kKeyFirmware = {
    {0x656A3BB3, 0xECC0, 0x43FD, {0x84, 0x77, 0x4A, 0xE0, 0x40, 0x4A, 0x96, 0xCD}}, 12289};
const DEVPROPKEY kKeyMac = {
    {0x656A3BB3, 0xECC0, 0x43FD, {0x84, 0x77, 0x4A, 0xE0, 0x40, 0x4A, 0x96, 0xCD}}, 12294};
const DEVPROPKEY kKeyIpList = {
    {0x656A3BB3, 0xECC0, 0x43FD, {0x84, 0x77, 0x4A, 0xE0, 0x40, 0x4A, 0x96, 0xCD}}, 12297};
const DEVPROPKEY kKeyServiceUri = {
    {0xA35996AB, 0x11CF, 0x4935, {0x8B, 0x61, 0xA6, 0x76, 0x10, 0x81, 0xEC, 0xDF}}, 12};
const DEVPROPKEY kKeyEsclHttpsUri = {
    {0x48C26F43, 0x6BD1, 0x4A86, {0xAA, 0x1D, 0x54, 0x3F, 0xCF, 0xD4, 0xBD, 0x95}}, 2};
const DEVPROPKEY kKeyEsclModel = {
    {0x48C26F43, 0x6BD1, 0x4A86, {0xAA, 0x1D, 0x54, 0x3F, 0xCF, 0xD4, 0xBD, 0x95}}, 3};
const DEVPROPKEY kKeyIppModel = {
    {0x87B5D949, 0xB013, 0x46FE, {0x84, 0x10, 0x01, 0xD2, 0xB5, 0x47, 0x4B, 0x7B}}, 14};
const DEVPROPKEY kKeyFriendlyName = {
    {0xA45C254E, 0xDF1C, 0x4EFD, {0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0}}, 14};
const DEVPROPKEY kKeyContainerId = {
    {0x8C7ED206, 0x3F8A, 0x4827, {0xB3, 0xAB, 0xAE, 0x9E, 0x1F, 0xAE, 0xFC, 0x6C}}, 2};

std::string ReadDevPropString(DEVINST dev, const DEVPROPKEY& key) {
    DEVPROPTYPE type = 0;
    ULONG size = 0;
    CONFIGRET cr = CM_Get_DevNode_PropertyW(dev, &key, &type, nullptr, &size, 0);
    if (cr != CR_BUFFER_SMALL || size < sizeof(wchar_t)) return {};
    std::vector<BYTE> buf(size);
    cr = CM_Get_DevNode_PropertyW(dev, &key, &type, buf.data(), &size, 0);
    if (cr != CR_SUCCESS) return {};
    if (type == DEVPROP_TYPE_STRING || type == DEVPROP_TYPE_STRING_LIST) {
        const wchar_t* ws = reinterpret_cast<const wchar_t*>(buf.data());
        size_t maxChars = buf.size() / sizeof(wchar_t);
        size_t len = wcsnlen(ws, maxChars);
        return wz::WideToUtf8(std::wstring(ws, len));
    }
    return {};
}

std::string ReadDevPropMac(DEVINST dev, const DEVPROPKEY& key) {
    DEVPROPTYPE type = 0;
    ULONG size = 0;
    if (CM_Get_DevNode_PropertyW(dev, &key, &type, nullptr, &size, 0) != CR_BUFFER_SMALL || size < 6) return {};
    std::vector<BYTE> buf(size);
    if (CM_Get_DevNode_PropertyW(dev, &key, &type, buf.data(), &size, 0) != CR_SUCCESS) return {};
    char mac[32];
    std::snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
                  buf[0], buf[1], buf[2], buf[3], buf[4], buf[5]);
    return mac;
}

std::string ReadDevPropGuid(DEVINST dev, const DEVPROPKEY& key) {
    DEVPROPTYPE type = 0;
    GUID g{};
    ULONG size = sizeof(g);
    if (CM_Get_DevNode_PropertyW(dev, &key, &type, reinterpret_cast<PBYTE>(&g), &size, 0) != CR_SUCCESS) return {};
    if (type != DEVPROP_TYPE_GUID) return {};
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                  g.Data1, g.Data2, g.Data3,
                  g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3],
                  g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    return buf;
}

struct PnpDeviceRecord {
    std::string instance_id;
    std::string container_id;
    std::string friendly_name;
    std::string model;
    std::string ip;
    std::string mac;
    std::string firmware;
    std::string ipp_uri;
    std::string escl_http_uri;
    std::string escl_https_uri;
    std::string ews_url;
};

std::vector<PnpDeviceRecord> QuerySwdDevices(const wchar_t* enumerator) {
    std::vector<PnpDeviceRecord> out;
    ULONG bufLen = 0;
    if (CM_Get_Device_ID_List_SizeW(&bufLen, enumerator, CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT) != CR_SUCCESS || bufLen == 0) {
        return out;
    }
    std::vector<wchar_t> multi(bufLen + 2, L'\0');
    if (CM_Get_Device_ID_ListW(enumerator, multi.data(), bufLen, CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT) != CR_SUCCESS) {
        return out;
    }
    for (const wchar_t* p = multi.data(); *p; p += wcslen(p) + 1) {
        DEVINST dev = 0;
        if (CM_Locate_DevNodeW(&dev, const_cast<DEVINSTID_W>(p), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) continue;
        PnpDeviceRecord rec;
        rec.instance_id = wz::WideToUtf8(p);
        rec.container_id = ReadDevPropGuid(dev, kKeyContainerId);
        rec.friendly_name = ReadDevPropString(dev, kKeyFriendlyName);
        rec.ip = ReadDevPropString(dev, kKeyIpList);
        rec.mac = ReadDevPropMac(dev, kKeyMac);
        rec.ews_url = ReadDevPropString(dev, kKeyEwsUrl);
        std::string fw = ReadDevPropString(dev, kKeyFirmware);
        if (!fw.empty()) {
            size_t semi = fw.find(';');
            rec.firmware = semi == std::string::npos ? fw : fw.substr(0, semi);
        }
        std::string uri = ReadDevPropString(dev, kKeyServiceUri);
        std::string loId = wz::ToLowerAscii(rec.instance_id);
        if (loId.find("swd\\ipp\\") == 0) {
            rec.ipp_uri = uri;
            rec.model = ReadDevPropString(dev, kKeyIppModel);
            if (rec.ip.empty() && !uri.empty()) {
                std::string host = ExtractHostFromUrl(uri);
                if (IsIpv4Address(host)) rec.ip = host;
            }
        } else if (loId.find("swd\\escl\\") == 0) {
            rec.escl_http_uri = uri;
            rec.escl_https_uri = ReadDevPropString(dev, kKeyEsclHttpsUri);
            rec.model = ReadDevPropString(dev, kKeyEsclModel);
            if (rec.ip.empty()) {
                std::string host = ExtractHostFromUrl(!rec.escl_http_uri.empty() ? rec.escl_http_uri : rec.escl_https_uri);
                if (IsIpv4Address(host)) rec.ip = host;
            }
        }
        out.push_back(std::move(rec));
    }
    return out;
}

std::string ReadTcpPortHost(const std::string& portName) {
    if (portName.empty()) return {};
    std::wstring keyPath = L"SYSTEM\\CurrentControlSet\\Control\\Print\\Monitors\\Standard TCP/IP Port\\Ports\\" + wz::Utf8ToWide(portName);
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, keyPath.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS) return {};
    std::string result;
    for (const wchar_t* valName : {L"IPAddress", L"HostName"}) {
        wchar_t buf[256]{};
        DWORD size = sizeof(buf);
        DWORD type = 0;
        if (RegQueryValueExW(hKey, valName, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ) && buf[0] != L'\0') {
            result = wz::WideToUtf8(buf);
            break;
        }
    }
    RegCloseKey(hKey);
    return result;
}

std::string ResolveHostToIpv4(const std::string& host) {
    if (host.empty()) return {};
    if (IsIpv4Address(host)) return host;

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return {};
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    std::string ip;
    for (const std::string& candidate : {host, host + ".local"}) {
        if (getaddrinfo(candidate.c_str(), nullptr, &hints, &res) == 0 && res) {
            auto* sin = reinterpret_cast<sockaddr_in*>(res->ai_addr);
            char buf[64]{};
            if (inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf))) {
                ip = buf;
            }
            freeaddrinfo(res);
            if (!ip.empty()) break;
        }
    }
    WSACleanup();
    return ip;
}

bool IsVirtualPrinter(const std::string& name, const std::string& driver, const std::string& port) {
    std::string lo = wz::ToLowerAscii(name + " " + driver + " " + port);
    return lo.find("print to pdf") != std::string::npos ||
           lo.find("onenote") != std::string::npos ||
           lo.find("xps document") != std::string::npos ||
           lo.find("microsoft shared fax") != std::string::npos ||
           lo.find("nul:") != std::string::npos ||
           lo.find("portprompt:") != std::string::npos;
}

bool LooksLikeMatch(const PrinterInfo& p, const PnpDeviceRecord& rec) {
    std::string pn = wz::ToLowerAscii(p.win_name + " " + p.port_name);
    std::string rn = wz::ToLowerAscii(rec.friendly_name);
    if (!rec.ip.empty() && !p.ip.empty() && rec.ip == p.ip) return true;
    // Match by port hostname.
    if (!p.port_name.empty() && p.port_name.size() >= 8) {
        std::string lp = wz::ToLowerAscii(p.port_name);
        if (rn.find(lp) != std::string::npos) return true;
    }
    // Match by MAC stripped of colons
    if (!rec.mac.empty()) {
        std::string stripped;
        for (char c : rec.mac) {
            if (c != ':') stripped.push_back((char)std::tolower((unsigned char)c));
        }
        if (stripped.size() == 12 && pn.find(stripped) != std::string::npos) return true;
    }
    // Match if WSD printer shares friendly name prefix
    if (!rn.empty() && pn.find(wz::ToLowerAscii(rec.model)) != std::string::npos && !rec.model.empty()) {
        return true;
    }
    // Single physical HP/Samsung printer fallback: match by brand name
    if (!rec.model.empty() && wz::ToLowerAscii(rec.model).find("hp ") != std::string::npos &&
        p.is_hp_or_samsung && !IsVirtualPrinter(p.win_name, p.driver, p.port_name)) {
        return true;
    }
    return false;
}

void MergePnp(PrinterInfo& p, const PnpDeviceRecord& rec) {
    if (p.ip.empty() && !rec.ip.empty()) p.ip = rec.ip;
    if (p.mac.empty() && !rec.mac.empty()) p.mac = rec.mac;
    if (p.firmware.empty() && !rec.firmware.empty()) p.firmware = rec.firmware;
    if (p.model.empty() && !rec.model.empty()) p.model = rec.model;
    if (p.ipp_uri.empty() && !rec.ipp_uri.empty()) p.ipp_uri = rec.ipp_uri;
    if (p.escl_http_uri.empty() && !rec.escl_http_uri.empty()) p.escl_http_uri = rec.escl_http_uri;
    if (p.escl_https_uri.empty() && !rec.escl_https_uri.empty()) p.escl_https_uri = rec.escl_https_uri;
    if (p.ews_url.empty() && !rec.ews_url.empty()) p.ews_url = rec.ews_url;
    if (wz::ToLowerAscii(rec.instance_id).find("swd\\escl\\") == 0 && p.wia_device_id.empty()) {
        p.wia_device_id = rec.instance_id;
    }
    p.is_network = p.is_network || !p.ip.empty();
}

}  // namespace

bool IsIpv4Address(const std::string& s) {
    if (s.empty() || s.size() > 15) return false;
    int parts = 0;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t dot = s.find('.', pos);
        std::string part = (dot == std::string::npos) ? s.substr(pos) : s.substr(pos, dot - pos);
        if (part.empty() || part.size() > 3) return false;
        int val = 0;
        for (char c : part) {
            if (c < '0' || c > '9') return false;
            val = val * 10 + (c - '0');
        }
        if (val > 255) return false;
        ++parts;
        if (dot == std::string::npos) break;
        pos = dot + 1;
    }
    return parts == 4;
}

std::string ExtractHostFromUrl(const std::string& url) {
    size_t scheme = url.find("://");
    size_t start = (scheme == std::string::npos) ? 0 : scheme + 3;
    size_t end = url.find_first_of(":/?#", start);
    return end == std::string::npos ? url.substr(start) : url.substr(start, end - start);
}

PrinterInfo MakeManualPrinter(const std::string& ip) {
    PrinterInfo p;
    p.win_name = "HP (" + ip + ")";
    p.model = "HP Network Printer";
    p.ip = wz::Trim(ip);
    p.is_network = true;
    p.is_hp_or_samsung = true;
    p.ipp_uri = "http://" + p.ip + ":631/ipp/print";
    p.escl_http_uri = "http://" + p.ip + ":80/eSCL";
    p.escl_https_uri = "https://" + p.ip + ":443/eSCL";
    p.ews_url = "http://" + p.ip + "/";
    return p;
}

std::vector<PrinterInfo> DiscoverPrinters(const std::string& manualIpOverride) {
    std::vector<PrinterInfo> result;

    // 1. Default Windows printer name
    wchar_t defBuf[512]{};
    DWORD defLen = (DWORD)std::size(defBuf);
    std::string defaultPrinter;
    if (GetDefaultPrinterW(defBuf, &defLen)) {
        defaultPrinter = wz::WideToUtf8(defBuf);
    }

    // 2. Enumerate Windows installed printers (level 2)
    DWORD needed = 0, returned = 0;
    EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 2, nullptr, 0, &needed, &returned);
    if (needed > 0) {
        std::vector<BYTE> buf(needed);
        if (EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 2,
                          buf.data(), needed, &needed, &returned)) {
            auto* infos = reinterpret_cast<const PRINTER_INFO_2W*>(buf.data());
            for (DWORD i = 0; i < returned; ++i) {
                const auto& pi = infos[i];
                PrinterInfo info;
                info.win_name = pi.pPrinterName ? wz::WideToUtf8(pi.pPrinterName) : "";
                info.driver = pi.pDriverName ? wz::WideToUtf8(pi.pDriverName) : "";
                info.port_name = pi.pPortName ? wz::WideToUtf8(pi.pPortName) : "";
                info.is_default = (!defaultPrinter.empty() && info.win_name == defaultPrinter);
                info.spooler_status = pi.Status;
                info.is_paused = (pi.Status & PRINTER_STATUS_PAUSED) != 0;
                info.is_offline = (pi.Attributes & PRINTER_ATTRIBUTE_WORK_OFFLINE) != 0 ||
                                  (pi.Status & PRINTER_STATUS_OFFLINE) != 0;
                info.job_count = (int)pi.cJobs;

                std::string brandCheck = wz::ToLowerAscii(info.win_name + " " + info.driver);
                info.is_hp_or_samsung = (brandCheck.find("hp ") != std::string::npos ||
                                         brandCheck.find("hewlett") != std::string::npos ||
                                         brandCheck.find("laserjet") != std::string::npos ||
                                         brandCheck.find("color laser") != std::string::npos ||
                                         brandCheck.find("deskjet") != std::string::npos ||
                                         brandCheck.find("officejet") != std::string::npos ||
                                         brandCheck.find("samsung") != std::string::npos);

                // TCP/IP port registry lookup
                std::string tcpHost = ReadTcpPortHost(info.port_name);
                if (!tcpHost.empty()) {
                    info.is_network = true;
                    if (IsIpv4Address(tcpHost)) {
                        info.ip = tcpHost;
                    } else {
                        info.hostname = tcpHost;
                    }
                } else if (info.port_name.find("WSD-") == 0 || info.port_name.find("IP_") == 0) {
                    info.is_network = true;
                    if (info.port_name.find("IP_") == 0 && IsIpv4Address(info.port_name.substr(3))) {
                        info.ip = info.port_name.substr(3);
                    }
                }
                result.push_back(std::move(info));
            }
        }
    }

    // 3. Query Windows PnP SWD\IPP & SWD\ESCL records (fast local cfgmgr32 call, no network!)
    auto ippDevs = QuerySwdDevices(L"SWD");
    for (auto& p : result) {
        if (IsVirtualPrinter(p.win_name, p.driver, p.port_name)) continue;
        // First pass: match IPP records to get IP/model/firmware/ipp_uri
        for (const auto& rec : ippDevs) {
            if (LooksLikeMatch(p, rec)) {
                MergePnp(p, rec);
            }
        }
        // Resolve hostname via DNS if IP still empty
        if (p.ip.empty() && !p.hostname.empty()) {
            p.ip = ResolveHostToIpv4(p.hostname);
        }
        // Synthesize standard endpoints once IP is known
        if (!p.ip.empty()) {
            p.is_network = true;
            if (p.ipp_uri.empty()) p.ipp_uri = "http://" + p.ip + ":631/ipp/print";
            if (p.escl_http_uri.empty()) p.escl_http_uri = "http://" + p.ip + ":80/eSCL";
            if (p.escl_https_uri.empty()) p.escl_https_uri = "https://" + p.ip + ":443/eSCL";
            if (p.ews_url.empty()) p.ews_url = "http://" + p.ip + "/";
        }
        // Apply manual IP override to the primary HP printer if specified
        std::string trimmedIp = wz::Trim(manualIpOverride);
        if (!trimmedIp.empty() && IsIpv4Address(trimmedIp) && p.is_hp_or_samsung) {
            p.ip = trimmedIp;
            p.is_network = true;
            p.ipp_uri = "http://" + p.ip + ":631/ipp/print";
            p.escl_http_uri = "http://" + p.ip + ":80/eSCL";
            p.escl_https_uri = "https://" + p.ip + ":443/eSCL";
            p.ews_url = "http://" + p.ip + "/";
        }
        if (p.model.empty()) p.model = p.win_name;
    }

    // If user specified a manual IP and no HP printer exists in spooler, add a virtual manual entry
    std::string trimmedIp = wz::Trim(manualIpOverride);
    if (!trimmedIp.empty() && IsIpv4Address(trimmedIp)) {
        bool found = false;
        for (const auto& p : result) {
            if (p.ip == trimmedIp) { found = true; break; }
        }
        if (!found) result.push_back(MakeManualPrinter(trimmedIp));
    }

    // 4. Rank printers: HP/Samsung physical with IP > HP/Samsung physical > other physical > default > virtual
    auto score = [](const PrinterInfo& p) -> int {
        if (IsVirtualPrinter(p.win_name, p.driver, p.port_name)) return -100;
        int s = 0;
        if (p.is_hp_or_samsung) s += 100;
        if (!p.ip.empty()) s += 40;
        if (!p.escl_http_uri.empty() || !p.wia_device_id.empty()) s += 20;
        if (p.win_name.find("WSD") == std::string::npos && p.port_name.find("WSD-") == std::string::npos) s += 15;
        if (p.is_default) s += 10;
        return s;
    };
    std::stable_sort(result.begin(), result.end(), [&](const PrinterInfo& a, const PrinterInfo& b) {
        return score(a) > score(b);
    });

    return result;
}

}  // namespace hpc

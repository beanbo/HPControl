#pragma once

#include "models.h"

#include <cstdint>
#include <stop_token>
#include <string>
#include <vector>

namespace hpc {

struct SnmpVarBind {
    std::string oid;
    uint8_t value_type = 0x05;  // NULL
    int64_t int_val = 0;
    std::string str_val;
};

struct SnmpMessage {
    bool ok = false;
    int version = 1;  // 0=v1, 1=v2c
    int32_t request_id = 0;
    int error_status = 0;
    std::vector<SnmpVarBind> varbinds;
};

struct SnmpPrinterData {
    bool ok = false;
    std::string sys_descr;
    std::string sys_name;
    int64_t sys_uptime_sec = -1;
    int total_pages = -1;
    std::vector<std::string> lcd_lines;
    std::vector<std::string> alerts;
    std::vector<SupplyItem> supplies;
    std::vector<TrayInfo> trays;
};

// Pure BER ASN.1 codec (exposed for unit tests)
std::vector<uint8_t> SnmpEncodeRequest(uint8_t pduType,
                                       int32_t requestId,
                                       const std::string& community,
                                       const std::vector<std::string>& oids,
                                       int version = 1);
SnmpMessage SnmpDecodeResponse(const uint8_t* data, size_t len);

// UDP port 161 Printer-MIB query
SnmpPrinterData SnmpQueryPrinterMib(const std::string& ip, std::stop_token stop = {});

}  // namespace hpc

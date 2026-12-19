#pragma once

#include "models.h"

#include <stop_token>
#include <string>

namespace hpc {

// Queries live printer telemetry by fusing:
//   1. Samsung/HP SWS JSON (/sws/app/information/...)
//   2. IPP 2.0/1.1 Get-Printer-Attributes (:631/ipp/print)
//   3. Classic HP LEDM XML (/DevMgmt/...) if SWS not present
//   4. SNMP v1/v2c Printer-MIB (:161) if data still missing
DeviceTelemetry QueryDeviceTelemetry(const PrinterInfo& printer, std::stop_token stop = {});

// Device-level EWS/SWS actions (require admin credentials if printer enforces auth).
struct DeviceActionResult {
    bool ok = false;
    std::string message;
};

DeviceActionResult SwsApplyDeviceSettings(const std::string& ip,
                                          const std::string& user,
                                          const std::string& pass,
                                          int sleepMinutes,
                                          int ecoMode,
                                          const std::string& location,
                                          std::stop_token stop = {});

// action: "config_page", "supplies_page", "demo_page", "reboot"
DeviceActionResult SwsTriggerMaintenance(const std::string& ip,
                                         const std::string& user,
                                         const std::string& pass,
                                         const std::string& action,
                                         std::stop_token stop = {});

}  // namespace hpc

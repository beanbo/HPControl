#include "printer_telemetry.h"

#include "http_client.h"
#include "ipp_client.h"
#include "js_parser.h"
#include "snmp_client.h"
#include "winzero/base.h"

#include <algorithm>
#include <cstdio>

namespace hpc {

namespace {

uint32_t ColorForKey(const std::string& key) {
    if (key == "C") return 0x06b6d4;
    if (key == "M") return 0xec4899;
    if (key == "Y") return 0xeab308;
    if (key == "K") return 0x94a3b8;
    return 0x64748b;
}

void ClassifyColorAndKind(SupplyItem& s, const std::string& rawName, const std::string& rawColor = "") {
    std::string lo = wz::ToLowerAscii(rawName + " " + rawColor);
    if (s.color_key.empty()) {
        if (lo.find("cyan") != std::string::npos || rawColor == "#00FFFF" || rawColor == "#00ffff") {
            s.color_key = "C";
        } else if (lo.find("magenta") != std::string::npos || rawColor == "#FF00FF" || rawColor == "#ff00ff") {
            s.color_key = "M";
        } else if (lo.find("yellow") != std::string::npos || rawColor == "#FFFF00" || rawColor == "#ffff00") {
            s.color_key = "Y";
        } else if (lo.find("black") != std::string::npos || lo.find("bk") != std::string::npos ||
                   rawColor == "#000000") {
            s.color_key = "K";
        }
    }
    s.color_rgb = ColorForKey(s.color_key);

    if (lo.find("waste") != std::string::npos || lo.find("wastetoner") != std::string::npos) {
        s.kind = SupplyKind::WasteToner;
    } else if (lo.find("drum") != std::string::npos || lo.find("imaging") != std::string::npos || lo.find("opc") != std::string::npos) {
        s.kind = SupplyKind::Drum;
    } else if (lo.find("belt") != std::string::npos || lo.find("transfer") != std::string::npos || lo.find("t2") != std::string::npos) {
        s.kind = SupplyKind::TransferBelt;
    } else if (lo.find("fuser") != std::string::npos || lo.find("heater") != std::string::npos) {
        s.kind = SupplyKind::Fuser;
    } else if (lo.find("ink") != std::string::npos) {
        s.kind = SupplyKind::Ink;
    } else if (lo.find("toner") != std::string::npos) {
        s.kind = SupplyKind::Toner;
    }
}

void FinalizeSupply(SupplyItem& s) {
    if (s.level_pct >= 0) {
        s.level_pct = std::clamp(s.level_pct, 0, 100);
        if (s.kind == SupplyKind::WasteToner) {
            // Waste container: high % or status warning means nearly full
            s.is_warning = s.level_pct <= 15;
            s.is_critical = s.level_pct <= 5;
        } else {
            s.is_warning = s.level_pct <= s.low_threshold;
            s.is_critical = s.level_pct <= 5;
        }
    }
}

void AddSwsSupplyIfPresent(std::vector<SupplyItem>& list,
                           const JsValue& root,
                           const char* key,
                           const char* displayName,
                           const char* colorKey,
                           SupplyKind kind) {
    const JsValue* node = root.Get(key);
    if (!node || !node->IsObject()) return;
    int opt = node->GetInt("opt", -1);
    int rem = node->GetInt("remaining", -1);
    int cnt = node->GetInt("cnt", -1);
    std::string st = node->GetString("status", "");
    std::string id = node->GetString("id", node->GetString("model_id", ""));
    // Skip unpopulated slots (opt==0 && remaining<=0 && cnt<=0)
    if (opt == 0 && rem <= 0 && cnt <= 0 && st.empty()) return;

    SupplyItem s;
    s.name = displayName;
    s.color_key = colorKey;
    s.color_rgb = ColorForKey(colorKey);
    s.kind = kind;
    s.level_pct = (rem >= 0 && rem <= 100) ? rem : -1;
    s.pages_printed = (cnt >= 0) ? cnt : -1;
    s.model_code = id;
    s.status_text = st;
    if (s.level_pct > 0 && s.level_pct < 100 && s.pages_printed > 0) {
        s.est_pages_remaining = (int)((double)s.pages_printed * s.level_pct / (100.0 - s.level_pct));
    }
    FinalizeSupply(s);
    list.push_back(std::move(s));
}

bool TryQuerySws(const std::string& ip, DeviceTelemetry& tel, std::stop_token stop) {
    std::vector<std::string> origins = {
        "http://" + ip,
        "https://" + ip,
    };

    std::string workingOrigin;
    HttpResponse homeRes;
    for (const auto& orig : origins) {
        if (stop.stop_requested()) return false;
        HttpRequest req;
        req.url = orig + "/sws/app/information/home/home.json";
        req.connect_timeout_ms = 1600;
        req.receive_timeout_ms = 2500;
        homeRes = HttpSend(req, stop);
        if (homeRes.ok && homeRes.status_code == 200 && !homeRes.body.empty()) {
            workingOrigin = orig;
            break;
        }
    }
    if (workingOrigin.empty()) return false;

    auto homeJs = ParseJsObject(homeRes.body);
    if (!homeJs || !homeJs->IsObject()) return false;

    tel.proto_sws_ok = true;
    tel.online = true;
    tel.ews_url = workingOrigin + "/sws/index.html";

    // Extract LCD status lines from home.json
    if (const auto* st = homeJs->Get("status")) {
        for (const char* k : {"status1", "status2", "status3", "status4"}) {
            std::string line = wz::Trim(st->GetString(k));
            if (!line.empty()) tel.lcd_lines.push_back(line);
        }
        int hr = st->GetInt("hrDeviceStatus", -1);
        if (hr == 2) tel.state_code = "idle";
        else if (hr == 3) tel.state_code = "warning";
        else if (hr == 5) tel.state_code = "error";
    }

    // Parse supplies from home.json (fallback/supplement with supplies.json below)
    AddSwsSupplyIfPresent(tel.supplies, *homeJs, "toner_black", "Black Toner", "K", SupplyKind::Toner);
    AddSwsSupplyIfPresent(tel.supplies, *homeJs, "toner_cyan", "Cyan Toner", "C", SupplyKind::Toner);
    AddSwsSupplyIfPresent(tel.supplies, *homeJs, "toner_magenta", "Magenta Toner", "M", SupplyKind::Toner);
    AddSwsSupplyIfPresent(tel.supplies, *homeJs, "toner_yellow", "Yellow Toner", "Y", SupplyKind::Toner);

    // Fetch supplies.json for drum, transfer belt, fuser, waste toner, and fuller toner info
    if (!stop.stop_requested()) {
        HttpRequest req;
        req.url = workingOrigin + "/sws/app/information/supplies/supplies.json";
        req.connect_timeout_ms = 1600;
        req.receive_timeout_ms = 2500;
        auto res = HttpSend(req, stop);
        if (res.ok && res.status_code == 200) {
            if (auto supJs = ParseJsObject(res.body); supJs && supJs->IsObject()) {
                std::vector<SupplyItem> full;
                AddSwsSupplyIfPresent(full, *supJs, "toner_black", "Black Toner", "K", SupplyKind::Toner);
                AddSwsSupplyIfPresent(full, *supJs, "toner_cyan", "Cyan Toner", "C", SupplyKind::Toner);
                AddSwsSupplyIfPresent(full, *supJs, "toner_magenta", "Magenta Toner", "M", SupplyKind::Toner);
                AddSwsSupplyIfPresent(full, *supJs, "toner_yellow", "Yellow Toner", "Y", SupplyKind::Toner);
                AddSwsSupplyIfPresent(full, *supJs, "drum_black", "Imaging Drum (K)", "K", SupplyKind::Drum);
                AddSwsSupplyIfPresent(full, *supJs, "drum_cyan", "Imaging Drum (C)", "C", SupplyKind::Drum);
                AddSwsSupplyIfPresent(full, *supJs, "drum_magenta", "Imaging Drum (M)", "M", SupplyKind::Drum);
                AddSwsSupplyIfPresent(full, *supJs, "drum_yellow", "Imaging Drum (Y)", "Y", SupplyKind::Drum);
                AddSwsSupplyIfPresent(full, *supJs, "imaging_unit", "Imaging Drum", "", SupplyKind::Drum);
                AddSwsSupplyIfPresent(full, *supJs, "t2_roller", "Transfer Belt", "", SupplyKind::TransferBelt);
                AddSwsSupplyIfPresent(full, *supJs, "transfer_belt", "Transfer Belt", "", SupplyKind::TransferBelt);
                AddSwsSupplyIfPresent(full, *supJs, "fuser", "Fuser Unit", "", SupplyKind::Fuser);
                AddSwsSupplyIfPresent(full, *supJs, "waste_toner", "Waste Toner", "", SupplyKind::WasteToner);
                if (!full.empty()) tel.supplies = std::move(full);
            }
        }
    }

    // Parse trays from home.json
    for (const auto& [tKey, tLabel] : std::vector<std::pair<const char*, const char*>>{
             {"tray1", "Tray 1"}, {"tray2", "Tray 2"}, {"mp_tray", "MP Tray"}, {"manual_tray", "Manual Tray"}}) {
        const auto* tn = homeJs->Get(tKey);
        if (!tn || !tn->IsObject()) continue;
        if (tn->GetInt("opt", 1) == 0) continue;
        TrayInfo tr;
        tr.name = tLabel;
        tr.paper_size = tn->GetString("paper_size", "");
        tr.media_type = tn->GetString("paper_type", "");
        tr.capacity = tn->GetInt("capa", -1);
        int st = tn->GetInt("status", -1);
        tr.is_empty = (st == 1);
        tr.is_open = (st == 2);
        tr.status = tr.is_empty ? "Empty" : (tr.is_open ? "Open" : "Ready");
        tr.level_pct = tr.is_empty ? 0 : -1;
        tel.trays.push_back(std::move(tr));
    }

    // Parse model / identity fields from home.json or identity object
    if (const auto* idObj = homeJs->Get("identity")) {
        if (tel.model.empty()) tel.model = idObj->GetString("model_name", "");
        if (tel.serial.empty()) tel.serial = idObj->GetString("serial_num", "");
        if (tel.hostname.empty()) tel.hostname = idObj->GetString("host_name", "");
        if (tel.location.empty()) tel.location = idObj->GetString("location", "");
    }
    if (tel.model.empty()) tel.model = homeJs->GetString("GXI_MODEL_NAME", "");
    if (tel.firmware.empty()) tel.firmware = homeJs->GetString("GXI_SYS_FIRMWARE_VERSION", "");
    if (tel.serial.empty()) tel.serial = homeJs->GetString("GXI_SYS_SERIAL_NUM", "");

    // Fetch counters.json
    if (!stop.stop_requested()) {
        HttpRequest req;
        req.url = workingOrigin + "/sws/app/information/counters/counters.json";
        req.connect_timeout_ms = 1600;
        req.receive_timeout_ms = 2500;
        auto res = HttpSend(req, stop);
        if (res.ok && res.status_code == 200) {
            if (auto cntJs = ParseJsObject(res.body); cntJs && cntJs->IsObject()) {
                int tot = cntJs->GetInt("GXI_TOTAL_IMPRESSION_CNT", cntJs->GetInt("total", -1));
                int clr = cntJs->GetInt("GXI_COLOR_IMPRESSION_CNT", cntJs->GetInt("color", -1));
                int mono = cntJs->GetInt("GXI_MONO_IMPRESSION_CNT", cntJs->GetInt("mono", -1));
                int prn = cntJs->GetInt("GXI_PRINT_TOTAL_IMP_CNT", cntJs->GetInt("print_total", -1));
                int cpy = cntJs->GetInt("GXI_COPY_TOTAL_IMP_CNT", cntJs->GetInt("copy_total", -1));
                int scn = cntJs->GetInt("GXI_SCAN_TOTAL_IMP_CNT", cntJs->GetInt("scan_total", -1));
                int fax = cntJs->GetInt("GXI_FAX_TOTAL_IMP_CNT", cntJs->GetInt("fax_total", -1));
                int dup = cntJs->GetInt("GXI_DUPLEX_IMP_CNT", -1);
                if (tot >= 0 || clr >= 0 || mono >= 0 || prn >= 0 || scn >= 0) {
                    tel.counters.has_data = true;
                    if (tot >= 0) tel.counters.total = tot;
                    if (clr >= 0) tel.counters.color = clr;
                    if (mono >= 0) tel.counters.mono = mono;
                    if (prn >= 0) tel.counters.print_total = prn;
                    if (cpy >= 0) tel.counters.copy_total = cpy;
                    if (scn >= 0) tel.counters.scan_total = scn;
                    if (fax >= 0) tel.counters.fax_total = fax;
                    if (dup >= 0) tel.counters.duplex_total = dup;
                }
            }
        }
    }

    // Fetch active_alert.json
    if (!stop.stop_requested()) {
        HttpRequest req;
        req.url = workingOrigin + "/sws/app/information/active_alert/active_alert.json";
        req.connect_timeout_ms = 1400;
        req.receive_timeout_ms = 2000;
        auto res = HttpSend(req, stop);
        if (res.ok && res.status_code == 200) {
            if (auto alertJs = ParseJsObject(res.body); alertJs && alertJs->IsObject()) {
                if (const auto* arr = alertJs->Get("active_alert"); arr && arr->IsArray()) {
                    for (const auto& item : arr->arr_val) {
                        std::string msg = item.GetString("message", item.GetString("desc", ""));
                        if (!msg.empty()) tel.alerts.push_back(msg);
                    }
                }
            }
        }
    }

    return true;
}

bool TryQueryLedm(const std::string& ip, DeviceTelemetry& tel, std::stop_token stop) {
    HttpRequest req;
    req.url = "http://" + ip + "/DevMgmt/ConsumableConfigDyn.xml";
    req.connect_timeout_ms = 1500;
    req.receive_timeout_ms = 2500;
    auto res = HttpSend(req, stop);
    if (!res.ok || res.status_code != 200 || res.body.find('<') == std::string::npos) {
        return false;
    }

    tel.proto_ledm_ok = true;
    tel.online = true;
    auto blocks = XmlFindAllTagBlocks(res.body, "ConsumableInfo");
    for (const auto& blk : blocks) {
        SupplyItem s;
        s.name = XmlFindTagText(blk, "ConsumableLabelCode").value_or("");
        if (s.name.empty()) s.name = XmlFindTagText(blk, "ConsumableTypeEnum").value_or("Supply");
        if (auto pct = XmlFindTagText(blk, "ConsumablePercentageLevelRemaining")) {
            s.level_pct = std::atoi(pct->c_str());
        }
        s.model_code = XmlFindTagText(blk, "ConsumableSelectibilityNumber").value_or("");
        s.status_text = XmlFindTagText(blk, "ConsumableState").value_or("");
        ClassifyColorAndKind(s, s.name);
        FinalizeSupply(s);
        tel.supplies.push_back(std::move(s));
    }

    if (!stop.stop_requested()) {
        HttpRequest sr;
        sr.url = "http://" + ip + "/DevMgmt/ProductStatusDyn.xml";
        sr.connect_timeout_ms = 1400;
        sr.receive_timeout_ms = 2000;
        auto sres = HttpSend(sr, stop);
        if (sres.ok && sres.status_code == 200) {
            if (auto cat = XmlFindTagText(sres.body, "StatusCategory")) {
                tel.lcd_lines.push_back(*cat);
            }
            for (const auto& a : XmlFindAllTagTexts(sres.body, "StringId")) {
                if (!a.empty()) tel.alerts.push_back(a);
            }
        }
    }

    if (!stop.stop_requested()) {
        HttpRequest ur;
        ur.url = "http://" + ip + "/DevMgmt/ProductUsageDyn.xml";
        ur.connect_timeout_ms = 1400;
        ur.receive_timeout_ms = 2000;
        auto ures = HttpSend(ur, stop);
        if (ures.ok && ures.status_code == 200) {
            if (auto tot = XmlFindTagText(ures.body, "TotalImpressions")) {
                tel.counters.total = std::atoi(tot->c_str());
                tel.counters.has_data = true;
            }
            if (auto clr = XmlFindTagText(ures.body, "ColorImpressions")) {
                tel.counters.color = std::atoi(clr->c_str());
                tel.counters.has_data = true;
            }
            if (auto mono = XmlFindTagText(ures.body, "MonochromeImpressions")) {
                tel.counters.mono = std::atoi(mono->c_str());
                tel.counters.has_data = true;
            }
        }
    }

    return true;
}

}  // namespace

DeviceTelemetry QueryDeviceTelemetry(const PrinterInfo& printer, std::stop_token stop) {
    DeviceTelemetry tel;
    tel.model = printer.model;
    tel.firmware = printer.firmware;
    tel.serial = printer.serial;
    tel.mac = printer.mac;
    tel.hostname = printer.hostname;
    tel.ews_url = printer.ews_url;
    tel.last_updated_utc_ms = wz::PreciseUtcMs();

    const double t0 = wz::MonotonicSec();
    const std::string& ip = printer.ip;

    if (!ip.empty() && !stop.stop_requested()) {
        // 1. Samsung / HP Color Laser MFP 178/179 SWS JSON API
        TryQuerySws(ip, tel, stop);
    }

    // 2. IPP 2.0/1.1 Get-Printer-Attributes
    if (!printer.ipp_uri.empty() && !stop.stop_requested()) {
        auto ipp = IppGetPrinterAttributes(printer.ipp_uri, stop);
        if (ipp.ok) {
            tel.proto_ipp_ok = true;
            tel.online = true;
            tel.supports_pdf_ipp = ipp.supports_pdf;
            if (tel.model.empty() && !ipp.make_and_model.empty()) tel.model = ipp.make_and_model;
            if (tel.firmware.empty() && !ipp.firmware.empty()) tel.firmware = ipp.firmware;
            if (tel.location.empty() && !ipp.location.empty()) tel.location = ipp.location;
            if (tel.ews_url.empty() && !ipp.more_info_url.empty()) tel.ews_url = ipp.more_info_url;
            if (tel.uptime_sec < 0 && ipp.uptime_sec >= 0) tel.uptime_sec = ipp.uptime_sec;

            if (tel.state_code == "offline" || tel.state_code.empty()) {
                tel.state_code = ipp.state;
            }
            for (const auto& reason : ipp.state_reasons) {
                if (reason == "none" || reason.empty()) continue;
                if (reason.find("sleep") != std::string::npos && tel.state_code == "idle") {
                    tel.state_code = "sleeping";
                }
                if (reason.find("warning") != std::string::npos || reason.find("low") != std::string::npos) {
                    if (tel.state_code == "idle") tel.state_code = "warning";
                }
                if (reason.find("error") != std::string::npos || reason.find("jam") != std::string::npos ||
                    reason.find("empty") != std::string::npos) {
                    tel.state_code = "error";
                }
                if (std::find(tel.alerts.begin(), tel.alerts.end(), reason) == tel.alerts.end()) {
                    tel.alerts.push_back(reason);
                }
            }
            if (tel.lcd_lines.empty() && !ipp.state_message.empty()) {
                tel.lcd_lines.push_back(ipp.state_message);
            }

            if (tel.counters.total < 0 && ipp.total_impressions >= 0) {
                tel.counters.total = ipp.total_impressions;
                tel.counters.has_data = true;
            }

            // Merge IPP markers if SWS didn't supply toner levels
            if (tel.supplies.empty() && !ipp.marker_names.empty()) {
                for (size_t i = 0; i < ipp.marker_names.size(); ++i) {
                    SupplyItem s;
                    s.name = ipp.marker_names[i];
                    std::string col = (i < ipp.marker_colors.size()) ? ipp.marker_colors[i] : "";
                    std::string type = (i < ipp.marker_types.size()) ? ipp.marker_types[i] : "";
                    int lvl = (i < ipp.marker_levels.size()) ? ipp.marker_levels[i] : -1;
                    int high = (i < ipp.marker_high_levels.size()) ? ipp.marker_high_levels[i] : 100;
                    int low = (i < ipp.marker_low_levels.size()) ? ipp.marker_low_levels[i] : 15;
                    s.low_threshold = (low > 0 && low < 90) ? low : 15;
                    if (lvl >= 0 && high > 0) {
                        s.level_pct = std::clamp((int)((int64_t)lvl * 100 / high), 0, 100);
                    }
                    ClassifyColorAndKind(s, s.name + " " + type, col);
                    FinalizeSupply(s);
                    tel.supplies.push_back(std::move(s));
                }
            }

            // Merge IPP trays if empty
            if (tel.trays.empty() && !ipp.media_ready.empty()) {
                for (size_t i = 0; i < ipp.media_ready.size(); ++i) {
                    TrayInfo tr;
                    tr.name = "Tray " + std::to_string(i + 1);
                    tr.paper_size = ipp.media_ready[i];
                    tr.status = "Ready";
                    tel.trays.push_back(std::move(tr));
                }
            }
        }
    }

    // 3. Classic HP LEDM XML fallback (if SWS wasn't available)
    if (!tel.proto_sws_ok && !ip.empty() && !stop.stop_requested()) {
        TryQueryLedm(ip, tel, stop);
    }

    // 4. SNMP v1/v2c Printer-MIB fallback if supplies or LCD lines or page counter are still missing
    if (!ip.empty() && !stop.stop_requested() &&
        (tel.supplies.empty() || tel.lcd_lines.empty() || tel.counters.total < 0)) {
        auto snmp = SnmpQueryPrinterMib(ip, stop);
        if (snmp.ok) {
            tel.proto_snmp_ok = true;
            tel.online = true;
            if (tel.uptime_sec < 0 && snmp.sys_uptime_sec >= 0) tel.uptime_sec = snmp.sys_uptime_sec;
            if (tel.counters.total < 0 && snmp.total_pages >= 0) {
                tel.counters.total = snmp.total_pages;
                tel.counters.has_data = true;
            }
            if (tel.supplies.empty() && !snmp.supplies.empty()) {
                tel.supplies = std::move(snmp.supplies);
            }
            if (tel.lcd_lines.empty() && !snmp.lcd_lines.empty()) {
                tel.lcd_lines = std::move(snmp.lcd_lines);
            }
            for (const auto& a : snmp.alerts) {
                if (std::find(tel.alerts.begin(), tel.alerts.end(), a) == tel.alerts.end()) {
                    tel.alerts.push_back(a);
                }
            }
        }
    }

    // Fallback to Windows Spooler status if network queries didn't respond
    if (!tel.online) {
        if (!printer.is_offline && printer.spooler_status == 0) {
            tel.state_code = "offline";
            tel.error_summary = ip.empty() ? "No IP address detected" : "Printer unreachable on LAN";
        } else {
            tel.state_code = "offline";
            tel.error_summary = "Offline";
        }
    } else if (tel.state_code == "offline" || tel.state_code.empty()) {
        tel.state_code = "idle";
    }

    tel.latency_ms = (wz::MonotonicSec() - t0) * 1000.0;
    return tel;
}

DeviceActionResult SwsApplyDeviceSettings(const std::string& ip,
                                          const std::string& user,
                                          const std::string& pass,
                                          int sleepMinutes,
                                          int ecoMode,
                                          const std::string& location,
                                          std::stop_token stop) {
    DeviceActionResult res;
    if (ip.empty()) {
        res.message = "No printer IP configured";
        return res;
    }

    std::string body = "{";
    bool first = true;
    auto addInt = [&](const char* k, int v) {
        if (!first) body += ",";
        first = false;
        body += std::string("\"") + k + "\":" + std::to_string(v);
    };
    if (sleepMinutes >= 0) addInt("sleep_time", sleepMinutes);
    if (ecoMode >= 0) addInt("eco_mode", ecoMode);
    if (!location.empty()) {
        if (!first) body += ",";
        first = false;
        body += "\"location\":\"" + location + "\"";
    }
    body += "}";

    HttpRequest req;
    req.method = "POST";
    req.url = (pass.empty() ? "http://" : "https://") + ip + "/sws/app/settings/machine/general/general_settings.json";
    req.content_type = "application/json";
    req.body = body;
    if (!pass.empty()) req.basic_user = user;
    req.basic_pass = pass;
    req.connect_timeout_ms = 2500;
    req.receive_timeout_ms = 4000;

    auto hr = HttpSend(req, stop);
    if (!hr.ok) {
        res.message = hr.error;
        return res;
    }
    if (hr.status_code == 200 || hr.status_code == 204) {
        res.ok = true;
        res.message = "Applied via SWS";
    } else if (hr.status_code == 401 || hr.status_code == 403) {
        res.message = "Auth required (check EWS login/password)";
    } else {
        res.message = "EWS returned HTTP " + std::to_string(hr.status_code) + " — open EWS in browser for advanced firmware settings";
    }
    return res;
}

DeviceActionResult SwsTriggerMaintenance(const std::string& ip,
                                         const std::string& user,
                                         const std::string& pass,
                                         const std::string& action,
                                         std::stop_token stop) {
    DeviceActionResult res;
    if (ip.empty()) {
        res.message = "No printer IP configured";
        return res;
    }
    std::string path;
    std::string payload;
    if (action == "config_page") {
        path = "/sws/app/information/print_report/print_report.json";
        payload = "{\"report_type\":\"configuration\"}";
    } else if (action == "supplies_page") {
        path = "/sws/app/information/print_report/print_report.json";
        payload = "{\"report_type\":\"supplies\"}";
    } else if (action == "demo_page") {
        path = "/sws/app/information/print_report/print_report.json";
        payload = "{\"report_type\":\"demo\"}";
    } else if (action == "reboot") {
        path = "/sws/app/maintenance/reboot/reboot.json";
        payload = "{\"reboot\":1}";
    } else {
        res.message = "Unknown action";
        return res;
    }

    HttpRequest req;
    req.method = "POST";
    req.url = (pass.empty() ? "http://" : "https://") + ip + path;
    req.content_type = "application/json";
    req.body = payload;
    if (!pass.empty()) req.basic_user = user;
    req.basic_pass = pass;
    req.connect_timeout_ms = 2500;
    req.receive_timeout_ms = 4000;

    auto hr = HttpSend(req, stop);
    if (!hr.ok) {
        res.message = hr.error;
        return res;
    }
    if (hr.status_code == 200 || hr.status_code == 202 || hr.status_code == 204) {
        res.ok = true;
        res.message = "Command sent (" + action + ")";
    } else if (hr.status_code == 401 || hr.status_code == 403) {
        res.message = "Auth required (HTTP " + std::to_string(hr.status_code) + ")";
    } else {
        res.message = "Device returned HTTP " + std::to_string(hr.status_code) + " — try via EWS browser";
    }
    return res;
}

}  // namespace hpc

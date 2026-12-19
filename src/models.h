#pragma once

#include "winzero/canvas.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hpc {

enum class Lang { Ru = 0, En = 1 };

enum class SupplyKind {
    Toner = 0,
    Ink,
    Drum,
    TransferBelt,
    Fuser,
    WasteToner,
    Other
};

enum class PaperSize {
    A4 = 0,
    A5,
    Letter,
    Legal,
    B5,
    Env10
};

enum class Orientation {
    Portrait = 0,
    Landscape
};

enum class DuplexMode {
    Simplex = 0,
    LongEdge,
    ShortEdge
};

enum class PrintQuality {
    Draft = 0,
    Normal,
    High
};

enum class MediaType {
    Plain = 0,
    Thick,
    Thin,
    Recycled,
    Labels,
    Cardstock,
    Glossy
};

enum class ScanSource {
    Auto = 0,
    Platen,
    Adf
};

enum class ScanColor {
    Color = 0,
    Gray,
    BW
};

enum class ScanAreaPreset {
    Full = 0,
    A4,
    A5,
    Photo10x15,
    IdCard,
    Custom
};

struct PrinterInfo {
    std::string win_name;
    std::string model;
    std::string driver;
    std::string port_name;
    std::string ip;
    std::string hostname;
    std::string mac;
    std::string firmware;
    std::string serial;
    std::string ipp_uri;
    std::string escl_http_uri;
    std::string escl_https_uri;
    std::string ews_url;
    std::string wia_device_id;
    bool is_default = false;
    bool is_network = false;
    bool is_paused = false;
    bool is_offline = false;
    DWORD spooler_status = 0;
    int job_count = 0;
    bool is_hp_or_samsung = false;
};

struct SupplyItem {
    std::string name;
    std::string color_key;  // "K", "C", "M", "Y", or ""
    uint32_t color_rgb = 0x64748b;
    SupplyKind kind = SupplyKind::Other;
    int level_pct = -1;     // -1 = unknown
    int low_threshold = 15;
    int pages_printed = -1;
    int est_pages_remaining = -1;
    std::string model_code;
    std::string status_text;
    bool is_warning = false;
    bool is_critical = false;
};

struct TrayInfo {
    std::string name;
    std::string paper_size;
    std::string media_type;
    std::string status;
    int capacity = -1;
    int level_pct = -1;     // -1 = unknown, 0 = empty, >0 = level
    bool is_empty = false;
    bool is_open = false;
};

struct PageCounters {
    int total = -1;
    int color = -1;
    int mono = -1;
    int print_total = -1;
    int copy_total = -1;
    int scan_total = -1;
    int fax_total = -1;
    int duplex_total = -1;
    bool has_data = false;
};

struct DeviceTelemetry {
    bool online = false;
    double latency_ms = 0.0;
    std::string state_code = "offline";  // idle, printing, sleeping, warning, error, offline
    std::string state_label;
    std::vector<std::string> lcd_lines;
    std::vector<std::string> alerts;
    std::string model;
    std::string firmware;
    std::string serial;
    std::string hostname;
    std::string mac;
    std::string location;
    int64_t uptime_sec = -1;
    std::string ews_url;
    std::vector<SupplyItem> supplies;
    std::vector<TrayInfo> trays;
    PageCounters counters;
    bool proto_ipp_ok = false;
    bool proto_sws_ok = false;
    bool proto_ledm_ok = false;
    bool proto_snmp_ok = false;
    bool proto_escl_ok = false;
    bool proto_wia_ok = false;
    bool supports_pdf_ipp = false;
    int sleep_minutes = -1;
    int eco_mode_device = -1;  // -1 unknown, 0 off, 1 on
    double last_updated_utc_ms = 0.0;
    std::string error_summary;
};

struct PrintSettings {
    bool loaded = false;
    bool can_write = true;
    std::string printer_name;
    bool is_default = false;
    bool color = true;
    PaperSize paper_size = PaperSize::A4;
    Orientation orientation = Orientation::Portrait;
    DuplexMode duplex = DuplexMode::Simplex;
    int copies = 1;
    bool collate = true;
    PrintQuality quality = PrintQuality::Normal;
    MediaType media_type = MediaType::Plain;
    bool toner_save = false;
    bool skip_blank_pages = false;
    bool darken_text = false;
    bool all_text_black = false;
    bool supports_print_ticket = false;
    std::string last_error;
};

struct PrintJobItem {
    DWORD job_id = 0;
    std::string document;
    std::string user;
    std::string status_text;
    DWORD status_flags = 0;
    int pages_printed = 0;
    int total_pages = 0;
    DWORD size_bytes = 0;
    std::string submitted_str;
};

struct ScanCapabilities {
    bool available = false;
    std::string engine = "None";  // "eSCL", "WIA", "None"
    std::string endpoint;
    bool has_platen = true;
    bool has_adf = false;
    bool adf_loaded = false;
    std::string scanner_state = "Unknown";
    std::vector<int> dpis;
    std::vector<std::string> color_modes;
    int max_width_300 = 2550;   // 8.5 in * 300
    int max_height_300 = 3508;  // 11.69 in (A4) * 300
    bool supports_jpeg = true;
    bool supports_pdf = false;
};

struct ScanOptions {
    ScanSource source = ScanSource::Auto;
    ScanColor color_mode = ScanColor::Color;
    int dpi = 300;
    ScanAreaPreset area_preset = ScanAreaPreset::Full;
    float crop_l = 0.0f;
    float crop_t = 0.0f;
    float crop_r = 1.0f;
    float crop_b = 1.0f;
    bool auto_enhance = false;
    bool auto_crop = false;
};

struct Word {
    std::string text;
    float x=0, y=0, w=0, h=0;  // Original image pixels.
};

struct RecognizedPage {
    std::vector<std::vector<Word>> lines;
    std::vector<std::vector<std::string>> table;
    std::string text;
    std::string language;
};

using Image = std::shared_ptr<const wz::RgbaImage>;

struct ScanPage {
    uint64_t id = 0;
    Image original;
    Image image;  // Same storage as original until an edit creates a new bitmap.
    std::shared_ptr<const RecognizedPage> ocr;
    wz::RgbaImage thumb;
    int dpi = 300;
    int rotation_deg = 0;  // 0, 90, 180, 270
    bool flipped = false;
    bool enhanced = false;
    bool auto_cropped = false;
    bool preview = false;
    std::string source_label;
};

struct TonerHistoryEntry {
    std::string timestamp;
    std::string printer;
    int total_pages = -1;
    int k_pct = -1;
    int c_pct = -1;
    int m_pct = -1;
    int y_pct = -1;
};

}  // namespace hpc

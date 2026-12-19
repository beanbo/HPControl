#include "history_store.h"
#include "image_ops.h"
#include "ipp_client.h"
#include "js_parser.h"
#include "pdf_writer.h"
#include "printer_discovery.h"
#include "scanner_engine.h"
#include "snmp_client.h"
#include "winzero/base.h"
#include "winzero/platform.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::cerr << "FAIL at line " << __LINE__ << ": " << #cond << std::endl;      \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

static void PushBe16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back((uint8_t)((v >> 8) & 0xFF));
    b.push_back((uint8_t)(v & 0xFF));
}
static void PushBe32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back((uint8_t)((v >> 24) & 0xFF));
    b.push_back((uint8_t)((v >> 16) & 0xFF));
    b.push_back((uint8_t)((v >> 8) & 0xFF));
    b.push_back((uint8_t)(v & 0xFF));
}
static void PushIppStr(std::vector<uint8_t>& b, uint8_t tag, const char* name, const char* val) {
    b.push_back(tag);
    PushBe16(b, (uint16_t)std::strlen(name));
    b.insert(b.end(), name, name + std::strlen(name));
    PushBe16(b, (uint16_t)std::strlen(val));
    b.insert(b.end(), val, val + std::strlen(val));
}
static void PushIppInt(std::vector<uint8_t>& b, uint8_t tag, const char* name, int32_t val) {
    b.push_back(tag);
    PushBe16(b, (uint16_t)std::strlen(name));
    b.insert(b.end(), name, name + std::strlen(name));
    PushBe16(b, 4);
    PushBe32(b, (uint32_t)val);
}

static int TestJsParser() {
    const char* sws =
        "var home = {\n"
        "  // comment\n"
        "  toner_black: { opt: 1, remaining: 84, cnt: 0x100, status: 'Ready', },\n"
        "  toner_cyan: { opt: 1, remaining: 62, status: \"OK\" },\n"
        "  /* block comment */\n"
        "  status: { status1: 'Ready to Print', hrDeviceStatus: 2, },\n"
        "  flags: [true, false, null, 'hello\\u0020world',],\n"
        "};";
    auto js = hpc::ParseJsObject(sws);
    CHECK(js.has_value());
    CHECK(js->IsObject());
    CHECK(js->GetPath({"toner_black", "remaining"})->AsInt() == 84);
    CHECK(js->GetPath({"toner_black", "cnt"})->AsInt() == 256);
    CHECK(js->GetPath({"toner_black", "status"})->AsString() == "Ready");
    CHECK(js->GetPath({"toner_cyan", "remaining"})->AsInt() == 62);
    CHECK(js->GetPath({"status", "status1"})->AsString() == "Ready to Print");
    CHECK(js->GetPath({"status", "hrDeviceStatus"})->AsInt() == 2);
    const auto* flags = js->Get("flags");
    CHECK(flags && flags->IsArray() && flags->arr_val.size() == 4);
    CHECK(flags->arr_val[0].AsBool() == true);
    CHECK(flags->arr_val[1].AsBool() == false);
    CHECK(flags->arr_val[2].IsNull());
    CHECK(flags->arr_val[3].AsString() == "hello world");

    // Malformed HTML must return nullopt cleanly
    CHECK(!hpc::ParseJsObject("<html><body>404 Not Found</body></html>").has_value());
    return 0;
}

static int TestXmlHelpers() {
    const char* xml =
        "<scan:ScannerCapabilities xmlns:scan=\"http://schemas.hp.com/imaging/escl/2011/05/03\">"
        "<scan:Platen><scan:PlatenInputCaps>"
        "<scan:MaxWidth>2550</scan:MaxWidth><scan:MaxHeight>3508</scan:MaxHeight>"
        "<scan:DiscreteResolutions>"
        "<scan:DiscreteResolution><scan:XResolution>150</scan:XResolution></scan:DiscreteResolution>"
        "<scan:DiscreteResolution><scan:XResolution>300</scan:XResolution></scan:DiscreteResolution>"
        "</scan:DiscreteResolutions>"
        "</scan:PlatenInputCaps></scan:Platen>"
        "<pwg:Note>A &amp; B &lt;C&gt;</pwg:Note>"
        "</scan:ScannerCapabilities>";
    CHECK(hpc::XmlFindTagText(xml, "MaxWidth").value_or("") == "2550");
    CHECK(hpc::XmlFindTagText(xml, "MaxHeight").value_or("") == "3508");
    CHECK(hpc::XmlFindTagText(xml, "Note").value_or("") == "A & B <C>");
    auto dpis = hpc::XmlFindAllTagTexts(xml, "XResolution");
    CHECK(dpis.size() == 2 && dpis[0] == "150" && dpis[1] == "300");
    return 0;
}

static int TestIppCodec() {
    auto req = hpc::IppEncodeGetAttributes("ipp://192.0.2.10:631/ipp/print", 2, 0, 7);
    CHECK(req.size() > 32);
    CHECK(req[0] == 2 && req[1] == 0);
    CHECK(req[2] == 0x00 && req[3] == 0x0B);
    CHECK(req.back() == 0x03);

    // Synthesize valid IPP response with multi-valued markers
    std::vector<uint8_t> resp = {2, 0, 0x00, 0x00, 0, 0, 0, 7, 0x01};
    PushIppStr(resp, 0x47, "attributes-charset", "utf-8");
    resp.push_back(0x04);  // printer-attributes-tag
    PushIppStr(resp, 0x41, "printer-make-and-model", "HP Color Laser MFP 179fnw");
    PushIppInt(resp, 0x23, "printer-state", 3);
    PushIppInt(resp, 0x21, "printer-impressions-completed", 1234);
    PushIppStr(resp, 0x42, "marker-names", "Black Toner");
    PushIppStr(resp, 0x42, "", "Cyan Toner");
    PushIppInt(resp, 0x21, "marker-levels", 88);
    PushIppInt(resp, 0x21, "", 54);
    PushIppStr(resp, 0x49, "document-format-supported", "application/pdf");
    resp.push_back(0x03);

    auto parsed = hpc::IppParseResponse(resp.data(), resp.size());
    CHECK(parsed.ok && parsed.status_code == 0);
    auto info = hpc::IppExtractPrinterInfo(parsed);
    CHECK(info.ok);
    CHECK(info.make_and_model == "HP Color Laser MFP 179fnw");
    CHECK(info.state == "idle");
    CHECK(info.total_impressions == 1234);
    CHECK(info.supports_pdf);
    CHECK(info.marker_names.size() == 2 && info.marker_names[1] == "Cyan Toner");
    CHECK(info.marker_levels.size() == 2 && info.marker_levels[0] == 88 && info.marker_levels[1] == 54);
    return 0;
}

static int TestSnmpCodec() {
    auto req = hpc::SnmpEncodeRequest(0xA0, 42, "public", {"1.3.6.1.2.1.1.1.0"}, 1);
    CHECK(req.size() > 20);
    CHECK(req[0] == 0x30);

    // Flip PDU tag from GetRequest (0xA0) to GetResponse (0xA2) to verify decoder round-trip
    for (size_t i = 0; i < req.size(); ++i) {
        if (req[i] == 0xA0) { req[i] = 0xA2; break; }
    }
    auto msg = hpc::SnmpDecodeResponse(req.data(), req.size());
    CHECK(msg.ok);
    CHECK(msg.version == 1);
    CHECK(msg.request_id == 42);
    CHECK(msg.error_status == 0);
    CHECK(msg.varbinds.size() == 1);
    CHECK(msg.varbinds[0].oid == "1.3.6.1.2.1.1.1.0");
    return 0;
}

static int TestImageOpsAndPdf() {
    wz::ScopedCom com(COINIT_MULTITHREADED);

    wz::RgbaImage img;
    img.w = 120;
    img.h = 80;
    img.opaque = true;
    img.bgra.resize((size_t)img.w * img.h * 4);
    for (int y = 0; y < img.h; ++y) {
        for (int x = 0; x < img.w; ++x) {
            uint8_t* p = img.bgra.data() + ((size_t)y * img.w + x) * 4;
            bool inside = (x >= 20 && x < 100 && y >= 15 && y < 65);
            p[0] = inside ? 30 : 245;
            p[1] = inside ? 80 : 245;
            p[2] = inside ? 190 : 245;
            p[3] = 255;
        }
    }

    auto r90 = hpc::Rotate90Cw(img);
    CHECK(r90.w == 80 && r90.h == 120);
    auto back = hpc::Rotate90Ccw(r90);
    CHECK(back.w == 120 && back.h == 80);

    auto cropped = hpc::AutoCropMargins(img);
    CHECK(cropped.w < img.w && cropped.h < img.h);
    CHECK(cropped.w >= 70 && cropped.h >= 40);

    auto enh = hpc::AutoEnhanceDocument(img);
    CHECK(enh.w == img.w && enh.h == img.h);

    std::vector<uint8_t> pdf;
    std::string err;
    CHECK(hpc::BuildMultiPagePdfBytes({{img, 150}, {r90, 150}}, 85, pdf, err));
    std::string pdfStr(pdf.begin(), pdf.end());
    CHECK(pdfStr.starts_with("%PDF-1.4"));
    CHECK(pdfStr.find("/Count 2") != std::string::npos);
    CHECK(pdfStr.find("/DCTDecode") != std::string::npos);
    CHECK(pdfStr.find("xref\n") != std::string::npos);
    CHECK(pdfStr.find("%%EOF") != std::string::npos);
    return 0;
}

static int TestHistoryStore() {
    auto tmp = std::filesystem::temp_directory_path() / L"hpcontrol_test_history.csv";
    std::error_code ec;
    std::filesystem::remove(tmp, ec);

    std::vector<hpc::TonerHistoryEntry> hist;
    hpc::DeviceTelemetry tel;
    tel.online = true;
    tel.counters.total = 500;
    hpc::SupplyItem k; k.kind = hpc::SupplyKind::Toner; k.color_key = "K"; k.level_pct = 80;
    tel.supplies.push_back(k);

    CHECK(hpc::AppendTonerHistoryIfChanged(tmp, "HP Test", tel, hist));
    CHECK(hist.size() == 1);
    // Same snapshot should not append duplicate
    CHECK(!hpc::AppendTonerHistoryIfChanged(tmp, "HP Test", tel, hist));
    // Changed toner % appends
    tel.supplies[0].level_pct = 79;
    CHECK(hpc::AppendTonerHistoryIfChanged(tmp, "HP Test", tel, hist));
    auto loaded = hpc::LoadTonerHistory(tmp);
    CHECK(loaded.size() == 2 && loaded[1].k_pct == 79 && loaded[1].total_pages == 500);

    std::filesystem::remove(tmp, ec);
    return 0;
}

static int TestLocalDiscovery() {
    auto printers = hpc::DiscoverPrinters();
    std::cout << "Discovered " << printers.size() << " printers:\n";
    for (const auto& p : printers) CHECK(!p.win_name.empty());
    CHECK(hpc::MakeManualPrinter("192.0.2.10").ip=="192.0.2.10");
    return 0;
}

int main() {
    CHECK(TestJsParser() == 0);
    CHECK(TestXmlHelpers() == 0);
    CHECK(TestIppCodec() == 0);
    CHECK(TestSnmpCodec() == 0);
    CHECK(TestImageOpsAndPdf() == 0);
    CHECK(TestHistoryStore() == 0);
    CHECK(TestLocalDiscovery() == 0);
    std::cout << "ALL HPControl unit tests PASSED!" << std::endl;
    return 0;
}

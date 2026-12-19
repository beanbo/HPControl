#include "scanner_engine.h"

#include "http_client.h"
#include "js_parser.h"
#include "winzero/base.h"
#include "winzero/images.h"
#include "winzero/platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <wia.h>
#include <wiadef.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <set>
#include <thread>

namespace hpc {

namespace {

std::string TrimTrailingSlash(std::string s) {
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

bool TryProbeEsclEndpoint(const std::string& rawEndpoint, ScanCapabilities& out, std::stop_token stop) {
    std::string ep = TrimTrailingSlash(rawEndpoint);
    if (ep.empty()) return false;

    HttpRequest req;
    req.url = ep + "/ScannerCapabilities";
    req.connect_timeout_ms = 1800;
    req.receive_timeout_ms = 2800;
    auto res = HttpSend(req, stop);
    if (!res.ok || res.status_code != 200 || res.body.find("ScannerCapabilities") == std::string::npos) {
        return false;
    }

    out = ScanCapabilities{};
    out.available = true;
    out.engine = "eSCL";
    out.endpoint = ep;
    out.has_platen = (res.body.find("Platen") != std::string::npos);
    out.has_adf = (res.body.find("Adf") != std::string::npos || res.body.find("ADF") != std::string::npos);
    if (!out.has_platen && !out.has_adf) out.has_platen = true;

    if (auto mw = XmlFindTagText(res.body, "MaxWidth")) {
        int v = std::atoi(mw->c_str());
        if (v >= 300) out.max_width_300 = v;
    }
    if (auto mh = XmlFindTagText(res.body, "MaxHeight")) {
        int v = std::atoi(mh->c_str());
        if (v >= 300) out.max_height_300 = v;
    }

    // Collect supported resolutions (prefer discrete list)
    std::set<int> dpiSet;
    for (const auto& s : XmlFindAllTagTexts(res.body, "XResolution")) {
        int v = std::atoi(s.c_str());
        if (v >= 75 && v <= 1200) dpiSet.insert(v);
    }
    if (dpiSet.empty()) {
        dpiSet = {150, 200, 300, 600};
    }
    out.dpis.assign(dpiSet.begin(), dpiSet.end());

    std::set<std::string> modeSet;
    for (const auto& m : XmlFindAllTagTexts(res.body, "ColorMode")) {
        if (!m.empty()) modeSet.insert(m);
    }
    if (modeSet.empty()) modeSet = {"RGB24", "Grayscale8", "BlackAndWhite1"};
    out.color_modes.assign(modeSet.begin(), modeSet.end());

    out.supports_jpeg = (res.body.find("image/jpeg") != std::string::npos) || true;
    out.supports_pdf = (res.body.find("application/pdf") != std::string::npos);

    // Fetch live scanner status (ADF paper detection + Idle/Processing state)
    if (!stop.stop_requested()) {
        HttpRequest sreq;
        sreq.url = ep + "/ScannerStatus";
        sreq.connect_timeout_ms = 1400;
        sreq.receive_timeout_ms = 2000;
        auto sres = HttpSend(sreq, stop);
        if (sres.ok && sres.status_code == 200) {
            if (auto st = XmlFindTagText(sres.body, "State")) {
                out.scanner_state = *st;
            }
            if (auto adf = XmlFindTagText(sres.body, "AdfState")) {
                out.adf_loaded = (*adf == "ScannerAdfLoaded");
            }
        }
    }
    if (out.scanner_state.empty() || out.scanner_state == "Unknown") out.scanner_state = "Idle";
    return true;
}

int PickBestDpi(const std::vector<int>& supported, int desired) {
    if (supported.empty()) return desired;
    if (std::find(supported.begin(), supported.end(), desired) != supported.end()) return desired;
    int best = supported.front();
    int bestDiff = std::abs(best - desired);
    for (int d : supported) {
        int diff = std::abs(d - desired);
        if (diff < bestDiff) {
            best = d;
            bestDiff = diff;
        }
    }
    return best;
}

int PickPreviewDpi(const std::vector<int>& supported) {
    if (supported.empty()) return 100;
    int best = supported.front();
    for (int d : supported) {
        if (d <= 150 && d >= best) best = d;
    }
    return best;
}

std::string MapEsclColorMode(const ScanCapabilities& caps, ScanColor c) {
    auto has = [&](const std::string& m) {
        return std::find(caps.color_modes.begin(), caps.color_modes.end(), m) != caps.color_modes.end();
    };
    if (c == ScanColor::BW) {
        if (has("BlackAndWhite1")) return "BlackAndWhite1";
        if (has("Grayscale8")) return "Grayscale8";
    } else if (c == ScanColor::Gray) {
        if (has("Grayscale8")) return "Grayscale8";
    }
    return "RGB24";
}

// Memory transfer callback for WIA 2.0 fallback
class MemoryWiaCallback final : public IWiaTransferCallback {
public:
    MemoryWiaCallback() = default;
    ~MemoryWiaCallback() {
        if (stream_) stream_->Release();
    }

    std::vector<uint8_t> TakeBytes() {
        std::vector<uint8_t> out;
        if (!stream_) return out;
        HGLOBAL hMem = nullptr;
        if (SUCCEEDED(GetHGlobalFromStream(stream_, &hMem)) && hMem) {
            STATSTG st{};
            if (SUCCEEDED(stream_->Stat(&st, STATFLAG_NONAME))) {
                size_t sz = (size_t)st.cbSize.QuadPart;
                void* p = GlobalLock(hMem);
                if (p && sz > 0) {
                    out.assign(reinterpret_cast<uint8_t*>(p), reinterpret_cast<uint8_t*>(p) + sz);
                }
                if (p) GlobalUnlock(hMem);
            }
        }
        return out;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IWiaTransferCallback) {
            *ppv = static_cast<IWiaTransferCallback*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&ref_); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&ref_);
        if (r == 0) delete this;
        return (ULONG)r;
    }
    HRESULT STDMETHODCALLTYPE TransferCallback(LONG, WiaTransferParams*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetNextStream(LONG, BSTR, BSTR, IStream** ppStream) override {
        if (!ppStream) return E_POINTER;
        if (stream_) { stream_->Release(); stream_ = nullptr; }
        HRESULT hr = CreateStreamOnHGlobal(nullptr, TRUE, &stream_);
        if (SUCCEEDED(hr) && stream_) {
            stream_->AddRef();
            *ppStream = stream_;
        }
        return hr;
    }

private:
    LONG ref_ = 1;
    IStream* stream_ = nullptr;
};

void WriteWiaPropLong(IWiaPropertyStorage* ps, PROPID id, LONG val) {
    PROPSPEC spec{};
    spec.ulKind = PRSPEC_PROPID;
    spec.propid = id;
    PROPVARIANT pv{};
    pv.vt = VT_I4;
    pv.lVal = val;
    ps->WriteMultiple(1, &spec, &pv, WIA_IPA_FIRST);
}

bool TryProbeWia(const PrinterInfo& printer, ScanCapabilities& out) {
    wz::ScopedCom com(COINIT_MULTITHREADED);
    if (!com.Ok() && com.Result() != RPC_E_CHANGED_MODE) return false;

    IWiaDevMgr2* mgr = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WiaDevMgr2, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&mgr))) || !mgr) {
        return false;
    }
    IEnumWIA_DEV_INFO* en = nullptr;
    bool found = false;
    if (SUCCEEDED(mgr->EnumDeviceInfo(WIA_DEVINFO_ENUM_LOCAL, &en)) && en) {
        IWiaPropertyStorage* ps = nullptr;
        ULONG fetched = 0;
        while (en->Next(1, &ps, &fetched) == S_OK && fetched == 1 && ps) {
            PROPSPEC spec[2]{};
            spec[0].ulKind = PRSPEC_PROPID; spec[0].propid = WIA_DIP_DEV_ID;
            spec[1].ulKind = PRSPEC_PROPID; spec[1].propid = WIA_DIP_DEV_NAME;
            PROPVARIANT pv[2]{};
            if (SUCCEEDED(ps->ReadMultiple(2, spec, pv))) {
                std::string id = (pv[0].vt == VT_BSTR && pv[0].bstrVal) ? wz::WideToUtf8(pv[0].bstrVal) : "";
                std::string name = (pv[1].vt == VT_BSTR && pv[1].bstrVal) ? wz::WideToUtf8(pv[1].bstrVal) : "";
                bool match = (!printer.wia_device_id.empty() && wz::ToLowerAscii(id) == wz::ToLowerAscii(printer.wia_device_id)) ||
                             wz::ToLowerAscii(name).find("hp") != std::string::npos ||
                             out.endpoint.empty();
                PropVariantClear(&pv[0]);
                PropVariantClear(&pv[1]);
                if (match && !id.empty()) {
                    out = ScanCapabilities{};
                    out.available = true;
                    out.engine = "WIA";
                    out.endpoint = id;
                    out.has_platen = true;
                    out.scanner_state = "Idle";
                    out.dpis = {150, 200, 300, 600};
                    out.color_modes = {"RGB24", "Grayscale8", "BlackAndWhite1"};
                    found = true;
                    ps->Release();
                    break;
                }
            }
            ps->Release();
        }
        en->Release();
    }
    mgr->Release();
    return found;
}

ScanResult ExecuteWiaScan(const ScanCapabilities& caps,
                          const ScanOptions& opts,
                          bool isPreview,
                          const std::function<void(wz::RgbaImage&&, int, const std::string&)>& onPage,
                          const std::function<void(const std::string&, float)>& onStatus,
                          std::stop_token stop) {
    ScanResult sr;
    if (stop.stop_requested()) { sr.error = "Cancelled"; return sr; }

    wz::ScopedCom com(COINIT_MULTITHREADED);
    if (!com.Ok() && com.Result() != RPC_E_CHANGED_MODE) {
        sr.error = "COM init failed";
        return sr;
    }

    if (onStatus) onStatus("Connecting WIA scanner...", 0.15f);
    IWiaDevMgr2* mgr = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WiaDevMgr2, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&mgr))) || !mgr) {
        sr.error = "WIA service unavailable";
        return sr;
    }

    BSTR devIdBstr = SysAllocString(wz::Utf8ToWide(caps.endpoint).c_str());
    IWiaItem2* root = nullptr;
    HRESULT hr = mgr->CreateDevice(0, devIdBstr, &root);
    SysFreeString(devIdBstr);
    if (FAILED(hr) || !root) {
        mgr->Release();
        sr.error = "Failed to connect WIA scanner";
        return sr;
    }

    IEnumWiaItem2* en = nullptr;
    IWiaItem2* scanItem = nullptr;
    if (SUCCEEDED(root->EnumChildItems(nullptr, &en)) && en) {
        ULONG fetched = 0;
        en->Next(1, &scanItem, &fetched);
        en->Release();
    }
    if (!scanItem) {
        root->Release();
        mgr->Release();
        sr.error = "No WIA scan item found";
        return sr;
    }

    int dpi = isPreview ? 100 : std::clamp(opts.dpi, 75, 600);
    IWiaPropertyStorage* ps = nullptr;
    if (SUCCEEDED(scanItem->QueryInterface(IID_PPV_ARGS(&ps))) && ps) {
        WriteWiaPropLong(ps, WIA_IPS_XRES, dpi);
        WriteWiaPropLong(ps, WIA_IPS_YRES, dpi);
        LONG dataType = (opts.color_mode == ScanColor::BW) ? WIA_DATA_THRESHOLD
                      : (opts.color_mode == ScanColor::Gray) ? WIA_DATA_GRAYSCALE
                      : WIA_DATA_COLOR;
        WriteWiaPropLong(ps, WIA_IPA_DATATYPE, dataType);
        ps->Release();
    }

    if (onStatus) onStatus("Scanning via WIA...", 0.45f);
    IWiaTransfer* xfer = nullptr;
    if (SUCCEEDED(scanItem->QueryInterface(IID_PPV_ARGS(&xfer))) && xfer) {
        auto* cb = new MemoryWiaCallback();
        hr = xfer->Download(0, cb);
        if (SUCCEEDED(hr) && !stop.stop_requested()) {
            auto bytes = cb->TakeBytes();
            wz::RgbaImage img;
            if (!bytes.empty() && wz::DecodeImageMemory(bytes.data(), bytes.size(), img, true)) {
                if (onPage) onPage(std::move(img), dpi, "WIA");
                sr.ok = true;
                sr.pages_scanned = 1;
            } else {
                sr.error = "Failed to decode WIA image";
            }
        } else {
            sr.error = stop.stop_requested() ? "Cancelled" : "WIA transfer failed";
        }
        cb->Release();
        xfer->Release();
    } else {
        sr.error = "IWiaTransfer not supported";
    }

    scanItem->Release();
    root->Release();
    mgr->Release();
    return sr;
}

}  // namespace

void ComputePresetCrop(ScanAreaPreset preset,
                       const ScanCapabilities& caps,
                       float& l, float& t, float& r, float& b) {
    float maxWmm = (float)caps.max_width_300 / 300.0f * 25.4f;
    float maxHmm = (float)caps.max_height_300 / 300.0f * 25.4f;
    if (maxWmm < 100.0f) maxWmm = 215.9f;
    if (maxHmm < 100.0f) maxHmm = 297.0f;

    l = 0.0f; t = 0.0f; r = 1.0f; b = 1.0f;
    switch (preset) {
        case ScanAreaPreset::Full:
            break;
        case ScanAreaPreset::A4:
            r = std::min(1.0f, 210.0f / maxWmm);
            b = std::min(1.0f, 297.0f / maxHmm);
            break;
        case ScanAreaPreset::A5:
            r = std::min(1.0f, 148.0f / maxWmm);
            b = std::min(1.0f, 210.0f / maxHmm);
            break;
        case ScanAreaPreset::Photo10x15:
            r = std::min(1.0f, 100.0f / maxWmm);
            b = std::min(1.0f, 150.0f / maxHmm);
            break;
        case ScanAreaPreset::IdCard:
            r = std::min(1.0f, 86.0f / maxWmm);
            b = std::min(1.0f, 54.0f / maxHmm);
            break;
        case ScanAreaPreset::Custom:
            break;
    }
}

std::string BuildEsclScanSettingsXml(const ScanCapabilities& caps,
                                     const ScanOptions& opts,
                                     bool isPreview) {
    int dpi = isPreview ? PickPreviewDpi(caps.dpis) : PickBestDpi(caps.dpis, opts.dpi);
    std::string inputSource = "Platen";
    if (!isPreview) {
        if (opts.source == ScanSource::Adf && caps.has_adf) inputSource = "Feeder";
        else if (opts.source == ScanSource::Auto && caps.has_adf && caps.adf_loaded) inputSource = "Feeder";
    }
    std::string colorMode = isPreview ? "RGB24" : MapEsclColorMode(caps, opts.color_mode);

    float cl = 0.0f, ct = 0.0f, cr = 1.0f, cb = 1.0f;
    if (!isPreview) {
        if (opts.area_preset == ScanAreaPreset::Custom) {
            cl = std::clamp(opts.crop_l, 0.0f, 0.95f);
            ct = std::clamp(opts.crop_t, 0.0f, 0.95f);
            cr = std::clamp(opts.crop_r, cl + 0.05f, 1.0f);
            cb = std::clamp(opts.crop_b, ct + 0.05f, 1.0f);
        } else {
            ComputePresetCrop(opts.area_preset, caps, cl, ct, cr, cb);
        }
    }

    int maxW = std::max(300, caps.max_width_300);
    int maxH = std::max(300, caps.max_height_300);
    int xOff = std::clamp((int)(cl * maxW), 0, maxW - 100);
    int yOff = std::clamp((int)(ct * maxH), 0, maxH - 100);
    int width = std::clamp((int)((cr - cl) * maxW), 100, maxW - xOff);
    int height = std::clamp((int)((cb - ct) * maxH), 100, maxH - yOff);

    char buf[1024];
    std::snprintf(buf, sizeof(buf),
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<scan:ScanSettings xmlns:pwg=\"http://www.pwg.org/schemas/2010/12/sm\" "
        "xmlns:scan=\"http://schemas.hp.com/imaging/escl/2011/05/03\">"
        "<pwg:Version>2.0</pwg:Version>"
        "<pwg:ScanRegions>"
        "<pwg:ScanRegion>"
        "<pwg:ContentRegionUnits>escl:ThreeHundredthsOfInches</pwg:ContentRegionUnits>"
        "<pwg:XOffset>%d</pwg:XOffset>"
        "<pwg:YOffset>%d</pwg:YOffset>"
        "<pwg:Width>%d</pwg:Width>"
        "<pwg:Height>%d</pwg:Height>"
        "</pwg:ScanRegion>"
        "</pwg:ScanRegions>"
        "<pwg:InputSource>%s</pwg:InputSource>%s"
        "<scan:ColorMode>%s</scan:ColorMode>"
        "<scan:XResolution>%d</scan:XResolution>"
        "<scan:YResolution>%d</scan:YResolution>"
        "<pwg:DocumentFormat>image/jpeg</pwg:DocumentFormat>"
        "</scan:ScanSettings>",
        xOff, yOff, width, height,
        inputSource.c_str(), inputSource=="Feeder" ? "<scan:Duplex>false</scan:Duplex>" : "",
        colorMode.c_str(), dpi, dpi);
    return buf;
}

ScanCapabilities ProbeScanner(const PrinterInfo& printer, std::stop_token stop) {
    ScanCapabilities caps;
    std::vector<std::string> candidates;
    auto pushUnique = [&](const std::string& u) {
        if (u.empty()) return;
        std::string t = TrimTrailingSlash(u);
        if (std::find(candidates.begin(), candidates.end(), t) == candidates.end()) {
            candidates.push_back(t);
        }
    };
    pushUnique(printer.escl_http_uri);
    pushUnique(printer.escl_https_uri);
    if (!printer.ip.empty()) {
        pushUnique("http://" + printer.ip + ":80/eSCL");
        pushUnique("https://" + printer.ip + ":443/eSCL");
        pushUnique("http://" + printer.ip + ":8080/eSCL");
    }

    for (const auto& ep : candidates) {
        if (stop.stop_requested()) return caps;
        if (TryProbeEsclEndpoint(ep, caps, stop)) {
            return caps;
        }
    }

    // Fallback to WIA 2.0 (for USB-attached scanners)
    if (!stop.stop_requested()) {
        TryProbeWia(printer, caps);
    }
    return caps;
}

ScanResult ExecuteScan(const ScanCapabilities& caps,
                       const PrinterInfo& printer,
                       const ScanOptions& opts,
                       bool isPreview,
                       std::function<void(wz::RgbaImage&& img, int dpi, const std::string& source)> onPage,
                       std::function<void(const std::string& statusText, float progress)> onStatus,
                       std::stop_token stop,
                       std::function<HttpResponse(const HttpRequest&,std::stop_token)> send) {
    ScanResult sr;
    if (!caps.available) {
        sr.error = "Scanner not available";
        return sr;
    }
    if (caps.engine == "WIA") {
        return ExecuteWiaScan(caps, opts, isPreview, onPage, onStatus, stop);
    }

    (void)printer;
    int dpi = isPreview ? PickPreviewDpi(caps.dpis) : PickBestDpi(caps.dpis, opts.dpi);
    bool isAdf = !isPreview &&
                 ((opts.source == ScanSource::Adf && caps.has_adf) ||
                  (opts.source == ScanSource::Auto && caps.has_adf && caps.adf_loaded));
    std::string srcLabel = isAdf ? "ADF" : "Platen";

    if (onStatus) onStatus(isPreview ? "Starting preview..." : "Starting scan job...", 0.1f);

    std::string xml = BuildEsclScanSettingsXml(caps, opts, isPreview);
    HttpRequest post;
    post.method = "POST";
    post.url = TrimTrailingSlash(caps.endpoint) + "/ScanJobs";
    post.content_type = "text/xml";
    post.body = xml;
    post.connect_timeout_ms = 3000;
    post.receive_timeout_ms = 10000;

    auto postRes = send(post, stop);
    if (!postRes.ok) {
        sr.error = postRes.error;
        return sr;
    }
    if (postRes.status_code != 201 && postRes.status_code != 200) {
        if (postRes.status_code == 503) sr.error = "Scanner is busy (try again in a moment)";
        else sr.error = "ScanJobs rejected (HTTP " + std::to_string(postRes.status_code) + ")";
        return sr;
    }

    std::string jobUrl = ResolveUrl(caps.endpoint, postRes.location_header);
    if (jobUrl.empty()) {
        sr.error = "Missing ScanJob Location header";
        return sr;
    }

    auto deleteJob = [&]() {
        HttpRequest del;
        del.method = "DELETE";
        del.url = jobUrl;
        del.connect_timeout_ms = 1500;
        del.receive_timeout_ms = 2000;
        send(del, {});
    };

    const int maxPages = isAdf ? 50 : 1;
    for (int pageIdx = 0; pageIdx < maxPages; ++pageIdx) {
        if (stop.stop_requested()) {
            deleteJob();
            sr.error = "Cancelled";
            return sr;
        }
        if (onStatus) {
            std::string st = isPreview ? "Capturing preview..." : ("Scanning page " + std::to_string(pageIdx + 1) + "...");
            onStatus(st, 0.25f + 0.55f * (float)pageIdx / (float)std::max(1, maxPages));
        }

        HttpResponse docRes;
        bool gotPage = false;
        bool noMorePages = false;
        for (int attempt = 0; attempt < 30; ++attempt) {
            if (stop.stop_requested()) {
                deleteJob();
                sr.error = "Cancelled";
                return sr;
            }
            HttpRequest getDoc;
            getDoc.method = "GET";
            getDoc.url = TrimTrailingSlash(jobUrl) + "/NextDocument";
            getDoc.connect_timeout_ms = 4000;
            getDoc.receive_timeout_ms = 30000;
            getDoc.on_progress = [&](size_t rx, size_t total) {
                if (onStatus && total > 0) {
                    float f = 0.25f + 0.65f * std::clamp((float)rx / (float)total, 0.0f, 1.0f);
                    onStatus(isPreview ? "Receiving preview..." : "Receiving image...", f);
                }
            };
            docRes = send(getDoc, stop);
            if (!docRes.ok) {
                if (stop.stop_requested()) {
                    deleteJob();
                    sr.error = "Cancelled";
                    return sr;
                }
                break;
            }
            if (docRes.status_code == 200 && !docRes.body.empty()) {
                gotPage = true;
                break;
            }
            if (docRes.status_code == 404 || docRes.status_code == 410) {
                noMorePages = true;
                break;
            }
            if (docRes.status_code == 503) {
                std::this_thread::sleep_for(std::chrono::milliseconds(350));
                continue;
            }
            break;
        }

        if (noMorePages) {
            break;
        }
        if (!gotPage) {
            deleteJob();
            // A partial feeder pass cannot safely be paired with the other side.
            sr.error = docRes.ok ? ("Scanner returned HTTP " + std::to_string(docRes.status_code)) : docRes.error;
            return sr;
        }

        if (onStatus) onStatus("Decoding image...", 0.92f);
        wz::RgbaImage img;
        if (!wz::DecodeImageMemory(reinterpret_cast<const uint8_t*>(docRes.body.data()),
                                   docRes.body.size(), img, true)) {
            deleteJob();
            sr.error = "Failed to decode scanned JPEG";
            return sr;
        }
        sr.pages_scanned++;
        if (onPage) onPage(std::move(img), dpi, srcLabel);
    }

    sr.ok = (sr.pages_scanned > 0);
    if (!sr.ok && sr.error.empty()) sr.error = "No pages received from scanner";
    if (onStatus) onStatus(sr.ok ? "Done" : sr.error, sr.ok ? 1.0f : 0.0f);
    return sr;
}

}  // namespace hpc

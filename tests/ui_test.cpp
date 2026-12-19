#include "app.h"
#include "ui_kit.h"
#include "printer_discovery.h"
#include "printer_telemetry.h"
#include "spooler_control.h"
#include "scanner_engine.h"
#include "history_store.h"
#include "winzero/images.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void saveFrame(const wz::Canvas& c, const std::string& path) {
    wz::RgbaImage frame;
    frame.w = c.WidthPx();
    frame.h = c.HeightPx();
    frame.bgra.resize(size_t(frame.w) * frame.h * 4);
    for (int y = 0; y < frame.h; ++y) {
        auto* row = frame.bgra.data() + size_t(y) * frame.w * 4;
        std::memcpy(row, c.Scanline(y), size_t(frame.w) * 4);
        for (int x = 0; x < frame.w; ++x) row[x * 4 + 3] = 255;
    }
    std::vector<uint8_t> bytes;
    require(wz::EncodePngMemory(frame, bytes) && wz::WriteFileBytes(wz::Utf8ToWide(path), bytes.data(), bytes.size()), "save frame");
}
}

struct HPControlUiTest {
    HPControlApp app;
    wz::Canvas& c = app.GetCanvas();
    wz::UiContext& ui = app.GetUi();

    std::string prefix;
    int actions = 0;
    void paint(const std::string& shot = {}) {
        ui.HandleMouseLeave();
        c.Begin();
        ui.BeginFrame(c.WidthDip(), c.HeightDip());
        c.Clear(ui.GetTheme().bg);
        app.OnPaint(c, ui);
        c.End();
        if (!prefix.empty() && !shot.empty()) saveFrame(c,prefix+"-"+shot+".png");
    }

    // Locate only through WinZero's actual hit test. This also catches controls
    // hidden behind another action or clipped beyond the viewport.
    void action(const std::string& id, bool activate = true) {
        for (int attempt=0;attempt<2;++attempt) {
            paint();
            for (float y=7; y<c.HeightDip(); y+=13) for (float x=7; x<c.WidthDip(); x+=13) {
                ui.HandleMouseMove(x,y);
                if (hpc::ui::HoveredControl(ui)!=id) continue;
                ++actions;
                if (activate) {
                    require(ui.PointerDown(x,y) && ui.PointerUp(x,y),"pointer dispatch");
                    paint();
                }
                return;
            }
            app.SetScrollY(app.ScrollY()>0 ? 0 : 100000);
        }
        throw std::runtime_error("unreachable control: "+id);
    }

    void simulate() {
        hpc::PrinterInfo printer;
        printer.win_name="Office";
        printer.model="HP Color Laser MFP";
        printer.ip="192.0.2.1";
        printer.is_hp_or_samsung=true;
        app.printers_={printer};
        app.active_printer_idx_=0;
        app.scan_caps_.available=true;
        app.scan_caps_.engine="eSCL";
        app.scan_caps_.has_adf=true;
        app.telemetry_={};
        auto& tel=app.telemetry_;
        tel.online=true;
        tel.state_code="idle";
        tel.counters={775,294,481};
        tel.counters.has_data=true;
        for (auto [key,level] : {std::pair{"K",60},{"C",10},{"M",30},{"Y",90}}) {
            hpc::SupplyItem s;
            s.kind=hpc::SupplyKind::Toner;
            s.color_key=key;
            s.level_pct=level;
            s.is_warning=level<=15;
            tel.supplies.push_back(s);
        }
        tel.trays={{"Tray 1","iso_a4_210x297mm","","Ready"}};
        app.history_={{"2026-03-20 09:00","Office",775,60,10,30,90}};
        app.edited_settings_=app.print_settings_={};
        app.print_settings_.loaded=app.edited_settings_.loaded=true;
        app.scan_pages_.clear();
        app.active_scan_page_=-1;
        app.staged_files_.clear();
        app.jobs_.clear();
        app.scan_opts_={};
        app.qp_copies_=1;
    }

    void tools(const hpc::ScanPage& sample) {
        using Input=HPControlApp::Input;
        auto invoice=sample;
        wz::RgbaImage input;
        auto fixture=wz::ExeDir()/L"invoice.png";
        if (wz::DecodeImageFile(fixture,input,true)) invoice=hpc::MakePage(std::move(input),300,"Test");
        app.scan_pages_={invoice};
        app.active_scan_page_=0;
        app.duplex_={};
        app.back_pass_=false;
        app.passport_={};
        app.passport_sheet_.reset();
        app.side_=0;
        app.ocr_view_=0;
        app.eco_={};
        app.OpenTab(1);
        action("scan_mode_1");
        require(app.scan_view_==1,"duplex tab");
        paint("duplex-empty");
        action("duplex_scan",false);
        action("duplex_files",false);
        app.ReceivePages(Input::Front,{invoice,sample});
        require(app.back_pass_,"switch to backs");
        app.ReceivePages(Input::Back,{sample});
        paint("mismatch");
        require(!app.duplex_.Complete(),"mispaired stack");
        app.ReceivePages(Input::Back,{invoice});
        action("duplex_reverse");
        require(!app.duplex_.reverse && app.duplex_.Back(0)->image==sample.image,"change back order");
        action("pair_next");
        action("duplex_rotate");
        require(app.duplex_.pair==1 && app.duplex_.rotate,"pair preview");
        action("duplex_join",false);
        paint("duplex");
        action("scan_mode_2");
        paint("passport-empty");
        action("id_existing");
        action("id_full");
        action("id_next");
        require(app.side_==1,"second side");
        action("id_existing");
        action("id_turn");
        require(app.passport_[1].image->w==invoice.image->h,"rotate side");
        action("id_side_0");
        action("id_detect");
        require(app.scan_preview_valid_,"passport preview");
        bool handled=false;
        const auto& box=app.passport_[0].crop;
        float sx=app.scan_img_l_+box.crop_l*(app.scan_img_r_-app.scan_img_l_);
        float sy=app.scan_img_t_+box.crop_t*(app.scan_img_b_-app.scan_img_t_);
        auto initial=box.crop_l;
        app.HandleCropMouse(WM_LBUTTONDOWN,sx,sy,handled);
        app.HandleCropMouse(WM_MOUSEMOVE,sx+8,sy+8,handled);
        app.HandleCropMouse(WM_LBUTTONUP,sx+8,sy+8,handled);
        require(handled && box.crop_l>initial,"passport manual crop");
        paint("passport");
        app.passport_sheet_=std::make_shared<wz::RgbaImage>(hpc::ComposeA4(app.passport_,100));
        app.side_=2;
        paint("passport-sheet");
        action("id_pdf",false);
        action("id_print",false);
        action("scan_mode_3");
        paint("ocr-input");
        action("ocr_start",false);
        auto result=std::make_shared<hpc::RecognizedPage>();
        if (std::filesystem::exists(fixture))
            *result=hpc::Recognize(*invoice.image,hpc::OcrLanguage::Auto,hpc::Lang::Ru);
        else {
            result->text="Test";
            result->table={{"Name","Quantity"},{"Paper","12"}};
        }
        app.scan_pages_[0].ocr=result;
        paint("ocr-text");
        action("ocr_show_1");
        action("ocr_copy",false);
        action("ocr_pdf",false);
        action("ocr_csv",false);
        paint("ocr-table");
        action("tab_queue");
        action("print_mode_1");
        require(app.eco_view_,"eco view");
        paint("eco-empty");
        if (wz::DecodeImageFile(wz::ExeDir()/L"dark.png",input,true))
            app.eco_=hpc::Economize(std::make_shared<wz::RgbaImage>(std::move(input)));
        else app.eco_=hpc::Economize(sample.image);
        action("eco_paste",false);
        action("eco_print",false);
        action("eco_save",false);
        paint("eco");
        action("eco_clear");
        require(!app.eco_.output,"clear preview");
    }

    void interactions() {
        simulate();
        app.OpenTab(0);
        paint("fixture");
        require(app.OnBenchAction() && app.OnBenchAction(),"theme switch");
        action("dash_history");
        require(app.tab_==4 && app.device_view_==2,"history");
        action("tab_dash");
        action("dash_alert");
        require(app.tab_==4 && app.device_view_==1,"alert details");
        action("tab_settings");
        action("ps_color_1");
        action("ps_sz_1");
        action("ps_tog_sb");
        require(!app.edited_settings_.color && app.edited_settings_.paper_size==hpc::PaperSize::A5 &&
                app.edited_settings_.skip_blank_pages && app.settings_edited_,"edit print defaults");
        action("ps_revert");
        require(!app.settings_edited_ && app.edited_settings_.color && !app.edited_settings_.skip_blank_pages,"revert");
        action("print_view_1");
        action("ews_slp_2");
        require(app.ews_sleep_min_==30,"EWS sleep selection");
        action("ews_apply",false);
        action("ews_reboot",false);
        app.OnFiles({L"C:\\Test\\Результат проверки.pdf",L"C:\\Test\\Фото.png"});
        require(app.tab_==3 && app.staged_files_.size()==2,"drop files");
        app.jobs_={{17,"Очень длинное название документа для проверки печати.pdf","User","Paused",1,3,7,8192}};
        action("qp_inc");
        action("qp_color_1");
        action("qp_ori_1");
        require(app.qp_copies_==2 && !app.qp_color_ && app.qp_landscape_,"print options");
        paint("staged");
        action("qp_print",false);
        action("jp_17",false);
        action("jd_17",false);
        action("qp_clear");
        require(app.staged_files_.empty(),"remove staged files");
        const auto firstJob = app.jobs_.front();
        for (DWORD id=18;id<=48;++id) {
            auto copy=firstJob;
            copy.job_id=id;
            app.jobs_.push_back(std::move(copy));
        }
        paint();
        app.OnKeyDown(VK_END);
        require(app.ScrollY()>1500,"queue scroll");
        paint("queue-end");
        action("jp_48",false);
        action("jd_48",false);
        action("hdr_refresh",false);
        app.OnKeyDown(VK_HOME);
        require(app.ScrollY()==0,"queue home");
        app.animate_wheel_=true;
        app.wheel_lines_=3;
        app.ScrollWheel(-120,10.0);
        float at=app.ScrollY();
        require(at>0 && at<48 && app.wheel_active_,"wheel responds immediately");
        for (int tick=1;tick<=8;++tick) {
            app.AdvanceWheel(10.0+tick*.016);
            require(app.ScrollY()>=at && app.ScrollY()<=48,"wheel monotonic");
            at=app.ScrollY();
        }
        require(!app.wheel_active_ && at==48,"one wheel notch");
        app.ScrollWheel(-120,11);
        app.ScrollWheel(-240,11.02);
        app.AdvanceWheel(11.25);
        require(app.ScrollY()==192,"accumulated notches");
        app.ScrollWheel(-120,12);
        at=app.ScrollY();
        app.ScrollWheel(120,12.01);
        require(app.ScrollY()<at,"wheel reversal");
        at=app.ScrollY();
        app.ScrollWheel(-30,12.02);
        require(!app.wheel_active_ && app.ScrollY()==at+12,"precision wheel");
        app.animate_wheel_=false;
        app.ScrollWheel(120,13);
        require(!app.wheel_active_ && app.ScrollY()==at-36,"reduced motion");
        app.animate_wheel_=true;
        app.ScrollWheel(-2400,14);
        app.AdvanceWheel(14.4);
        app.jobs_.resize(1);
        paint();
        require(app.ScrollY()<=app.content_h_ && ui.HandleMouseMove(40,102) &&
                hpc::ui::HoveredControl(ui)=="tab_dash","content shrink");
        app.ScrollWheel(120,15);
        action("tab_scan");
        app.AdvanceWheel(16);
        require(!app.wheel_active_ && app.ScrollY()==0,"stop motion on navigation");
        require(app.content_h_<=c.HeightDip()+.01f,"scanner must fit");
        action("sc_src_1");
        action("sc_dpi_3");
        action("sc_ar1_2");
        require(app.scan_opts_.dpi==600 && app.scan_opts_.source==hpc::ScanSource::Platen &&
                app.scan_opts_.area_preset==hpc::ScanAreaPreset::A5,"scan options");
        action("sc_go",false);
        action("sc_prev",false);
        hpc::ScanPage page;
        wz::RgbaImage original;
        original.w=210;
        original.h=297;
        original.bgra.assign(210*297*4,255);
        for (int y=18; y<255; y+=15) for (int x=16; x<192; ++x)
            for (int k=0;k<3;++k) original.bgra[(y*210+x)*4+k]=115;
        page.original=std::make_shared<wz::RgbaImage>(std::move(original));
        app.RebuildPageImage(page);
        app.scan_pages_.assign(14,page);
        app.active_scan_page_=12;
        app.SetScrollY(0);
        action("sc_next_pg");
        require(app.active_scan_page_==13 && app.scan_preview_valid_,"last page");
        action("sc_rot_r");
        require(app.scan_pages_[13].image->w==297,"rotation");
        action("sc_reset_img");
        require(app.scan_pages_[13].image->w==210,"reset");
        action("sc_ar2_2");
        bool handled=false;
        float sx=app.scan_img_l_, sy=app.scan_img_t_;
        app.HandleCropMouse(WM_LBUTTONDOWN,sx,sy,handled);
        require(handled,"crop begin");
        app.HandleCropMouse(WM_MOUSEMOVE,sx+20,sy+22,handled);
        app.HandleCropMouse(WM_LBUTTONUP,sx+20,sy+22,handled);
        require(app.scan_opts_.crop_l>0 && app.scan_opts_.crop_t>0 && app.crop_drag_==HPControlApp::CropDrag::None,"crop");
        paint("pages");
        for (auto id : {"sc_exp_pdf","sc_exp_png","sc_exp_jpg","sc_exp_as","sc_exp_clip","sc_exp_print"}) action(id,false);
        action("sc_del_pg");
        require(app.active_scan_page_==12 && app.scan_pages_.size()==13,"remove page");
        tools(page);
        action("tab_app");
        app.jobs_.clear();
        action("app_language_1");
        require(app.lang_==hpc::Lang::En,"English");
        action("app_language_0");
        require(app.lang_==hpc::Lang::Ru,"Russian");
        app.printers_.clear();
        app.active_printer_idx_=-1;
        app.telemetry_={};
        app.OpenTab(0);
        paint("empty");
        action("dash_setup");
        require(app.tab_==4,"connect from empty state");
    }

    void live() {
        app.printers_ = hpc::DiscoverPrinters({});
        if (app.printers_.empty()) return;
        app.active_printer_idx_ = 0;
        const auto& p = app.printers_[0];
        app.telemetry_ = hpc::QueryDeviceTelemetry(p);
        app.scan_caps_ = hpc::ProbeScanner(p);
        app.telemetry_.proto_escl_ok = app.scan_caps_.engine == "eSCL";
        app.telemetry_.proto_wia_ok = app.scan_caps_.engine == "WIA";
        app.edited_settings_ = app.print_settings_ = hpc::ReadPrintSettings(p.win_name);
        app.history_ = hpc::LoadTonerHistory(hpc::DefaultHistoryCsvPath());
        auto& t = app.telemetry_;
        printf("Printer %s (%s), %zu supplies, %zu trays, %zu alerts, scanner %s\n",
               t.model.c_str(), t.state_code.c_str(), t.supplies.size(), t.trays.size(), t.alerts.size(), app.scan_caps_.engine.c_str());
        for (auto& s : t.supplies) s.is_warning = s.level_pct >= 0 && s.level_pct <= 15;
    }

    void run(int argc, char** argv) {
        require(c.Init(), "canvas");
        app.services_started_ = true;
        app.hotkey_ok_ = true;
        app.printer_art_ = hpc::ui::LoadPrinterArt();
        require(!app.printer_art_.Empty(),"art");
        if (argc > 1 && std::string(argv[1]) == "--live") live();
        else simulate();
        app.scan_folder_ = L"C:\\Users\\User\\Pictures\\HPControl Scans";
        std::string dest=argc>2 ? argv[2] : "";
        if (argc>2 && std::string(argv[1])=="--readme") {
            // Documentation uses the normal renderer with synthetic data only.
            app.lang_=hpc::Lang::En;
            app.printers_[0].model="HP Color Laser MFP 179fnw";
            app.telemetry_.counters.color=app.telemetry_.counters.mono=-1;
            app.telemetry_.counters.total=1248;
            for (auto& s:app.telemetry_.supplies)
                s.level_pct=s.color_key=="C"?12:s.color_key=="M"?61:s.color_key=="Y"?87:48;
            app.telemetry_.ews_url="https://192.0.2.1/";
            prefix=dest;
            require(c.Resize(1425,925,1.25f),"documentation canvas");
            app.SetTheme(hpc::ui::Palette(true));
            app.OpenTab(0);
            paint("overview");
            app.SetTheme(hpc::ui::Palette(false));
            require(c.Resize(1125,210,1.25f),"shortcut canvas");
            c.Begin(); ui.BeginFrame(c.WidthDip(),c.HeightDip()); c.Clear(ui.GetTheme().bg);
            app.PaintShortcut(c,ui,16,15,868);
            c.End();
            saveFrame(c,prefix+"-shortcut.png");
            return;
        }
        for (int i = 0; i < 3; ++i) {
            require(c.Resize(i==1 ? 880 : 1140, i==1 ? 540 : 740, 1), "resize");
            app.SetTheme(i ? hpc::ui::Palette(false) : hpc::ui::Palette(true));
            if (!dest.empty()) prefix=dest+(i==1?"-small":i==2?"-light":"");
            for (int tab = 0; tab < 6; ++tab) {
                app.OpenTab(tab);
                const auto name = std::to_string(tab);
                paint(name);
                app.SetScrollY(10000);
                if (app.ScrollY() > 0) paint(name+"-end");
            }
            app.OpenTab(4);
            app.device_view_=1;
            paint("details");
            app.device_view_=2;
            paint("history");
            app.OpenTab(2);
            app.settings_view_=1;
            paint("maintenance");
        }
        for (int i=0;i<3;++i) {
            app.SetTheme(hpc::ui::Palette(i!=1));
            if (!dest.empty()) prefix=dest+(i==1?"-small":i==2?"-dpi":"");
            float scale=i==2?1.5f:1;
            require(c.Resize(int((i==1?880:1140)*scale),int((i==1?540:740)*scale),scale),"interaction resize");
            interactions();
        }
        printf("UI checks passed (%d control interactions/visibility checks)\n",actions);
    }
};

int TestWindowFrames();
int TestDocumentWorkflow(bool print);
int TestHotkeys();

int main(int argc, char** argv) {
    if (argc>1 && std::string(argv[1])=="--window") return TestWindowFrames();
    if (argc==2 && std::string(argv[1])=="--hotkeys") return TestHotkeys();
    if (argc==2 && (std::string(argv[1])=="--workflow" || std::string(argv[1])=="--virtual-print"))
        return TestDocumentWorkflow(std::string(argv[1])=="--virtual-print");
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int status = 0;
    try {
        HPControlUiTest{}.run(argc, argv);
    } catch (const std::exception& e) {
        fprintf(stderr, "%s\n", e.what());
        status = 1;
    }
    CoUninitialize();
    return status;
}

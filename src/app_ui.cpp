#include "app.h"
#include "ui_kit.h"
#include "quick_print.h"
#include "winzero/dialogs.h"
#include "winzero/images.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace hpc::ui;

namespace {
struct Tab {
    const char* id;
    const char* ru;
    const char* en;
    wchar_t icon;
};
constexpr Tab tabs[] = {
    {"tab_dash", "Обзор", "Overview", glyph::Home},
    {"tab_scan", "Сканирование", "Scan", glyph::Scan},
    {"tab_settings", "Настройки печати", "Print settings", glyph::Tune},
    {"tab_queue", "Печать и очередь", "Print & queue", glyph::Printer},
    {"tab_device", "Устройства", "Devices", glyph::Devices},
    {"tab_app", "Приложение", "Preferences", glyph::Settings}
};

std::string UpdatedAt(double ms) {
    ULARGE_INTEGER ticks{};
    ticks.QuadPart = static_cast<ULONGLONG>(ms * 10000) + 116444736000000000ULL;
    FILETIME utc{ticks.LowPart, ticks.HighPart}, local{};
    SYSTEMTIME time{};
    if (!FileTimeToLocalFileTime(&utc, &local) || !FileTimeToSystemTime(&local, &time)) return {};
    char buf[12];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", time.wHour, time.wMinute, time.wSecond);
    return buf;
}

struct ScrollTrack {
    float start, end, size, pos, range;
    ScrollTrack(float top, float height, float total, float scroll) {
        start = top + 5;
        end = height - 8;
        range = std::max(0.f, total - height);
        size = std::max(40.f, (end-start)*(height-top)/std::max(1.f,total-top));
        pos = start + (end-start-size)*scroll/std::max(1.f,range);
    }
};

// A cut-paper motif along the right edge, leaving the text on a quiet background.
void Banner(View& v, float x, float y, float w, float h) {
    auto& c = v.c;
    const bool dark = v.t.is_dark;
    if (v.t.border == v.t.text) { v.panel(x,y,w,h); return; }
    c.FillRoundRect(x, y, x+w, y+h, 18, dark ? 0x1b253b : 0xe9f1ff);
    const float r = x+w;
    const float span = std::min(w*.59f, 600.f);
    const float start = r-span;
    // The clipping bounds follow the two rounded corners on the right.
    for (int i = 0; i < 128; ++i) {
        const float u = i/128.f;
        const float l = std::round((start+u*span)*c.Scale())/c.Scale();
        const float edge = std::round((start+(i+1)*span/128)*c.Scale())/c.Scale();
        c.PushClip(l, y, edge, y+h);
        c.FillRoundRect(x, y, r, y+h, 18, dark ? 0x325fc4 : 0x9abff9, .84f*u*u*(3-2*u));
        c.PopClip();
    }
    c.PushClip(start, y+1, r-1, y+h-1);
    for (int strand = 0; strand < 24; ++strand) {
        const float k = strand / 23.f;
        float px = start, py = y + h*.6f;
        for (int step=1; step<=64; ++step) {
            float u = step/64.f;
            const float xx = start+u*(span-1);
            const float yy = y + h*(.53f + k*.20f + (.13f+.16f*u)*std::sin(7.7f*u-1.6f*k+.75f) - .27f*u);
            float fade = std::clamp((u-.17f)*3.f,0.f,1.f);
            c.Line(px,py,xx,yy,.85f, dark ? 0x9fc8ff : 0x4983df, .25f*fade);
            px=xx;
            py=yy;
        }
    }
    c.PopClip();
    c.StrokeRoundRect(x, y, x+w, y+h, 18, 1, dark ? 0x5376b5 : 0x8db0df, .38f);
}

void TonerMeter(View& v, float x, float y, float w, float h, const hpc::SupplyItem& item, hpc::Lang lang) {
    const auto& t = v.t;
    auto& c = v.c;
    v.panel(x,y,w,h);
    Color color = TonerColor(item.color_key,t);
    const bool compact = w < 185;
    const float pad = compact ? 13.f : 19.f;
    float gx = x+pad, gy = y+20;
    float gw = compact ? 33.f : 42.f, gh = h-40;
    const float radius = gw*.3f;
    c.FillRoundRect(gx,gy,gx+gw,gy+gh,radius,color,t.is_dark ? .14f : .16f);
    c.StrokeRoundRect(gx,gy,gx+gw,gy+gh,radius,1,color,.3f);
    if (item.level_pct > 0) {
        float fy = gy + gh*(1-std::min(1.f,item.level_pct/100.f));
        c.PushClip(gx, fy, gx+gw, gy+gh);
        c.FillRoundRect(gx,gy,gx+gw,gy+gh,radius,color);
        c.FillRect(gx+1,fy,gx+gw-1,fy+2,0xffffff,.38f);
        c.PopClip();
    }
    for (int tick = 1; tick <= 9; ++tick) {
        float ty = gy + tick*gh/10;
        float len = tick == 5 ? 10.f : 5.f;
        c.Line(gx+6,ty,gx+6+len,ty,1.35f,t.is_dark ? 0xffffff : 0x172645, tick == 5 ? .65f : .38f);
    }
    float tx = gx+gw+(compact ? 11 : 17), tw = x+w-pad-tx;
    auto label = TonerName(item,lang);
    v.text(label, tx, y+29, tw, compact ? 13.f : 14.f, t.text2, Medium);
    v.text(Count(item.level_pct,"%"), tx, y+h*.5f, tw+3, compact ? 27.f : 31.f, t.text, Medium);
    std::string meta;
    Color fg = t.muted;
    if (item.is_warning || item.is_critical) {
        fg = item.is_critical ? t.danger : t.warning;
        meta = item.level_pct == 0 ? hpc::Tr(lang,"Пусто","Empty") : hpc::Tr(lang,"Мало","Low");
        v.icon(glyph::Warn,tx+7,y+h-27,14,fg);
        tx+=21;
        tw-=21;
    } else if (item.level_pct < 0) meta = hpc::Tr(lang,"Нет данных","No data");
    else if (item.est_pages_remaining > 0) meta = "≈ " + Count(item.est_pages_remaining,hpc::Tr(lang," стр."," pages"));
    else if (item.pages_printed >= 0) meta = Count(item.pages_printed,hpc::Tr(lang," стр."," pages"));
    else if (!item.model_code.empty()) meta = item.model_code;
    else meta = hpc::Tr(lang,"В норме","Normal");
    v.text(meta,tx,y+h-27,tw,12.5f,fg);
}

bool TonerAlert(const std::string& msg) {
    auto s = wz::ToLowerAscii(msg);
    return s == "toner-low-report" || s == "toner-low" ||
           (s.find("time to order") != std::string::npos && s.find("toner") != std::string::npos);
}

std::string LowSupplyMessage(const hpc::SupplyItem& item, hpc::Lang lang) {
    const bool ink = item.kind == hpc::SupplyKind::Ink;
    if (item.level_pct <= 0) {
        return TonerName(item,lang) + (item.level_pct == 0 ? hpc::Tr(lang," · Картридж пуст"," · Empty cartridge")
                                                          : hpc::Tr(lang," · Проверьте картридж"," · Check cartridge"));
    }
    if (lang == hpc::Lang::En)
        return TonerName(item,lang) + (ink ? " ink" : " toner") + " at " + Count(item.level_pct,"%") + ". Order a replacement cartridge.";
    const char* color = item.color_key == "C" ? (ink ? "голубых " : "голубого ") :
                        item.color_key == "M" ? (ink ? "пурпурных " : "пурпурного ") :
                        item.color_key == "Y" ? (ink ? "жёлтых " : "жёлтого ") :
                        item.color_key == "K" ? (ink ? "чёрных " : "чёрного ") : "";
    return "Осталось " + Count(item.level_pct,"% ") + color + (ink ? "чернил." : "тонера.") + " Пора заказать картридж.";
}
}  // namespace

void HPControlApp::OpenTab(int tab) {
    RecordShortcut(false);
    StopWheel();
    GetUi().HandleMouseLeave();
    tab_ = tab;
    if (tab==1) ChangeScanView(0);
    if (tab==3) eco_view_=false;
    if (tab == 4) device_view_ = 0;
    if (tab == 2) settings_view_ = 0;
    SetScrollY(0);
    if (tab == 5 && IsAfterFirstFrame()) stats_ = wz::GetResourceStats();
    Invalidate();
}

void HPControlApp::FinishPage(float height) {
    content_h_ = height + kHeaderH + kPagePad;
    SetContentHeight(content_h_);
    if (wheel_active_ && ScrollY() >= content_h_ - GetCanvas().HeightDip() && wheel_target_ >= ScrollY())
        StopWheel();
}

void HPControlApp::ReadWheelPreferences() {
    BOOL enabled = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0);
    animate_wheel_ = enabled != FALSE;
    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&wheel_lines_,0);
    if (!animate_wheel_) StopWheel();
}

void HPControlApp::StopWheel() {
    if (wheel_active_ && Handle()) KillTimer(Handle(),kScrollTimerId);
    wheel_active_=false;
}

void HPControlApp::ScrollWheel(int delta, double now) {
    if (!delta || !wheel_lines_) return;
    const float height=GetCanvas().HeightDip();
    const float limit=std::max(0.f,content_h_-height);
    if (limit<=0) return;
    const float page=std::max(1.f,height-kHeaderH-32);
    const float step=wheel_lines_==WHEEL_PAGESCROLL ? page : std::min(page,wheel_lines_*16.f);
    const float distance=-delta*step/WHEEL_DELTA;
    // Trackpad deltas are already paced by the device. Discard outstanding
    // travel immediately on reversal instead of fighting the user's input.
    bool smooth=animate_wheel_ && delta%WHEEL_DELTA==0;
    bool continuing=smooth && wheel_active_ && (wheel_target_-ScrollY())*distance>0;
    wheel_from_=ScrollY();
    wheel_target_=std::clamp((continuing ? wheel_target_ : wheel_from_)+distance,0.f,limit);
    if (wheel_target_==wheel_from_) { StopWheel(); return; }
    GetUi().HandleMouseLeave();
    if (!smooth || (!wheel_active_ && Handle() && !SetTimer(Handle(),kScrollTimerId,USER_TIMER_MINIMUM,nullptr))) {
        StopWheel();
        SetScrollY(wheel_target_);
        Invalidate();
        return;
    }
    wheel_active_=true;
    wheel_start_=now-.008;
    AdvanceWheel(now);
}

void HPControlApp::AdvanceWheel(double now) {
    if (!wheel_active_) return;
    const float remaining=std::clamp(1.f-static_cast<float>((now-wheel_start_)/.12),0.f,1.f);
    float position=wheel_target_+(wheel_from_-wheel_target_)*remaining*remaining*remaining;
    float scale=GetCanvas().Scale();
    if (std::abs(position-wheel_target_)*scale < .5f) {
        position=wheel_target_;
        StopWheel();
    } else {
        position=std::round(position*scale)/scale;
    }
    const float previous=ScrollY();
    SetScrollY(position);
    if (ScrollY()!=previous) Invalidate();
}

bool HPControlApp::HandleScrollbar(UINT msg, LPARAM lp) {
    if (msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE) dragging_scroll_ = false;
    if (msg != WM_LBUTTONDOWN && msg != WM_LBUTTONUP && msg != WM_MOUSEMOVE) return false;
    const float x = static_cast<short>(LOWORD(lp)) / DpiScale();
    const float y = static_cast<short>(HIWORD(lp)) / DpiScale();
    const auto& c = GetCanvas();
    ScrollTrack track(kHeaderH,c.HeightDip(),content_h_,ScrollY());
    if (msg == WM_LBUTTONDOWN && x >= c.WidthDip()-14 && y >= kHeaderH && track.range > 0) {
        scroll_grab_ = (y >= track.pos && y < track.pos+track.size) ? y-track.pos : track.size*.5f;
        dragging_scroll_ = true;
        GetUi().HandleMouseLeave();
        SetCapture(Handle());
    }
    if (!dragging_scroll_) return false;
    SetScrollY(track.range * (y - track.start - scroll_grab_) / std::max(1.f, track.end-track.start-track.size));
    if (msg == WM_LBUTTONUP) {
        dragging_scroll_ = false;
        if (GetCapture() == Handle()) ReleaseCapture();
    }
    Invalidate();
    return true;
}

void HPControlApp::OnPaint(wz::Canvas& c, wz::UiContext& ui) {
    const float w = c.WidthDip(), h = c.HeightDip();
    if (!IsAfterFirstFrame() && ui.GetTheme().border != ui.GetTheme().text) {
        ui.SetTheme(Palette(ui.GetTheme().is_dark));
        c.Clear(ui.GetTheme().bg);
    }
    sidebar_w_ = w < 1000 ? 198.f : 218.f;
    const float pad = w < 1000 ? 19.f : 30.f;
    const float mw = std::min(1230.f, w-sidebar_w_-2*pad);
    const float x = std::round((w+sidebar_w_-mw)*.5f);
    if (tab_ != 4 && manual_ip_edit_) Edits().SetVisible(manual_ip_edit_,false);
    if (tab_ != 5 && shortcut_edit_) Edits().SetVisible(shortcut_edit_,false);
    if ((tab_!=1 || scan_view_!=3) && ocr_name_edit_) Edits().SetVisible(ocr_name_edit_,false);
    if (tab_ != 2 && ews_user_edit_) {
        Edits().SetVisible(ews_user_edit_,false);
        Edits().SetVisible(ews_pass_edit_,false);
    }
    // A shorter queue or a resized window can clamp the scroll offset during
    // layout. Rebuild the bitmap and hit regions before presenting that frame.
    for (int pass=0; pass<2; ++pass) {
        if (pass) {
            ui.BeginFrame(w,h);
            c.Clear(ui.GetTheme().bg);
        }
        PaintSidebar(c,ui,h);
        const float offset=ScrollY();
        const float y=kHeaderH-offset;
        scan_preview_valid_=false;
        c.PushClip(sidebar_w_,kHeaderH,w,h);
        switch (tab_) {
        case 0: PaintDashboard(c,ui,x,y,mw); break;
        case 1:
            if (scan_view_==1) PaintDuplex(c,ui,x,y,mw,h-kHeaderH-kPagePad);
            else if (scan_view_==2) PaintPassport(c,ui,x,y,mw,h-kHeaderH-kPagePad);
            else if (scan_view_==3) PaintOcr(c,ui,x,y,mw,h-kHeaderH-kPagePad);
            else PaintScanTab(c,ui,x,y,mw,h-kHeaderH-kPagePad);
            break;
        case 2: PaintSettingsTab(c,ui,x,y,mw); break;
        case 3:
            if (eco_view_) PaintEconomy(c,ui,x,y,mw,h-kHeaderH-kPagePad);
            else PaintQueueTab(c,ui,x,y,mw);
            break;
        case 4: PaintDeviceTab(c,ui,x,y,mw); break;
        case 5: PaintAppTab(c,ui,x,y,mw); break;
        }
        c.PopClip();
        if (ScrollY()==offset) break;
    }
    // DirectWrite's bitmap target can paint glyphs outside the GDI clip while scrolling.
    c.FillRect(sidebar_w_,0,w,kHeaderH,ui.GetTheme().bg);
    PaintHeader(c,ui,x,mw);
    if (content_h_ > h) {
        ScrollTrack track(kHeaderH,h,content_h_,ScrollY());
        c.FillRoundRect(w-9,track.pos,w-4,track.pos+track.size,2.5f,ui.GetTheme().muted,dragging_scroll_ ? .9f : .48f);
    }
}

void HPControlApp::PaintHeader(wz::Canvas& c, wz::UiContext& ui, float x, float w) {
    View v(c,ui);
    const auto& t = v.t;
    const auto& tab = tabs[tab_];
    const float cy = 40, end = x+w;
    const bool compact=w<735;
    v.text(T(tab.ru,tab.en),x,cy,w*.51f,compact && (tab_==1 || tab_==3)?22.f:26.f,t.text,Medium);
    theme_btn_cx_ = end-19;
    theme_btn_cy_ = cy;
    const bool busy = telemetry_busy_ || discovery_busy_;
    std::string info;
    if (busy) info = T("Обновление…","Refreshing…");
    else if (tab_ != 0 && ActivePrinter()) info = ActivePrinter()->model.empty() ? ActivePrinter()->win_name : ActivePrinter()->model;
    else if (telemetry_.last_updated_utc_ms > 0) info = T("Обновлено в ","Updated at ") + UpdatedAt(telemetry_.last_updated_utc_ms);
    if (tab_==1) {
        float width=std::min(w-(compact?276:310),455.f);
        v.segments("scan_mode_",end-98-width,cy-20,width,
                   {T("Сканер","Scanner"),T("Две стороны","Two sides"),T("Паспорт","ID copy"),"OCR"},
                   scan_view_,[this](int i){ChangeScanView(i);},40);
    } else if (tab_==3) {
        float width=std::min(w-320,367.f);
        v.segments("print_mode_",end-98-width,cy-20,width,
                   {T("Очередь","Queue"),T("Экономная печать","Economy print")},
                   eco_view_?1:0,[this](int i){
                       eco_view_=i==1;
                       StopWheel(); SetScrollY(0);
                       if (eco_view_ && !eco_.output && staged_files_.size()==1)
                           LoadImages(Input::Economy,staged_files_);
                       Invalidate();
                   },40);
    } else v.text(info,x+w*.49f,cy,w*.51f-105,13,t.muted,Normal,Align::Right);
    v.tool("hdr_refresh",T("Обновить (F5)","Refresh (F5)"),end-84,cy-19,38,glyph::Refresh,[this]{ RefreshCurrent(); });
    c.FillRect(end-42,cy-10,end-41,cy+10,v.rule);
    v.tool("hdr_theme",t.is_dark ? T("Светлая тема","Light theme") : T("Тёмная тема","Dark theme"),
           end-38,cy-19,38,t.is_dark ? glyph::Light : glyph::Dark,[this]{ OnCommand(kCmdToggleTheme); });
}

void HPControlApp::PaintSidebar(wz::Canvas& c, wz::UiContext& ui, float h) {
    View v(c,ui);
    const auto& t = v.t;
    const float w = sidebar_w_;
    c.FillRect(0,0,w,h,t.surface);
    c.FillRect(w-1,0,w,h,v.rule);
    c.FillRoundRect(22,22,58,58,11,v.blue);
    v.icon(glyph::Printer,40,40,22,0xffffff);
    v.text("HPControl",69,39,w-78,20,t.text,Bold);

    auto item = [&](int i, float y) {
        const auto& tab = tabs[i];
        const bool active = tab_ == i;
        const bool hover = HoveredControl(ui)==tab.id;
        bool showJobs = i == 3 && !jobs_.empty();
        const char* title = showJobs && w < 210 ? T("Очередь","Queue") : T(tab.ru,tab.en);
        if (active || hover) c.FillRoundRect(13,y,w-13,y+44,10,active ? t.accent_bg : t.surface_hover);
        Color color = active ? t.accent : hover ? t.text : t.text2;
        v.icon(tab.icon,36,y+22,18,color);
        v.text(title,55,y+22,w-72-(showJobs ? 25 : 0),w>210 ? 14.f : 13.5f,color,active ? Medium : Normal);
        if (showJobs) {
            c.FillRoundRect(w-42,y+12,w-19,y+32,7,v.blue);
            v.text(jobs_.size()>99 ? "99+" : std::to_string(jobs_.size()),w-42,y+22,23,11,0xffffff,Medium,Align::Center);
        }
        v.radio(tab.id,title,13,y,w-26,44,active,[this,i]{ OpenTab(i); });
    };
    item(0,80);
    item(1,130);
    item(3,180);
    v.line(23,244,w-46);
    item(2,265);
    item(4,315);
    if (h >= 520) {
        const float y = h-151;
        c.FillRoundRect(15,y,w-15,y+69,12,HoveredControl(ui)=="hdr_scan" ? t.surface_hover : t.surface2);
        v.icon(glyph::Scan,37,y+34,19,t.accent);
        auto label = T("Быстрый скан","Quick scan");
        v.text(label,56,y+23,w-75,13.5f,t.text,Medium);
        v.text(hotkey_ok_ ? shortcut_ : T("Открыть сканер","Open scanner"),56,y+45,w-75,12,t.muted);
        v.hit("hdr_scan",label,15,y,w-30,69,[this]{ OnCommand(kCmdQuickScan); });
    }
    v.line(23,h-67,w-46);
    item(5,h-56);
}

void HPControlApp::ChoosePrintFile(bool printNow) {
    auto r = wz::ChoosePath(Handle(),wz::DialogKind::Open,wz::Utf8ToWide(T("Файл для печати","File to print")));
    if (r.Cancelled() || r.path.empty()) return;
    if (printNow) PrintFilesAsync({r.path.wstring()});
    else {
        staged_files_ = {r.path.wstring()};
        Invalidate();
    }
}

void HPControlApp::PrintColorTest() {
    const auto* p = ActivePrinter();
    if (!p) return;
    StartWorker([this,name=p->win_name](std::stop_token) {
        std::string err;
        bool ok = hpc::PrintCmykTestSheet(name,err);
        PostToUi([this,ok,err] {
            ShowToast(ok ? T("Тестовая страница CMYK отправлена","CMYK test sheet sent") : err);
            RefreshJobsAsync();
        });
    });
}

void HPControlApp::PaintDashboard(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w) {
    View v(c,ui);
    const auto& t = v.t;
    const auto* p = ActivePrinter();
    const auto& tel = telemetry_;
    const float top = y;
    const bool narrow = w < 760;
    const bool loading = (!p && (!services_started_ || discovery_busy_) && tel.model.empty()) ||
                         (telemetry_busy_ && !tel.last_updated_utc_ms);
    const bool ready = tel.online && (tel.state_code=="idle" ||
        (tel.state_code=="warning" && !tel.lcd_lines.empty() &&
         wz::ToLowerAscii(tel.lcd_lines.front()).starts_with("printer is ready to print") &&
         std::all_of(tel.alerts.begin(),tel.alerts.end(),TonerAlert)));
    const bool warning = tel.state_code == "warning";
    const bool error = tel.state_code == "error";
    const bool windowsOnly = p && p->ip.empty() && !p->is_offline && !tel.online;

    const float hh = narrow ? 190.f : 214.f;
    const float left = x + (narrow ? 22 : 30);
    Banner(v,x,y,w,hh);
    float artH = hh - 22;
    float artW = artH*520/420;
    float artX = x+w-artW-std::clamp(w*.067f,24.f,100.f);
    if (!printer_art_.Empty() && (!p || p->is_hp_or_samsung)) {
        int pw = (int)std::round(artW*c.Scale());
        int ph = (int)std::round(artH*c.Scale());
        if (scaled_art_.w != pw || scaled_art_.h != ph) scaled_art_ = wz::ResizeBgra(printer_art_,pw,ph);
        c.DrawImage(scaled_art_,artX,y+12,artX+artW,y+12+artH);
    } else if (p && !p->is_hp_or_samsung) {
        v.icon(glyph::Printer,artX+artW*.5f,y+hh/2,80,t.text2);
    }
    const float textW = artX-left-4;
    std::string status = loading ? T("Подключение…","Connecting…")
                       : ready ? T("Готов к печати","Ready to print")
                       : !p ? T("Нет устройства","No device")
                       : windowsOnly ? (p->spooler_status ? hpc::TranslateSpoolerStatus(p->spooler_status,lang_)
                                                          : T("Очередь Windows","Windows queue"))
                       : hpc::LocalizeStateCode(tel.state_code,lang_);
    Color fg = ready ? t.success : error ? t.danger : warning ? t.warning : t.accent;
    Color bg = ready ? t.success_bg : error ? t.danger_bg : warning ? t.warning_bg : t.accent_bg;
    const float cy = y+hh*.20f;
    const float badgeW = std::min(textW,c.MeasureTextWidthUtf8(status,13,true)+33);
    c.FillRoundRect(left,cy-14,left+badgeW,cy+14,14,bg);
    c.FillCircle(left+15,cy,4,fg);
    v.text(status,left+27,cy,badgeW-31,13,fg,Medium);
    if (p && !p->ip.empty()) {
        v.icon(glyph::Network,left+badgeW+26,cy,16,t.text2);
        v.text(p->ip,left+badgeW+42,cy,textW-badgeW-42,13.5f,t.text2);
    }
    std::string model = p ? (tel.model.empty() ? (p->model.empty() ? p->win_name : p->model) : tel.model)
                          : loading ? T("Поиск принтеров…","Finding printers…") : T("Принтер не найден","No printer found");
    v.text(model,left,y+hh*.435f,textW,narrow ? 23.f : 28.f,t.text,Medium);

    float ay = y+hh- (narrow ? 63 : 73);
    if (p) {
        v.button("dash_scan",T("Сканировать","Scan"),left,ay,151,42,
                 [this]{ OnCommand(kCmdQuickScan); },Kind::Primary,glyph::Scan);
        v.button("dash_print",T("Печать файла","Print file"),left+161,ay,155,42,
                 [this]{ ChoosePrintFile(true); },Kind::Regular,glyph::PrintFile);
        if (!tel.ews_url.empty()) {
            v.tool("dash_ews",T("Веб-интерфейс принтера","Printer web interface"),left+326,ay,42,
                   glyph::Launch,[url=tel.ews_url]{ wz::OpenUrl(url); },Kind::Regular);
        }
        if (textW >= 429)
            v.tool("dash_settings",T("Настройки печати","Print settings"),left+378,ay,42,
                   glyph::Tune,[this]{ OpenTab(2); },Kind::Regular);
    } else if (loading) {
        v.text(T("Проверяем устройства Windows и локальную сеть","Checking Windows devices and the local network"),
               left,ay+21,textW,14,t.text2);
    } else {
        v.button("dash_setup",T("Указать IP принтера","Enter printer IP"),left,ay,198,42,
                 [this]{ OpenTab(4); },Kind::Primary,glyph::Add);
        v.button("dash_retry",T("Повторить","Try again"),left+208,ay,130,42,
                 [this]{ StartDiscoveryAndRefresh(); },Kind::Regular,glyph::Refresh);
    }
    y += hh;

    std::vector<const hpc::SupplyItem*> toners, other;
    for (const auto& item : tel.supplies) {
        bool cartridge = item.kind == hpc::SupplyKind::Toner || item.kind == hpc::SupplyKind::Ink;
        (cartridge ? toners : other).push_back(&item);
    }
    std::stable_sort(toners.begin(),toners.end(),[](auto* a, auto* b) {
        constexpr std::string_view order = "CMYK";
        auto rank = [&](const auto* item) { return item->color_key.empty() ? order.npos : order.find(item->color_key); };
        return rank(a) < rank(b);
    });
    const bool ink = !toners.empty() && toners.front()->kind == hpc::SupplyKind::Ink;
    v.text(ink ? T("Уровень чернил","Ink levels") : T("Уровень тонера","Toner levels"),x,y+36,w-310,19,t.text,Medium);
    if (p) v.button("dash_cmyk",T("Тест CMYK","CMYK test"),x+w-290,y+19,122,34,
                    [this]{PrintColorTest();},Kind::Link,glyph::Palette);
    v.button("dash_history",T("История расхода","Usage history"),x+w-164,y+19,164,34,
             [this]{ OpenTab(4); device_view_ = 2; },Kind::Link,glyph::History);
    y += 65;
    constexpr float gap = 14;
    if (toners.empty()) {
        v.panel(x,y,w,103);
        v.icon(loading ? glyph::Clock : glyph::Info,x+33,y+51,22,t.muted);
        v.text(loading ? T("Получаем данные картриджей…","Reading cartridge levels…")
                       : T("Уровни картриджей недоступны","Cartridge levels unavailable"),
               x+57,y+39,w-80,15,t.text,Medium);
        v.text(loading ? T("Показания появятся после ответа принтера.","Levels will appear when the printer responds.")
                       : windowsOnly ? T("Выберите сетевой принтер в разделе «Устройства».","Select a network printer in Devices.")
                       : T("Проверьте питание и подключение принтера.","Check the printer power and connection."),
               x+57,y+65,w-80,13.5f,t.muted);
        y+=103;
    } else {
        int cols = std::min(4,(int)toners.size());
        const float cw = (w-gap*(cols-1))/cols;
        const float ch = narrow ? 118.f : 132.f;
        for (int i=0; i<(int)toners.size(); ++i)
            TonerMeter(v,x+i%cols*(cw+gap),y+i/cols*(ch+gap),cw,ch,*toners[i],lang_);
        y+=((toners.size()+cols-1)/cols)*(ch+gap)-gap;
    }

    auto low = std::find_if(toners.begin(),toners.end(),[](auto* s){return s->is_warning || s->is_critical;});
    auto alert = std::find_if(tel.alerts.begin(),tel.alerts.end(),[](auto& s){return !TonerAlert(s);});
    if (p && (low != toners.end() || warning || error || !tel.alerts.empty() || (!tel.online && !loading && !windowsOnly))) {
        y+=gap;
        bool critical = error || (low != toners.end() && (*low)->is_critical);
        const Color tone = critical ? t.danger : t.warning;
        std::string message;
        if (alert != tel.alerts.end()) message = *alert;
        else if (!tel.online) message = T("Нет связи с принтером. Проверьте подключение.","Printer unreachable. Check the connection.");
        else if (error) message = T("Принтер сообщает об ошибке","Printer error");
        else if (low != toners.end()) message = LowSupplyMessage(**low,lang_);
        else message = tel.alerts.empty() ? T("Проверьте сообщения принтера","Check printer messages")
                                            : T("Заканчивается тонер","Toner is running low");
        c.FillRoundRect(x,y,x+w,y+54,12,critical ? t.danger_bg : t.warning_bg);
        c.StrokeRoundRect(x,y,x+w,y+54,12,1,tone,HoveredControl(ui)=="dash_alert" ? .65f : .22f);
        v.icon(glyph::Warn,x+26,y+27,18,tone);
        v.text(message,x+48,y+27,w-188,14,tone,Medium);
        v.text(T("Подробнее","Details"),x+w-136,y+27,92,13,tone,Medium,Align::Right);
        v.icon(glyph::Arrow,x+w-24,y+27,13,tone);
        v.hit("dash_alert",message,x,y,w,54,[this]{ OpenTab(4); device_view_ = 1; });
        y+=54;
    }

    y+=22;
    const auto& n = tel.counters;
    const auto& trays = tel.trays;
    const bool extraCounts = n.color >= 0 || n.mono >= 0 || n.copy_total >= 0 || n.scan_total >= 0;
    float sh = 135 + 28 * (int)std::max<size_t>(trays.empty() ? 0 : trays.size()-1,extraCounts ? 1 : 0);
    const float sw = w/3;
    v.panel(x,y,w,sh);
    for (int i=1;i<=2;++i) c.FillRect(x+i*sw,y+21,x+i*sw+1,y+sh-21,v.rule);
    auto stat = [&](int col, wchar_t symbol, const char* title, std::string value, const std::string& note) {
        const float px = x+col*sw+(narrow ? 16 : 23);
        const float width = sw-(narrow ? 32 : 46);
        v.icon(symbol,px+9,y+29,18,t.muted);
        v.text(title,px+28,y+29,width-28,14,t.text2,Medium);
        v.text(value,px,y+69,width,25,t.text,Medium);
        v.text(note,px,y+105,width,13,t.muted);
    };
    stat(0,glyph::Paper,T("Бумага","Paper"),trays.empty() ? "—" : PaperLabel(trays[0].paper_size),
         trays.empty() ? T("Нет данных о лотках","No tray data") : TrayLabel(trays[0],lang_) + "  ·  " + TrayState(trays[0],lang_));
    for (int i=1; i<(int)trays.size(); ++i) {
        auto& tr = trays[i];
        v.text(TrayLabel(tr,lang_) + " · " + PaperLabel(tr.paper_size) + " · " + TrayState(tr,lang_),
               x+(narrow ? 16 : 23),y+105+28*i,sw-32,13,(tr.is_empty || tr.is_open) ? t.warning : t.muted);
    }
    stat(1,glyph::Page,T("Счётчик страниц","Page count"),Count(n.total),T("Всего отпечатков","Total impressions"));
    if (extraCounts) {
        auto detail = (n.color >= 0 || n.mono >= 0) ? T("Цвет ","Color ") + Count(n.color) + T(" · Ч/б "," · Mono ") + Count(n.mono)
                         : T("Копии ","Copies ") + Count(n.copy_total) + T(" · Скан "," · Scans ") + Count(n.scan_total);
        v.text(detail,x+sw+(narrow ? 16 : 23),y+133,sw-32,13,t.muted);
    }
    stat(2,glyph::Queue,T("Очередь печати","Print queue"),p && !loading ? std::to_string(jobs_.size()) : "—",
         p && p->is_paused ? T("Приостановлена","Paused") : !p || loading ? T("Нет данных","No data")
             : jobs_.empty() ? T("Нет заданий","No pending jobs") : T("Заданий в очереди","Pending jobs"));
    v.icon(glyph::Arrow,x+w-24,y+29,13,HoveredControl(ui)=="dash_queue" ? t.accent : t.muted);
    v.hit("dash_queue",T("Очередь печати","Print queue"),x+2*sw+2,y,sw-2,sh,[this]{ OpenTab(3); });
    y+=sh;
    if (!other.empty()) {
        y+=18;
        v.panel(x,y,w,63+other.size()*42.f);
        v.title(T("Ресурс компонентов","Other supplies"),x+20,y+28,w-40);
        y+=51;
        for (auto* s : other) {
            v.text(hpc::LocalizeSupplyName(*s,lang_),x+20,y+16,w*.43f,14,t.text2);
            if (s->level_pct >= 0)
                ui.ProgressBar(c,x+w*.48f,y+12,w*.36f,8,s->level_pct/100.f,s->is_warning ? t.warning : v.blue);
            v.text(s->level_pct<0 && !s->status_text.empty() ? s->status_text : Count(s->level_pct,"%"),
                   x+w*.84f,y+16,w*.16f-20,14,s->is_warning ? t.warning : t.text,Medium,Align::Right);
            y+=42;
        }
        y+=12;
    }
    FinishPage(y-top);
}

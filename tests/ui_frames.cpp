#include "app.h"
#include "ui_kit.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

// Exercise the production renderer inside a real AppWindow without starting
// discovery, registering a tray icon, modifying preferences or sending jobs.
struct HPControlFrameTest final : HPControlApp {
    wz::Canvas shot;
    int badFrames=0, frames=0;
    int motionFrames=0;
    bool passed=false;
    void OnAfterFirstFrame() override {
        SetTheme(hpc::ui::Palette(true));
        printers_.resize(4);
        for (auto& p:printers_) {
            p.model=p.win_name="Test printer";
            p.ip="192.0.2.1";
            p.is_hp_or_samsung=true;
        }
        active_printer_idx_=0;
        telemetry_.online=true;
        telemetry_.state_code="idle";
        scan_caps_.available=true;
        print_settings_.loaded=edited_settings_.loaded=true;
        services_started_=true;
        manual_ip_edit_=Edits().CreateEdit(3101);
        ews_user_edit_=Edits().CreateEdit(3102);
        ews_pass_edit_=Edits().CreateEdit(3103,true);
        ocr_name_edit_=Edits().CreateEdit(3104);
        Edits().SetUtf8(ews_user_edit_,"Test user");
        Edits().SetUtf8(manual_ip_edit_,"192.0.2.1");
        for (DWORD i=1;i<=32;++i) jobs_.push_back({i,"Print job","User","Paused",1,5,12,8192});
        SetTimer(Handle(),501,50,nullptr);
    }
    void capture(const char* label) {
        auto& canvas=GetCanvas();
        int w=canvas.WidthPx(),h=canvas.HeightPx();
        auto dc=GetDCEx(Handle(),nullptr,DCX_CACHE);
        bool read=dc && BitBlt(shot.MemoryDc(),0,0,w,h,dc,0,0,SRCCOPY);
        if (dc) ReleaseDC(Handle(),dc);
        GdiFlush();
        if (!read) {++badFrames;return;}
        RECT edits[4]{};
        int count=0;
        for (auto edit:{manual_ip_edit_,ews_user_edit_,ews_pass_edit_,ocr_name_edit_}) if (IsWindowVisible(edit)) {
            auto& box=edits[count++];
            GetWindowRect(edit,&box);
            MapWindowPoints(nullptr,Handle(),reinterpret_cast<POINT*>(&box),2);
        }
        int stale=0, firstX=-1, firstY=-1;
        for (int y=0;y<h;++y) {
            auto a=canvas.Scanline(y),b=shot.Scanline(y);
            for (int x=0;x<w;++x) if ((a[x]^b[x])&0xffffff) {
                bool native=false;
                for (int k=0;k<count;++k) if (PtInRect(&edits[k],{x,y})) native=true;
                if (!native && !stale++) {firstX=x;firstY=y;}
            }
        }
        if (stale) {
            ++badFrames;
            if (badFrames<=8) std::printf("%s tab=%d scroll=%.0f stale=%d first=%d,%d\n",label,tab_,ScrollY(),stale,firstX,firstY);
        }
        ++frames;
        RedrawWindow(Handle(),nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
    }

    void OnTimer(UINT_PTR id) override {
        if (id==kScrollTimerId) {
            HPControlApp::OnTimer(id);
            UpdateWindow(Handle());
            capture("wheel");
            ++motionFrames;
            if (!wheel_active_) {
                passed=passed && ScrollY()==90.f && !badFrames;
                std::printf("wheel frames=%d final=%.2f stale=%d\n",motionFrames,ScrollY(),badFrames);
                RequestQuit();
            }
            return;
        }
        if (id!=501) {HPControlApp::OnTimer(id);return;}
        KillTimer(Handle(),501);
        auto& c=GetCanvas();
        if (!shot.Init() || !shot.Resize(c.WidthPx(),c.HeightPx(),1)) {RequestQuit();return;}
        std::vector<double> switchMs, scrollMs;
        auto frame=[&](const char* label,std::vector<double>& times){
            double t=wz::MonotonicSec();
            Invalidate();
            UpdateWindow(Handle());
            GdiFlush();
            times.push_back((wz::MonotonicSec()-t)*1000);
            capture(label);
        };
        for (int tab:{2,1,3,5,4,0,2,4,1,5,0,3}) {
            OpenTab(tab);
            frame("switch",switchMs);
            if (tab==1) {
                scan_caps_.available=false;
                scan_probe_busy_=true;
                scan_caps_.dpis.clear();
                frame("pending scanner",switchMs);
                scan_caps_.available=true;
                scan_probe_busy_=false;
                scan_caps_.dpis={100,200,300};
                frame("device capabilities",switchMs);
                for (int view:{1,2,3}) {
                    ChangeScanView(view);
                    frame("scan mode",switchMs);
                    if (view==1) {
                        duplex_.front.resize(1);
                        duplex_.front[0].image=std::make_shared<wz::RgbaImage>(hpc::ui::LoadPrinterArt());
                        back_pass_=true;
                        frame("first stack",switchMs);
                        duplex_={};back_pass_=false;
                    }
                }
            }
            if (tab==3) {
                eco_view_=true; frame("economy",switchMs);
                eco_view_=false; frame("queue",switchMs);
            }
            if (tab==2) {
                settings_view_=1;
                frame("maintenance",switchMs);
            }
            if (tab==4) {
                SetScrollY(96);
                frame("edit move",scrollMs);
            }
        }
        for (int i=0;i<60;++i) {
            SetScrollY((i<30 ? i : 60-i)*21.f);
            frame("scroll",scrollMs);
        }
        std::sort(switchMs.begin(),switchMs.end());
        std::sort(scrollMs.begin(),scrollMs.end());
        std::printf("frames=%d stale=%d switch p50=%.3f ms scroll p50=%.3f ms p95=%.3f ms\n",frames,badFrames,
            switchMs[switchMs.size()/2],scrollMs[scrollMs.size()/2],scrollMs[scrollMs.size()*95/100]);
        passed=frames==92 && badFrames==0;
        // The last frame is 21 DIPs below the top. Test a real wheel message,
        // including both accumulated motion and TIMER-driven final delivery.
        SetScrollY(42);
        SendMessageW(Handle(),WM_MOUSEWHEEL,MAKEWPARAM(0,-WHEEL_DELTA),0);
        if (!wheel_active_ || ScrollY()<=42.f || ScrollY()>=90.f) {
            passed=false;
            RequestQuit();
        }
    }
};

int TestWindowFrames() {
    HPControlFrameTest app;
    wz::WindowOptions opts;
    opts.width_dip=880;
    opts.height_dip=540;
    opts.class_name="HPControl.FrameTest";
    opts.title="HPControl frame test";
    return app.Run(GetModuleHandleW(nullptr),opts) || !app.passed ? 1 : 0;
}

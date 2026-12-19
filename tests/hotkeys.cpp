#include "app.h"
#include "ui_kit.h"
#include <cstdio>
#include <stdexcept>

namespace {
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
}

// Runs in its own window and profile, without discovery, tray or scanner.
struct HotkeyTest final : HPControlApp {
    std::filesystem::path file;
    int pass=0;
    bool passed=false;
    void OnAfterFirstFrame() override {
        settings_=wz::SettingsStore(file);
        writable_=settings_.Load();
        services_started_=true;
        InitShortcut();
        OpenTab(5);
        SetTimer(Handle(),812,60,nullptr);
    }
    void checkSaved(bool enabled,const std::string& value) {
        wz::SettingsStore read(file);
        require(read.Load() && read.Has("quick_scan_hotkey") &&
                read.GetString("quick_scan_hotkey","missing")==value &&
                read.GetBool("hotkey_enabled",!enabled)==enabled &&
                read.GetString("other")=="kept","persisted shortcut");
    }
    void click(const std::string& id) {
        Invalidate();
        UpdateWindow(Handle());
        auto& ui=GetUi();
        for (float y=7;y<ui.HeightDip();y+=12) for (float x=7;x<ui.WidthDip();x+=12) {
            ui.HandleMouseMove(x,y);
            if (hpc::ui::HoveredControl(ui)!=id) continue;
            const auto point=MAKELPARAM((int)(x*DpiScale()),(int)(y*DpiScale()));
            SendMessageW(Handle(),WM_LBUTTONDOWN,MK_LBUTTON,point);
            SendMessageW(Handle(),WM_LBUTTONUP,0,point);
            return;
        }
        throw std::runtime_error("missing button: "+id);
    }
    void test() {
        require(shortcut_edit_ && writable_,"settings setup");
        wz::GlobalHotkey probe;
        if (pass==0) {
            require(!hotkey_enabled_ && !hotkey_ok_ && shortcut_==kDefaultShortcut,"legacy disabled");
            click("key_record");
            require(recording_ && GetFocus()==Handle(),"capture focus");
            SendMessageW(Handle(),WM_KEYDOWN,VK_ESCAPE,0);
            require(!recording_ && !hotkey_ok_,"escape cancels");
            click("key_record");
            SendMessageW(Handle(),WM_KEYDOWN,VK_F23,0);
            require(!recording_ && Edits().GetUtf8(shortcut_edit_)=="F23","record key");
            click("key_apply");
            require(hotkey_ok_ && !probe.Register(Handle(),104,"F23"),"register");
            checkSaved(true,"F23");
            require(probe.Register(Handle(),104,"Ctrl+Alt+F22"),"conflict fixture");
            Edits().SetUtf8(shortcut_edit_,"Ctrl+Alt+F22");
            click("key_apply");
            require(hotkey_ok_ && shortcut_=="F23","keep previous on conflict");
            checkSaved(true,"F23");
            probe.Unregister();
            require(!probe.Register(Handle(),104,"F23"),"old key still owned");
            require(!UpdateShortcut("X",true) && !UpdateShortcut("F12",true),"invalid shortcuts");
            SendMessageW(Handle(),WM_HOTKEY,active_slot_+1,0);
            require(tab_==1,"dispatch current hotkey");
            OpenTab(5);
            auto old=active_slot_+1;
            require(UpdateShortcut("alt + Ctrl + f22",true),"remap");
            require(probe.Register(Handle(),104,"F23"),"old key released");
            SendMessageW(Handle(),WM_HOTKEY,old,0);
            require(tab_==5,"stale notification");
            checkSaved(true,"Ctrl+Alt+F22");
            auto valid=settings_;
            settings_=wz::SettingsStore(file/L"no-directory.ini");
            require(!UpdateShortcut("F21",true) && hotkey_ok_,"save error");
            settings_=valid;
            require(probe.Register(Handle(),104,"F21"),"candidate released after write failure");
            require(!probe.Register(Handle(),104,"Ctrl+Alt+F22"),"live shortcut survived write failure");
            checkSaved(true,"Ctrl+Alt+F22");
        } else if (pass==1) {
            require(hotkey_ok_ && shortcut_=="Ctrl+Alt+F22","restore key on restart");
            click("key_enabled");
            require(!hotkey_ok_ && probe.Register(Handle(),104,"Ctrl+Alt+F22"),"toggle releases key");
            checkSaved(false,"Ctrl+Alt+F22");
            probe.Unregister();
            click("key_enabled");
            require(hotkey_ok_,"enable saved shortcut");
            click("key_remove");
            require(shortcut_.empty() && !hotkey_ok_ && probe.Register(Handle(),104,"Ctrl+Alt+F22"),"remove releases key");
            checkSaved(false,"");
        } else {
            require(!hotkey_enabled_ && !hotkey_ok_ && shortcut_.empty(),"cleared key remains empty on restart");
            SendMessageW(Handle(),WM_HOTKEY,1,0);
            require(tab_==5,"disabled shortcut ignored");
            if (probe.Register(Handle(),104,kDefaultShortcut)) {
                probe.Unregister();
                click("key_default");
                require(hotkey_ok_ && shortcut_==kDefaultShortcut,"default restored");
                click("key_remove");
            } else {
                click("key_default");
                require(!hotkey_ok_ && shortcut_.empty(),"occupied default rejected");
            }
        }
        passed=true;
    }
    void OnTimer(UINT_PTR id) override {
        if(id!=812) return;
        KillTimer(Handle(),812);
        try {test();} catch (const std::exception& e){ std::fprintf(stderr,"hotkey pass %d: %s\n",pass,e.what()); }
        RequestQuit();
    }
};

int TestHotkeys() {
    const auto folder=std::filesystem::temp_directory_path()/
        ("hpcontrol-hotkey-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    if(!std::filesystem::create_directory(folder)) return 1;
    const auto file=folder/L"settings.ini";
    if(!wz::WriteFileString(file,"# WinZero Settings v2\nhotkey_enabled=false\nother=kept\n")) return 1;
    for (int i=0;i<3;++i) {
        HotkeyTest app;
        app.file=file;
        app.pass=i;
        wz::WindowOptions opts;
        opts.title="HPControl hotkey test";
        opts.class_name="HPControl.ShortcutTest";
        opts.width_dip=880;
        opts.height_dip=540;
        if (app.Run(GetModuleHandleW(nullptr),opts) || !app.passed) return 1;
    }
    std::filesystem::remove(file);
    std::filesystem::remove(folder);
    std::puts("PASS record, cancel, busy key, edit, storage failure, dispatch, disable, clear, reset and restart");
    return 0;
}

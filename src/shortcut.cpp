#include "app.h"
#include "ui_kit.h"

namespace {
std::string KeyName(UINT mods,UINT vk) {
    std::string key;
    if (mods&MOD_CONTROL) key+="Ctrl+";
    if (mods&MOD_ALT) key+="Alt+";
    if (mods&MOD_SHIFT) key+="Shift+";
    if (mods&MOD_WIN) key+="Win+";
    if (vk>=VK_F1 && vk<=VK_F24 && vk!=VK_F12)
        return key+"F"+std::to_string(vk-VK_F1+1);
    // A global shortcut must not consume normal typing or text selection.
    if (!(mods&(MOD_CONTROL|MOD_ALT|MOD_WIN))) return {};
    if ((vk>='A' && vk<='Z') || (vk>='0' && vk<='9')) return key+char(vk);
    switch (vk) {
        case VK_INSERT: return key+"Insert";
        case VK_DELETE: return key+"Delete";
        case VK_HOME: return key+"Home";
        case VK_END: return key+"End";
        case VK_PRIOR: return key+"PgUp";
        case VK_NEXT: return key+"PgDn";
        case VK_SPACE: return key+"Space";
        case VK_PAUSE: return key+"Pause";
        case VK_SNAPSHOT: return key+"PrintScreen";
        case VK_LEFT: return key+"Left";
        case VK_RIGHT: return key+"Right";
        case VK_UP: return key+"Up";
        case VK_DOWN: return key+"Down";
        default: return {};
    }
}

std::string Normalize(const std::string& spec) {
    UINT mods=0,vk=0;
    return wz::ParseHotkey(spec,mods,vk)?KeyName(mods,vk):std::string{};
}
} // namespace

void HPControlApp::InitShortcut() {
    shortcut_=Normalize(settings_.GetString("quick_scan_hotkey",kDefaultShortcut));
    hotkey_enabled_=settings_.GetBool("hotkey_enabled",true) && !shortcut_.empty();
    hotkey_ok_=hotkey_enabled_ && hotkeys_[active_slot_].Register(Handle(),1+active_slot_,shortcut_);
    shortcut_edit_=Edits().CreateEdit(3105,false,false,false);
    if (shortcut_edit_) {
        SendMessageW(shortcut_edit_,EM_SETLIMITTEXT,48,0);
        Edits().SetUtf8(shortcut_edit_,shortcut_);
        Edits().SetVisible(shortcut_edit_,false);
    }
}

bool HPControlApp::UpdateShortcut(std::string spec,bool enable) {
    RecordShortcut(false);
    spec=wz::Trim(spec);
    if (!spec.empty()) {
        spec=Normalize(spec);
        if (spec.empty()) {
            ShowToast(T("Используйте Ctrl или Alt с клавишей либо F1–F24, кроме F12.",
                        "Use Ctrl or Alt with a key, or F1–F24 except F12."));
            return false;
        }
    }
    if (enable && spec.empty()) {
        ShowToast(T("Сначала задайте сочетание","Set a shortcut first"));
        return false;
    }

    // Register the proposed combination under a separate ID. Keep the current
    // registration alive until Windows accepts it and the settings are saved.
    const bool replace=enable && (!hotkey_ok_ || shortcut_!=spec);
    const int next=1-active_slot_;
    if (replace && !hotkeys_[next].Register(Handle(),next+1,spec)) {
        ShowToast(T("Сочетание занято или недоступно. Выберите другое.",
                    "Shortcut in use or unavailable. Choose another."));
        return false;
    }
    auto proposed=settings_;
    proposed.SetBool("hotkey_enabled",enable);
    proposed.SetString("quick_scan_hotkey",spec);
    if (!writable_ || !proposed.Save()) {
        if (replace) hotkeys_[next].Unregister();
        ShowToast(T("Не удалось сохранить сочетание. Изменения отменены.",
                    "Could not save the shortcut. Changes reverted."));
        return false;
    }
    if (!enable || replace) hotkeys_[active_slot_].Unregister();
    if (replace) active_slot_=next;
    settings_=std::move(proposed);
    shortcut_=std::move(spec);
    hotkey_enabled_=enable;
    hotkey_ok_=enable && hotkeys_[active_slot_].Active();
    if (shortcut_edit_) Edits().SetUtf8(shortcut_edit_,shortcut_);
    Invalidate();
    return true;
}

void HPControlApp::RecordShortcut(bool start) {
    if (recording_==start) return;
    if (start) {
        if (tab_!=5 || !shortcut_edit_) return;
        GetUi().HandleKey(VK_ESCAPE);
        SetFocus(Handle());
        Edits().SetVisible(shortcut_edit_,false);
    }
    recording_=start;
    Invalidate();
}

bool HPControlApp::CaptureShortcut(UINT msg,WPARAM key,LPARAM flags) {
    if (msg==WM_KILLFOCUS || msg==WM_CANCELMODE || msg==WM_MOUSEWHEEL ||
        msg==WM_LBUTTONDOWN || (msg==WM_ACTIVATEAPP && !key)) {
        RecordShortcut(false);
        return false;
    }
    if (msg!=WM_KEYDOWN && msg!=WM_SYSKEYDOWN) return false;
    if (key==VK_ESCAPE) { RecordShortcut(false); return true; }
    if (key==VK_CONTROL || key==VK_SHIFT || key==VK_MENU || key==VK_LWIN ||
        key==VK_RWIN || (flags&(1LL<<30))) return true;
    UINT mods=0;
    if (GetKeyState(VK_CONTROL)<0) mods|=MOD_CONTROL;
    if (GetKeyState(VK_MENU)<0) mods|=MOD_ALT;
    if (GetKeyState(VK_SHIFT)<0) mods|=MOD_SHIFT;
    if (GetKeyState(VK_LWIN)<0 || GetKeyState(VK_RWIN)<0) mods|=MOD_WIN;
    const auto candidate=KeyName(mods,static_cast<UINT>(key));
    if (candidate.empty()) {
        ShowToast(T("Нажмите Ctrl или Alt вместе с клавишей.","Press Ctrl or Alt together with a key."));
        return true;
    }
    Edits().SetUtf8(shortcut_edit_,candidate);
    RecordShortcut(false);
    return true;
}

void HPControlApp::PaintShortcut(wz::Canvas& c,wz::UiContext& ui,float x,float y,float w) {
    using namespace hpc::ui;
    View v(c,ui);
    const auto& t=v.t;
    const float left=x+22,inner=w-44;
    v.panel(x,y,w,137);
    v.title(T("Быстрый скан","Quick scan shortcut"),left,y+27,inner-174,glyph::Scan);
    v.toggle("key_enabled",hotkey_enabled_?T("Включено","Enabled"):T("Выключено","Disabled"),
             left+inner-144,y+13,144,hotkey_enabled_,[this] {
        if (hotkey_enabled_) UpdateShortcut(shortcut_,false);
        else UpdateShortcut(Edits().GetUtf8(shortcut_edit_),true);
    });

    const float fieldW=inner-385;
    if (recording_) {
        c.FillRoundRect(left,y+52,left+fieldW,y+88,8,t.accent_bg);
        v.text(T("Нажмите клавиши…","Press keys…"),left+10,y+70,fieldW-20,13,t.accent,Medium);
    } else {
        PlaceEdit(c,shortcut_edit_,left,y+52,fieldW);
        if (!shortcut_edit_) v.text(shortcut_,left+10,y+70,fieldW-20,13,t.text);
    }
    const float bx=left+fieldW+9;
    v.button("key_record",recording_?T("Отмена","Cancel"):T("Записать","Record"),bx,y+52,86,36,
             [this]{ RecordShortcut(!recording_); });
    v.button("key_apply",T("Применить","Apply"),bx+94,y+52,100,36,[this] {
        auto spec=wz::Trim(Edits().GetUtf8(shortcut_edit_));
        UpdateShortcut(spec,!spec.empty());
    },recording_?Kind::Disabled:Kind::Primary);
    v.button("key_remove",T("Убрать","Clear"),bx+202,y+52,76,36,
             [this]{ UpdateShortcut({},false); },Kind::Bare);
    v.button("key_default",T("Сбросить","Reset"),bx+284,y+52,92,36,
             [this]{ UpdateShortcut(kDefaultShortcut,true); });

    std::string status;
    if (recording_) status=T("Esc отменяет запись. Нажмите «Применить», чтобы сохранить.",
                             "Esc cancels recording. Select Apply to save.");
    else if (shortcut_.empty()) status=T("Сочетание не задано. Введите его или нажмите «Записать».",
                                       "No shortcut assigned. Type a shortcut or choose Record.");
    else if (!hotkey_enabled_) status=shortcut_+T(" отключено. Клавиши свободны."," is disabled. The keys are free.");
    else if (!hotkey_ok_) status=shortcut_+T(" занято. Выберите другое сочетание или повторите попытку.",
                                        " is unavailable. Try again or choose a different shortcut.");
    else status=shortcut_+T(" запускает сканирование из любого приложения.",
                           " starts a scan from any application.");
    v.text(status,left,y+110,inner,13,hotkey_enabled_ && !hotkey_ok_?t.warning:t.muted);
}

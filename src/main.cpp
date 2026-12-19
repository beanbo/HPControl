#include "app.h"

#include "history_store.h"
#include "i18n.h"
#include "image_ops.h"
#include "pdf_writer.h"
#include "printer_discovery.h"
#include "printer_telemetry.h"
#include "quick_print.h"
#include "scanner_engine.h"
#include "spooler_control.h"
#include "ui_kit.h"
#include "winzero/dialogs.h"
#include "winzero/images.h"
#include "winzero_app_version.h"

#include <shellapi.h>
#include <shlobj.h>
#include <winspool.h>

#include <algorithm>
#include <cstdio>

namespace {

std::wstring GetDefaultScanFolder() {
    PWSTR pics = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &pics)) && pics) {
        std::wstring path = std::wstring(pics) + L"\\HPControl Scans";
        CoTaskMemFree(pics);
        return path;
    }
    return (wz::UserDataDir(L"HPControl") / L"Scans").wstring();
}

}  // namespace

const hpc::PrinterInfo* HPControlApp::ActivePrinter() const {
    if (active_printer_idx_ < 0 || active_printer_idx_ >= (int)printers_.size()) return nullptr;
    return &printers_[(size_t)active_printer_idx_];
}

bool HPControlApp::OnInstallVerify() {
    return wz::SettingsStore::CanMigrateForApp(L"HPControl");
}

void HPControlApp::LoadPrefs() {
    if (IsBenchMode()) {
        scan_folder_ = L"";
        return;
    }
    settings_ = wz::SettingsStore::ForApp(L"HPControl");
    writable_ = settings_.Load() ||
                (GetFileAttributesW(settings_.Path().c_str()) == INVALID_FILE_ATTRIBUTES &&
                 GetLastError() == ERROR_FILE_NOT_FOUND);

    std::string themePref = settings_.GetString("theme", "dark");
    SetTheme(hpc::ui::Palette(themePref != "light"));

    const auto fallback=PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_RUSSIAN ? "ru" : "en";
    lang_ = settings_.GetString("lang",fallback)=="ru" ? hpc::Lang::Ru : hpc::Lang::En;
    minimize_to_tray_ = settings_.GetBool("minimize_to_tray", true);
    low_toner_alerts_ = settings_.GetBool("low_toner_alerts", true);
    low_toner_threshold_ = std::clamp(settings_.GetInt("low_toner_threshold", 15), 5, 40);
    poll_interval_sec_ = settings_.GetInt("poll_interval_sec", 30);
    manual_ip_ = settings_.GetString("manual_ip", "");
    ews_user_ = settings_.GetString("ews_user", "admin");
    std::string sf = settings_.GetString("scan_folder", "");
    scan_folder_ = sf.empty() ? GetDefaultScanFolder() : wz::Utf8ToWide(sf);
    autostart_ = wz::GetAutostart(L"HPControl");
}

bool HPControlApp::SavePrefs() {
    if (IsBenchMode() || !writable_) return false;
    settings_.SetString("theme", GetTheme().is_dark ? "dark" : "light");
    settings_.SetString("lang", lang_ == hpc::Lang::En ? "en" : "ru");
    settings_.SetBool("minimize_to_tray", minimize_to_tray_);
    settings_.SetBool("low_toner_alerts", low_toner_alerts_);
    settings_.SetInt("low_toner_threshold", low_toner_threshold_);
    settings_.SetInt("poll_interval_sec", poll_interval_sec_);
    settings_.SetBool("hotkey_enabled", hotkey_enabled_);
    settings_.SetString("quick_scan_hotkey",shortcut_);
    settings_.SetString("manual_ip", manual_ip_);
    settings_.SetString("ews_user", ews_user_);
    settings_.SetString("scan_folder", wz::WideToUtf8(scan_folder_));
    return settings_.Save();
}

void HPControlApp::CheckReady() {
    if (services_started_ && tray_ready_) MarkReady();
}

void HPControlApp::CompleteTray() {
    if (tray_ready_ || !tray_finished_.load(std::memory_order_acquire)) return;
    tray_ready_ = true;
    if (tray_restart_) {
        tray_.Remove();
        tray_.Restore();
    }
    if (!tray_.IsAdded() && !IsBenchMode()) {
        // Tray registration failed gracefully — keep window visible
        ShowAndRaise();
    } else if (pending_hide_ && tray_.IsAdded()) {
        HideWindow();
    }
    UpdateTrayTooltip();
    CheckReady();
}

void HPControlApp::UpdateTrayTooltip() {
    if (!tray_ready_ || !tray_.IsAdded()) return;
    std::string tip = "HPControl";
    if (!telemetry_.supplies.empty()) {
        std::string levels;
        for (const auto& s : telemetry_.supplies) {
            if ((s.kind == hpc::SupplyKind::Toner || s.kind == hpc::SupplyKind::Ink) &&
                !s.color_key.empty() && s.level_pct >= 0) {
                if (!levels.empty()) levels += " ";
                levels += s.color_key + ":" + std::to_string(s.level_pct) + "%";
            }
        }
        if (!levels.empty()) tip += " · " + levels;
    } else if (const auto* p = ActivePrinter()) {
        tip += " · " + (p->model.empty() ? p->win_name : p->model);
    }
    tray_.SetTooltip(tip);
}

void HPControlApp::RestartPollTimer() {
    KillTimer(Handle(), kPollTimerId);
    if (poll_interval_sec_ > 0 && !IsBenchMode()) {
        SetTimer(Handle(), kPollTimerId, (UINT)poll_interval_sec_ * 1000u, nullptr);
    }
}

void HPControlApp::OnAfterFirstFrame() {
    boot_ms_ = FirstSubmitMs();
    LoadPrefs();
    ReadWheelPreferences();

    tray_finished_.store(false, std::memory_order_relaxed);
    pending_hide_ = services_started_ = tray_restart_ = tray_ready_ = false;
    taskbar_msg_ = RegisterWindowMessageW(L"TaskbarCreated");
    tray_icon_ = IconSmall() ? CopyIcon(IconSmall()) : nullptr;

    // Register tray icon off the UI thread (WinZero Showcase contract)
    StartWorker([this, owner = Handle(), icon = tray_icon_](std::stop_token stop) {
        if (stop.stop_requested()) return;
        tray_.Add(owner, wz::WM_WZ_TRAY, icon, "HPControl");
        tray_finished_.store(true, std::memory_order_release);
        PostToUi([this] { CompleteTray(); });
    });

    if (!IsBenchMode()) InitShortcut();

    // Native Win32 edit controls (hidden until their tab is active)
    manual_ip_edit_ = Edits().CreateEdit(3101, false, false, false, L"192.0.2.10");
    ews_user_edit_ = Edits().CreateEdit(3102, false, false, false, L"admin");
    ews_pass_edit_ = Edits().CreateEdit(3103, true, false, false, L"password");
    ocr_name_edit_ = Edits().CreateEdit(3104);
    Edits().SetVisible(ocr_name_edit_,false);
    Edits().SetUtf8(manual_ip_edit_, manual_ip_);
    Edits().SetUtf8(ews_user_edit_, ews_user_);
    Edits().SetVisible(manual_ip_edit_, false);
    Edits().SetVisible(ews_user_edit_, false);
    Edits().SetVisible(ews_pass_edit_, false);

    stats_ = wz::GetResourceStats();
    SetTimer(Handle(), kStatsTimerId, 1500, nullptr);
    RestartPollTimer();

    // Keep WIC off the startup path and on its own COM apartment.
    if (!IsBenchMode()) {
        StartWorker([this](std::stop_token stop) {
            if (stop.stop_requested()) return;
            auto art = hpc::ui::LoadPrinterArt();
            auto hist = hpc::LoadTonerHistory(hpc::DefaultHistoryCsvPath());
            PostToUi([this, h = std::move(hist), art = std::move(art)]() mutable {
                printer_art_ = std::move(art);
                history_ = std::move(h);
                Invalidate();
            });
        });
        StartDiscoveryAndRefresh();
    }

    services_started_ = true;
    CheckReady();
}

bool HPControlApp::OnBenchAction() {
    bool oldDark = GetTheme().is_dark;
    float cx = (theme_btn_cx_ > 1.0f) ? theme_btn_cx_ : (GetCanvas().WidthDip() - 68.0f);
    float cy = (theme_btn_cy_ > 1.0f) ? theme_btn_cy_ : 29.0f;
    return GetUi().HandleClick(cx, cy) && oldDark != GetTheme().is_dark;
}

void HPControlApp::OnTimer(UINT_PTR id) {
    if (id == kScrollTimerId) {
        AdvanceWheel(wz::MonotonicSec());
    } else if (id == kStatsTimerId) {
        CompleteTray();
        if (tab_ == 5 && IsWindowVisible(Handle())) {
            stats_ = wz::GetResourceStats();
            Invalidate();
        }
    } else if (id == kPollTimerId) {
        if (!telemetry_busy_ && !discovery_busy_ && ActivePrinter()) {
            RefreshTelemetryAsync(false);
        }
    }
}

void HPControlApp::OnHotkey(int id) {
    if (id == 1+active_slot_ && hotkey_ok_ && hotkey_enabled_) {
        if (recording_) {
            RecordShortcut(false);
            Edits().SetUtf8(shortcut_edit_,shortcut_);
            return;
        }
        ShowAndRaise();
        OpenTab(1);
        if (scan_caps_.available && !scan_busy_) {
            TriggerScanAsync(false);
        } else {
            ShowToast(T("Открыт сканер", "Scanner opened"));
        }
    }
}

void HPControlApp::OnTrayEvent(LPARAM lp) {
    CompleteTray();
    if (!tray_ready_) return;
    UINT ev = LOWORD(lp);
    if (ev == WM_LBUTTONDBLCLK || ev == WM_LBUTTONUP || ev == NIN_KEYSELECT || ev == NIN_SELECT) {
        ShowAndRaise();
    } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
        bool isPaused = ActivePrinter() && ActivePrinter()->is_paused;
        std::vector<wz::TrayMenuItem> presets = {
            {kCmdPresetMono, T("Документ Ч/Б", "Mono Document")},
            {kCmdPresetEco, T("Эконом тонер", "Eco Toner Save")},
            {kCmdPresetColorHq, T("Цветной HQ", "Color HQ")},
        };
        wz::TrayMenuItem presetSub;
        presetSub.label = T("Пресеты печати", "Print Presets");
        presetSub.children = std::move(presets);

        tray_.ShowContextMenu({
            {kCmdShow, T("Открыть HPControl", "Open HPControl")},
            {kCmdQuickScan, std::string(T("Быстрое сканирование", "Quick scan"))+
                            (hotkey_ok_ ? "\t"+shortcut_ : "")},
            presetSub,
            {kCmdToggleQueuePause, isPaused ? T("Возобновить очередь", "Resume Queue") : T("Пауза очереди", "Pause Queue")},
            {kCmdToggleTheme, T("Переключить тему", "Toggle Theme")},
            wz::TrayMenuItem::Sep(),
            {kCmdQuit, T("Выход", "Quit")},
        });
    }
}

void HPControlApp::OnCommand(UINT cmdId) {
    switch (cmdId) {
        case kCmdShow: ShowAndRaise(); break;
        case kCmdQuickScan:
            ShowAndRaise();
            OpenTab(1);
            if (scan_caps_.available && !scan_busy_) TriggerScanAsync(false);
            break;
        case kCmdPresetMono: ApplyPreset(0); break;
        case kCmdPresetEco: ApplyPreset(1); break;
        case kCmdPresetColorHq: ApplyPreset(2); break;
        case kCmdToggleQueuePause:
            if (const auto* p = ActivePrinter()) {
                std::string name = p->win_name;
                DWORD cmd = p->is_paused ? PRINTER_CONTROL_RESUME : PRINTER_CONTROL_PAUSE;
                StartWorker([this, name, cmd](std::stop_token) {
                    std::string err;
                    bool ok = hpc::ControlPrinterQueue(name, cmd, err);
                    PostToUi([this, ok, err] {
                        ShowToast(ok ? T("Очередь обновлена", "Queue updated") : err);
                        StartDiscoveryAndRefresh();
                    });
                });
            }
            break;
        case kCmdToggleTheme:
            SetTheme(hpc::ui::Palette(!GetTheme().is_dark));
            SavePrefs();
            break;
        case kCmdQuit: RequestQuit(); break;
        default: break;
    }
}

void HPControlApp::OnFiles(const std::vector<std::wstring>& paths) {
    if (paths.empty()) return;
    if (tab_==1 || (tab_==3 && eco_view_)) {
        Input target=Input::Scan;
        if (tab_==3) target=Input::Economy;
        else if (scan_view_==1) target=back_pass_?Input::Back:Input::Front;
        else if (scan_view_==2) target=side_==1?Input::Passport2:Input::Passport1;
        LoadImages(target,paths);
        return;
    }
    staged_files_ = paths;
    OpenTab(3);
    ShowToast(std::string(T("Добавлено файлов для печати: ", "Staged files for print: ")) + std::to_string(paths.size()));
    Invalidate();
}

void HPControlApp::OnKeyDown(UINT vk) {
    if (vk == VK_F5) {
        RefreshCurrent();
    } else if (vk == VK_PRIOR || vk == VK_NEXT || vk == VK_HOME || vk == VK_END) {
        StopWheel();
        GetUi().HandleMouseLeave();
        const float delta = GetCanvas().HeightDip() - kHeaderH - 32;
        SetScrollY(vk == VK_HOME ? 0 : vk == VK_END ? content_h_ : ScrollY() + (vk == VK_NEXT ? delta : -delta));
        Invalidate();
    } else if (vk == VK_ESCAPE && scan_busy_) {
        CancelScan();
    } else if (vk==VK_ESCAPE && ocr_running_) {
        doc_cancel_.request_stop();
    }
}

bool HPControlApp::OnCloseRequested() {
    RecordShortcut(false);
    if (!IsAfterFirstFrame()) return true;
    if (!IsQuitRequested() && minimize_to_tray_ && !tray_ready_) {
        pending_hide_ = true;
        return false;
    }
    if (!IsQuitRequested() && minimize_to_tray_ && tray_.IsAdded()) {
        HideWindow();
        std::string message=T("HPControl работает в трее.","HPControl is running in the system tray.");
        if (hotkey_ok_) message+=" "+shortcut_+T(" — быстрый скан."," — quick scan.");
        tray_.ShowBalloon("HPControl",message);
        return false;
    }
    SavePrefs();
    return true;
}

void HPControlApp::OnDestroy() {
    StopWheel();
    KillTimer(Handle(), kStatsTimerId);
    KillTimer(Handle(), kPollTimerId);
    for (auto& key:hotkeys_) key.Unregister();
    tray_.Remove();
    if (tray_icon_) {
        DestroyIcon(tray_icon_);
        tray_icon_ = nullptr;
    }
}

bool HPControlApp::OnCustomMessage(UINT msg, WPARAM wp, LPARAM lp, LRESULT& out) {
    if (recording_ && CaptureShortcut(msg,wp,lp)) {
        out=0;
        return true;
    }
    if (taskbar_msg_ && msg == taskbar_msg_) {
        if (!tray_ready_) tray_restart_ = true;
        else if (!tray_.Restore()) ShowAndRaise();
        out = 0;
        return true;
    }
    if (msg == WM_SETTINGCHANGE) ReadWheelPreferences();
    if (msg == WM_MOUSEWHEEL) {
        if (!dragging_scroll_ && crop_drag_ == CropDrag::None)
            ScrollWheel(GET_WHEEL_DELTA_WPARAM(wp),wz::MonotonicSec());
        out = 0;
        return true;
    }
    if (msg == WM_LBUTTONDOWN || msg == WM_SIZE || msg == WM_DPICHANGED || msg == WM_CANCELMODE)
        StopWheel();
    if (HandleScrollbar(msg, lp)) {
        out = 0;
        return true;
    }
    if (msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE) crop_drag_ = CropDrag::None;
    if (tab_ == 1 && scan_preview_valid_ &&
        (msg == WM_LBUTTONDOWN || msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP)) {
        float xDip = (float)(short)LOWORD(lp) / DpiScale();
        float yDip = (float)(short)HIWORD(lp) / DpiScale();
        bool handled = false;
        HandleCropMouse(msg, xDip, yDip, handled);
        if (handled) {
            out = 0;
            return true;
        }
    }
    (void)wp;
    return false;
}

void HPControlApp::RefreshCurrent() {
    if (telemetry_busy_ || discovery_busy_) return;
    if (ActivePrinter()) RefreshTelemetryAsync(true);
    else StartDiscoveryAndRefresh();
}

void HPControlApp::SelectPrinter(int index) {
    if (discovery_busy_ || index < 0 || index >= (int)printers_.size() || index == active_printer_idx_) return;
    ++generation_;
    active_printer_idx_ = index;
    if (ews_pass_edit_) Edits().SetUtf8(ews_pass_edit_,"");
    telemetry_ = {};
    print_settings_ = edited_settings_ = {};
    settings_edited_ = false;
    scan_caps_ = {};
    jobs_.clear();
    UpdateTrayTooltip();
    RefreshTelemetryAsync(true);
}

void HPControlApp::StartDiscoveryAndRefresh() {
    if (discovery_busy_) return;
    discovery_busy_ = true;
    std::string manualIp = manual_ip_;
    uint64_t gen = generation_.fetch_add(1) + 1;
    Invalidate();

    StartWorker([this, manualIp, gen](std::stop_token stop) {
        if (stop.stop_requested()) return;
        auto found = hpc::DiscoverPrinters(manualIp);
        PostToUi([this, gen, list = std::move(found)]() mutable {
            if (gen != generation_.load()) return;
            discovery_busy_ = false;
            std::string prevName = ActivePrinter() ? ActivePrinter()->win_name : "";
            std::string prevIp = ActivePrinter() ? ActivePrinter()->ip : "";
            printers_ = std::move(list);
            active_printer_idx_ = printers_.empty() ? -1 : 0;
            if (!prevName.empty()) {
                for (size_t i = 0; i < printers_.size(); ++i) {
                    if (printers_[i].win_name == prevName) {
                        active_printer_idx_ = (int)i;
                        break;
                    }
                }
            }
            telemetry_busy_ = scan_probe_busy_ = false;
            if (!ActivePrinter() || ActivePrinter()->win_name != prevName || ActivePrinter()->ip != prevIp) {
                if (ews_pass_edit_) Edits().SetUtf8(ews_pass_edit_,"");
                telemetry_ = {};
                print_settings_ = edited_settings_ = {};
                settings_edited_ = false;
                scan_caps_ = {};
                jobs_.clear();
            }
            UpdateTrayTooltip();
            Invalidate();
            if (ActivePrinter()) {
                RefreshTelemetryAsync(true);
            }
        });
    });
}

void HPControlApp::RefreshTelemetryAsync(bool probeScanner) {
    const auto* p = ActivePrinter();
    if (!p || telemetry_busy_ || discovery_busy_) return;
    hpc::PrinterInfo printer = *p;
    uint64_t gen = generation_.load();
    hpc::Lang lang = lang_;
    telemetry_busy_ = true;
    if (probeScanner) scan_probe_busy_ = true;
    Invalidate();

    StartWorker([this, printer, gen, lang, probeScanner](std::stop_token stop) {
        if (stop.stop_requested()) return;
        auto tel = hpc::QueryDeviceTelemetry(printer, stop);
        auto ps = hpc::ReadPrintSettings(printer.win_name);
        auto jobs = hpc::EnumPrintJobs(printer.win_name, lang);
        hpc::ScanCapabilities caps;
        bool hasCaps = false;
        if (probeScanner && !stop.stop_requested()) {
            caps = hpc::ProbeScanner(printer, stop);
            hasCaps = true;
        }
        if (stop.stop_requested()) return;

        PostToUi([this, gen, printerName = printer.win_name,
                  t = std::move(tel), s = std::move(ps), j = std::move(jobs),
                  c = std::move(caps), hasCaps]() mutable {
            if (gen != generation_.load()) return;
            telemetry_busy_ = false;
            if (hasCaps) {
                scan_probe_busy_ = false;
                scan_caps_ = std::move(c);
                const auto& dpis=scan_caps_.dpis;
                if (!dpis.empty()) {
                    scan_opts_.dpi=*std::min_element(dpis.begin(),dpis.end(),[this](int a,int b){
                        return std::abs(a-scan_opts_.dpi)<std::abs(b-scan_opts_.dpi);
                    });
                }
            }
            t.proto_escl_ok = (scan_caps_.available && scan_caps_.engine == "eSCL");
            t.proto_wia_ok = (scan_caps_.available && scan_caps_.engine == "WIA");

            // Apply user low-toner threshold
            for (auto& sup : t.supplies) {
                sup.low_threshold = low_toner_threshold_;
                if (sup.level_pct >= 0) {
                    sup.is_warning = (sup.level_pct <= low_toner_threshold_);
                    sup.is_critical = (sup.level_pct <= 5);
                }
            }

            telemetry_ = std::move(t);
            print_settings_ = s;
            // A periodic status update must not overwrite edits in the print form.
            if (!settings_edited_ && !settings_busy_) edited_settings_ = s;
            jobs_ = std::move(j);

            // Check low toner balloon notification once per distinct warning state
            if (low_toner_alerts_ && tray_ready_ && tray_.IsAdded()) {
                std::string sig;
                std::string msg;
                for (const auto& sup : telemetry_.supplies) {
                    if ((sup.kind == hpc::SupplyKind::Toner || sup.kind == hpc::SupplyKind::Ink) &&
                        sup.is_warning && sup.level_pct >= 0) {
                        sig += sup.color_key + std::to_string(sup.level_pct / 5) + ",";
                        if (!msg.empty()) msg += ", ";
                        msg += hpc::LocalizeSupplyName(sup, lang_) + ": " + std::to_string(sup.level_pct) + "%";
                    }
                }
                if (!sig.empty() && sig != last_alert_sig_) {
                    last_alert_sig_ = sig;
                    tray_.ShowBalloon(T("Низкий уровень тонера", "Low Toner Alert"), msg);
                }
            }

            UpdateTrayTooltip();
            Invalidate();

            // Persist toner history CSV snapshot asynchronously if changed
            if (!IsBenchMode() && telemetry_.online && !telemetry_.supplies.empty()) {
                auto telCopy = telemetry_;
                StartWorker([this, printerName, telCopy = std::move(telCopy)](std::stop_token st) {
                    if (st.stop_requested()) return;
                    auto hist = hpc::LoadTonerHistory(hpc::DefaultHistoryCsvPath());
                    if (hpc::AppendTonerHistoryIfChanged(hpc::DefaultHistoryCsvPath(), printerName, telCopy, hist)) {
                        PostToUi([this, h = std::move(hist)]() mutable {
                            history_ = std::move(h);
                            Invalidate();
                        });
                    }
                });
            }
        });
    });
}

void HPControlApp::RefreshJobsAsync() {
    const auto* p = ActivePrinter();
    if (!p) return;
    std::string name = p->win_name;
    hpc::Lang lang = lang_;
    StartWorker([this, name, lang](std::stop_token stop) {
        if (stop.stop_requested()) return;
        auto jobs = hpc::EnumPrintJobs(name, lang);
        PostToUi([this, name, j = std::move(jobs)]() mutable {
            if (!ActivePrinter() || ActivePrinter()->win_name != name) return;
            jobs_ = std::move(j);
            Invalidate();
        });
    });
}

void HPControlApp::ApplyPrintSettingsAsync(const hpc::PrintSettings& s) {
    if (settings_busy_) return;
    settings_busy_ = true;
    Invalidate();
    StartWorker([this, s, hwnd = Handle()](std::stop_token stop) {
        if (stop.stop_requested()) return;
        std::string err;
        bool ok = hpc::ApplyPrintSettings(hwnd, s, err);
        auto verified = hpc::ReadPrintSettings(s.printer_name);
        PostToUi([this, ok, err, v = std::move(verified)]() mutable {
            settings_busy_ = false;
            if (!ActivePrinter() || ActivePrinter()->win_name != v.printer_name) { Invalidate(); return; }
            settings_edited_ = false;
            print_settings_ = v;
            edited_settings_ = v;
            if (ok) ShowToast(T("Настройки печати применены", "Print settings applied"));
            else ShowToast(err.empty() ? T("Не удалось применить настройки", "Failed to apply settings") : err);
            Invalidate();
        });
    });
}

void HPControlApp::ApplyPreset(int presetId) {
    const auto* p = ActivePrinter();
    if (!p) {
        ShowToast(T("Принтер не выбран", "No printer selected"));
        return;
    }
    hpc::PrintSettings s = edited_settings_;
    s.printer_name = p->win_name;
    if (presetId == 0) {  // Mono Document
        s.color = false;
        s.quality = hpc::PrintQuality::Normal;
        s.media_type = hpc::MediaType::Plain;
        s.toner_save = false;
        s.all_text_black = true;
    } else if (presetId == 1) {  // Eco Toner Save
        s.color = false;
        s.quality = hpc::PrintQuality::Draft;
        s.media_type = hpc::MediaType::Plain;
        s.toner_save = true;
        s.skip_blank_pages = true;
    } else if (presetId == 2) {  // Color HQ
        s.color = true;
        s.quality = hpc::PrintQuality::High;
        s.media_type = hpc::MediaType::Plain;
        s.toner_save = false;
        s.all_text_black = false;
    } else if (presetId == 3) {  // Photo / Thick
        s.color = true;
        s.quality = hpc::PrintQuality::High;
        s.media_type = hpc::MediaType::Thick;
        s.toner_save = false;
        s.duplex = hpc::DuplexMode::Simplex;
    }
    edited_settings_ = s;
    ApplyPrintSettingsAsync(s);
}

void HPControlApp::ExportScan(int mode) {
    if (scan_pages_.empty()) {
        ShowToast(T("Нет отсканированных страниц", "No scanned pages"));
        return;
    }
    int idx = std::clamp(active_scan_page_, 0, (int)scan_pages_.size() - 1);
    const auto& curPage = scan_pages_[(size_t)idx];
    if (!curPage.image) return;
    const auto& curImg = *curPage.image;

    if (mode == 4) {  // Clipboard
        bool ok = hpc::CopyImageToClipboard(Handle(), curImg);
        ShowToast(ok ? T("Скопировано в буфер обмена", "Copied to clipboard")
                     : T("Ошибка копирования", "Copy failed"));
        return;
    }
    if (mode == 5) {  // 1-click Photocopier -> Print
        const auto* p = ActivePrinter();
        if (!p) return;
        std::string name = p->win_name;
        auto copyImg=curPage.image;
        ShowToast(T("Отправка копии на печать...", "Sending copy to printer..."));
        StartWorker([this, name, copyImg = std::move(copyImg)](std::stop_token) {
            std::string err;
            bool ok = hpc::PrintImageGdi(name, *copyImg, 1, true, true, false, "HPControl Copy", err);
            PostToUi([this, ok, err] {
                ShowToast(ok ? T("Копия отправлена на печать", "Copy sent to printer") : err);
                RefreshJobsAsync();
            });
        });
        return;
    }

    if (mode==0) {
        SaveDocument(0);
        return;
    }
    const auto image=curPage.image;
    auto pages=scan_pages_;
    std::filesystem::path destination;
    if (mode==3) {
        auto result=wz::ChoosePath(Handle(),wz::DialogKind::Save,
                                  wz::Utf8ToWide(T("Сохранить скан (.pdf / .jpg / .png)","Save scan (.pdf / .jpg / .png)")));
        if (result.Cancelled() || result.path.empty()) return;
        destination=result.path;
        if (destination.extension().empty()) destination+=L".pdf";
        auto ext=wz::ToLowerAscii(wz::WideToUtf8(destination.extension().wstring()));
        if (ext==".png") mode=2;
        else if (ext==".jpeg" || ext==".jpg") mode=1;
        else if (ext!=".pdf") {
            ShowToast(T("Выберите формат PDF, JPEG или PNG","Choose PDF, JPEG or PNG"));
            return;
        }
    }
    if (!ReadyForInput()) return;
    doc_busy_=true;
    doc_status_=T("Сохраняем…","Saving…");
    Invalidate();
    StartWorker([this,mode,image,pages=std::move(pages),destination,folder=scan_folder_,lang=lang_](std::stop_token stop) mutable {
        if (stop.stop_requested()) return;
        std::string error;
        try {
            if (destination.empty()) destination=hpc::NewDocumentPath(folder,L"Scan",mode==1?L"jpg":L"png");
            if (mode==3) hpc::WriteMultiPagePdf(destination,pages,94,error);
            else {
                std::vector<uint8_t> bytes;
                bool ok=mode==2 ? wz::EncodePngMemory(*image,bytes) : wz::EncodeJpegMemory(*image,92,bytes,0xffffff);
                if (!ok || !wz::WriteFileBytes(destination,bytes.data(),bytes.size()))
                    error=hpc::Tr(lang,"Не удалось сохранить файл","Could not save file");
            }
        } catch (const std::exception& e) {error=e.what();}
        PostToUi([this,destination,error]{
            DocumentDone(error.empty()?T("Сохранено · ","Saved · ")+wz::WideToUtf8(destination.filename().wstring()):error);
        });
    });
}

void HPControlApp::PrintFilesAsync(const std::vector<std::wstring>& files) {
    const auto* p = ActivePrinter();
    if (!p || files.empty()) return;
    std::string pName = p->win_name;
    std::string ippUri = p->ipp_uri;
    bool pdfIpp = telemetry_.supports_pdf_ipp;
    int copies = qp_copies_;
    bool color = qp_color_;
    bool fit = qp_fit_;
    bool land = qp_landscape_;

    ShowToast(T("Отправка заданий на печать...", "Sending print jobs..."));
    StartWorker([this, pName, ippUri, pdfIpp, files, copies, color, fit, land](std::stop_token stop) {
        int sent = 0;
        std::string lastErr;
        for (const auto& f : files) {
            if (stop.stop_requested()) break;
            std::string err;
            if (hpc::PrintDocumentFile(pName, ippUri, pdfIpp, f, copies, color, fit, land, err, stop)) {
                ++sent;
            } else {
                lastErr = err;
            }
        }
        PostToUi([this, sent, total = (int)files.size(), lastErr] {
            if (sent == total) {
                ShowToast(std::string(T("Отправлено в очередь: ", "Sent to queue: ")) + std::to_string(sent));
            } else {
                ShowToast(lastErr.empty() ? T("Ошибка печати", "Print error") : lastErr);
            }
            RefreshJobsAsync();
        });
    });
}

void HPControlApp::CopyDiagnosticsToClipboard() {
    std::string d = "HPControl v" WZ_APP_VERSION_STR "\r\n";
    if (const auto* p = ActivePrinter()) {
        d += "Printer: " + p->win_name + "\r\n";
        d += "Model: " + (telemetry_.model.empty() ? p->model : telemetry_.model) + "\r\n";
        d += "Port: " + p->port_name + "\r\n";
        d += "IP: " + p->ip + "\r\n";
        d += "MAC: " + p->mac + "\r\n";
        d += "Firmware: " + (telemetry_.firmware.empty() ? p->firmware : telemetry_.firmware) + "\r\n";
        d += "IPP: " + p->ipp_uri + "\r\n";
        d += "eSCL: " + scan_caps_.endpoint + " (" + scan_caps_.engine + ")\r\n";
        d += "Protocols: SWS=" + std::string(telemetry_.proto_sws_ok ? "OK" : "NO") +
             " IPP=" + (telemetry_.proto_ipp_ok ? "OK" : "NO") +
             " LEDM=" + (telemetry_.proto_ledm_ok ? "OK" : "NO") +
             " SNMP=" + (telemetry_.proto_snmp_ok ? "OK" : "NO") +
             " eSCL=" + (telemetry_.proto_escl_ok ? "OK" : "NO") +
             " WIA=" + (telemetry_.proto_wia_ok ? "OK" : "NO") + "\r\n";
        d += "Total pages: " + std::to_string(telemetry_.counters.total) + "\r\n";
        for (const auto& s : telemetry_.supplies) {
            d += "Supply: " + s.name + " = " + std::to_string(s.level_pct) + "%\r\n";
        }
    }
    wz::CopyTextToClipboard(Handle(), d);
    ShowToast(T("Диагностика скопирована", "Diagnostics copied"));
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int) {
    wz::WindowOptions opts;
    opts.title = "HPControl v" WZ_APP_VERSION_STR;
    opts.class_name = "HPControl.Main";
    opts.width_dip = 1140;
    opts.height_dip = 740;
    opts.min_width_dip = 880;
    opts.min_height_dip = 540;
    opts.accept_files = true;
    opts.single_instance_mutex = "Local\\HPControl_SingleInstance";

    HPControlApp app;
    return app.Run(hInst, opts);
}

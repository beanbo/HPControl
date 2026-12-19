#pragma once

#include "i18n.h"
#include "models.h"
#include "document_ops.h"
#include "winzero/settings.h"
#include "winzero/tray.h"
#include "winzero/winzero.h"

#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

class HPControlApp : public wz::AppWindow {
protected:
    bool OnInstallVerify() override;
    void OnAfterFirstFrame() override;
    bool OnBenchAction() override;
    void OnTimer(UINT_PTR id) override;
    void OnHotkey(int id) override;
    void OnTrayEvent(LPARAM lp) override;
    void OnCommand(UINT cmdId) override;
    void OnFiles(const std::vector<std::wstring>& paths) override;
    void OnKeyDown(UINT vk) override;
    bool OnCloseRequested() override;
    void OnDestroy() override;
    bool OnCustomMessage(UINT msg, WPARAM wp, LPARAM lp, LRESULT& out) override;
    void OnPaint(wz::Canvas& c, wz::UiContext& ui) override;

private:
    friend struct HPControlUiTest;
    friend struct HPControlFrameTest;
    friend struct HPControlWorkflowTest;
    friend struct HotkeyTest;
    static constexpr UINT_PTR kStatsTimerId = 1001;
    static constexpr UINT_PTR kPollTimerId = 1002;
    static constexpr UINT_PTR kScrollTimerId = 1003;
    static constexpr UINT kCmdShow = 2001;
    static constexpr UINT kCmdQuickScan = 2002;
    static constexpr UINT kCmdPresetMono = 2003;
    static constexpr UINT kCmdPresetEco = 2004;
    static constexpr UINT kCmdPresetColorHq = 2005;
    static constexpr UINT kCmdToggleQueuePause = 2006;
    static constexpr UINT kCmdToggleTheme = 2007;
    static constexpr UINT kCmdQuit = 2008;

    static constexpr float kHeaderH = 80.0f;
    static constexpr float kPagePad = 24.0f;
    float sidebar_w_ = 216.0f;
    float content_h_ = 0;
    bool dragging_scroll_ = false;
    float scroll_grab_ = 0;
    bool animate_wheel_ = true;
    UINT wheel_lines_ = 3;
    float wheel_from_ = 0, wheel_target_ = 0;
    double wheel_start_ = 0;
    bool wheel_active_ = false;
    wz::RgbaImage printer_art_, scaled_art_;

    // UI state
    int tab_ = 0;  // 0=Dashboard, 1=Scan, 2=Settings, 3=Queue, 4=Device, 5=App
    int device_view_ = 0; // 0=printers, 1=details, 2=history
    int settings_view_ = 0; // 0=defaults, 1=maintenance
    hpc::Lang lang_ = hpc::Lang::Ru;
    bool services_started_ = false;
    bool tray_ready_ = false;
    bool tray_restart_ = false;
    bool pending_hide_ = false;
    bool writable_ = false;
    std::atomic<bool> tray_finished_{false};
    UINT taskbar_msg_ = 0;
    HICON tray_icon_ = nullptr;
    double boot_ms_ = 0.0;
    float theme_btn_cx_ = 0.0f;
    float theme_btn_cy_ = 0.0f;

    // Persisted app preferences
    bool minimize_to_tray_ = true;
    bool autostart_ = false;
    bool low_toner_alerts_ = true;
    int low_toner_threshold_ = 15;
    int poll_interval_sec_ = 30;
    bool hotkey_enabled_ = true;
    bool hotkey_ok_ = false;
    static constexpr const char* kDefaultShortcut="Ctrl+Shift+S";
    std::string shortcut_=kDefaultShortcut;
    bool recording_=false;
    int active_slot_=0;
    std::string manual_ip_;
    std::string ews_user_ = "admin";
    std::wstring scan_folder_;
    std::string last_alert_sig_;

    // Printer state
    std::atomic<uint64_t> generation_{0};
    std::vector<hpc::PrinterInfo> printers_;
    int active_printer_idx_ = -1;
    hpc::DeviceTelemetry telemetry_;
    hpc::PrintSettings print_settings_;
    hpc::PrintSettings edited_settings_;
    std::vector<hpc::PrintJobItem> jobs_;
    std::vector<hpc::TonerHistoryEntry> history_;
    bool discovery_busy_ = false;
    bool telemetry_busy_ = false;
    bool settings_busy_ = false;
    bool settings_edited_ = false;
    bool action_busy_ = false;
    std::string last_action_msg_;

    // EWS settings state
    int ews_sleep_min_ = 15;
    int ews_eco_mode_ = 0;

    // Quick print state
    std::vector<std::wstring> staged_files_;
    int qp_copies_ = 1;
    bool qp_color_ = true;
    bool qp_fit_ = true;
    bool qp_landscape_ = false;

    // Scanner state
    hpc::ScanCapabilities scan_caps_;
    hpc::ScanOptions scan_opts_;
    std::vector<hpc::ScanPage> scan_pages_;
    int active_scan_page_ = -1;
    uint64_t next_scan_page_id_ = 1;
    bool scan_busy_ = false;
    bool scan_probe_busy_ = false;
    float scan_progress_ = 0.0f;
    std::string scan_status_text_;
    std::stop_source scan_cancel_;
    enum class Input { Scan, Preview, Front, Back, Passport1, Passport2, Economy };
    int scan_view_ = 0; // 0=single, 1=two passes, 2=passport, 3=OCR
    bool eco_view_ = false;
    bool doc_busy_ = false;
    std::string doc_status_;
    std::stop_source doc_cancel_;
    hpc::DuplexBatch duplex_;
    std::weak_ptr<const wz::RgbaImage> rotated_back_source_;
    wz::RgbaImage rotated_back_;
    bool back_pass_ = false;
    hpc::DocumentSides passport_;
    int side_ = 0;
    hpc::Image passport_sheet_;
    hpc::EconomyResult eco_;
    hpc::OcrLanguage ocr_language_ = hpc::OcrLanguage::Auto;
    int ocr_view_ = 0;
    HWND ocr_name_edit_ = nullptr;
    HWND shortcut_edit_ = nullptr;
    bool ocr_running_ = false;
    std::filesystem::path last_document_;

    // Interactive crop dragging geometry (in DIPs, updated every paint of scan tab)
    bool scan_preview_valid_ = false;
    float scan_img_l_ = 0.0f, scan_img_t_ = 0.0f, scan_img_r_ = 0.0f, scan_img_b_ = 0.0f;
    enum class CropDrag { None, Move, TL, TR, BL, BR };
    CropDrag crop_drag_ = CropDrag::None;
    float drag_start_x_ = 0.0f, drag_start_y_ = 0.0f;
    float drag_orig_l_ = 0.0f, drag_orig_t_ = 0.0f, drag_orig_r_ = 0.0f, drag_orig_b_ = 0.0f;

    // Native edit controls
    HWND manual_ip_edit_ = nullptr;
    HWND ews_user_edit_ = nullptr;
    HWND ews_pass_edit_ = nullptr;

    // WinZero subsystems
    wz::SettingsStore settings_;
    wz::TrayIcon tray_;
    wz::GlobalHotkey hotkeys_[2];
    wz::ResourceStats stats_;

    // Helpers
    const hpc::PrinterInfo* ActivePrinter() const;
    const char* T(const char* ru, const char* en) const { return hpc::Tr(lang_, ru, en); }
    void CheckReady();
    void CompleteTray();
    void LoadPrefs();
    bool SavePrefs();
    void InitShortcut();
    bool UpdateShortcut(std::string spec,bool enable);
    void RecordShortcut(bool start);
    bool CaptureShortcut(UINT msg,WPARAM key,LPARAM flags);
    void PaintShortcut(wz::Canvas& c,wz::UiContext& ui,float x,float y,float w);
    void RestartPollTimer();
    void UpdateTrayTooltip();
    void PlaceEdit(wz::Canvas& c, HWND edit, float x, float y, float width);
    void OpenTab(int tab);
    void RefreshCurrent();
    void SelectPrinter(int index);
    void FinishPage(float height);
    void ReadWheelPreferences();
    void StopWheel();
    void ScrollWheel(int delta, double now);
    void AdvanceWheel(double now);
    bool HandleScrollbar(UINT msg, LPARAM lp);
    void ChoosePrintFile(bool printNow);
    void PrintColorTest();
    void HandleCropMouse(UINT msg, float xDip, float yDip, bool& handled);

    // Background operations
    void StartDiscoveryAndRefresh();
    void RefreshTelemetryAsync(bool probeScanner = false);
    void RefreshJobsAsync();
    void ApplyPrintSettingsAsync(const hpc::PrintSettings& s);
    void ApplyPreset(int presetId);
    void TriggerScanAsync(bool isPreview);
    void Capture(Input target);
    void ReceivePages(Input target,std::vector<hpc::ScanPage> pages);
    void LoadImages(Input target,const std::vector<std::wstring>& paths={});
    void LoadEconomy(hpc::Image source);
    void ChangeScanView(int view);
    void AssembleDuplex();
    void ComposePassport();
    void RecognizePages();
    void SaveDocument(int mode); // 0=searchable PDF, 1=text, 2=CSV, 3=passport PDF, 4=economy PNG
    void PrintDocumentImage(bool passport);
    void DocumentDone(const std::string& message);
    void AppendScans(std::vector<hpc::ScanPage> pages);
    bool ReadyForInput() const { return !scan_busy_ && !doc_busy_; }
    hpc::ScanOptions& CropSettings();
    void DrawCrop(wz::Canvas& c, float x,float y,float width,float height);
    void CancelScan();
    void RebuildPageImage(hpc::ScanPage& page);
    void ExportScan(int mode);  // 0=PDF, 1=JPG, 2=PNG, 3=SaveAs, 4=Clipboard, 5=PrintCopy
    void PrintFilesAsync(const std::vector<std::wstring>& files);
    void CopyDiagnosticsToClipboard();

    // Paint methods (app_ui.cpp & app_ui_scan.cpp)
    void PaintHeader(wz::Canvas& c, wz::UiContext& ui, float x, float w);
    void PaintSidebar(wz::Canvas& c, wz::UiContext& ui, float h);
    void PaintDashboard(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w);
    void PaintScanTab(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w, float h);
    void PaintDuplex(wz::Canvas& c,wz::UiContext& ui,float x,float y,float w,float h);
    void PaintPassport(wz::Canvas& c,wz::UiContext& ui,float x,float y,float w,float h);
    void PaintOcr(wz::Canvas& c,wz::UiContext& ui,float x,float y,float w,float h);
    void PaintEconomy(wz::Canvas& c,wz::UiContext& ui,float x,float y,float w,float h);
    void PaintSettingsTab(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w);
    void PaintQueueTab(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w);
    void PaintDeviceTab(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w);
    void PaintAppTab(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w);
};

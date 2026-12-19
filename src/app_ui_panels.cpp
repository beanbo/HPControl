#include "app.h"
#include "ui_kit.h"
#include "printer_discovery.h"
#include "printer_telemetry.h"
#include "quick_print.h"
#include "spooler_control.h"
#include "winzero/dialogs.h"
#include "winzero_app_version.h"

#include <winspool.h>
#include <algorithm>
#include <cstdio>

using namespace hpc::ui;

void HPControlApp::PlaceEdit(wz::Canvas& c, HWND edit, float x, float y, float width) {
    const auto& t = GetTheme();
    c.FillRoundRect(x,y,x+width,y+36,8,t.surface2);
    c.StrokeRoundRect(x,y,x+width,y+36,8,1,edit && GetFocus()==edit ? t.accent : t.border);
    if (!edit || IsBenchMode()) return;
    Edits().SetBoundsDip(edit,x+10,y+8,width-20,20,y >= kHeaderH && y+36 <= c.HeightDip());
}

void HPControlApp::PaintSettingsTab(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w) {
    View v(c,ui);
    const auto& t = v.t;
    const auto* p = ActivePrinter();
    float top = y;
    const float pad = 22;
    const float left = x+pad, inner = w-pad*2;
    const float fields = std::min(w*.30f,228.f);
    const float sx = left+fields;
    const float controls = std::min(inner-fields,640.f);
    const bool ready = p && !settings_busy_ && print_settings_.loaded;

    v.segments("print_view_",x,y,396,{T("Параметры","Defaults"),T("Обслуживание","Maintenance")},
               settings_view_,[this](int i){ OpenTab(2); settings_view_=i; },40);
    if (p && p->is_default) {
        v.text(T("Основной принтер","Default printer"),x+400,y+20,w-405,13,t.success,Medium,Align::Right);
    }
    y+=52;
    if (settings_view_ == 0) {
        if (ews_user_edit_) {
            Edits().SetVisible(ews_user_edit_,false);
            Edits().SetVisible(ews_pass_edit_,false);
        }
        v.panel(x,y,w,100);
        v.title(T("Быстрые профили","Quick profiles"),left,y+26,inner*.5f);
        v.text(T("Применяются сразу","Applied immediately"),left+inner*.5f,y+26,inner*.5f,13,t.muted,Normal,Align::Right);
        const char* labels[] = {T("Документ Ч/Б","Mono"),T("Экономия","Economy"),T("Цветной HQ","Color HQ"),T("Фото","Photo")};
        const wchar_t icons[] = {glyph::Page,glyph::Eco,glyph::Palette,glyph::Photo};
        const float pw = (inner-30)/4;
        for (int i=0; i<4; ++i) {
            v.button("preset_"+std::to_string(i),labels[i],left+i*(pw+10),y+48,pw,38,[this,i]{ ApplyPreset(i); },
                     ready ? Kind::Regular : Kind::Disabled,icons[i]);
        }
        y+=112;
        v.panel(x,y,w,418);
        v.title(T("Печать по умолчанию в Windows","Windows print defaults"),left,y+29,inner-174);
        v.button("ps_native_dlg",T("Окно драйвера","Driver dialog"),x+w-185,y+12,169,34,[this] {
            auto* active = ActivePrinter();
            if (active && hpc::OpenNativeDriverDialog(Handle(),active->win_name)) {
                settings_edited_=false;
                RefreshTelemetryAsync(false);
            }
        },p ? Kind::Link : Kind::Disabled,glyph::Launch);
        v.line(left,y+55,inner);

        auto& ed = edited_settings_;
        auto assign = [this](auto& field) {
            return [this,&field](auto value) {
                if (!print_settings_.loaded || settings_busy_) return;
                field = static_cast<std::remove_reference_t<decltype(field)>>(value);
                settings_edited_ = true;
                Invalidate();
            };
        };
        float ry = y+65;
        auto label = [&](const char* ru, const char* en) {
            v.text(T(ru,en),left,ry+18,fields-8,14,t.text2);
        };
        label("Режим цвета","Color mode");
        v.segments("ps_color_",sx,ry,controls,{T("Цветная","Color"),T("Чёрно-белая","Black and white")},
                   ed.color?0:1,[set=assign(ed.color)](int i){set(i==0);});
        ry+=42;
        label("Бумага","Paper size");
        v.segments("ps_sz_",sx,ry,controls,{"A4","A5","Letter","Legal","B5"},(int)ed.paper_size,assign(ed.paper_size));
        ry+=42;
        label("Ориентация","Orientation");
        v.segments("ps_ori_",sx,ry,controls,{T("Книжная","Portrait"),T("Альбомная","Landscape")},
                   (int)ed.orientation,assign(ed.orientation));
        ry+=42;
        label("Стороны печати","Duplex");
        v.segments("ps_dup_",sx,ry,controls,{T("Одна сторона","One-sided"),T("Длинный край","Long edge"),T("Короткий край","Short edge")},
                   (int)ed.duplex,assign(ed.duplex));
        ry+=42;
        label("Качество","Quality");
        v.segments("ps_q_",sx,ry,controls,{T("Черновик","Draft"),T("Обычное","Normal"),T("Высокое","High")},
                   (int)ed.quality,assign(ed.quality));
        ry+=42;
        label("Копии","Copies");
        v.copies("ps_cp",sx,ry,ed.copies,lang_,assign(ed.copies));
        ry+=48;
        v.line(left,ry,inner);
        const float half = (inner-36)/2;
        auto option = [&](const char* id, const char* caption, int col, int row, bool& val) {
            v.toggle(id,caption,left+col*(half+36),ry+8+34*row,half,val,[set=assign(val), val]{set(!val);});
        };
        option("ps_tog_ts",T("Экономия тонера","Save toner"),0,0,ed.toner_save);
        option("ps_tog_sb",T("Пропуск пустых страниц","Skip blank pages"),1,0,ed.skip_blank_pages);
        option("ps_tog_dt",T("Повысить чёткость текста","Darken text"),0,1,ed.darken_text);
        option("ps_tog_tb",T("Весь текст чёрным","All text in black"),1,1,ed.all_text_black);
        y+=432;

        if (!p || !print_settings_.loaded) {
            v.text(telemetry_busy_ ? T("Чтение параметров…","Loading defaults…") :
                   T("Параметры принтера недоступны","Print defaults unavailable"),x,y+20,w-190,13,t.muted);
        } else if (!p->is_default) {
            v.button("ps_setdefault",T("Сделать основным","Set as default"),x,y,181,40,[this] {
                auto* active = ActivePrinter();
                if (!active) return;
                std::string err;
                bool ok = hpc::SetAsDefaultPrinter(active->win_name,err);
                ShowToast(ok ? T("Принтер назначен основным","Default printer changed") : err);
                if (ok) StartDiscoveryAndRefresh();
            });
        }
        if (settings_edited_ && !settings_busy_)
            v.button("ps_revert",T("Отменить","Revert"),x+w-302,y,120,40,[this] {
                edited_settings_ = print_settings_;
                settings_edited_ = false;
                Invalidate();
            },Kind::Bare);
        v.button("ps_apply",settings_busy_ ? T("Сохранение…","Applying…") : T("Применить","Apply"),
                 x+w-172,y,172,40,[this]{ ApplyPrintSettingsAsync(edited_settings_); },
                 ready ? Kind::Primary : Kind::Disabled,glyph::Check);
        FinishPage(y+40-top);
        return;
    }

    bool network = p && !p->ip.empty();
    v.panel(x,y,w,262);
    v.title(T("Параметры устройства","Device preferences"),left,y+30,inner-184,glyph::Power);
    if (!telemetry_.ews_url.empty())
        v.button("ews_open",T("Открыть EWS","Open EWS"),x+w-173,y+13,156,34,
                 [url=telemetry_.ews_url]{wz::OpenUrl(url);},Kind::Link,glyph::Launch);
    v.line(left,y+55,inner);
    v.text(T("Сон через, мин","Sleep after (min)"),left,y+91,140,14,t.text2);
    constexpr int mins[] = {5,15,30,60};
    int selected = int(std::find(std::begin(mins),std::end(mins),ews_sleep_min_)-mins);
    v.segments("ews_slp_",left+144,y+73,231,{"5","15","30","60"},selected,
               [this,mins](int i){ews_sleep_min_=mins[i]; Invalidate();});
    v.toggle("ews_eco",T("Экорежим","Eco mode"),x+w-pad-175,y+77,175,ews_eco_mode_==1,
             [this]{ ews_eco_mode_ = !ews_eco_mode_; Invalidate(); });
    float ew = (inner-18)/2;
    v.text(T("Логин EWS","EWS username"),left,y+136,ew,13,t.text2);
    v.text(T("Пароль","Password"),left+ew+18,y+136,ew,13,t.text2);
    PlaceEdit(c,ews_user_edit_,left,y+152,ew);
    PlaceEdit(c,ews_pass_edit_,left+ew+18,y+152,ew);
    if (!network) v.text(T("Не задан IP-адрес принтера","No printer IP address"),left,y+222,inner-200,14,t.warning);
    else v.text(T("Для пароля нужен доверенный сертификат HTTPS.","A password requires a trusted HTTPS certificate."),
                left,y+222,inner-200,13,t.muted);
    v.button("ews_apply",T("Применить в EWS","Apply to EWS"),x+w-pad-184,y+204,184,38,[this] {
        auto* active = ActivePrinter();
        if (!active || active->ip.empty() || action_busy_) return;
        ews_user_ = Edits().GetUtf8(ews_user_edit_);
        auto password=Edits().GetUtf8(ews_pass_edit_);
        Edits().SetUtf8(ews_pass_edit_,"");
        SavePrefs();
        action_busy_=true;
        Invalidate();
        StartWorker([this,ip=active->ip,u=ews_user_,pw=std::move(password),sleep=ews_sleep_min_,eco=ews_eco_mode_](std::stop_token st) {
            auto r = hpc::SwsApplyDeviceSettings(ip,u,pw,sleep,eco,"",st);
            PostToUi([this,r]{ action_busy_=false; ShowToast(r.message); Invalidate(); });
        });
    },network && !action_busy_ ? Kind::Primary : Kind::Disabled);
    y+=280;
    v.panel(x,y,w,179);
    v.title(T("Обслуживание принтера","Printer maintenance"),left,y+29,inner,glyph::Printer);
    auto run = [this](const char* command, bool reboot = false) {
        const auto* active = ActivePrinter();
        if (!active || active->ip.empty() || action_busy_) return;
        const auto ip = active->ip;
        if (reboot && MessageBoxW(Handle(),wz::Utf8ToWide(T("Перезагрузить принтер?","Restart printer?")).c_str(),
                                  L"HPControl",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2) != IDYES) return;
        auto user = Edits().GetUtf8(ews_user_edit_);
        auto password = Edits().GetUtf8(ews_pass_edit_);
        Edits().SetUtf8(ews_pass_edit_,"");
        action_busy_=true;
        Invalidate();
        StartWorker([this,ip,user,password,command](std::stop_token st) {
            auto r = hpc::SwsTriggerMaintenance(ip,user,password,command,st);
            PostToUi([this,r]{ action_busy_=false; ShowToast(r.message); Invalidate(); });
        });
    };
    float mw = (inner-20)/3;
    auto mode = network && !action_busy_ ? Kind::Regular : Kind::Disabled;
    v.button("ews_cfg",T("Лист конфигурации","Configuration page"),left,y+58,mw,38,[run]{run("config_page");},mode);
    v.button("ews_sup",T("Отчёт о тонере","Supplies report"),left+mw+10,y+58,mw,38,[run]{run("supplies_page");},mode);
    v.button("ews_demo",T("Демо-страница","Demo page"),left+2*(mw+10),y+58,mw,38,[run]{run("demo_page");},mode);
    v.line(left,y+114,inner);
    v.button("ews_reboot",T("Перезагрузить принтер","Restart printer"),left-8,y+125,210,38,[run]{run("reboot",true);},
             mode == Kind::Disabled ? mode : Kind::Danger,glyph::Power);
    FinishPage(y+179-top);
}

void HPControlApp::PaintQueueTab(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w) {
    View v(c,ui);
    const auto& t = v.t;
    const auto* p = ActivePrinter();
    const float top = y, left = x+22, inner = w-44;
    const bool staged = !staged_files_.empty();
    const bool wide = inner >= 790;
    const float panelH = wide ? 300.f : 353.f;
    v.panel(x,y,w,panelH);
    v.title(T("Быстрая печать","Quick print"),left,y+29,inner-174);
    v.button("qp_options",T("Настройки печати","Print settings"),x+w-193,y+12,177,34,
             [this]{ OpenTab(2); },Kind::Link,glyph::Tune);

    float dy = y+58;
    const bool hover = HoveredControl(ui)=="qp_pick";
    c.FillRoundRect(left,dy,left+inner,dy+99,12,hover ? t.surface_hover : t.accent_bg,.63f);
    c.StrokeRoundRect(left,dy,left+inner,dy+99,12,1,t.accent,hover ? .8f : .32f);
    v.icon(staged ? glyph::File : glyph::Upload,left+39,dy+49,28,t.accent);
    std::string name = staged ? wz::WideToUtf8(std::filesystem::path(staged_files_[0]).filename().wstring())
                              : T("Перетащите файлы в окно","Drop files here");
    std::string note = staged ? T("Файлов выбрано  ·  ","Selected files  ·  ") + std::to_string(staged_files_.size())
                              : T("PDF, изображения и текстовые файлы","PDF, images and text files");
    v.text(name,left+73,dy+36,inner-245,16,t.text,Medium);
    v.text(note,left+73,dy+63,inner-245,13,t.muted);
    auto pickLabel = staged ? T("Заменить","Replace") : T("Выбрать файл","Choose file");
    v.text(pickLabel,left+inner-168,dy+49,staged?103.f:149.f,14,t.accent,Medium,Align::Center);
    v.hit("qp_pick",pickLabel,left,dy,inner-(staged?54:0),99,[this]{ChoosePrintFile(false);});
    if (staged) {
        v.tool("qp_clear",T("Убрать файлы","Remove files"),left+inner-47,dy+32,35,glyph::Close,
               [this]{staged_files_.clear(); Invalidate();},Kind::Danger);
    }

    float row = dy+147;
    v.text(T("Копии","Copies"),left,row-18,116,13,t.muted);
    v.copies("qp",left,row,qp_copies_,lang_,[this](int value){qp_copies_=value; Invalidate();});
    float col = left+132;
    float width = inner-132-(wide ? 151 : 0);
    float cw = (width-22)*.28f, fw = (width-22)*.34f, ow = width-cw-fw-22;
    v.text(T("Цвет","Color mode"),col,row-18,cw,13,t.muted);
    v.segments("qp_color_",col,row,cw,{T("Цвет","Color"),T("Ч/Б","Mono")},qp_color_?0:1,
               [this](int i){qp_color_=i==0; Invalidate();});
    col+=cw+11;
    v.text(T("Масштаб","Scaling"),col,row-18,fw,13,t.muted);
    v.segments("qp_fit_",col,row,fw,{T("Вписать","Fit"),T("Заполнить","Fill")},qp_fit_?0:1,
               [this](int i){qp_fit_=i==0; Invalidate();});
    col+=fw+11;
    v.text(T("Ориентация","Orientation"),col,row-18,ow,13,t.muted);
    v.segments("qp_ori_",col,row,ow,{T("Книжная","Portrait"),T("Альбомная","Landscape")},qp_landscape_?1:0,
               [this](int i){qp_landscape_=i==1; Invalidate();});
    v.button("qp_print",T("Печатать","Print"),left+inner-136,wide ? row-2 : row+51,136,40,[this] {
        if (staged_files_.empty()) ChoosePrintFile(true);
        else PrintFilesAsync(staged_files_);
    },p ? Kind::Primary : Kind::Disabled,glyph::Printer);
    row+=wide ? 51 : 104;
    v.line(left,row,inner);
    v.text(T("Тестовая страница","Test page"),left,row+21,165,13,t.muted);
    v.button("qp_win_test","Windows",left+170,row+5,100,32,[this] {
        if (const auto* active=ActivePrinter()) {
            std::string err;
            bool ok = hpc::PrintWindowsTestPage(Handle(),active->win_name,err);
            ShowToast(ok ? T("Тест Windows отправлен","Windows test page sent") : err);
        }
    },p ? Kind::Link : Kind::Disabled);
    v.button("qp_cmyk_test","CMYK",left+276,row+5,95,32,[this]{PrintColorTest();},p ? Kind::Link : Kind::Disabled,glyph::Palette);

    y+=panelH+18;
    const float height = jobs_.empty() ? 213.f : 76.f + jobs_.size()*66.f;
    v.panel(x,y,w,height);
    v.title(T("Очередь печати","Print queue") + std::string("  ·  ") + std::to_string(jobs_.size()),left,y+30,inner-254);
    v.tool("q_refresh",T("Обновить очередь","Refresh queue"),x+w-190,y+13,34,glyph::Refresh,
           [this]{ RefreshJobsAsync(); },p ? Kind::Bare : Kind::Disabled);
    v.button("q_purge",T("Очистить всё","Clear all"),x+w-151,y+13,131,34,[this] {
        auto* active = ActivePrinter();
        if (!active) return;
        auto name = active->win_name;
        if (MessageBoxW(Handle(),wz::Utf8ToWide(T("Отменить все задания печати?","Cancel all print jobs?")).c_str(),
                        L"HPControl",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2) != IDYES) return;
        StartWorker([this,name](std::stop_token) {
            std::string err;
            bool ok = hpc::ControlPrinterQueue(name,PRINTER_CONTROL_PURGE,err);
            PostToUi([this,ok,err]{
                ShowToast(ok ? T("Очередь очищена","Queue cleared") : err);
                RefreshJobsAsync();
            });
        });
    },jobs_.empty() || !p ? Kind::Disabled : Kind::Danger,glyph::Delete);
    v.line(left,y+59,inner);
    if (jobs_.empty()) {
        v.icon(glyph::Queue,x+w/2,y+109,29,t.muted);
        v.text(!p ? T("Выберите принтер","Select a printer")
               : p->is_paused ? T("Очередь приостановлена","Queue paused")
               : T("В очереди нет заданий","No pending jobs"),left,y+154,inner,16,t.text2,Medium,Align::Center);
    }
    float jy = y+60;
    for (const auto& job : jobs_) {
        if (jy+66<=kHeaderH) { jy+=66; continue; }
        if (jy>=c.HeightDip()) break;
        const auto jid = job.job_id;
        const auto printer = p ? p->win_name : "";
        const bool paused = (job.status_flags & JOB_STATUS_PAUSED)!=0;
        auto execute = [this,printer,jid](DWORD command) {
            std::string err;
            bool ok = hpc::ControlPrintJob(printer,jid,command,err);
            ShowToast(ok ? T("Очередь обновлена","Queue updated") : err);
            RefreshJobsAsync();
        };
        v.icon(glyph::Page,left+10,jy+33,19,t.muted);
        v.text(job.document,left+35,jy+21,inner-230,14,t.text,Medium);
        std::string meta = "#" + std::to_string(jid) + "   ·   " + job.status_text + "   ·   " + hpc::FormatBytes(job.size_bytes,lang_);
        if (job.total_pages>0) meta+="   ·   " + Count(job.pages_printed) + " / " + Count(job.total_pages);
        v.text(meta,left+35,jy+44,inner-230,13,t.muted);
        v.button("jp_"+std::to_string(jid),paused ? T("Продолжить","Resume") : T("Пауза","Pause"),
                 x+w-207,jy+16,133,34,[execute,paused]{ execute(paused ? JOB_CONTROL_RESUME : JOB_CONTROL_PAUSE); },
                 Kind::Regular,paused ? glyph::Play : glyph::Pause);
        v.tool("jd_"+std::to_string(jid),T("Отменить задание","Cancel job"),x+w-60,jy+16,34,glyph::Close,
               [execute]{execute(JOB_CONTROL_DELETE);},Kind::Danger);
        jy+=66;
        if (&job != &jobs_.back()) v.line(left,jy,inner);
    }
    FinishPage(y+height-top);
}

void HPControlApp::PaintDeviceTab(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w) {
    View v(c,ui);
    const auto& t = v.t;
    const auto* p = ActivePrinter();
    const auto& tel = telemetry_;
    const float top = y, left = x+22, inner = w-44;
    v.segments("device_view_",x,y,std::min(w-170,540.f),
               {T("Принтеры","Printers"),T("Сведения","Details"),T("История расхода","Usage history")},
               device_view_,[this](int i){OpenTab(4); device_view_=i;},40);
    if (device_view_ == 0) {
        v.button("dev_rescan",discovery_busy_ ? T("Поиск…","Searching…") : T("Найти заново","Search again"),
                 x+w-155,y+1,155,38,[this]{StartDiscoveryAndRefresh();},
                 discovery_busy_ ? Kind::Disabled : Kind::Regular,glyph::Refresh);
    } else if (device_view_ == 1) {
        v.button("dev_copy_diag",T("Диагностика","Diagnostics"),x+w-155,y+1,155,38,
                 [this]{CopyDiagnosticsToClipboard();},Kind::Regular,glyph::Copy);
    }
    y+=58;
    if (device_view_ == 0) {
        float height = 68 + std::max<size_t>(1,printers_.size())*75.f;
        v.panel(x,y,w,height);
        v.title(T("Доступные принтеры","Available printers"),left,y+29,inner,glyph::Printer);
        float row = y+57;
        if (!p) {
            v.text(discovery_busy_ ? T("Идёт поиск…","Searching…") : T("Принтеры не найдены","No printers found"),
                   left,row+28,inner,14,t.muted,Normal,Align::Center);
        }
        for (int i=0; i<(int)printers_.size(); ++i) {
            if (row+75<=kHeaderH) {row+=75; continue;}
            if (row>=c.HeightDip()) break;
            const auto& pr = printers_[i];
            bool active = active_printer_idx_ == i;
            auto id = "dev_sel_"+std::to_string(i);
            if (active || HoveredControl(ui)==id)
                c.FillRoundRect(x+12,row,x+w-12,row+69,11,active?t.accent_bg:t.surface_hover);
            const float dotX=left+13;
            c.StrokeCircle(dotX,row+34,8.5f,1.5f,active?t.accent:t.muted);
            if (active) c.FillCircle(dotX,row+34,5,t.accent);
            v.text(pr.win_name,left+39,row+22,inner-188,15,t.text,Medium);
            std::string info = pr.ip.empty() ? pr.port_name : pr.ip;
            if (pr.is_default) info+=T("   ·   По умолчанию в Windows","   ·   Windows default");
            v.text(info,left+39,row+46,inner-188,13,t.muted);
            v.text(active ? T("Выбран","Selected") : T("Выбрать","Select"),
                   left+inner-144,row+34,130,13.5f,active ? t.accent : t.text2,Medium,Align::Right);
            v.radio(id,pr.win_name,x+12,row,w-24,69,active,[this,i]{SelectPrinter(i);});
            row+=75;
        }
        y+=height+18;
        v.panel(x,y,w,124);
        v.title(T("Подключение по IP","Connect by IP"),left,y+28,inner,glyph::Network);
        v.text(T("IP-адрес","IP address"),left,y+79,110,14,t.text2);
        float ew=std::min(300.f,inner-273);
        PlaceEdit(c,manual_ip_edit_,left+113,y+61,ew);
        v.button("dev_connect_ip",T("Подключить","Connect"),left+126+ew,y+60,144,38,[this] {
            auto address = wz::Trim(Edits().GetUtf8(manual_ip_edit_));
            if (!address.empty() && !hpc::IsIpv4Address(address)) {
                ShowToast(T("Проверьте адрес IPv4","Check the IPv4 address"));
                return;
            }
            manual_ip_=address;
            SavePrefs();
            StartDiscoveryAndRefresh();
        },discovery_busy_ ? Kind::Disabled : Kind::Primary);
        FinishPage(y+124-top);
        return;
    }
    if (manual_ip_edit_) Edits().SetVisible(manual_ip_edit_,false);
    if (device_view_ == 2) {
        const float col = (inner-161)/5;
        int rows = (int)history_.size();
        v.panel(x,y,w,rows ? 120+rows*58.f : 184);
        v.title(T("История расхода","Usage history"),left,y+30,inner-162,glyph::History);
        v.text("history.csv",x+w-170,y+30,148,13,t.muted,Normal,Align::Right);
        if (!rows) {
            v.text(T("Здесь появятся показания при изменении уровня тонера или счётчика страниц.",
                     "Levels are recorded when the page count or cartridge level changes."),
                   left,y+105,inner,14,t.muted,Normal,Align::Center);
            FinishPage(y+184-top);
            return;
        }
        v.line(left,y+58,inner);
        v.text(T("Дата и принтер","Date and printer"),left,y+82,160,13,t.muted,Medium);
        v.text(T("Страницы","Pages"),left+161,y+82,col,13,t.muted,Medium,Align::Center);
        const char* channel[] = {"C","M","Y","K"};
        for (int i=0;i<4;++i) {
            float cx = left+161+(i+1.5f)*col;
            c.FillCircle(cx-10,y+82,5,TonerColor(channel[i],t));
            v.text(channel[i],cx+1,y+82,20,13,t.text,Medium);
        }
        y+=103;
        for (auto it=history_.rbegin();it!=history_.rend();++it) {
            if (y+58 >= kHeaderH && y < c.HeightDip()) {
                v.line(left,y,inner);
                v.text(it->timestamp,left,y+18,158,13,t.text,Medium);
                v.text(it->printer,left,y+39,158,12,t.muted);
                const int values[] = {it->total_pages,it->c_pct,it->m_pct,it->y_pct,it->k_pct};
                for (int i=0;i<5;++i)
                    v.text(Count(values[i],i?"%":""),left+161+i*col,y+29,col,14,t.text2,Medium,Align::Center);
            }
            y+=58;
        }
        FinishPage(y+17-top);
        return;
    }

    // Keep the original display and protocol messages available even when summarized on the dashboard.
    const bool empty = tel.lcd_lines.empty() && tel.alerts.empty();
    float noticeH = empty ? 105.f : 70.f;
    for (const auto* lines : {&tel.lcd_lines,&tel.alerts}) {
        for (const auto& msg : *lines) noticeH+=c.MeasureTextHeightUtf8(msg,inner,13.5f)+10;
    }
    v.panel(x,y,w,noticeH);
    v.title(T("Сообщения принтера","Printer messages"),left,y+28,inner-166,glyph::Info);
    if (!tel.ews_url.empty())
        v.button("dev_ews",T("Открыть EWS","Open EWS"),x+w-176,y+11,159,34,
                 [url=tel.ews_url]{wz::OpenUrl(url);},Kind::Link,glyph::Launch);
    float ly=y+51;
    if (empty) v.text(T("Нет сообщений","No messages"),left,ly+16,inner,14,t.muted);
    for (const auto* lines : {&tel.lcd_lines,&tel.alerts}) {
        for (const auto& msg : *lines) {
            const float h = c.MeasureTextHeightUtf8(msg,inner,13.5f);
            c.DrawTextUtf8(msg,left,ly,inner,h+2,13.5f,lines==&tel.alerts?t.warning:t.text2,false,Align::Left,true);
            ly+=h+10;
        }
    }
    y+=noticeH+17;
    if (p) {
        const std::pair<const char*,std::string> details[] = {
            {T("Модель","Model"),tel.model.empty()?p->model:tel.model},
            {T("IP-адрес","IP address"),p->ip},
            {T("MAC-адрес","MAC address"),tel.mac.empty()?p->mac:tel.mac},
            {T("Прошивка","Firmware"),tel.firmware.empty()?p->firmware:tel.firmware},
            {T("Время работы","Uptime"),hpc::FormatUptime(tel.uptime_sec,lang_)},
            {T("Опрос","Poll duration"),tel.latency_ms>0?Count((int)tel.latency_ms,T(" мс"," ms")):"—"},
            {T("Драйвер","Driver"),p->driver},
            {T("Порт","Port"),p->port_name},
            {"IPP",p->ipp_uri},
            {T("Сканер","Scanner"),scan_caps_.endpoint},
        };
        v.panel(x,y,w,121+std::size(details)*33.f);
        v.title(T("Подключение","Connection"),left,y+28,inner,glyph::Network);
        const std::pair<const char*,bool> protocols[] = {
            {"SWS",tel.proto_sws_ok},{"IPP",tel.proto_ipp_ok},{"LEDM",tel.proto_ledm_ok},
            {"SNMP",tel.proto_snmp_ok},{"eSCL",tel.proto_escl_ok},{"WIA",tel.proto_wia_ok},{"PDF-IPP",tel.supports_pdf_ipp}
        };
        float px = left;
        for (auto [protocol,ok] : protocols) {
            c.FillCircle(px+5,y+69,4.5f,ok ? t.success : t.muted,ok ? 1.f : .55f);
            v.text(protocol,px+17,y+69,66,13,ok ? t.text : t.muted,Medium);
            px+=inner/7;
        }
        v.line(left,y+96,inner);
        y+=109;
        for (const auto& [key,value] : details) {
            v.text(key,left,y+15,168,13.5f,t.muted);
            v.text(value.empty() ? "—" : value,left+172,y+15,inner-172,13.5f,t.text);
            y+=33;
        }
        y+=12;
        auto& n = tel.counters;
        if (n.has_data) {
            y+=17;
            const std::pair<const char*,int> counts[] = {
                {T("Всего","Total"),n.total},{T("Цветные","Color"),n.color},{T("Чёрно-белые","Mono"),n.mono},
                {T("Печать","Print"),n.print_total},{T("Копии","Copies"),n.copy_total},{T("Сканы","Scans"),n.scan_total},
                {T("Факс","Fax"),n.fax_total},{T("Двусторонняя печать","Duplex"),n.duplex_total}
            };
            const auto available = std::count_if(std::begin(counts),std::end(counts),[](auto& entry){return entry.second>=0;});
            v.panel(x,y,w,71+available*33.f);
            v.title(T("Счётчики страниц","Page counters"),left,y+28,inner,glyph::Page);
            y+=55;
            for (auto [caption,value] : counts) if (value>=0) {
                v.text(caption,left,y+15,171,13.5f,t.muted);
                v.text(Count(value),left+172,y+15,inner-172,14,t.text,Medium);
                y+=33;
            }
            y+=16;
        }
    }
    FinishPage(y-top);
}

void HPControlApp::PaintAppTab(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w) {
    View v(c,ui);
    const auto& t = v.t;
    const float top=y, left=x+22, inner=w-44;
    const float fw=std::min(354.f,inner-225), sx=x+w-22-fw;

    v.panel(x,y,w,161);
    v.title(T("Оформление","Appearance"),left,y+28,inner,glyph::Palette);
    v.text(T("Тема","Theme"),left,y+77,215,14,t.text);
    v.segments("app_theme_",sx,y+59,fw,{T("Светлая","Light"),T("Тёмная","Dark")},t.is_dark?1:0,[this](int i) {
        SetTheme(Palette(i==1));
        SavePrefs();
    });
    v.text(T("Язык интерфейса","Language"),left,y+123,215,14,t.text);
    v.segments("app_language_",sx,y+105,fw,{"Русский","English"},lang_==hpc::Lang::Ru?0:1,[this](int i) {
        lang_=i==0 ? hpc::Lang::Ru : hpc::Lang::En;
        SavePrefs();
        Invalidate();
        if (!jobs_.empty()) RefreshJobsAsync();
    });
    y+=177;

    PaintShortcut(c,ui,x,y,w);
    y+=153;

    v.panel(x,y,w,285);
    v.title(T("Работа в фоне","Background activity"),left,y+29,inner,glyph::Alarm);
    v.toggle("app_tray",T("Сворачивать в трей при закрытии","Minimize to tray on close"),left,y+57,inner,minimize_to_tray_,
             [this]{ minimize_to_tray_=!minimize_to_tray_; SavePrefs(); Invalidate(); });
    v.toggle("app_auto",T("Запускать вместе с Windows","Start with Windows"),left,y+97,inner,autostart_,[this] {
        auto r = wz::ChangeAutostart(L"HPControl",!autostart_);
        autostart_=r.enabled;
        if (!r.success) ShowToast(T("Ошибка автозапуска","Could not update startup settings"));
        Invalidate();
    });
    v.toggle("app_alert",T("Уведомлять о низком уровне тонера","Notify when toner runs low"),left,y+137,inner,low_toner_alerts_,
             [this]{ low_toner_alerts_=!low_toner_alerts_; SavePrefs(); Invalidate(); });
    v.text(T("Порог уведомления","Alert threshold"),left,y+201,215,14,t.text);
    const int thresholds[] = {10,15,20};
    v.segments("app_thr_",sx,y+183,fw,{"10%","15%","20%"},
               (int)(std::find(std::begin(thresholds),std::end(thresholds),low_toner_threshold_)-thresholds),
               [this,thresholds](int i){
                   low_toner_threshold_=thresholds[i];
                   for (auto& s : telemetry_.supplies) {
                       s.low_threshold=low_toner_threshold_;
                       if (s.level_pct>=0) s.is_warning=s.level_pct<=low_toner_threshold_;
                   }
                   SavePrefs();
                   Invalidate();
                   RefreshTelemetryAsync(false);
               });
    v.text(T("Обновлять статус","Refresh status"),left,y+247,215,14,t.text);
    const int periods[] = {15,30,60,0};
    v.segments("app_poll_",sx,y+229,fw,{T("15 с","15 s"),T("30 с","30 s"),T("1 мин","1 min"),T("Вручную","Manual")},
               (int)(std::find(std::begin(periods),std::end(periods),poll_interval_sec_)-periods),
               [this,periods](int i){poll_interval_sec_=periods[i]; RestartPollTimer(); SavePrefs(); Invalidate();});
    y+=301;
    v.panel(x,y,w,99);
    v.title(T("Папка сканов","Scan folder"),left,y+29,inner-226,glyph::Folder);
    v.text(wz::WideToUtf8(scan_folder_),left,y+65,inner-215,13,t.text2);
    v.button("app_pick_dir",T("Изменить","Change"),left+inner-205,y+33,100,35,[this] {
        auto r=wz::ChoosePath(Handle(),wz::DialogKind::Folder,wz::Utf8ToWide(T("Папка сканов","Scan folder")));
        if (!r.Cancelled() && !r.path.empty()) {
            scan_folder_=r.path.wstring();
            SavePrefs();
            Invalidate();
        }
    });
    v.button("app_open_dir",T("Открыть","Open"),left+inner-96,y+33,96,35,[this] {
        std::error_code ec;
        std::filesystem::create_directories(scan_folder_,ec);
        if (ec) ShowToast(T("Не удалось открыть папку","Cannot open folder"));
        else wz::OpenUrl(wz::WideToUtf8(scan_folder_));
    });
    y+=120;
    char stats[160];
    std::snprintf(stats,sizeof(stats),"HPControl  " WZ_APP_VERSION_STR "    ·    WinZero    ·    %.1f ms    ·    %.1f MB    ·    CPU %.1f%%",
                  boot_ms_,stats_.ram_mb,stats_.cpu_pct);
    v.text(stats,x+3,y+13,w-6,12.5f,t.muted);
    FinishPage(y+26-top);
}

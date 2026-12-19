#include "app.h"

#include "ui_kit.h"
#include "image_ops.h"
#include "scanner_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

bool NearPt(float ax, float ay, float bx, float by, float r = 10.0f) {
    return std::fabs(ax - bx) <= r && std::fabs(ay - by) <= r;
}

}  // namespace

hpc::ScanOptions& HPControlApp::CropSettings() {
    return scan_view_==2 && side_<2 ? passport_[side_].crop : scan_opts_;
}

void HPControlApp::HandleCropMouse(UINT msg, float xDip, float yDip, bool& handled) {
    if (!scan_preview_valid_ || !ReadyForInput() ||
        (scan_view_==0 && (active_scan_page_ < 0 || active_scan_page_ >= (int)scan_pages_.size()))) {
        return;
    }
    auto& crop=CropSettings();
    const float pw = scan_img_r_ - scan_img_l_;
    const float ph = scan_img_b_ - scan_img_t_;
    if (pw < 20.0f || ph < 20.0f) return;

    float cl = std::clamp(crop.crop_l, 0.0f, 0.95f);
    float ct = std::clamp(crop.crop_t, 0.0f, 0.95f);
    float cr = std::clamp(crop.crop_r, cl + 0.05f, 1.0f);
    float cb = std::clamp(crop.crop_b, ct + 0.05f, 1.0f);

    float bx0 = scan_img_l_ + cl * pw;
    float by0 = scan_img_t_ + ct * ph;
    float bx1 = scan_img_l_ + cr * pw;
    float by1 = scan_img_t_ + cb * ph;

    if (msg == WM_LBUTTONDOWN) {
        if (yDip < kHeaderH || xDip < scan_img_l_ - 8.0f || xDip > scan_img_r_ + 8.0f ||
            yDip < scan_img_t_ - 8.0f || yDip > scan_img_b_ + 8.0f) {
            return;
        }
        CropDrag mode = CropDrag::None;
        if (NearPt(xDip, yDip, bx0, by0)) mode = CropDrag::TL;
        else if (NearPt(xDip, yDip, bx1, by0)) mode = CropDrag::TR;
        else if (NearPt(xDip, yDip, bx0, by1)) mode = CropDrag::BL;
        else if (NearPt(xDip, yDip, bx1, by1)) mode = CropDrag::BR;
        else if (xDip >= bx0 && xDip <= bx1 && yDip >= by0 && yDip <= by1) mode = CropDrag::Move;

        if (mode != CropDrag::None) {
            crop_drag_ = mode;
            drag_start_x_ = xDip;
            drag_start_y_ = yDip;
            drag_orig_l_ = cl;
            drag_orig_t_ = ct;
            drag_orig_r_ = cr;
            drag_orig_b_ = cb;
            crop.area_preset = hpc::ScanAreaPreset::Custom;
            SetCapture(Handle());
            handled = true;
            Invalidate();
        }
    } else if (msg == WM_MOUSEMOVE && crop_drag_ != CropDrag::None) {
        float dx = (xDip - drag_start_x_) / pw;
        float dy = (yDip - drag_start_y_) / ph;
        float nl = drag_orig_l_, nt = drag_orig_t_, nr = drag_orig_r_, nb = drag_orig_b_;
        const float minSz = 0.05f;

        switch (crop_drag_) {
            case CropDrag::Move: {
                float bw = nr - nl, bh = nb - nt;
                nl = std::clamp(nl + dx, 0.0f, 1.0f - bw);
                nt = std::clamp(nt + dy, 0.0f, 1.0f - bh);
                nr = nl + bw;
                nb = nt + bh;
                break;
            }
            case CropDrag::TL:
                nl = std::clamp(nl + dx, 0.0f, nr - minSz);
                nt = std::clamp(nt + dy, 0.0f, nb - minSz);
                break;
            case CropDrag::TR:
                nr = std::clamp(nr + dx, nl + minSz, 1.0f);
                nt = std::clamp(nt + dy, 0.0f, nb - minSz);
                break;
            case CropDrag::BL:
                nl = std::clamp(nl + dx, 0.0f, nr - minSz);
                nb = std::clamp(nb + dy, nt + minSz, 1.0f);
                break;
            case CropDrag::BR:
                nr = std::clamp(nr + dx, nl + minSz, 1.0f);
                nb = std::clamp(nb + dy, nt + minSz, 1.0f);
                break;
            default: break;
        }
        crop.crop_l = nl;
        crop.crop_t = nt;
        crop.crop_r = nr;
        crop.crop_b = nb;
        if (scan_view_==2) passport_sheet_.reset();
        handled = true;
        Invalidate();
    } else if (msg == WM_LBUTTONUP && crop_drag_ != CropDrag::None) {
        crop_drag_ = CropDrag::None;
        if (GetCapture() == Handle()) ReleaseCapture();
        handled = true;
        Invalidate();
    }
}


using namespace hpc::ui;

namespace {
void DrawEmptyPreview(View& v, float x, float y, float w, float h, bool connected, hpc::Lang lang) {
    auto& c = v.c;
    const auto& t = v.t;
    const float cx=x+w/2, cy=y+h/2-39;
    for (float dy=24; dy<h-14; dy+=20)
        for (float dx=20; dx<w-14; dx+=20)
            c.FillCircle(x+dx,y+dy,1,t.muted,.18f);
    c.FillRoundRect(cx-30,cy-41,cx+30,cy+41,7,t.surface);
    c.StrokeRoundRect(cx-30,cy-41,cx+30,cy+41,7,1,t.border);
    for (int i=0;i<5;++i)
        c.FillRoundRect(cx-18,cy-23+i*10,cx+(i==4?3:18),cy-20+i*10,1.5f,t.muted,.48f);
    c.FillRect(cx-29,cy-2,cx+29,cy+40,t.accent,.09f);
    c.Line(cx-44,cy-2,cx+44,cy-2,2,t.accent);
    for (float side : {-1.f,1.f}) for (float end : {-1.f,1.f}) {
        c.Line(cx+side*40,cy+end*50,cx+side*27,cy+end*50,2,t.accent);
        c.Line(cx+side*40,cy+end*50,cx+side*40,cy+end*37,2,t.accent);
    }
    v.text(hpc::Tr(lang,"Здесь появится скан","Your scan will appear here"),
           x+5,cy+86,w-10,16,t.text,Medium,Align::Center);
    v.text(connected ? hpc::Tr(lang,"Положите оригинал в сканер","Place an original in the scanner")
                     : hpc::Tr(lang,"Проверьте подключение сканера","Check your scanner connection"),
           x+5,cy+112,w-10,13,t.muted,Normal,Align::Center);
}
} // namespace

void HPControlApp::PaintScanTab(wz::Canvas& c, wz::UiContext& ui, float x, float y, float w, float viewH) {
    View v(c,ui);
    const auto& t = v.t;
    const auto& caps = scan_caps_;
    const bool probing = scan_probe_busy_ || discovery_busy_;
    const bool connected = caps.available && ActivePrinter() && !doc_busy_;
    const bool hasPage = active_scan_page_ >= 0 && active_scan_page_ < (int)scan_pages_.size();
    const bool narrow = w < 780;
    const float cw = std::clamp(w*.36f,272.f,341.f);
    const float pad = narrow ? 16.f : 20.f;
    const bool shortWindow = viewH < 574;
    const float height = std::max(436.f,viewH);
    const float fx = x+pad, fw = cw-2*pad;
    const float rx = x+cw+(narrow ? 14 : 18);
    const float rw = w-(rx-x);
    const float tx = rx+14, tw = rw-28;
    const float gap = std::clamp((height-(shortWindow ? 436 : 574))/5.f,0.f,14.f);
    const float optionH = shortWindow ? 31.f : 36.f;
    const float step = shortWindow ? 41.f : 53.f;
    v.panel(x,y,cw,height);
    v.panel(rx,y,rw,height);

    std::string status = connected ? caps.engine : probing ? T("Поиск сканера…","Finding scanner…") : T("Сканер не найден","Scanner unavailable");
    if (connected && caps.has_adf)
        status+=caps.adf_loaded ? T("  ·  АПД загружен","  ·  ADF loaded") : T("  ·  АПД пуст","  ·  ADF empty");
    else if (connected && !caps.scanner_state.empty() && caps.scanner_state!="Unknown")
        status+="  ·  " + caps.scanner_state;
    c.FillCircle(fx+5,y+29,4.5f,connected ? t.success : probing ? t.accent : t.muted);
    v.text(status,fx+18,y+29,fw-55,13,t.text2,Medium);
    v.tool("sc_probe",T("Проверить сканер","Check scanner"),fx+fw-32,y+13,32,glyph::Refresh,
           [this]{RefreshCurrent();},probing || scan_busy_ ? Kind::Disabled : Kind::Bare);
    if (!shortWindow) v.line(fx,y+53,fw);

    float ly = y+(shortWindow ? 56 : 74);
    auto section = [&](const char* ru, const char* en){
        v.text(T(ru,en),fx,ly,fw,13.5f,t.text2,Medium);
        ly+=shortWindow ? 14 : 18;
    };
    section("Источник","Source");
    v.segments("sc_src_",fx,ly,fw,{T("Авто","Auto"),T("Стекло","Flatbed"),T("АПД","ADF")},
               (int)scan_opts_.source,[this](int i){
        if (i==2 && scan_caps_.available && !scan_caps_.has_adf) {
            ShowToast(T("У сканера нет автоподатчика","No document feeder detected"));
            return;
        }
        scan_opts_.source = (hpc::ScanSource)i;
        Invalidate();
    },optionH);
    ly+=step+gap;
    section("Режим цвета","Color mode");
    v.segments("sc_clr_",fx,ly,fw,{T("Цвет","Color"),T("Серый","Gray"),T("Ч/Б","B&W")},(int)scan_opts_.color_mode,
               [this](int i){scan_opts_.color_mode=(hpc::ScanColor)i; Invalidate();},optionH);
    ly+=step+gap;
    section("Разрешение, dpi","Resolution, dpi");
    auto dpis=caps.dpis.empty()?std::vector<int>{150,200,300,600}:caps.dpis;
    if (dpis.size()>5) {
        std::erase_if(dpis,[&](int n){return n!=scan_opts_.dpi && n!=150 && n!=200 && n!=300 && n!=600;});
    }
    std::vector<std::string> resolutions;
    for (int dpi:dpis) resolutions.push_back(std::to_string(dpi));
    v.segments("sc_dpi_",fx,ly,fw,resolutions,
               (int)(std::find(dpis.begin(),dpis.end(),scan_opts_.dpi)-dpis.begin()),
               [this,dpis](int i){scan_opts_.dpi=dpis[i]; Invalidate();},optionH);
    ly+=step+gap;
    char dims[64];
    std::snprintf(dims,sizeof(dims),"%.0f × %.0f %s",
                  (scan_opts_.crop_r-scan_opts_.crop_l)*caps.max_width_300*25.4f/300,
                  (scan_opts_.crop_b-scan_opts_.crop_t)*caps.max_height_300*25.4f/300,T("мм","mm"));
    v.text(dims,fx+fw*.43f,ly,fw*.57f,12.5f,t.muted,Normal,Align::Right);
    section("Область","Scan area");
    auto area=[this](int i) {
        auto& o=scan_opts_;
        o.area_preset=(hpc::ScanAreaPreset)i;
        if (o.area_preset!=hpc::ScanAreaPreset::Custom)
            hpc::ComputePresetCrop(o.area_preset,scan_caps_,o.crop_l,o.crop_t,o.crop_r,o.crop_b);
        Invalidate();
    };
    const int preset=(int)scan_opts_.area_preset;
    v.segments("sc_ar1_",fx,ly,fw,{T("Вся","Full"),"A4","A5"},preset,area,optionH);
    v.segments("sc_ar2_",fx,ly+optionH+4,fw,{"10×15",T("ID-карта","ID card"),T("Своя","Custom")},
               preset-3,[area](int i){area(i+3);},optionH);
    ly+=2*optionH+14+gap;
    v.toggle("sc_enh",T("Автоулучшение","Auto-enhance"),fx,ly,fw,scan_opts_.auto_enhance,
             [this]{scan_opts_.auto_enhance=!scan_opts_.auto_enhance; Invalidate();});
    v.toggle("sc_crop",T("Обрезать поля","Auto-crop margins"),fx,ly+35,fw,scan_opts_.auto_crop,
             [this]{scan_opts_.auto_crop=!scan_opts_.auto_crop; Invalidate();});

    float sy = y+height-(shortWindow ? 56 : 107);
    if (scan_busy_) {
        float progressW = shortWindow ? fw-46 : fw;
        if (shortWindow) v.tool("sc_cancel",T("Отменить сканирование","Cancel scan"),fx+fw-38,sy,38,
                                glyph::Close,[this]{CancelScan();},Kind::Danger);
        else v.button("sc_cancel",T("Отменить сканирование","Cancel scan"),fx,sy,fw,42,[this]{CancelScan();},Kind::Danger,glyph::Close);
        ui.ProgressBar(c,fx,sy+(shortWindow ? 3 : 53),progressW,6,scan_progress_,v.blue);
        v.text(scan_status_text_,fx,sy+(shortWindow ? 27 : 77),progressW,12.5f,t.muted,Normal,Align::Center);
    } else if (doc_busy_) {
        v.text(doc_status_,fx,sy+22,fw,14,t.accent,Medium,Align::Center);
    } else if (shortWindow) {
        float scanW = std::floor(fw*.54f);
        v.button("sc_go",T("Сканировать","Scan"),fx,sy,scanW,40,[this]{TriggerScanAsync(false);},
                 connected ? Kind::Primary : Kind::Disabled);
        v.button("sc_prev",T("Просмотр","Preview"),fx+scanW+7,sy,fw-scanW-7,40,[this]{TriggerScanAsync(true);},
                 connected ? Kind::Regular : Kind::Disabled);
    } else {
        v.button("sc_go",T("Сканировать","Scan"),fx,sy,fw,42,[this]{TriggerScanAsync(false);},
                 connected ? Kind::Primary : Kind::Disabled,glyph::Scan);
        v.button("sc_prev",T("Предпросмотр","Preview"),fx,sy+50,fw,38,[this]{TriggerScanAsync(true);},
                 connected ? Kind::Regular : Kind::Disabled,glyph::Photo);
    }
    FinishPage(height);

    float ay = y+59;
    if (!hasPage) {
        v.title(T("Предпросмотр","Preview"),rx+21,y+30,rw-152);
        v.button("sc_import",T("Из файла","Open file"),rx+rw-131,y+13,115,34,
                 [this]{LoadImages(Input::Scan);},ReadyForInput()?Kind::Link:Kind::Disabled,glyph::Folder);
        const float h=height-75;
        c.FillRoundRect(tx,ay,tx+tw,ay+h,11,t.is_dark ? t.bg : t.surface2,.80f);
        DrawEmptyPreview(v,tx,ay,tw,h,connected,lang_);
        return;
    }

    auto& page = scan_pages_[active_scan_page_];
    const auto& img = *page.image;
    const std::string counter = std::to_string(active_scan_page_+1) + " / " + std::to_string(scan_pages_.size());
    const bool mini = tw<435;
    v.text(mini ? counter : T("Страница ","Page ")+counter,tx+4,y+29,tw-265,14,t.text,Medium);
    auto transform = [this](int action) {
        if (active_scan_page_<0 || active_scan_page_ >= (int)scan_pages_.size()) return;
        auto& pg=scan_pages_[active_scan_page_];
        switch (action) {
        case 0: pg.rotation_deg=(pg.rotation_deg+270)%360; break;
        case 1: pg.rotation_deg=(pg.rotation_deg+90)%360; break;
        case 2: pg.enhanced=!pg.enhanced; break;
        case 3: pg.auto_cropped=!pg.auto_cropped; break;
        case 4:
            pg.rotation_deg=0;
            pg.flipped=pg.enhanced=pg.auto_cropped=false;
            scan_opts_.area_preset=hpc::ScanAreaPreset::Full;
            scan_opts_.crop_l=scan_opts_.crop_t=0;
            scan_opts_.crop_r=scan_opts_.crop_b=1;
            break;
        }
        RebuildPageImage(pg);
        Invalidate();
    };
    float bx = tx+tw-222;
    v.tool("sc_import",T("Добавить изображение","Add image"),bx-37,y+12,34,glyph::Add,
           [this]{LoadImages(Input::Scan);},ReadyForInput()?Kind::Bare:Kind::Disabled);
    const char* ids[] = {"sc_rot_l","sc_rot_r","sc_enh_now","sc_acrop_now","sc_reset_img"};
    const char* names[] = {T("Повернуть влево","Rotate left"),T("Повернуть вправо","Rotate right"),
        T("Улучшить","Enhance"),T("Обрезать поля","Crop margins"),T("Сбросить изменения","Reset edits")};
    const wchar_t symbols[] = {glyph::RotateLeft,glyph::RotateRight,glyph::Enhance,glyph::Crop,glyph::Refresh};
    for (int i=0;i<5;++i) {
        bool on = (i==2 && page.enhanced) || (i==3 && page.auto_cropped);
        v.tool(ids[i],names[i],bx+37*i,y+12,34,symbols[i],[transform,i]{transform(i);},on?Kind::Selected:Kind::Bare);
    }
    v.tool("sc_del_pg",T("Удалить страницу","Delete page"),tx+tw-34,y+12,34,glyph::Delete,[this] {
        if (active_scan_page_<0 || active_scan_page_>=(int)scan_pages_.size()) return;
        scan_pages_.erase(scan_pages_.begin()+active_scan_page_);
        active_scan_page_=std::min(active_scan_page_,(int)scan_pages_.size()-1);
        Invalidate();
    },Kind::Danger);

    const float ey = y+height-54;
    const float areaB = ey - (scan_pages_.size()>1 ? 93 : 16);
    c.FillRoundRect(tx,ay,tx+tw,areaB,10,t.is_dark?t.bg:t.surface2);
    if (!img.Empty()) {
        const float scale = std::min((tw-32)/img.w,(areaB-ay-32)/img.h);
        const float dw=img.w*scale, dh=img.h*scale;
        float ix=tx+(tw-dw)/2, iy=ay+(areaB-ay-dh)/2;
        c.DrawImage(img,ix,iy,ix+dw,iy+dh);
        DrawCrop(c,ix,iy,dw,dh);
    }

    if (scan_pages_.size()>1) {
        const float strip = areaB+10;
        const int slots = std::max(1,(int)((tw-80)/55));
        const int count = (int)scan_pages_.size();
        const int visible = std::min(slots,count);
        const int first = std::clamp(active_scan_page_-visible/2,0,count-visible);
        for (int i=first;i<first+visible;++i) {
            const float dx=tx+(tw-55*visible)/2+(i-first)*55;
            const auto& thumb=scan_pages_[i].thumb;
            bool active=i==active_scan_page_;
            c.FillRoundRect(dx,strip,dx+49,strip+61,6,t.surface2);
            if (!thumb.Empty()) {
                float k = std::min(41.f/thumb.w,53.f/thumb.h);
                float l = dx+(49-thumb.w*k)/2, b=strip+(61-thumb.h*k)/2;
                c.DrawImage(thumb,l,b,l+thumb.w*k,b+thumb.h*k);
            }
            if (active) c.StrokeRoundRect(dx,strip,dx+49,strip+61,6,2,t.accent);
            v.radio("sc_th_"+std::to_string(i),T("Страница ","Page ")+std::to_string(i+1),dx,strip,49,61,active,
                    [this,i]{active_scan_page_=i; Invalidate();});
        }
        if (active_scan_page_>0) v.tool("sc_prev_pg",T("Предыдущая страница","Previous page"),tx,strip+14,34,glyph::Back,
                                       [this]{--active_scan_page_; Invalidate();});
        if (active_scan_page_+1<count) v.tool("sc_next_pg",T("Следующая страница","Next page"),tx+tw-34,strip+14,34,glyph::Arrow,
                                               [this]{++active_scan_page_; Invalidate();});
    }

    const float pdfW = mini ? 51.f : 88.f;
    const float rasterW = mini ? 47.f : 53.f;
    v.button("sc_exp_pdf","PDF",tx,ey,pdfW,37,[this]{ExportScan(0);},Kind::Primary,mini?0:glyph::Save);
    v.button("sc_exp_jpg","JPG",tx+pdfW+6,ey,rasterW,37,[this]{ExportScan(1);});
    v.button("sc_exp_png","PNG",tx+pdfW+rasterW+12,ey,rasterW,37,[this]{ExportScan(2);});
    v.tool("sc_exp_as",T("Сохранить как…","Save as…"),tx+tw-123,ey,37,glyph::SaveAs,[this]{ExportScan(3);});
    v.tool("sc_exp_clip",T("Копировать в буфер","Copy to clipboard"),tx+tw-80,ey,37,glyph::Copy,[this]{ExportScan(4);});
    v.tool("sc_exp_print",T("Напечатать копию","Print a copy"),tx+tw-37,ey,37,glyph::Printer,[this]{ExportScan(5);});
    if (scan_pages_.size()>1) {
        v.tool("sc_new",T("Новый документ","New document"),tx+tw-(mini?162:168),ey,36,glyph::File,[this]{
            if (!ReadyForInput()) return;
            if (MessageBoxW(Handle(),wz::Utf8ToWide(T("Убрать все страницы из сканера? Сохранённые файлы останутся на диске.",
                "Remove all pages from the scanner? Saved files will stay on disk.")).c_str(),
                L"HPControl",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES) return;
            scan_pages_.clear();
            active_scan_page_=-1;
            if (ocr_name_edit_) Edits().SetUtf8(ocr_name_edit_,"");
            scan_preview_valid_=false;
            Invalidate();
        },ReadyForInput()?Kind::Bare:Kind::Disabled);
    }
}


void HPControlApp::DrawCrop(wz::Canvas& c,float ix,float iy,float dw,float dh) {
    auto& crop=CropSettings();
    const auto blue=hpc::ui::View(c,GetUi()).blue;
    scan_preview_valid_=true;
    scan_img_l_=ix;
    scan_img_t_=iy;
    scan_img_r_=ix+dw;
    scan_img_b_=iy+dh;
    if (scan_view_==2 || crop.area_preset!=hpc::ScanAreaPreset::Full) {
        float x0=ix+crop.crop_l*dw, y0=iy+crop.crop_t*dh;
        float x1=ix+crop.crop_r*dw, y1=iy+crop.crop_b*dh;
        c.FillRect(ix,iy,ix+dw,y0,0x0d1523,.45f);
        c.FillRect(ix,y1,ix+dw,iy+dh,0x0d1523,.45f);
        c.FillRect(ix,y0,x0,y1,0x0d1523,.45f);
        c.FillRect(x1,y0,ix+dw,y1,0x0d1523,.45f);
        c.StrokeRoundRect(x0,y0,x1,y1,2,2,blue);
        for (float hx:{x0,x1}) for (float hy:{y0,y1}) {
            c.FillCircle(hx,hy,5.5f,blue);
            c.StrokeCircle(hx,hy,5.5f,1.5f,0xffffff);
        }
    }
}

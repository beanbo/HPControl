#include "app.h"
#include "image_ops.h"
#include "ui_kit.h"

#include <algorithm>
#include <cmath>

using namespace hpc::ui;

namespace {
struct Box {float x,y,w,h;};
Box Picture(View& v,const wz::RgbaImage& image,Box area,float pad=13) {
    auto& c=v.c;
    if (image.Empty()) return {};
    float scale=std::min((area.w-2*pad)/image.w,(area.h-2*pad)/image.h);
    float w=image.w*scale,h=image.h*scale;
    float x=area.x+(area.w-w)/2, y=area.y+(area.h-h)/2;
    c.FillRoundRect(x-1,y+1,x+w+1,y+h+3,3,0x080d19,.12f);
    c.DrawImage(image,x,y,x+w,y+h);
    return {x,y,w,h};
}

void Well(View& v,Box area) {
    v.c.FillRoundRect(area.x,area.y,area.x+area.w,area.y+area.h,10,v.t.is_dark?v.t.bg:v.t.surface2,.84f);
}

void Hint(View& v,Box area,wchar_t icon,const std::string& title,const std::string& note) {
    float mid=area.y+area.h/2;
    v.icon(icon,area.x+area.w/2,mid-33,30,v.t.accent);
    v.text(title,area.x+6,mid+4,area.w-12,15,v.t.text,Medium,Align::Center);
    v.c.DrawTextUtf8(note,area.x+10,mid+23,area.w-20,62,13,v.t.muted,false,Align::Center,true);
}

void Help(View& v,const std::string& label,float x,float y,float width,float height=60) {
    v.c.DrawTextUtf8(label,x,y,width,height,13.5f,v.t.text2,false,Align::Left,true);
}

bool ConfirmClear(HWND owner,const char* text) {
    return MessageBoxW(owner,wz::Utf8ToWide(text).c_str(),L"HPControl",
                       MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2)==IDYES;
}

void Pager(View& v,std::string id,float x,float y,int index,int count,hpc::Lang lang,
           std::function<void(int)> set) {
    v.tool(id+"_prev",hpc::Tr(lang,"Назад","Previous"),x,y,34,glyph::Back,[set,index]{set(index-1);},
           index>0?Kind::Bare:Kind::Disabled);
    v.text(std::to_string(count?index+1:0)+" / "+std::to_string(count),x+34,y+17,73,13,v.t.text2,Medium,Align::Center);
    v.tool(id+"_next",hpc::Tr(lang,"Далее","Next"),x+107,y,34,glyph::Arrow,[set,index]{set(index+1);},
           index+1<count?Kind::Bare:Kind::Disabled);
}
} // namespace

void HPControlApp::PaintDuplex(wz::Canvas& c,wz::UiContext& ui,float x,float y,float w,float h) {
    View v(c,ui);
    auto& t=v.t;
    const bool ready=ReadyForInput();
    const float cw=std::clamp(w*.36f,272.f,335.f), left=x+18, inner=cw-36;
    const float rx=x+cw+15, rw=w-cw-15;
    auto& stack=back_pass_?duplex_.back:duplex_.front;
    const size_t n=duplex_.front.size(), m=duplex_.back.size(), count=std::max(n,m);
    const bool both=duplex_.Complete();
    float sy=y+h;
    v.panel(x,y,cw,h);
    v.panel(rx,y,rw,h);
    v.title(T("Два прохода","Two passes"),left,y+29,inner-40,glyph::Copy);
    if (!stack.empty()) v.tool("duplex_reset",T("Очистить выбранную стопку","Clear selected stack"),left+inner-33,y+12,34,
        glyph::Delete,[this]{
            if (!ReadyForInput() || !ConfirmClear(Handle(),T("Очистить выбранную стопку?","Clear this stack?"))) return;
            (back_pass_?duplex_.back:duplex_.front).clear();
            rotated_back_={};
            rotated_back_source_.reset();
            duplex_.pair=0;
            Invalidate();
        },ready?Kind::Danger:Kind::Disabled);
    v.segments("duplex_side_",left,y+55,inner,
               {T("Лицевые · ","Fronts · ")+std::to_string(n),T("Обороты · ","Backs · ")+std::to_string(m)},
               back_pass_?1:0,[this](int i){if (ReadyForInput()) {back_pass_=i==1; Invalidate();}});
    bool feeder=scan_caps_.has_adf;
    std::string guide=back_pass_ ?
        (feeder ? T("Переверните стопку и положите её в автоподатчик оборотами вверх.","Flip the stack and feed the backs face up.")
                : T("Переверните лист и положите его на стекло.","Turn the sheet over on the flatbed.")) :
        (feeder ? T("Положите стопку в автоподатчик лицевыми сторонами вверх.","Load the originals face up in the feeder.")
                : T("Положите лист на стекло лицевой стороной вниз.","Place the first side face down on the flatbed."));
    if (both) guide=T("Сверьте лицевую и оборотную стороны каждого листа. При необходимости измените порядок.",
                      "Check each front and back pair. Adjust the order if needed.");
    Help(v,guide,left,y+104,inner,64);
    v.text((feeder?T("АПД","ADF"):T("Стекло","Flatbed"))+std::string("  ·  ")+std::to_string(scan_opts_.dpi)+" dpi",
           left,y+171,inner,13,t.muted);
    Input dest=back_pass_?Input::Back:Input::Front;
    if (scan_busy_) {
        v.button("duplex_stop",T("Отмена","Cancel"),left,y+192,inner,40,[this]{CancelScan();},Kind::Danger,glyph::Close);
        ui.ProgressBar(c,left,y+251,inner,6,scan_progress_,v.blue);
    } else {
        const auto label=!stack.empty()?T("Добавить листы","Add sheets"):
            back_pass_?T("Сканировать обороты","Scan backs"):T("Сканировать лицевые","Scan fronts");
        v.button("duplex_scan",label,left,y+191,inner,40,[this,dest]{Capture(dest);},
                 ready && ActivePrinter() && scan_caps_.available?Kind::Primary:Kind::Disabled,glyph::Scan);
        v.button("duplex_files",T("Добавить из файла","Add from file"),left,y+239,inner,35,
                 [this,dest]{LoadImages(dest);},ready?Kind::Regular:Kind::Disabled,glyph::Folder);
    }
    const float oy=std::min(sy-141,y+323);
    v.line(left,oy-10,inner);
    v.toggle("duplex_reverse",T("Обороты с конца","Reverse back order"),left,oy,inner,duplex_.reverse,
             [this]{if(ReadyForInput()){duplex_.reverse=!duplex_.reverse;Invalidate();}});
    v.toggle("duplex_rotate",T("Повернуть обороты на 180°","Rotate backs 180°"),left,oy+35,inner,duplex_.rotate,
             [this]{if(ReadyForInput()){duplex_.rotate=!duplex_.rotate;Invalidate();}});
    v.button("duplex_join",both ? T("Собрать · ","Combine · ")+std::to_string(n*2)+T(" стр."," pages") : T("Собрать документ","Combine pages"),
             left,sy-59,inner,41,[this]{AssembleDuplex();},both && ready?Kind::Primary:Kind::Disabled,glyph::Check);

    v.title(T("Проверка пар","Check pairs"),rx+18,y+28,rw-174);
    Pager(v,"pair",rx+rw-155,y+12,(int)duplex_.pair,(int)count,lang_,
          [this](int i){duplex_.pair=(size_t)i;Invalidate();});
    const float gap=10, pw=(rw-32-gap)/2;
    for (int i=0;i<2;++i) {
        float px=rx+16+i*(pw+gap);
        auto* p=i ? duplex_.Back(duplex_.pair) : duplex_.pair<n?&duplex_.front[duplex_.pair]:nullptr;
        std::string caption=i ? T("Оборот","Back") : T("Лицевая","Front");
        if (p) caption+="  ·  "+std::to_string(duplex_.pair*2+1+i);
        v.text(caption,px,y+75,pw,13,t.text2,Medium,Align::Center);
        Box area{px,y+94,pw,h-188};
        Well(v,area);
        if (!p) v.icon(glyph::File,px+pw/2,y+h/2,26,t.muted);
        else if (i && duplex_.rotate) {
            if (rotated_back_source_.lock()!=p->image) {
                rotated_back_source_=p->image;
                auto thumb=hpc::MakeThumbnail(*p->image,680,900);
                rotated_back_=hpc::Rotate90Cw(hpc::Rotate90Cw(thumb));
            }
            Picture(v,rotated_back_,area,9);
        } else Picture(v,*p->image,area,9);
    }
    std::string status;
    Color fg=t.muted;
    if (scan_busy_) status=scan_status_text_;
    else if (doc_busy_) status=doc_status_;
    else if (both) {status=T("Количество сторон совпадает","Counts match");fg=t.success;}
    else if (n && m) {status=T("Разное число страниц","Page count mismatch"); fg=t.warning;}
    else status=n ? T("Теперь отсканируйте обороты","Scan the backs next") : T("Начните с лицевых сторон","Start with the fronts");
    v.text(status,rx+15,sy-65,rw-30,15,fg,Medium,Align::Center);
    std::string note=both ? (scan_pages_.empty() ? T("Сохраните готовый документ на вкладке «Сканер».","Save the combined document in Scan.")
                                                 : T("Листы добавятся к текущему документу.","Sheets will be appended to the current document.")) :
        n && m ? T("Добавьте недостающие листы или повторите проход.","Add missing sheets or repeat a pass.") :
                 T("Можно перетащить сразу несколько изображений.","You can drop multiple images here.");
    c.DrawTextUtf8(note,rx+14,sy-48,rw-28,42,13,t.text2,false,Align::Center,true);
    FinishPage(h);
}

void HPControlApp::PaintPassport(wz::Canvas& c,wz::UiContext& ui,float x,float y,float w,float h) {
    View v(c,ui);
    auto& t=v.t;
    const float cw=std::clamp(w*.36f,272.f,335.f),left=x+18,inner=cw-36;
    const float rx=x+cw+15,rw=w-cw-15, bottom=y+h;
    const bool ready=ReadyForInput();
    const bool composed=side_==2 && passport_sheet_;
    const bool both=passport_[0] && passport_[1];
    const int selected=side_==1 ? 1:0;
    auto& side=passport_[selected];
    const auto target=selected?Input::Passport2:Input::Passport1;
    v.panel(x,y,cw,h);
    v.panel(rx,y,rw,h);
    v.title(T("Копия на A4","Copy on A4"),left,y+29,inner-37,glyph::Copy);
    if (passport_[0] || passport_[1]) {
        v.tool("id_clear",T("Очистить обе стороны","Clear both sides"),left+inner-33,y+12,34,glyph::Delete,
               [this]{
                   if (!ReadyForInput() || !ConfirmClear(Handle(),T("Очистить обе стороны и лист A4?","Clear both sides and the sheet?"))) return;
                   passport_={}; passport_sheet_.reset(); side_=0; last_document_.clear(); Invalidate();
               },ready?Kind::Danger:Kind::Disabled);
    }
    v.segments("id_side_",left,y+56,inner,{T("Сторона 1","Side 1"),T("Сторона 2","Side 2"),"A4"},side_,
               [this](int i){
                   if (!ReadyForInput()) return;
                   if (i<2) {side_=i;Invalidate();}
                   else if (passport_[0] && passport_[1]) ComposePassport();
                   else ShowToast(T("Сначала добавьте обе стороны","Add both sides first"));
               });
    if (composed) {
        Help(v,T("Две стороны на одном листе A4. Проверьте расположение перед печатью.",
                 "Both sides share one A4 sheet. Check the layout before printing."),left,y+110,inner,83);
        v.text("210 × 297 "+std::string(T("мм","mm"))+"   ·   300 dpi",left,y+199,inner,13,t.muted,Medium);
        v.line(left,y+230,inner);
        v.button("id_pdf",T("Сохранить PDF","Save PDF"),left,bottom-110,inner,41,[this]{SaveDocument(3);},
                 ready?Kind::Primary:Kind::Disabled,glyph::Save);
        v.button("id_print",T("Печатать на A4","Print on A4"),left,bottom-59,inner,41,[this]{PrintDocumentImage(true);},
                 ready && ActivePrinter()?Kind::Regular:Kind::Disabled,glyph::Printer);
        if (!last_document_.empty())
            v.button("id_open",T("Открыть файл","Open file"),left,bottom-154,inner,34,
                     [this]{wz::OpenUrl(wz::WideToUtf8(last_document_.wstring()));},Kind::Link,glyph::Launch);
    } else {
        Help(v,selected?T("Переверните документ или откройте следующий разворот. Положите его на стекло.",
                          "Turn the document over or open the next spread. Place it on the flatbed.")
                       :T("Положите паспорт или ID-карту на стекло. После сканирования уточните границы рамки.",
                          "Place the passport or ID card on the flatbed. Adjust the frame after scanning."),
             left,y+106,inner,79);
        if (scan_busy_) {
            v.button("id_cancel",T("Отмена","Cancel"),left,y+195,inner,40,[this]{CancelScan();},Kind::Danger);
            ui.ProgressBar(c,left,y+245,inner,6,scan_progress_,v.blue);
        } else {
            v.button("id_scan",side ? T("Пересканировать","Rescan") : T("Сканировать","Scan"),
                     left,y+193,inner,41,[this,target]{Capture(target);},
                     ready && ActivePrinter() && scan_caps_.available && scan_caps_.has_platen?Kind::Primary:Kind::Disabled,glyph::Scan);
            v.button("id_file",T("Из файла","Open image"),left,y+241,inner,36,[this,target]{LoadImages(target);},
                     ready?Kind::Regular:Kind::Disabled,glyph::Folder);
            v.button("id_existing",T("Из текущего скана","Use current scan"),left,y+285,inner,36,[this,target]{
                if (active_scan_page_>=0 && active_scan_page_<(int)scan_pages_.size())
                    ReceivePages(target,{scan_pages_[active_scan_page_]});
            },ready && active_scan_page_>=0 ? Kind::Regular:Kind::Disabled,glyph::File);
        }
        v.button("id_next",both?T("Собрать лист A4","Compose A4"):selected?T("К первой стороне","First side"):T("Ко второй стороне","Second side"),
                 left,bottom-59,inner,41,[this,both,selected]{
                    if (both) ComposePassport(); else {side_=1-selected;Invalidate();}
                 },ready && side ? Kind::Primary:Kind::Disabled,glyph::Arrow);
    }
    v.title(composed ? T("Лист A4","A4 sheet") : T("Границы","Crop area"),rx+18,y+29,rw-148);
    if (!composed && side) {
        v.tool("id_turn",T("Повернуть на 90°","Rotate 90°"),rx+rw-129,y+12,34,glyph::RotateRight,[this,selected]{
            passport_[selected].Rotate(); passport_sheet_.reset(); Invalidate();
        },ready?Kind::Bare:Kind::Disabled);
        v.tool("id_detect",T("Найти края","Find edges"),rx+rw-89,y+12,34,glyph::Crop,[this,selected]{
            passport_[selected].Detect(); passport_sheet_.reset(); Invalidate();
        },ready?Kind::Bare:Kind::Disabled);
        v.tool("id_full",T("Показать целиком","Use entire image"),rx+rw-49,y+12,34,glyph::Undo,[this,selected]{
            passport_[selected].crop={};passport_sheet_.reset();Invalidate();
        },ready?Kind::Bare:Kind::Disabled);
    }
    Box area{rx+14,y+58,rw-28,h-113};
    Well(v,area);
    if (composed) Picture(v,*passport_sheet_,area);
    else if (side) {
        auto b=Picture(v,*side.image,area,17);
        DrawCrop(c,b.x,b.y,b.w,b.h);
    } else {
        Hint(v,area,glyph::File,selected?T("Вторая сторона","Second side"):T("Первая сторона","First side"),
             T("Используйте стекло или перетащите фото","Use the flatbed or drop an image"));
    }
    auto note=composed?T("Файл создаётся только при сохранении","A file is created only when you save")
                       :T("Потяните за углы рамки для обрезки","Drag the corners to crop");
    v.text(doc_busy_?doc_status_:scan_busy_?scan_status_text_:side?note:T("Стекло   ·   300 dpi","Flatbed   ·   300 dpi"),
           rx+12,bottom-29,rw-24,13,t.muted,Normal,Align::Center);
    FinishPage(h);
}

void HPControlApp::PaintOcr(wz::Canvas& c,wz::UiContext& ui,float x,float y,float w,float h) {
    View v(c,ui);
    auto& t=v.t;
    const bool ready=ReadyForInput();
    const float top=y, left=x+19, inner=w-38;
    const int count=(int)scan_pages_.size();
    int idx=std::clamp(active_scan_page_,0,std::max(0,count-1));
    auto page=count ? &scan_pages_[idx] : nullptr;
    auto recognized=page ? page->ocr.get() : nullptr;
    bool complete=count && std::all_of(scan_pages_.begin(),scan_pages_.end(),[](auto& p){return p.ocr!=nullptr;});
    bool text=complete && std::any_of(scan_pages_.begin(),scan_pages_.end(),[](auto& p){return !p.ocr->text.empty();});
    bool table=complete && std::any_of(scan_pages_.begin(),scan_pages_.end(),[](auto& p){return !p.ocr->table.empty();});
    const float head=complete ? 177.f : 125.f;
    v.panel(x,y,w,head);
    v.title(T("Распознавание","Recognition"),left,y+34,inner-333,glyph::File);
    v.segments("ocr_lang_",left+inner-315,y+16,315,{T("Авто","Auto"),"Русский","English"},
               (int)ocr_language_,[this](int i){ if (ReadyForInput()){ocr_language_=(hpc::OcrLanguage)i;Invalidate();}});
    v.button("ocr_import",T("Из файла","Open image"),left,y+68,132,39,[this]{LoadImages(Input::Scan);},
             ready?Kind::Regular:Kind::Disabled,glyph::Folder);
    if (scan_busy_) {
        v.button("ocr_stop_scan",T("Отмена","Cancel"),left+141,y+68,155,39,[this]{CancelScan();},Kind::Danger);
    } else {
        v.button("ocr_scan",T("Сканировать","Scan"),left+141,y+68,155,39,[this]{Capture(Input::Scan);},
                 ready && ActivePrinter() && scan_caps_.available?Kind::Regular:Kind::Disabled,glyph::Scan);
    }
    const float actionW=std::min(254.f,inner-308);
    auto caption=ocr_running_?T("Отменить OCR","Cancel OCR"):T("Распознать","Recognize");
    std::string action=caption;
    if (count && !ocr_running_) action+="  ·  "+std::to_string(count)+T(" стр."," pages");
    v.button("ocr_start",action,left+inner-actionW,y+68,actionW,39,[this]{
        if (ocr_running_) doc_cancel_.request_stop(); else RecognizePages();
    },ocr_running_?Kind::Danger:ready && count?Kind::Primary:Kind::Disabled,ocr_running_?glyph::Close:glyph::Enhance);
    if (complete) {
        v.text(T("Имя","Name"),left,y+140,56,13,t.muted,Medium);
        float nameW=inner-343;
        PlaceEdit(c,ocr_name_edit_,left+59,y+122,nameW);
        if (!ocr_name_edit_) v.text(wz::WideToUtf8(hpc::DocumentName(scan_pages_)),left+68,y+140,nameW-18,13,t.text);
        float ex=left+inner-268;
        v.button("ocr_pdf","PDF",ex,y+122,75,36,[this]{SaveDocument(0);},ready && text?Kind::Primary:Kind::Disabled,glyph::Save);
        v.button("ocr_txt","TXT",ex+82,y+122,65,36,[this]{SaveDocument(1);},ready && text?Kind::Regular:Kind::Disabled);
        v.button("ocr_csv","CSV",ex+154,y+122,65,36,[this]{SaveDocument(2);},ready && table?Kind::Regular:Kind::Disabled);
        v.tool("ocr_folder",T("Открыть папку сканов","Open scan folder"),ex+229,y+122,36,glyph::Folder,
               [this]{
                   std::error_code ec;
                   std::filesystem::create_directories(scan_folder_,ec);
                   if (ec) ShowToast(T("Ошибка доступа к папке","Cannot open folder"));
                   else wz::OpenUrl(wz::WideToUtf8(scan_folder_));
               });
    } else if (ocr_name_edit_) Edits().SetVisible(ocr_name_edit_,false);
    y+=head+16;
    float height=std::max(241.f,h-(y-top));
    const bool showTable=recognized && ocr_view_==1 && !recognized->table.empty();
    const bool showText=recognized && ocr_view_==0 && !recognized->text.empty();
    if (showText) height=std::max(height,126+c.MeasureTextHeightUtf8(recognized->text,inner-12,15));
    if (showTable) height=std::max(height,126+37.f*recognized->table.size());
    v.panel(x,y,w,height);
    if (count) {
        float sw=std::min(323.f,inner-265);
        v.segments("ocr_show_",left,y+14,sw,{T("Текст","Text"),T("Таблица","Table"),T("Скан","Image")},
                   recognized ? ocr_view_:2,[this](int i){ocr_view_=i;StopWheel();SetScrollY(0);Invalidate();});
        Pager(v,"ocr",left+inner-229,y+15,idx,count,lang_,[this](int i){
            active_scan_page_=i; StopWheel();SetScrollY(0);Invalidate();
        });
        v.tool("ocr_copy",showTable?T("Копировать таблицу","Copy table"):T("Копировать текст","Copy text"),
               left+inner-78,y+14,36,glyph::Copy,[this,idx,showTable]{
            auto& doc=scan_pages_[idx].ocr;
            if (!doc) return;
            bool ok=wz::CopyTextToClipboard(Handle(),showTable?hpc::TableText(*doc,false):doc->text);
            ShowToast(ok ? T("Скопировано","Copied") : T("Буфер обмена недоступен","Clipboard unavailable"));
        },showTable||showText ? Kind::Bare:Kind::Disabled);
        v.tool("ocr_delete",T("Удалить страницу","Remove page"),left+inner-36,y+14,36,glyph::Delete,
               [this,idx]{
                   if (idx>=(int)scan_pages_.size()) return;
                   scan_pages_.erase(scan_pages_.begin()+idx);
                   active_scan_page_=std::min(idx,(int)scan_pages_.size()-1);
                   if (ocr_name_edit_) Edits().SetUtf8(ocr_name_edit_,wz::WideToUtf8(hpc::DocumentName(scan_pages_)));
                   StopWheel();SetScrollY(0);Invalidate();
               },ready?Kind::Danger:Kind::Disabled);
    } else v.title(T("Документ","Document"),left,y+31,inner);
    v.line(left,y+62,inner);
    Box area{left,y+75,inner,height-125};
    if (!page) {
        Hint(v,area,glyph::File,T("Добавьте страницы","Add pages"),
             T("Отсканируйте документ или перетащите изображения в окно.","Scan the document or drop images into the window."));
    } else if (!recognized || ocr_view_==2) {
        Well(v,area);
        Picture(v,*page->image,area);
    } else if (showTable) {
        float ry=area.y;
        for (auto& row:recognized->table) {
            if (ry+37>=kHeaderH && ry<c.HeightDip()) {
                const bool header=&row==&recognized->table.front();
                float colW=inner/std::max<size_t>(1,row.size());
                if (header) c.FillRoundRect(left,ry,left+inner,ry+36,7,t.accent_bg);
                for (int i=0;i<(int)row.size();++i)
                    v.text(row[i],left+i*colW+11,ry+18,colW-19,14,header?t.accent:t.text,header?Medium:Normal);
                if (!header) v.line(left,ry+36,inner);
            }
            ry+=37;
        }
    } else if (showText) {
        c.DrawTextUtf8(recognized->text,left+6,area.y,inner-12,area.h+4,15,t.text,false,Align::Left,true);
    } else {
        Hint(v,area,glyph::Info,ocr_view_==1 ? T("Таблица не найдена","No table detected") : T("Текст не найден","No text detected"),
             T("Проверьте изображение или выберите другой язык.","Check the scan or select another language."));
    }
    std::string status=complete ? T("PDF с поиском   ·   TXT с текстом   ·   CSV с таблицами","Searchable PDF   ·   Plain text   ·   CSV tables")
                                : T("Windows OCR   ·   Обработка на этом компьютере","Windows OCR   ·   On this PC");
    if (recognized) status+="   ·   "+recognized->language;
    if (scan_busy_) status=scan_status_text_;
    if (doc_busy_) status=doc_status_;
    v.text(status,left,y+height-24,inner,13,ready?t.muted:t.accent,Medium,Align::Center);
    FinishPage(y+height-top);
}

void HPControlApp::PaintEconomy(wz::Canvas& c,wz::UiContext& ui,float x,float y,float w,float h) {
    View v(c,ui);
    auto& t=v.t;
    const bool ready=ReadyForInput(),loaded=eco_.output && eco_.original;
    const float left=x+18, inner=w-36;
    v.panel(x,y,w,h);
    v.button("eco_open",T("Из файла","Open file"),left,y+17,132,38,[this]{LoadImages(Input::Economy);},
             ready?Kind::Regular:Kind::Disabled,glyph::Folder);
    v.button("eco_paste",T("Из буфера","Paste image"),left+142,y+17,143,38,[this]{
        auto bitmap=hpc::ClipboardBitmap(Handle());
        if (bitmap.Empty()) {ShowToast(T("Скопируйте изображение в буфер","Copy an image to the clipboard first"));return;}
        LoadEconomy(std::make_shared<wz::RgbaImage>(std::move(bitmap)));
    },ready?Kind::Regular:Kind::Disabled,glyph::Copy);
    v.button("eco_scan",T("Из скана","Use scan"),left+295,y+17,128,38,[this]{
        if (active_scan_page_>=0 && active_scan_page_<(int)scan_pages_.size()) LoadEconomy(scan_pages_[active_scan_page_].image);
    },ready && active_scan_page_>=0?Kind::Regular:Kind::Disabled,glyph::Scan);
    if (loaded) v.tool("eco_clear",T("Убрать изображение","Clear image"),left+inner-38,y+17,38,glyph::Close,
                       [this]{eco_={};Invalidate();},ready?Kind::Bare:Kind::Disabled);
    const float width=(inner-15)/2, bottom=y+h;
    for (int i=0;i<2;++i) {
        float px=left+i*(width+15);
        v.text(i?T("Для печати","Print preview"):T("Оригинал","Original"),px,y+86,width-85,15,t.text,Medium);
        if (loaded)
            v.text(hpc::ui::Count(i?eco_.after:eco_.before,"%"),px+width-80,y+86,79,15,i?t.success:t.muted,Medium,Align::Right);
        Box area{px,y+108,width,h-269};
        Well(v,area);
        if (loaded) Picture(v,i?*eco_.output:*eco_.original,area);
        else if (i) Hint(v,area,glyph::Eco,T("Светлый фон","Light background"),
                         T("Цветные элементы сохранят оттенок","Color accents retain their hue"));
        else Hint(v,area,glyph::Photo,T("Добавьте скриншот","Add a screenshot"),
                  T("Перетащите изображение или вставьте из буфера","Drop an image or paste from clipboard"));
    }
    std::string status=loaded ?
        (eco_.dark ? T("Тёмный фон заменён светлым","Dark background converted to light")
                   : T("Светлая страница · заливка ослаблена","Light page · softer fills")) :
        T("PNG, JPEG, BMP, TIFF   ·   Оригинал останется без изменений","PNG, JPEG, BMP, TIFF   ·   Original stays unchanged");
    if (loaded) status+=T("   ·   Проценты показывают среднюю тёмность","   ·   Percentages show mean darkness");
    v.text(doc_busy_?doc_status_:status,left,bottom-138,inner,13,t.muted,Normal,Align::Center);
    v.line(left,bottom-116,inner);
    const float row=bottom-104;
    v.copies("eco_copies",left,row,qp_copies_,lang_,[this](int i){qp_copies_=i;Invalidate();});
    float width3=(inner-149)/3;
    v.segments("eco_color_",left+128,row,width3,{T("Цвет","Color"),T("Ч/Б","Mono")},qp_color_?0:1,
               [this](int i){qp_color_=i==0;Invalidate();});
    v.segments("eco_fit_",left+138+width3,row,width3,{T("Вписать","Fit"),T("Залить","Fill")},qp_fit_?0:1,
               [this](int i){qp_fit_=i==0;Invalidate();});
    v.segments("eco_land_",left+148+width3*2,row,width3,{T("Книга","Portrait"),T("Альбом","Landscape")},qp_landscape_?1:0,
               [this](int i){qp_landscape_=i==1;Invalidate();});
    v.button("eco_save",T("Сохранить PNG","Save PNG"),left+inner-347,bottom-56,168,39,[this]{SaveDocument(4);},
             ready && loaded?Kind::Regular:Kind::Disabled,glyph::Save);
    v.button("eco_print",T("Печатать","Print"),left+inner-168,bottom-56,168,39,[this]{PrintDocumentImage(false);},
             ready && loaded && ActivePrinter()?Kind::Primary:Kind::Disabled,glyph::Printer);
    FinishPage(h);
}

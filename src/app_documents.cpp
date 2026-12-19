#include "app.h"
#include "pdf_writer.h"
#include "quick_print.h"
#include "scanner_engine.h"
#include "winzero/dialogs.h"
#include "winzero/images.h"

#include <algorithm>
#include <stdexcept>

void HPControlApp::ChangeScanView(int view) {
    if (GetCapture()==Handle() && crop_drag_!=CropDrag::None) ReleaseCapture();
    scan_view_=view;
    scan_preview_valid_=false;
    crop_drag_=CropDrag::None;
    StopWheel();
    SetScrollY(0);
    GetUi().HandleMouseLeave();
    Invalidate();
}

void HPControlApp::DocumentDone(const std::string& message) {
    doc_busy_=false;
    doc_status_.clear();
    if (!message.empty()) ShowToast(message);
    Invalidate();
}

void HPControlApp::RebuildPageImage(hpc::ScanPage& page) { hpc::RefreshPage(page); }

void HPControlApp::TriggerScanAsync(bool isPreview) {
    Capture(isPreview?Input::Preview:Input::Scan);
}

void HPControlApp::Capture(Input target) {
    if (!ReadyForInput()) return;
    auto* p=ActivePrinter();
    if (!p || !scan_caps_.available) {
        ShowToast(T("Сканер недоступен. Проверьте подключение.","Scanner unavailable. Check your connection."));
        RefreshCurrent();
        return;
    }
    const bool preview=target==Input::Preview;
    const bool pair=target==Input::Front || target==Input::Back;
    const bool passport=target==Input::Passport1 || target==Input::Passport2;
    auto options=scan_opts_;
    if (pair) {
        options.source=scan_caps_.has_adf ? hpc::ScanSource::Adf : hpc::ScanSource::Platen;
        if (options.area_preset==hpc::ScanAreaPreset::Custom) options.area_preset=hpc::ScanAreaPreset::Full;
    }
    if (passport) {
        if (!scan_caps_.has_platen) { ShowToast(T("Для паспорта нужно стекло сканера","Flatbed required")); return; }
        options={};
        options.source=hpc::ScanSource::Platen;
        options.dpi=300;
    }
    scan_busy_=true;
    scan_cancel_=std::stop_source{};
    scan_progress_=0;
    scan_status_text_=preview?T("Предпросмотр…","Previewing…"):T("Сканирование…","Scanning…");
    Invalidate();
    StartWorker([this,printer=*p,caps=scan_caps_,options,target,preview,source=scan_cancel_](std::stop_token shutdown) {
        std::stop_callback onShutdown(shutdown,[source]() mutable {source.request_stop();});
        hpc::ScanResult res;
        std::vector<hpc::ScanPage> received;
        try {
            auto onPage=[&](wz::RgbaImage&& image,int dpi,const std::string& label) {
                if (source.stop_requested()) return;
                received.push_back(hpc::MakePage(std::move(image),dpi,label,!preview && options.auto_crop,
                                                 !preview && options.auto_enhance));
                received.back().preview=preview;
            };
            auto onStatus=[this,source,&received](const std::string& text,float progress){
                PostProgress(77,[this,source,text,progress,n=received.size()]{
                    if (scan_cancel_!=source || source.stop_requested() || !scan_busy_) return;
                    scan_progress_=progress;
                    if (lang_==hpc::Lang::En) scan_status_text_=text;
                    else if (n) scan_status_text_="Получено страниц · "+std::to_string(n);
                    Invalidate();
                });
            };
            res=hpc::ExecuteScan(caps,printer,options,preview,onPage,onStatus,source.get_token());
        } catch (const std::exception& e) {res.error=e.what();}
        if (shutdown.stop_requested()) return;
        PostToUi([this,target,res,source,pages=std::move(received)]() mutable {
            if (source!=scan_cancel_) return;
            scan_busy_=false;
            scan_progress_=0;
            if (source.stop_requested()) ShowToast(T("Сканирование отменено","Scan cancelled"));
            else if (!res.ok || pages.empty() || (int)pages.size()!=res.pages_scanned) {
                ShowToast(res.error.empty()?T("Не удалось получить все страницы","Incomplete scan"):res.error);
            } else {
                scan_progress_=1;
                ReceivePages(target,std::move(pages));
            }
            Invalidate();
        });
    });
}

void HPControlApp::CancelScan() {
    scan_cancel_.request_stop();
    scan_status_text_=T("Отмена…","Cancelling…");
    Invalidate();
}

void HPControlApp::AppendScans(std::vector<hpc::ScanPage> pages) {
    if (pages.empty()) return;
    int first=(int)scan_pages_.size();
    scan_pages_.reserve(scan_pages_.size()+pages.size());
    for (auto& pg:pages) {
        pg.id=next_scan_page_id_++;
        scan_pages_.push_back(std::move(pg));
    }
    active_scan_page_=first;
    last_document_.clear();
}

void HPControlApp::ReceivePages(Input target,std::vector<hpc::ScanPage> pages) {
    if (pages.empty()) return;
    const size_t count=pages.size();
    if (target==Input::Front || target==Input::Back) {
        auto& dst=target==Input::Back?duplex_.back:duplex_.front;
        for (auto& pg:pages) dst.push_back(std::move(pg));
        duplex_.pair=0;
        back_pass_=true;
    } else if (target==Input::Passport1 || target==Input::Passport2) {
        size_t start=target==Input::Passport1 ? 0 : 1;
        if (pages.size()>2-start) {ShowToast(T("Выберите не более двух сторон","Choose up to two sides"));return;}
        for (size_t i=0;i<pages.size();++i) passport_[start+i].Set(pages[i].image,pages[i].dpi);
        side_=(int)(start+pages.size()-1);
        passport_sheet_.reset();
        last_document_.clear();
    } else if (target==Input::Economy) {
        LoadEconomy(pages.front().image);
    } else {
        const bool current=active_scan_page_>=0 && active_scan_page_<(int)scan_pages_.size();
        if (current && scan_pages_[active_scan_page_].preview) {
            scan_pages_.erase(scan_pages_.begin()+active_scan_page_);
        }
        AppendScans(std::move(pages));
        if (target==Input::Preview) scan_opts_.area_preset=hpc::ScanAreaPreset::Custom;
        else ShowToast(T("Добавлено страниц · ","Pages added · ")+std::to_string(count));
    }
    Invalidate();
}

void HPControlApp::LoadImages(Input target,const std::vector<std::wstring>& paths) {
    if (!ReadyForInput()) return;
    auto selected=paths;
    if (selected.empty()) {
        auto r=wz::ChoosePath(Handle(),wz::DialogKind::Open,wz::Utf8ToWide(T("Открыть изображение","Open image")));
        if (r.Cancelled() || r.path.empty() || !ReadyForInput()) return;
        selected.push_back(r.path.wstring());
    }
    if (((target==Input::Economy || target==Input::Passport2) && selected.size()!=1) ||
        (target==Input::Passport1 && selected.size()>2)) {
        ShowToast(T("Проверьте количество изображений","Check the number of images")); return;
    }
    doc_busy_=true;
    doc_status_=T("Открываем изображения…","Opening images…");
    Invalidate();
    StartWorker([this,selected=std::move(selected),target,lang=lang_](std::stop_token stop) {
        std::vector<hpc::ScanPage> pages;
        std::string error;
        try {
            for (auto& path:selected) {
                if (stop.stop_requested()) return;
                wz::RgbaImage img;
                if (!wz::DecodeImageFile(path,img,true)) {
                    error=hpc::Tr(lang,"Откройте изображение PNG, JPEG, TIFF или BMP","Open a PNG, JPEG, TIFF or BMP image");
                    break;
                }
                pages.push_back(hpc::MakePage(std::move(img),300,"File"));
            }
        } catch (const std::exception& e) {error=e.what();}
        PostToUi([this,pages=std::move(pages),target,error]() mutable {
            DocumentDone(error);
            if (error.empty()) ReceivePages(target,std::move(pages));
        });
    });
}

void HPControlApp::AssembleDuplex() {
    if (!ReadyForInput() || !duplex_.Complete()) return;
    doc_busy_=true;
    doc_status_=T("Объединяем страницы…","Combining pages…");
    Invalidate();
    StartWorker([this,batch=duplex_](std::stop_token stop) {
        try {
            auto pages=batch.Interleave(stop);
            if (stop.stop_requested()) return;
            PostToUi([this,pages=std::move(pages)]() mutable {
                if (pages.empty()) {DocumentDone(T("Проверьте обе стопки","Check both stacks"));return;}
                auto count=pages.size();
                AppendScans(std::move(pages));
                duplex_={};
                rotated_back_={};
                rotated_back_source_.reset();
                back_pass_=false;
                ChangeScanView(0);
                DocumentDone(T("Добавлено страниц · ","Pages added · ")+std::to_string(count));
            });
        } catch (const std::exception& e) {PostToUi([this,s=std::string(e.what())]{DocumentDone(s);});}
    });
}

void HPControlApp::ComposePassport() {
    if (!ReadyForInput() || !passport_[0] || !passport_[1]) return;
    doc_busy_=true;
    doc_status_=T("Готовим лист…","Preparing sheet…");
    Invalidate();
    StartWorker([this,sides=passport_](std::stop_token stop){
        try {
            auto page=std::make_shared<wz::RgbaImage>(hpc::ComposeA4(sides));
            if (stop.stop_requested()) return;
            PostToUi([this,page] {
                if (page->Empty()) {DocumentDone(T("Не удалось собрать лист","Could not compose sheet"));return;}
                passport_sheet_=page;
                side_=2;
                DocumentDone({});
            });
        } catch (const std::exception& e) {PostToUi([this,s=std::string(e.what())]{DocumentDone(s);});}
    });
}

void HPControlApp::LoadEconomy(hpc::Image source) {
    if (!source || source->Empty() || !ReadyForInput()) return;
    doc_busy_=true;
    doc_status_=T("Осветляем фон…","Lightening background…");
    Invalidate();
    StartWorker([this,source](std::stop_token stop){
        try {
            auto output=hpc::Economize(source,stop);
            if (stop.stop_requested()) return;
            PostToUi([this,output=std::move(output)]() mutable {
                if (!output.output) {DocumentDone(T("Не удалось подготовить лист","Could not prepare image"));return;}
                eco_=std::move(output);
                last_document_.clear();
                DocumentDone({});
            });
        } catch (const std::exception& e) {PostToUi([this,s=std::string(e.what())]{DocumentDone(s);});}
    });
}

void HPControlApp::RecognizePages() {
    if (!ReadyForInput() || scan_pages_.empty()) return;
    doc_busy_=ocr_running_=true;
    doc_status_=T("Распознаём текст…","Recognizing…");
    doc_cancel_=std::stop_source{};
    Invalidate();
    StartWorker([this,pages=scan_pages_,mode=ocr_language_,lang=lang_,source=doc_cancel_](std::stop_token stop) mutable {
        std::stop_callback onShutdown(stop,[source]() mutable {source.request_stop();});
        std::string error;
        try {
            for (size_t i=0;i<pages.size() && !source.stop_requested();++i) {
                PostProgress(78,[this,i,n=pages.size(),source]{
                    if (!ocr_running_ || doc_cancel_!=source) return;
                    doc_status_="OCR  "+std::to_string(i+1)+" / "+std::to_string(n);
                    Invalidate();
                });
                auto result=hpc::Recognize(*pages[i].image,mode,lang,source.get_token());
                pages[i].ocr=std::make_shared<hpc::RecognizedPage>(std::move(result));
            }
        } catch (const std::exception& e) {error=e.what();}
        if (stop.stop_requested()) return;
        PostToUi([this,pages=std::move(pages),source,error]() mutable {
            ocr_running_=false;
            if (source.stop_requested()) {DocumentDone(T("Распознавание отменено","Recognition cancelled"));return;}
            if (!error.empty()) {DocumentDone(error);return;}
            if (pages.size()!=scan_pages_.size() || !std::equal(pages.begin(),pages.end(),scan_pages_.begin(),
                [](auto& a,auto& b){return a.id==b.id && a.image==b.image;})) {
                DocumentDone(T("Страницы изменились. Повторите OCR.","Pages changed. Run OCR again."));return;
            }
            for (size_t i=0;i<pages.size();++i) scan_pages_[i].ocr=std::move(pages[i].ocr);
            auto title=hpc::DocumentName(scan_pages_);
            if (ocr_name_edit_) Edits().SetUtf8(ocr_name_edit_,wz::WideToUtf8(title));
            last_document_.clear();
            ocr_view_=0;
            DocumentDone(hpc::DocumentText(scan_pages_,false).empty()?T("Текст не найден","No text detected"):T("Распознавание завершено","Recognition complete"));
        });
    });
}

void HPControlApp::SaveDocument(int mode) {
    if (!ReadyForInput()) return;
    if ((mode<3 && scan_pages_.empty()) || (mode==3 && !passport_sheet_) || (mode==4 && !eco_.output)) return;
    const bool recognized=std::all_of(scan_pages_.begin(),scan_pages_.end(),[](auto& p){return p.ocr!=nullptr;});
    auto activeName=recognized && ocr_name_edit_ ? wz::Trim(Edits().GetUtf8(ocr_name_edit_)) : std::string{};
    std::wstring name=mode==3 ? L"Copy_A4" : mode==4 ? L"Eco" :
        !activeName.empty() ? wz::Utf8ToWide(activeName) : recognized ? hpc::DocumentName(scan_pages_) : L"Scan";
    auto folder=std::filesystem::path(scan_folder_);
    std::vector<hpc::ScanPage> pages;
    if (mode<3) pages=scan_pages_;
    if (mode==3) {
        hpc::ScanPage page;
        page.dpi=300; page.image=passport_sheet_;
        pages.push_back(std::move(page));
    }
    doc_busy_=true;
    doc_status_=T("Сохраняем…","Saving…");
    Invalidate();
    StartWorker([this,folder,name,mode,pages=std::move(pages),png=eco_.output,lang=lang_](std::stop_token stop){
        std::string error;
        std::filesystem::path path;
        try {
            if (stop.stop_requested()) return;
            path=hpc::NewDocumentPath(folder,name,mode==1?L"txt":mode==2?L"csv":mode==4?L"png":L"pdf");
            bool ok=false;
            if (mode==0 || mode==3) ok=hpc::WriteMultiPagePdf(path,pages,94,error);
            else if (mode==4) {
                std::vector<uint8_t> bytes;
                ok=wz::EncodePngMemory(*png,bytes) && wz::WriteFileBytes(path,bytes.data(),bytes.size());
            } else {
                auto data=hpc::DocumentText(pages,mode==2);
                ok=!data.empty() && wz::WriteFileString(path,data);
            }
            if (!ok && error.empty()) error=hpc::Tr(lang,"Не удалось сохранить файл","Could not save file");
        } catch (const std::exception& e) {error=e.what();}
        PostToUi([this,path,error,mode]{
            if (mode==3 && error.empty()) last_document_=path;
            DocumentDone(error.empty()?T("Сохранено · ","Saved · ")+wz::WideToUtf8(path.filename().wstring()):error);
        });
    });
}

void HPControlApp::PrintDocumentImage(bool passport) {
    auto* printer=ActivePrinter();
    auto image=passport?passport_sheet_:eco_.output;
    if (!ReadyForInput() || !image || !printer) return;
    doc_busy_=true;
    doc_status_=T("Отправляем на печать…","Sending to printer…");
    Invalidate();
    StartWorker([this,printerName=printer->win_name,image,passport,copies=qp_copies_,
                 color=qp_color_,fit=qp_fit_,land=qp_landscape_](std::stop_token stop){
        if (stop.stop_requested()) return;
        std::string err;
        bool ok=hpc::PrintImageGdi(printerName,*image,passport?1:copies,passport||color,passport||fit,
                                  !passport && land,passport?"HPControl A4":"HPControl Eco",err,passport);
        PostToUi([this,ok,err]{
            DocumentDone(ok?T("Отправлено на печать","Sent to printer"):err);
            RefreshJobsAsync();
        });
    });
}

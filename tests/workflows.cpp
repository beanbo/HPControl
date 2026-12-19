#include "app.h"
#include "scanner_engine.h"
#include "quick_print.h"
#include "winzero/images.h"
#include "ui_kit.h"
#include <winspool.h>
#include <cstdio>
#include <stdexcept>
#include <algorithm>

namespace {
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
void CheckScannerTransport() {
    wz::RgbaImage img;
    require(wz::DecodeImageFile(L"invoice.png",img),"synthetic image");
    std::vector<uint8_t> jpeg;
    require(wz::EncodeJpegMemory(img,85,jpeg),"capture fixture");
    hpc::ScanCapabilities caps;
    caps.available=caps.has_adf=true;
    caps.engine="eSCL";
    caps.endpoint="http://example.invalid/eSCL";
    caps.dpis={100,200,300};
    hpc::ScanOptions options;
    options.source=hpc::ScanSource::Adf;
    for (int pass=0;pass<5;++pass) {
        int delivered=0,deleted=0,posts=0;
        std::stop_source cancelled;
        bool platen=pass==4;
        options.source=platen?hpc::ScanSource::Platen:hpc::ScanSource::Adf;
        auto send=[&](const hpc::HttpRequest& req,std::stop_token) {
            hpc::HttpResponse res;
            res.ok=true;
            if (req.method=="POST") {
                ++posts;
                require(req.body.find(platen?">Platen<":">Feeder<")!=std::string::npos,"source XML");
                require(platen || req.body.find("<scan:Duplex>false</scan:Duplex>")!=std::string::npos,"simplex passes");
                require(req.body.find("<scan:XResolution>300</scan:XResolution>")!=std::string::npos,"resolution");
                res.status_code=201;
                res.location_header="/eSCL/ScanJobs/123";
            } else if (req.method=="DELETE") {
                ++deleted;
                res.status_code=200;
            } else {
                require(req.url=="http://example.invalid/eSCL/ScanJobs/123/NextDocument","job location");
                if (delivered==1 && pass==2) res.status_code=500;
                else if (delivered<2) {
                    res.status_code=200;
                    res.body.assign(reinterpret_cast<const char*>(jpeg.data()),jpeg.size());
                } else res.status_code=404;
            }
            return res;
        };
        auto receive=[&](wz::RgbaImage&& page,int dpi,const std::string& src) {
            ++delivered;
            require(!page.Empty() && page.w==img.w && dpi==300 && src==(platen?"Platen":"ADF"),"image and resolution");
            if (pass==3) cancelled.request_stop();
        };
        auto res=hpc::ExecuteScan(caps,{},options,false,receive,{},cancelled.get_token(),send);
        require(posts==1 && delivered==res.pages_scanned,"page count");
        if (pass==2 || pass==3) require(!res.ok && delivered==1 && deleted==1 && !res.error.empty(),"partial pass and cancel");
        else require(res.ok && delivered==(platen?1:2),"number of pages received");
    }
    std::puts("eSCL two feeder passes, partial error, cancellation and flatbed passed");
}

const std::string pdfPrinter="Microsoft Print to PDF";
void PrintFixture(hpc::Image img,const std::filesystem::path& output,bool a4) {
    // Refuse to send a job if this name is mapped to a physical device.
    HANDLE handle=nullptr;
    auto name=wz::Utf8ToWide(pdfPrinter);
    require(OpenPrinterW(name.data(),&handle,nullptr),"virtual printer missing");
    DWORD size=0;
    GetPrinterW(handle,2,nullptr,0,&size);
    std::vector<BYTE> info(size);
    bool read=GetPrinterW(handle,2,info.data(),size,&size)!=0;
    ClosePrinter(handle);
    require(read,"virtual printer data");
    auto* p=reinterpret_cast<PRINTER_INFO_2W*>(info.data());
    require(p->pDriverName && p->pPortName && !_wcsicmp(p->pDriverName,L"Microsoft Print To PDF") &&
            !_wcsicmp(p->pPortName,L"PORTPROMPT:"),"unexpected virtual printer driver or port");
    require(!std::filesystem::exists(output),"unexpected output file");
    std::string error;
    if (!hpc::PrintImageGdi(pdfPrinter,*img,1,true,true,false,"HPControl synthetic check",error,a4,output.c_str()))
        throw std::runtime_error(error);
    for (int i=0;i<60;++i) {
        std::string bytes;
        if (wz::ReadFileString(output,bytes) && bytes.starts_with("%PDF-") && bytes.rfind("%%EOF")!=bytes.npos) return;
        Sleep(100);
    }
    throw std::runtime_error("virtual print output");
}
} // namespace

struct HPControlWorkflowTest final : HPControlApp {
    bool passed=false;
    int step=0;
    std::filesystem::path folder;
    double deadline=0;
    void printExamples() {
        PrintFixture(passport_sheet_,folder/L"print-a4.pdf",true);
        PrintFixture(eco_.output,folder/L"print-eco.pdf",false);
    }
    void OnAfterFirstFrame() override {
        services_started_=true;
        SetTheme(hpc::ui::Palette(true));
        ocr_name_edit_=Edits().CreateEdit(3104);
        scan_folder_=folder.wstring();
        deadline=wz::MonotonicSec()+60;
        SetTimer(Handle(),902,25,nullptr);
    }
    void render() {
        auto& c=GetCanvas();
        auto& ui=GetUi();
        c.Begin(); ui.BeginFrame(c.WidthDip(),c.HeightDip()); c.Clear(ui.GetTheme().bg);
        OnPaint(c,ui); c.End();
    }
    void click(const std::string& id) {
        render();
        auto& ui=GetUi();
        for (int y=6;y<ui.HeightDip();y+=12) for(int x=6;x<ui.WidthDip();x+=12) {
            ui.HandleMouseMove(float(x),float(y));
            if (hpc::ui::HoveredControl(ui)==id) {
                require(ui.HandleClick(float(x),float(y)),"dispatch");
                return;
            }
        }
        throw std::runtime_error("button unavailable: "+id);
    }
    std::filesystem::path file(const wchar_t* ext,const wchar_t* start) {
        for (auto& f:std::filesystem::directory_iterator(folder))
            if (f.path().extension()==ext && f.path().filename().wstring().starts_with(start))
                return f.path();
        throw std::runtime_error("export missing");
    }
    void advance() {
        if (wz::MonotonicSec()>deadline) throw std::runtime_error("workflow timeout");
        if (!ReadyForInput()) return;
        switch (step++) {
        case 0:
            OpenTab(1); click("scan_mode_1");
            OnFiles({L"invoice.png",L"office.png"});
            break;
        case 1:
            require(back_pass_ && duplex_.front.size()==2,"first stack");
            OnFiles({L"office.png"});
            break;
        case 2:
            AssembleDuplex();
            require(!duplex_.Complete() && scan_pages_.empty() && ReadyForInput(),"mismatched stacks");
            OnFiles({L"invoice.png"});
            break;
        case 3:
            require(duplex_.Complete(),"second stack");
            click("duplex_join");
            break;
        case 4:
            require(scan_view_==0 && scan_pages_.size()==4 && duplex_.front.empty(),"committed batch");
            click("scan_mode_3"); click("ocr_start");
            break;
        case 5: {
            require(!ocr_running_ && scan_pages_[0].ocr && scan_pages_[1].ocr && scan_pages_[2].ocr && scan_pages_[3].ocr,"completed recognition");
            auto has=[&](int page,const char* word){return scan_pages_[page].ocr->text.find(word)!=std::string::npos;};
            require(has(0,"Бумага") && has(1,"Бумага") && has(2,"Paper") && has(3,"Paper"),"PDF page ordering");
            require(Edits().GetUtf8(ocr_name_edit_)=="Счёт на оплату","editable suggested name");
            click("ocr_show_1"); click("ocr_pdf");
            break;
        }
        case 6:
            require(std::filesystem::file_size(file(L".pdf",L"Счёт на оплату"))>4000,"PDF saved");
            click("ocr_txt");
            break;
        case 7: {
            std::string value;
            require(wz::ReadFileString(file(L".txt",L"Счёт на оплату"),value) && value.find("Notebook")!=value.npos,"text saved");
            click("ocr_csv");
            break;
        }
        case 8: {
            std::string value;
            require(wz::ReadFileString(file(L".csv",L"Счёт на оплату"),value) && value.find("Бумага;12;450")!=value.npos,"CSV saved");
            click("scan_mode_2");
            OnFiles({L"invoice.png",L"office.png"});
            break;
        }
        case 9:
            require(passport_[0] && passport_[1],"passport imports");
            click("id_next");
            break;
        case 10:
            require(side_==2 && passport_sheet_ && passport_sheet_->h==3508,"A4 composition");
            click("id_pdf");
            break;
        case 11:
            require(std::filesystem::file_size(file(L".pdf",L"Copy_A4"))>4000,"A4 PDF saved");
            OpenTab(3);click("print_mode_1");OnFiles({L"dark.png"});
            break;
        case 12:
            require(eco_.dark && eco_.after<eco_.before,"dark image conversion");
            click("eco_save");
            break;
        case 13:
            require(std::filesystem::file_size(file(L".png",L"Eco"))>1000,"light PNG saved");
            require(scan_pages_.size()==4,"scan originals preserved");
            passed=true; RequestQuit(); break;
        }
    }
    void OnTimer(UINT_PTR id) override {
        if (id!=902) return;
        try { advance(); }
        catch (const std::exception& e){ std::fprintf(stderr,"Workflow step %d: %s\n",step,e.what());RequestQuit(); }
    }
};

int TestDocumentWorkflow(bool print) {
    try {
        CheckScannerTransport();
        HPControlWorkflowTest app;
        app.folder=std::filesystem::current_path()/("workflow-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
        require(std::filesystem::create_directory(app.folder),"new output folder");
        wz::WindowOptions opts;
        opts.start_hidden=true;
        opts.class_name="HPControl.DocumentTests";
        opts.width_dip=1140; opts.height_dip=740;
        require(app.Run(GetModuleHandleW(nullptr),opts)==0 && app.passed,"document workflow");
        std::printf("PASS document workflow %s\n",wz::WideToUtf8(app.folder.filename().wstring()).c_str());
        if (print) {
            app.printExamples();
            std::puts("PASS virtual printing");
        }
        return 0;
    } catch (const std::exception& e) {std::fprintf(stderr,"%s\n",e.what());return 1;}
}

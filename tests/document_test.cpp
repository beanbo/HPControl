#include "document_ops.h"
#include "pdf_writer.h"
#include "winzero/images.h"
#include <cstdio>
#include <cstring>
#include <stdexcept>
using namespace hpc;

namespace {
void require(bool ok,const char* why) {
    if (!ok) throw std::runtime_error(why);
}
wz::RgbaImage sample(bool english) {
    wz::Canvas c;
    require(c.Init() && c.Resize(1400,800,1),"test canvas");
    c.Begin();
    c.Clear(0xffffff);
    c.DrawTextUtf8(english ? "Office supplies" : "Счёт на оплату",60,56,1200,92,58,0x151515,true);
    auto row=[&](int i,const char* a,const char* b,const char* d) {
        float y=202.f+96*i;
        c.DrawTextUtf8(a,60,y,565,74,44,0);
        c.DrawTextUtf8(b,690,y,300,74,44,0);
        c.DrawTextUtf8(d,1100,y,244,74,44,0);
    };
    row(0,english?"Product":"Товар",english?"Quantity":"Количество",english?"Price":"Цена");
    row(1,english?"Paper":"Бумага","12","450");
    row(2,english?"Folder":"Папка","35","180");
    row(3,english?"Notebook":"Блокнот","28","325");
    c.End();
    wz::RgbaImage img;
    img.w=c.WidthPx();img.h=c.HeightPx();img.opaque=true;
    img.bgra.resize(size_t(img.w)*img.h*4);
    for (int y=0;y<img.h;++y) {
        auto rowData=img.bgra.data()+size_t(y)*img.w*4;
        std::memcpy(rowData,c.Scanline(y),img.w*4);
        for (int i=0;i<img.w;++i) rowData[i*4+3]=255;
    }
    return img;
}
void tests() {
    std::vector<ScanPage> pages;
    for(bool en:{false,true}) {
        auto img=sample(en);
        auto result=Recognize(img,OcrLanguage::Auto,Lang::Ru);
        std::printf("OCR %s\n%s\n%s\n",result.language.c_str(),result.text.c_str(),TableText(result,true).c_str());
        require(result.text.find(en?"Office supplies":"Счёт на оплату")!=std::string::npos,"OCR heading");
        require(result.table.size()==4 && result.table[1].size()==3 && result.table[1][1]=="12" &&
                result.table[1][2]=="450" && result.table[3][0]==(en?"Notebook":"Блокнот"),"table contents");
        auto p=MakePage(std::move(img),150,"test");
        p.ocr=std::make_shared<RecognizedPage>(std::move(result));
        pages.push_back(p);
    }
    require(DocumentName(pages)==L"Счёт на оплату","automatic filename");
    auto csv=DocumentText(pages,true);
    require(csv.starts_with("\xef\xbb\xbf") && csv.find("Папка;35;180")!=csv.npos && csv.find("Paper;12;450")!=csv.npos,"UTF-8 CSV");
    require(wz::WriteFileString(L"ocr.csv",csv),"CSV file");
    std::string err;
    require(WriteMultiPagePdf(L"ocr.pdf",pages,92,err),"searchable pdf");
    DocumentSides sides;
    for (int i=0;i<2;++i) {
        sides[i].Set(pages[i].image,300);
        sides[i].crop={};
    }
    auto sheet=ComposeA4(sides);
    require(sheet.w==2480 && sheet.h==3508,"A4 dimensions");
    require(WriteMultiPagePdf(L"a4.pdf",{MakePage(std::move(sheet),300,"A4")},94,err),"A4 file");
    DuplexBatch batch;
    for (int i=0;i<3;++i) {
        batch.front.push_back(pages[0]); batch.front.back().id=i*2+1;
        batch.back.push_back(pages[1]); batch.back.back().id=6-i*2;
    }
    auto merged=batch.Interleave();
    require(merged.size()==6,"duplex count");
    for (size_t i=0;i<6;++i) require(merged[i].id==i+1,"interleave order");
    batch.reverse=false;
    batch.rotate=true;
    merged=batch.Interleave();
    require(merged[1].id==6 && merged[1].rotation_deg==180 && merged[5].id==2 && !merged[1].ocr,"reverse option and invalidate OCR");
    batch.back.pop_back();
    require(batch.Interleave().empty() && batch.front.size()==3 && batch.back.size()==2,"mismatch preserves batch");
    auto dark=*pages[0].image;
    for (size_t i=0;i<dark.bgra.size();++i) if(i%4!=3) dark.bgra[i]=255-dark.bgra[i];
    auto e=Economize(std::make_shared<wz::RgbaImage>(std::move(dark)));
    require(e.dark && e.after<e.before/2 && e.original->bgra[0]==0 && e.output->bgra[0]==255,"dark screenshot");
    require(!Economize(pages[1].image).dark,"positive content");
    std::vector<uint8_t> png;
    require(wz::EncodePngMemory(*e.original,png) && wz::WriteFileBytes(L"dark.png",png.data(),png.size()),"test input");
    require(wz::EncodePngMemory(*e.output,png) && wz::WriteFileBytes(L"eco.png",png.data(),png.size()),"eco output");
    require(wz::EncodePngMemory(*pages[0].image,png) && wz::WriteFileBytes(L"invoice.png",png.data(),png.size()),"OCR input");
    require(wz::EncodePngMemory(*pages[1].image,png) && wz::WriteFileBytes(L"office.png",png.data(),png.size()),"English input");
    RecognizedPage unsafe;
    unsafe.table={{"=2+2","Text;with quote\"","-24"},{"@user","+cmd","normal"}};
    require(TableText(unsafe,true)=="'=2+2;\"Text;with quote\"\"\";-24\r\n'@user;'+cmd;normal","spreadsheet safety");
    require(NewDocumentPath(std::filesystem::current_path(),L"..\\nested/unsafe:?",L"txt").parent_path()==std::filesystem::current_path(),"safe name");
    require(ComposeA4({}).Empty(),"missing sides");
    std::stop_source cancelled;
    cancelled.request_stop();
    require(!Economize(pages[1].image,cancelled.get_token()).output,"cancelled conversion");
    auto blank=std::make_shared<wz::RgbaImage>(*pages[0].image);
    std::fill(blank->bgra.begin(),blank->bgra.end(),0);
    blank->opaque=false;
    require(Economize(blank).after==0,"transparency over paper");
    std::puts("Document checks passed");
}
}
int main() {
    try { tests(); return 0; }
    catch (std::exception& e){ std::fprintf(stderr,"%s\n",e.what());return 1; }
}

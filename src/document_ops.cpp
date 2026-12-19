#include "document_ops.h"
#include "image_ops.h"
#include "winzero/images.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <cstring>
#include <stdexcept>

namespace hpc {

void RefreshPage(ScanPage& page) {
    if (!page.original || page.original->Empty()) return;
    Image current=page.original;
    const int rotation=((page.rotation_deg%360)+360)%360;
    auto replace=[&](wz::RgbaImage img) {
        current=std::make_shared<wz::RgbaImage>(std::move(img));
    };
    if (rotation==180) {
        auto img=*current;
        auto& pixels=img.bgra;
        for (size_t i=0, j=pixels.size()-4;i<j;i+=4,j-=4)
            for (int c=0;c<4;++c) std::swap(pixels[i+c],pixels[j+c]);
        replace(std::move(img));
    }
    if (rotation==90) replace(Rotate90Cw(*current));
    if (rotation==270) replace(Rotate90Ccw(*current));
    if (page.flipped) replace(FlipHorizontal(*current));
    if (page.auto_cropped) replace(AutoCropMargins(*current));
    if (page.enhanced) replace(AutoEnhanceDocument(*current));
    page.thumb=MakeThumbnail(*current,92,116);
    page.image=std::move(current);
    page.ocr.reset();
}

ScanPage MakePage(wz::RgbaImage image,int dpi,std::string source,bool crop,bool enhance) {
    ScanPage page;
    page.dpi=dpi;
    page.source_label=std::move(source);
    page.original=std::make_shared<wz::RgbaImage>(std::move(image));
    page.auto_cropped=crop;
    page.enhanced=enhance;
    RefreshPage(page);
    return page;
}

const ScanPage* DuplexBatch::Back(size_t i) const {
    if (i>=back.size()) return nullptr;
    return &back[reverse ? back.size()-i-1 : i];
}

std::vector<ScanPage> DuplexBatch::Interleave(std::stop_token stop) const {
    if (!Complete()) return {};
    std::vector<ScanPage> pages;
    pages.reserve(2*front.size());
    for (size_t i=0;i<front.size();++i) {
        if (stop.stop_requested()) return {};
        pages.push_back(front[i]);
        pages.push_back(*Back(i));
        if (rotate) {
            auto& p=pages.back();
            p.rotation_deg=(p.rotation_deg+180)%360;
            RefreshPage(p);
        }
    }
    return pages;
}

void DocumentSide::Set(Image source,int resolution) {
    image=std::move(source);
    dpi=resolution>0 ? resolution : 300;
    Detect();
}

void DocumentSide::Detect() {
    crop={};
    if (!*this) return;
    auto [l,t,r,b]=DetectMargins(*image);
    crop.crop_l=l; crop.crop_t=t; crop.crop_r=r; crop.crop_b=b;
}

void DocumentSide::Rotate() {
    if (!*this) return;
    image=std::make_shared<wz::RgbaImage>(Rotate90Cw(*image));
    auto old=crop;
    crop.crop_l=1-old.crop_b; crop.crop_t=old.crop_l;
    crop.crop_r=1-old.crop_t; crop.crop_b=old.crop_r;
}

wz::RgbaImage ComposeA4(const DocumentSides& sides,int dpi) {
    if (!sides[0] || !sides[1] || dpi<72 || dpi>600) return {};
    auto mm=[dpi](double length){return int(std::lround(length*dpi/25.4));};
    wz::RgbaImage page;
    page.w=mm(210);
    page.h=mm(297);
    page.bgra.assign(size_t(page.w)*page.h*4,255);
    page.opaque=true;
    const int margin=mm(10), gap=mm(12);
    const int cellH=(page.h-2*margin-gap)/2;
    for (int i=0;i<2;++i) {
        const auto& s=sides[i];
        const auto& box=s.crop;
        auto part=CropImage(*s.image,box.crop_l,box.crop_t,box.crop_r,box.crop_b);
        if (part.Empty()) return {};
        const double scale=std::min({double(dpi)/std::max(1,s.dpi),
                    double(page.w-2*margin)/part.w,double(cellH)/part.h});
        int w=std::max(1,int(std::lround(part.w*scale)));
        int h=std::max(1,int(std::lround(part.h*scale)));
        if (w!=part.w || h!=part.h) part=wz::ResizeBgra(part,w,h);
        if (part.Empty()) return {};
        int x=(page.w-w)/2, y=margin+i*(cellH+gap)+(cellH-h)/2;
        for (int row=0;row<h;++row) {
            auto* dst=page.bgra.data()+(size_t(y+row)*page.w+x)*4;
            auto* src=part.bgra.data()+size_t(row)*w*4;
            if (part.opaque) std::memcpy(dst,src,w*4);
            else for (int px=0;px<w;++px,src+=4,dst+=4) {
                for (int ch=0;ch<3;++ch) {
                    int component=part.premultiplied?src[ch]:(int(src[ch])*src[3]+127)/255;
                    dst[ch]=uint8_t(std::min(255,component+255-src[3]));
                }
            }
        }
    }
    return page;
}

EconomyResult Economize(Image source,std::stop_token stop) {
    if (!source || source->Empty()) return {};
    auto output=std::make_shared<wz::RgbaImage>(*source);
    size_t n=size_t(source->w)*source->h;
    std::array<size_t,256> histogram{};
    auto brightness=[](const uint8_t* p) {return (p[0]*29+p[1]*150+p[2]*77+128)>>8;};
    size_t dark=0;
    uint64_t before=0,after=0;
    for (size_t i=0;i<n;++i) {
        if (i%65536==0 && stop.stop_requested()) return {};
        auto* p=output->bgra.data()+i*4;
        if (p[3]!=255) {
            for (int k=0;k<3;++k) {
                int channel=source->premultiplied ? p[k] : (p[k]*p[3]+127)/255;
                p[k]=uint8_t(std::min(255,channel+255-p[3]));
            }
            p[3]=255;
        }
        int l=brightness(p);
        ++histogram[l];
        dark+=l<120;
        before+=255-l;
    }
    const bool invert=dark*2>n;
    const int bg=int(std::max_element(histogram.begin(),histogram.begin()+120)-histogram.begin());
    const int floor=std::min(100,bg+8);
    for (size_t i=0;i<n;++i) {
        if (i%65536==0 && stop.stop_requested()) return {};
        auto* p=output->bgra.data()+i*4;
        const int lum=brightness(p);
        const int chroma=std::max({p[0],p[1],p[2]})-std::min({p[0],p[1],p[2]});
        if (invert) {
            // Map the modal dark background to paper white, keep the hue of highlights.
            const int contrast=std::clamp((lum-floor)*232/(255-floor),0,232);
            const int depth=std::max(contrast,std::min(140,std::max(0,chroma-32)));
            const int target=255-depth;
            for (int k=0;k<3;++k) {
                int color=chroma>32 ? (p[k]-lum)*3/4 : 0;
                p[k]=uint8_t(std::clamp(target+color,0,255));
            }
        } else {
            // Leave light pages positive and lift heavy near-black fills.
            for (int k=0;k<3;++k) p[k]=uint8_t(255-(255-p[k])*85/100);
        }
        after+=255-brightness(p);
    }
    output->opaque=true;
    output->premultiplied=true;
    auto coverage=[n](uint64_t sum){return int(std::lround(100.*sum/(255.*n)));};
    return {source,output,invert,coverage(before),coverage(after)};
}

wz::RgbaImage ClipboardBitmap(HWND owner) {
    wz::RgbaImage image;
    if (!OpenClipboard(owner)) return image;
    struct Close { ~Close(){CloseClipboard();} } close;
    auto bitmap=static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
    BITMAP bm{};
    if (!bitmap || !GetObjectW(bitmap,sizeof(bm),&bm) || bm.bmWidth<=0 || bm.bmHeight<=0 ||
        uint64_t(bm.bmWidth)*bm.bmHeight>33554432) return image;
    image.w=bm.bmWidth;
    image.h=bm.bmHeight;
    image.bgra.resize(size_t(image.w)*image.h*4);
    BITMAPINFO b{};
    b.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    b.bmiHeader.biWidth=image.w;
    b.bmiHeader.biHeight=-image.h;
    b.bmiHeader.biPlanes=1;
    b.bmiHeader.biBitCount=32;
    b.bmiHeader.biCompression=BI_RGB;
    auto dc=GetDC(nullptr);
    int rows=GetDIBits(dc,bitmap,0,image.h,image.bgra.data(),&b,DIB_RGB_COLORS);
    ReleaseDC(nullptr,dc);
    if (rows!=image.h) return {};
    for (size_t i=3;i<image.bgra.size();i+=4) image.bgra[i]=255;
    image.opaque=true;
    return image;
}

std::filesystem::path NewDocumentPath(const std::filesystem::path& folder,std::wstring name,const wchar_t* extension) {
    for (auto& ch:name) if (ch<32 || std::wcschr(L"<>:\"/\\|?*",ch)) ch=L'_';
    if (name.size()>76) name.resize(76);
    if (!name.empty() && name.back()>=0xd800 && name.back()<=0xdbff) name.pop_back();
    while (!name.empty() && (name.back()==L' ' || name.back()==L'.')) name.pop_back();
    if (name.find(L'.')!=name.npos) name=L"Scan_"+name;
    std::filesystem::create_directories(folder);
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t stamp[48]{};
    swprintf_s(stamp,L"%04d-%02d-%02d_%02d-%02d-%02d-%03d",now.wYear,now.wMonth,now.wDay,
               now.wHour,now.wMinute,now.wSecond,now.wMilliseconds);
    if (name.empty()) name=L"Scan";
    for (int i=0;i<1000;++i) {
        auto path=folder/(name+L"_"+stamp+(i ? L"_"+std::to_wstring(i) : L"")+L"."+extension);
        if (!std::filesystem::exists(path)) return path;
    }
    throw std::runtime_error("Unable to create a unique document name");
}
} // namespace hpc

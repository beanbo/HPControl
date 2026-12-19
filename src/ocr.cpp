#include "document_ops.h"
#include "i18n.h"
#include "winzero/images.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <stdexcept>

namespace hpc {
namespace {
using winrt::Windows::Media::Ocr::OcrEngine;
using winrt::Windows::Graphics::Imaging::SoftwareBitmap;
using winrt::Windows::Globalization::Language;
using winrt::Windows::Storage::Streams::Buffer;

struct Apartment {
    Apartment() {winrt::init_apartment(winrt::apartment_type::multi_threaded);}
    ~Apartment(){winrt::uninit_apartment();}
};

RecognizedPage Read(OcrEngine engine,const SoftwareBitmap& bitmap,float scale,std::stop_token stop) {
    RecognizedPage result;
    result.language=winrt::to_string(engine.RecognizerLanguage().LanguageTag());
    auto data=engine.RecognizeAsync(bitmap).get();
    std::vector<Word> words;
    for (auto line:data.Lines()) {
        if (stop.stop_requested()) return {};
        for (auto word:line.Words()) {
            auto r=word.BoundingRect();
            words.push_back({winrt::to_string(word.Text()),r.X/scale,r.Y/scale,r.Width/scale,r.Height/scale});
        }
    }
    AnalyzeWords(result,std::move(words));
    return result;
}

bool HasRussianText(const std::string& value) {
    int ru=0,letters=0;
    for (wchar_t ch:wz::Utf8ToWide(value)) {
        if ((ch>=L'А' && ch<=L'я') || ch==L'Ё' || ch==L'ё') ++ru;
        if ((ch>=L'A' && ch<=L'Z') || (ch>=L'a' && ch<=L'z')) ++letters;
    }
    return ru>=2 && ru*8>letters;
}

struct Cell {
    float x=0, right=0;
    std::string text;
};

std::string SafeField(std::string s,bool csv) {
    for (auto& ch:s) if (ch=='\t' || ch=='\r' || ch=='\n') ch=' ';
    auto start=s.find_first_not_of(" ");
    if (start!=s.npos && std::string_view("=+-@").find(s[start])!=std::string_view::npos) {
        const bool number=(s[start]=='-' || s[start]=='+') && start+1<s.size() &&
                          s.find_first_not_of("0123456789., ",start+1)==s.npos;
        if (!number) s.insert(s.begin(),'\'');
    }
    if (!csv || s.find_first_of(";\"")==s.npos) return s;
    std::string quoted="\"";
    for (char ch:s) {
        if (ch=='"') quoted+='"';
        quoted+=ch;
    }
    return quoted+'"';
}
} // namespace

RecognizedPage Recognize(const wz::RgbaImage& image,OcrLanguage mode,Lang lang,std::stop_token stop) {
    if (image.Empty()) throw std::runtime_error(Tr(lang,"Пустая страница","Empty page"));
    try {
        Apartment apartment;
        const int maxSide=std::min<int>(OcrEngine::MaxImageDimension(),3800);
        const float scale=std::min(1.f,float(maxSide)/std::max(image.w,image.h));
        wz::RgbaImage resized;
        if (scale<1) resized=wz::ResizeBgra(image,std::max(1,int(image.w*scale)),std::max(1,int(image.h*scale)));
        auto& src=scale<1 ? resized : image;
        if (src.Empty() || stop.stop_requested()) return {};
        uint32_t count=uint32_t(src.w*src.h);
        Buffer bytes(count);
        bytes.Length(count);
        auto dst=bytes.data();
        for (size_t i=0;i<count;++i) {
            auto p=src.bgra.data()+i*4;
            int value=(p[0]*29+p[1]*150+p[2]*77+128)>>8;
            if (p[3]!=255) value=std::min(255,255-p[3]+(src.premultiplied?value:value*p[3]/255));
            dst[i]=uint8_t(value);
        }
        auto bitmap=SoftwareBitmap::CreateCopyFromBuffer(bytes,winrt::Windows::Graphics::Imaging::BitmapPixelFormat::Gray8,src.w,src.h);
        RecognizedPage result;
        for (auto language:{L"ru-RU",L"en-US"}) {
            bool ru=language[0]==L'r';
            if ((mode==OcrLanguage::Russian && !ru) || (mode==OcrLanguage::English && ru)) continue;
            if (stop.stop_requested()) return {};
            auto engine=OcrEngine::TryCreateFromLanguage(Language(language));
            if (!engine) continue;
            auto current=Read(engine,bitmap,scale,stop);
            if (mode!=OcrLanguage::Auto || (ru && HasRussianText(current.text))) return current;
            if (result.language.empty() || !current.text.empty()) result=std::move(current);
        }
        if (result.language.empty())
            throw std::runtime_error(Tr(lang,"Установите нужный язык OCR в параметрах Windows","Install the OCR language in Windows Settings"));
        return result;
    } catch (const winrt::hresult_error& e) {
        throw std::runtime_error("Windows OCR · "+winrt::to_string(e.message()));
    }
}

void AnalyzeWords(RecognizedPage& result,std::vector<Word> words) {
    result.lines.clear(); result.table.clear(); result.text.clear();
    std::erase_if(words,[](auto& w){return w.text.empty() || w.w<=0 || w.h<=0;});
    if (words.empty()) return;
    auto center=[](auto& w){return w.y+w.h*.5f;};
    std::sort(words.begin(),words.end(),[&](auto& a,auto& b){return center(a)<center(b);});
    std::vector<float> heights;
    for (auto& word:words) {
        heights.push_back(word.h);
        if (result.lines.empty() ||
            center(word)-center(result.lines.back().back())>.55f*std::max(word.h,result.lines.back().back().h))
            result.lines.emplace_back();
        result.lines.back().push_back(std::move(word));
    }
    auto mid=heights.begin()+heights.size()/2;
    std::nth_element(heights.begin(),mid,heights.end());
    const float h=*mid;
    std::vector<std::vector<Cell>> rows;
    for (auto& line:result.lines) {
        std::sort(line.begin(),line.end(),[](auto& a,auto& b){return a.x<b.x;});
        std::vector<Cell> row;
        if (!result.text.empty()) result.text+="\r\n";
        for (auto& word:line) {
            if (!row.empty()) result.text+=' ';
            result.text+=word.text;
            if (row.empty() || word.x-row.back().right>1.3f*h)
                row.push_back({word.x,word.x+word.w,word.text});
            else {
                row.back().right=word.x+word.w;
                row.back().text+=' '+word.text;
            }
        }
        if (row.size()>=2) rows.push_back(std::move(row));
    }
    if (rows.size()<2) return;
    // A wide, repeated gutter is evidence of a column. Use the centers of
    // the gaps so right-aligned amounts can have different left edges.
    auto widest=std::max_element(rows.begin(),rows.end(),[](auto& a,auto& b){return a.size()<b.size();});
    std::vector<float> cuts;
    for (size_t k=1;k<widest->size();++k) {
        const float split=((*widest)[k-1].right+(*widest)[k].x)*.5f;
        int matches=0;
        for (auto& row:rows)
            for(size_t j=1;j<row.size();++j)
                if (row[j-1].right<split && row[j].x>split) {++matches;break;}
        if (matches>=2 && matches*3>=(int)rows.size()) cuts.push_back(split);
    }
    if (cuts.empty()) return;
    for (auto& row:rows) {
        std::vector<std::string> cells(cuts.size()+1);
        for (auto& cell:row) {
            size_t col=std::upper_bound(cuts.begin(),cuts.end(),(cell.x+cell.right)*.5f)-cuts.begin();
            if (!cells[col].empty()) cells[col]+=' ';
            cells[col]+=cell.text;
        }
        if (std::count_if(cells.begin(),cells.end(),[](auto& s){return !s.empty();})>=2)
            result.table.push_back(std::move(cells));
    }
    if (result.table.size()<2) result.table.clear();
}

std::string TableText(const RecognizedPage& page,bool csv) {
    std::string value;
    for (auto& row:page.table) {
        if (!value.empty()) value+="\r\n";
        for (size_t i=0;i<row.size();++i) {
            if (i) value+=csv ? ';' : '\t';
            value+=SafeField(row[i],csv);
        }
    }
    return value;
}

std::string DocumentText(const std::vector<ScanPage>& pages,bool csv) {
    std::string value;
    for (auto& page:pages) if (page.ocr) {
        auto body=csv ? TableText(*page.ocr,true) : page.ocr->text;
        if (body.empty()) continue;
        if (!value.empty()) value+="\r\n\r\n";
        value+=body;
    }
    if (csv && !value.empty()) value.insert(0,"\xef\xbb\xbf");
    return value;
}

std::wstring DocumentName(const std::vector<ScanPage>& pages) {
    for (auto& p:pages) if (p.ocr) {
        for(auto& line:p.ocr->lines) {
            std::wstring name;
            for (auto& w:line) {
                if (!name.empty()) name+=L' ';
                for (auto ch:wz::Utf8ToWide(w.text)) {
                    if (ch<32 || (ch>=0xd800 && ch<=0xdfff) || std::wcschr(L"<>:\"/\\|?*",ch)) continue;
                    name+=ch;
                }
            }
            if (name.size()>60) name.resize(60);
            while (!name.empty() && (name.back()==L' ' || name.back()==L'.')) name.pop_back();
            if (name.size()>=3 && name!=L".." && name!=L"...") return name;
        }
    }
    return L"Scan";
}
} // namespace hpc

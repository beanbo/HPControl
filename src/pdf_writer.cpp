#include "pdf_writer.h"

#include "winzero/base.h"
#include "winzero/images.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <cstring>

namespace hpc {
namespace {
struct Sheet {
    const wz::RgbaImage* image;
    int dpi;
    const RecognizedPage* text;
};

std::string Hex(unsigned n) {
    char buf[5];
    std::snprintf(buf,sizeof(buf),"%04X",n&65535u);
    return buf;
}

// Invisible text with explicit Unicode mappings. The JPEG remains the only
// visible content and each word is selectable at its original coordinates.
struct SearchLayer {
    std::map<std::wstring,unsigned> ids;
    std::string Encode(const std::wstring& word) {
        std::string hex;
        for (size_t i=0;i<word.size();++i) {
            std::wstring glyph(1,word[i]);
            if (word[i]>=0xd800 && word[i]<=0xdbff && i+1<word.size()) glyph+=word[++i];
            auto [entry,created]=ids.try_emplace(glyph,unsigned(ids.size()+1));
            hex+=Hex(entry->second);
        }
        return hex;
    }

    std::string Content(const RecognizedPage& text,double unit,double height) {
        std::string result="BT /OCR 1 Tf 3 Tr\n";
        for (auto& line:text.lines) for (auto& word:line) {
            auto value=wz::Utf8ToWide(word.text);
            if (value.empty()) continue;
            auto sub=Encode(value);
            char placement[150];
            std::snprintf(placement,sizeof(placement),"%.4f 0 0 %.4f %.3f %.3f Tm <",
                word.w*unit*2/(sub.size()/4),word.h*unit,word.x*unit,height-(word.y+word.h*.86)*unit);
            if (&word!=&line.back()) sub+=Encode(L" ");
            result+=placement+sub+"> Tj\n";
        }
        return result+"ET\n";
    }

    std::string CMap() const {
        std::string map="/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
            "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
            "/CMapName /HPControl-UCS def\n/CMapType 2 def\n"
            "1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n";
        size_t i=0;
        for (auto& [glyph,id]:ids) {
            if (i%100==0) map+=std::to_string(std::min<size_t>(100,ids.size()-i))+" beginbfchar\n";
            map+="<"+Hex(id)+"> <";
            for (auto ch:glyph) map+=Hex(ch);
            map+=">\n";
            if (++i%100==0 || i==ids.size()) map+="endbfchar\n";
        }
        return map+"endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
    }
};

bool BuildPdf(const std::vector<Sheet>& imagesAndDpis,int jpegQuality,
              std::vector<uint8_t>& outPdf,std::string& outError) {
    outPdf.clear();
    if (imagesAndDpis.empty()) {
        outError = "No pages to export";
        return false;
    }

    const int nPages = (int)imagesAndDpis.size();
    // Object numbering:
    //   1 = Catalog
    //   2 = Pages
    //   For page i (0..n-1):
    //     3 + i*3 + 0 = Page object
    //     3 + i*3 + 1 = Content stream
    //     3 + i*3 + 2 = Image XObject
    const bool searchable=std::any_of(imagesAndDpis.begin(),imagesAndDpis.end(),
                                [](auto& page){return page.text && !page.text->lines.empty();});
    const int fontId = 3 + nPages * 3;
    const int totalObjs = 2 + nPages * 3 + (searchable ? 4 : 0);
    SearchLayer layer;
    std::vector<size_t> offsets((size_t)totalObjs + 1, 0);

    std::string buf;
    buf.reserve(64 * 1024);
    buf += "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";

    auto beginObj = [&](int id) {
        offsets[(size_t)id] = buf.size();
        buf += std::to_string(id) + " 0 obj\n";
    };

    // 1: Catalog
    beginObj(1);
    buf += "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n";

    // 2: Pages
    beginObj(2);
    buf += "<< /Type /Pages /Count " + std::to_string(nPages) + " /Kids [";
    for (int i = 0; i < nPages; ++i) {
        if (i > 0) buf += " ";
        buf += std::to_string(3 + i * 3) + " 0 R";
    }
    buf += "] >>\nendobj\n";

    int q = std::clamp(jpegQuality, 40, 100);
    for (int i = 0; i < nPages; ++i) {
        const auto& [image, rawDpi, text] = imagesAndDpis[(size_t)i];
        if (!image || image->Empty()) {
            outError = "Empty image page";
            return false;
        }
        const auto& img=*image;
        int dpi = rawDpi > 0 ? rawDpi : 300;
        std::vector<uint8_t> jpg;
        if (!wz::EncodeJpegMemory(img, q, jpg, 0xffffff) || jpg.empty()) {
            outError = "JPEG encoding failed (WIC)";
            return false;
        }

        double wPt = (double)img.w * 72.0 / (double)dpi;
        double hPt = (double)img.h * 72.0 / (double)dpi;

        int pageId = 3 + i * 3;
        int contentId = pageId + 1;
        int imageId = pageId + 2;

        const std::string font=text && searchable ? "/Font << /OCR "+std::to_string(fontId)+" 0 R >> " : "";
        char pageDict[320];
        std::snprintf(pageDict, sizeof(pageDict),
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.2f %.2f] "
            "/Resources << %s/XObject << /Im0 %d 0 R >> >> /Contents %d 0 R >>\nendobj\n",
            wPt, hPt, font.c_str(), imageId, contentId);
        beginObj(pageId);
        buf += pageDict;

        char contentCmd[128];
        std::snprintf(contentCmd, sizeof(contentCmd), "q %.2f 0 0 %.2f 0 0 cm /Im0 Do Q\n", wPt, hPt);
        beginObj(contentId);
        std::string commands=contentCmd;
        if (text && searchable) commands+=layer.Content(*text,72.0/dpi,hPt);
        buf += "<< /Length " + std::to_string(commands.size()) + " >>\nstream\n";
        buf += commands;
        buf += "endstream\nendobj\n";

        char imgDict[256];
        std::snprintf(imgDict, sizeof(imgDict),
            "<< /Type /XObject /Subtype /Image /Width %d /Height %d "
            "/ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /DCTDecode /Length %zu >>\nstream\n",
            img.w, img.h, jpg.size());
        beginObj(imageId);
        buf += imgDict;
        buf.append(reinterpret_cast<const char*>(jpg.data()), jpg.size());
        buf += "\nendstream\nendobj\n";
    }

    if (searchable) {
        beginObj(fontId);
        buf+="<< /Type /Font /Subtype /Type0 /BaseFont /Arial /Encoding /Identity-H /DescendantFonts ["+
            std::to_string(fontId+1)+" 0 R] /ToUnicode "+std::to_string(fontId+3)+" 0 R >>\nendobj\n";
        beginObj(fontId+1);
        buf+="<< /Type /Font /Subtype /CIDFontType2 /BaseFont /Arial /CIDToGIDMap /Identity /DW 500 "
             "/CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /FontDescriptor "+
             std::to_string(fontId+2)+" 0 R >>\nendobj\n";
        beginObj(fontId+2);
        buf+="<< /Type /FontDescriptor /FontName /Arial /Flags 32 /FontBBox [-665 -325 2000 1040] "
             "/Ascent 905 /Descent -212 /ItalicAngle 0 /CapHeight 716 /StemV 80 >>\nendobj\n";
        auto cmap=layer.CMap();
        beginObj(fontId+3);
        buf+="<< /Length "+std::to_string(cmap.size())+" >>\nstream\n"+cmap+"endstream\nendobj\n";
    }
    size_t xrefPos = buf.size();
    char xrefHdr[64];
    std::snprintf(xrefHdr, sizeof(xrefHdr), "xref\n0 %d\n0000000000 65535 f \n", totalObjs + 1);
    buf += xrefHdr;
    for (int id = 1; id <= totalObjs; ++id) {
        char line[32];
        std::snprintf(line, sizeof(line), "%010zu 00000 n \n", offsets[(size_t)id]);
        buf += line;
    }

    char trailer[128];
    std::snprintf(trailer, sizeof(trailer),
        "trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%zu\n%%%%EOF\n",
        totalObjs + 1, xrefPos);
    buf += trailer;

    outPdf.assign(buf.begin(), buf.end());
    return true;
}
} // namespace

bool BuildMultiPagePdfBytes(const std::vector<std::pair<wz::RgbaImage, int>>& imagesAndDpis,
                            int jpegQuality,std::vector<uint8_t>& pdf,std::string& error) {
    std::vector<Sheet> sheets;
    for (auto& [image,dpi]:imagesAndDpis) sheets.push_back({&image,dpi,nullptr});
    return BuildPdf(sheets,jpegQuality,pdf,error);
}

bool WriteMultiPagePdf(const std::filesystem::path& path,
                       const std::vector<ScanPage>& pages,
                       int jpegQuality,
                       std::string& outError) {
    std::vector<Sheet> items;
    items.reserve(pages.size());
    for (const auto& p : pages) {
        items.push_back({p.image.get(),p.dpi,p.ocr.get()});
    }
    std::vector<uint8_t> pdf;
    if (!BuildPdf(items, jpegQuality, pdf, outError)) return false;
    if (!wz::WriteFileBytes(path, pdf.data(), pdf.size())) {
        outError = "Failed to write PDF file";
        return false;
    }
    return true;
}

}  // namespace hpc

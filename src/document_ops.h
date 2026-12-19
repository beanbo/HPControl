#pragma once

#include "models.h"
#include <array>
#include <filesystem>
#include <stop_token>

namespace hpc {

void RefreshPage(ScanPage& page);
ScanPage MakePage(wz::RgbaImage image, int dpi, std::string source, bool crop=false, bool enhance=false);

struct DuplexBatch {
    std::vector<ScanPage> front, back;
    bool reverse = true;
    bool rotate = false;
    size_t pair = 0;
    bool Complete() const { return !front.empty() && front.size()==back.size(); }
    const ScanPage* Back(size_t i) const;
    // The originals remain in this batch until the whole operation succeeds.
    std::vector<ScanPage> Interleave(std::stop_token stop={}) const;
};

struct DocumentSide {
    Image image;
    int dpi=300;
    ScanOptions crop;
    void Set(Image source,int resolution);
    void Rotate();
    void Detect();
    explicit operator bool() const { return image && !image->Empty(); }
};
using DocumentSides=std::array<DocumentSide,2>;
wz::RgbaImage ComposeA4(const DocumentSides& sides,int dpi=300);

struct EconomyResult {
    Image original, output;
    bool dark=false;
    int before=0, after=0;
};
EconomyResult Economize(Image source, std::stop_token stop={});
wz::RgbaImage ClipboardBitmap(HWND owner);

enum class OcrLanguage { Auto, Russian, English };
RecognizedPage Recognize(const wz::RgbaImage& image, OcrLanguage mode, Lang lang, std::stop_token stop={});
void AnalyzeWords(RecognizedPage& result,std::vector<Word> words);
std::string TableText(const RecognizedPage&,bool csv);
std::string DocumentText(const std::vector<ScanPage>& pages,bool csv);
std::wstring DocumentName(const std::vector<ScanPage>& pages);
std::filesystem::path NewDocumentPath(const std::filesystem::path& folder,std::wstring name,
                                      const wchar_t* extension);

} // namespace hpc

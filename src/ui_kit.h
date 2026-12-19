#pragma once

#include "models.h"
#include "winzero/ui.h"
#include <functional>
#include <string_view>

namespace hpc::ui {
std::string_view HoveredControl(const wz::UiContext& ui);
using Color = uint32_t;
using Action = std::function<void()>;
using Align = wz::Canvas::Align;
inline constexpr auto Medium = DWRITE_FONT_WEIGHT_SEMI_BOLD;
inline constexpr auto Normal = DWRITE_FONT_WEIGHT_NORMAL;
inline constexpr auto Bold = DWRITE_FONT_WEIGHT_BOLD;
enum class Kind { Regular, Primary, Bare, Link, Danger, Selected, Disabled };

namespace glyph {
inline constexpr wchar_t Home = 0xe80f, Printer = 0xe749, Scan = 1, Queue = 0xe8fd,
    Tune = 0xe9e9, Settings = 0xe713, Devices = 0xe772, Network = 0xe968,
    Clock = 0xe81c, Refresh = 0xe72c, Light = 0xe706, Dark = 0xe708,
    Arrow = 0xe76c, Back = 0xe76b, Launch = 0xe8a7, History = 0xe81c,
    File = 0xe8a5, Folder = 0xe8b7, Add = 0xe710, Remove = 0xe738,
    Check = 0xe73e, Warn = 0xe7ba, Info = 0xe946, Close = 0xe711,
    PrintFile = 0xe749, Test = 0xe8a1, Upload = 0xe898, Photo = 0xeb9f,
    Page = 0xe8a5, Paper = 0xe8b7, Copy = 0xe8c8, Crop = 0xe7a8,
    RotateRight = 0xe7ad, RotateLeft = 0xe7a7, Delete = 0xe74d, Undo = 0xe7a7,
    Edit = 0xe70f, Save = 0xe74e, Enhance = 0xe771, SaveAs = 0xe792,
    Palette = 0xe790, Alarm = 0xea8f, Contrast = 0xe7a1, Eco = 0xec0a,
    Power = 0xe7e8, Pause = 0xe769, Play = 0xe768, Status = 0xe9d9;
}

wz::Theme Palette(bool dark);
wz::RgbaImage LoadPrinterArt();
Color TonerColor(const std::string& key, const wz::Theme& t);
std::string TonerName(const SupplyItem& s, Lang lang);
std::string Count(int value, const std::string& unit = {});
std::string PaperLabel(const std::string& paper);
std::string TrayLabel(const TrayInfo& tray, Lang lang);
std::string TrayState(const TrayInfo& tray, Lang lang);

class View {
    // Let WinZero register named native controls, checked state and clipped hits.
    // The uninitialized sink skips the stock pixels. The active canvas owns clipping.
    wz::Canvas sink_;
public:
    wz::Canvas& c;
    wz::UiContext& ui;
    const wz::Theme& t;
    const Color blue;
    const Color rule;

    View(wz::Canvas& canvas, wz::UiContext& context);
    void text(const std::string& s, float x, float centerY, float width, float size,
              Color color, DWRITE_FONT_WEIGHT weight = Normal, Align align = Align::Left);
    void icon(wchar_t glyph, float cx, float cy, float size, Color color);
    void panel(float x, float y, float w, float h, float radius = 15);
    void line(float x, float y, float w);
    void title(const std::string& s, float x, float cy, float width, wchar_t symbol = 0);
    void hit(const std::string& id, const std::string& label, float x, float y, float w, float h, Action fn,
             const std::string& tip = {});
    void radio(const std::string& id, const std::string& label, float x, float y, float w, float h,
               bool selected, Action fn);
    void button(const std::string& id, const std::string& label, float x, float y, float w, float h,
                Action fn, Kind kind = Kind::Regular, wchar_t symbol = 0, bool iconOnly = false);
    void tool(const std::string& id, const std::string& label, float x, float y, float side, wchar_t symbol,
              Action fn, Kind kind = Kind::Bare);
    void segments(const std::string& id, float x, float y, float w, const std::vector<std::string>& labels,
                  int selected, std::function<void(int)> set, float h = 36);
    void toggle(const std::string& id, const std::string& label, float x, float y, float w, bool on, Action fn);
    void copies(const std::string& prefix, float x, float y, int count, Lang lang, std::function<void(int)> change);
};
}  // namespace hpc::ui

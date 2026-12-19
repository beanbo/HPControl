#include "ui_kit.h"
#include "i18n.h"
#include "winzero/images.h"

#include <algorithm>
#include <cmath>

namespace hpc::ui {
namespace {
// In WinZero 1.2.1, changing the caption or enabled state on a visible
// BUTTON can draw native pixels after the canvas blit. Recreate just that
// peer on such a transition, retaining the logical ID for hit testing.
std::string PeerId(const std::string& id,const std::string& label,bool enabled=true) {
    std::string result;
    result.reserve(id.size()+label.size()+2);
    result+=id;
    result+='\x1f';
    result+=enabled ? '1' : '0';
    result+=label;
    return result;
}
}

std::string_view HoveredControl(const wz::UiContext& ui) {
    std::string_view id=ui.HoveredId();
    return id.substr(0,id.find('\x1f'));
}

wz::Theme Palette(bool dark) {
    auto t = dark ? wz::Theme::Dark() : wz::Theme::Light();
    t.bg            = dark ? 0x101217 : 0xf4f6fa;
    t.surface       = dark ? 0x1b1e26 : 0xffffff;
    t.surface2      = dark ? 0x252a35 : 0xeff2f8;
    t.surface_hover = dark ? 0x303745 : 0xe6ecf7;
    t.border        = dark ? 0x373d4b : 0xd8dfea;
    t.text          = dark ? 0xf4f6fc : 0x172034;
    t.text2         = dark ? 0xc5cbd8 : 0x44526a;
    t.muted         = dark ? 0x9ca6b9 : 0x606f86;
    t.accent        = dark ? 0x84b0ff : 0x1e59d9;
    t.accent_bg     = dark ? 0x233555 : 0xe7efff;
    t.accent_text   = 0xffffff;
    t.success       = dark ? 0x58dfac : 0x087952;
    t.success_bg    = dark ? 0x173b34 : 0xdaf6ea;
    t.warning       = dark ? 0xffc46a : 0x925000;
    t.warning_bg    = dark ? 0x342b20 : 0xfff3d9;
    t.danger        = dark ? 0xff878e : 0xba2039;
    t.danger_bg     = dark ? 0x41232b : 0xffebef;
    return t;
}

wz::RgbaImage LoadPrinterArt() {
    wz::RgbaImage image;
    const auto module = GetModuleHandleW(nullptr);
    if (auto res = FindResourceW(module, MAKEINTRESOURCEW(101), RT_RCDATA)) {
        auto bytes = static_cast<const uint8_t*>(LockResource(LoadResource(module, res)));
        wz::DecodeImageMemory(bytes, SizeofResource(module, res), image);
    }
    return image;
}

Color TonerColor(const std::string& key, const wz::Theme& t) {
    if (key == "C") return 0x13bafa;
    if (key == "M") return 0xfb4997;
    if (key == "Y") return 0xffcc22;
    if (key == "K") return t.is_dark ? 0xb4bdcf : 0x343b4b;
    return t.accent;
}

std::string TonerName(const SupplyItem& s, Lang lang) {
    if (s.color_key == "C") return Tr(lang, "Голубой", "Cyan");
    if (s.color_key == "M") return Tr(lang, "Пурпурный", "Magenta");
    if (s.color_key == "Y") return Tr(lang, "Жёлтый", "Yellow");
    if (s.color_key == "K") return Tr(lang, "Чёрный", "Black");
    return s.name.empty() ? Tr(lang, "Картридж", "Cartridge") : s.name;
}

std::string Count(int value, const std::string& unit) {
    return value < 0 ? "—" : std::to_string(value) + unit;
}

std::string PaperLabel(const std::string& paper) {
    if (paper.empty()) return "—";
    auto s = wz::ToLowerAscii(paper);
    for (auto size : {"A3","A4","A5","A6","B5","Letter","Legal"}) {
        auto name = wz::ToLowerAscii(size);
        if (s == name || s.find("_" + name + "_") != std::string::npos) return size;
    }
    return paper;
}

std::string TrayLabel(const TrayInfo& tray, Lang lang) {
    if (tray.name.starts_with("Tray ")) return Tr(lang, "Лоток ", "Tray ") + tray.name.substr(5);
    if (tray.name == "Manual Tray") return Tr(lang, "Ручная подача", "Manual feed");
    if (tray.name == "MP Tray") return Tr(lang, "Универсальный лоток", "Multipurpose tray");
    return tray.name;
}

std::string TrayState(const TrayInfo& tray, Lang lang) {
    if (tray.is_open) return Tr(lang, "Открыт", "Open");
    if (tray.is_empty) return Tr(lang, "Нет бумаги", "Empty");
    if (tray.status == "Ready") return Tr(lang, "Готов", "Ready");
    return tray.status.empty() ? "—" : tray.status;
}

View::View(wz::Canvas& canvas, wz::UiContext& context)
    : c(canvas), ui(context), t(context.GetTheme()),
      blue(t.text == t.border ? t.accent : t.is_dark ? 0x326ef3 : 0x215fe7),
      rule(t.text == t.border ? t.border : t.is_dark ? 0x2a2e39 : 0xe2e7ef) {}

void View::text(const std::string& s, float x, float centerY, float width, float size,
                Color color, DWRITE_FONT_WEIGHT weight, Align align) {
    float h = size * 1.6f;
    if (width <= 1 || s.empty() || centerY + h < 0 || centerY - h > c.HeightDip()) return;
    wz::Canvas::Style style;
    style.size = size;
    style.weight = weight;
    style.align = align;
    auto* layout = c.Layout(wz::Utf8ToWide(s), width, h, style);
    if (!layout) return;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    float y = std::round((centerY - m.height * .5f) * c.Scale()) / c.Scale();
    c.PushClip(x - 1, y - 1, x + width + 1, y + h + 1);
    c.DrawTextLayout(layout, x, y, color);
    c.PopClip();
    layout->Release();
}

void View::icon(wchar_t symbol, float cx, float cy, float size, Color color) {
    const float d = size * .5f;
    if (symbol == glyph::Scan) {
        const float k = size / 20;
        for (int dx : {-1, 1}) for (int dy : {-1, 1}) {
            c.Line(cx + dx * 8*k, cy + dy * 8*k, cx + dx * 4*k, cy + dy * 8*k, 1.65f*k, color);
            c.Line(cx + dx * 8*k, cy + dy * 8*k, cx + dx * 8*k, cy + dy * 4*k, 1.65f*k, color);
        }
        c.Line(cx - 9*k, cy, cx + 9*k, cy, 1.7f*k, color);
    } else if (symbol) {
        c.DrawIcon(symbol, L"•", cx - d, cy - d, size, color);
    }
}

void View::panel(float x, float y, float w, float h, float radius) {
    if (!t.is_dark) c.FillRoundRect(x, y+1.5f, x+w, y+h+1.5f, radius, 0x203453, .035f);
    c.FillRoundRect(x, y, x+w, y+h, radius, t.surface);
    c.StrokeRoundRect(x, y, x+w, y+h, radius, 1, rule);
}

void View::line(float x, float y, float w) {
    c.FillRect(x, y, x+w, y+1, rule);
}

void View::title(const std::string& s, float x, float cy, float width, wchar_t symbol) {
    if (symbol) {
        icon(symbol, x+9, cy, 18, t.muted);
        x += 29;
        width -= 29;
    }
    text(s, x, cy, width, 16, t.text, Medium);
}

void View::hit(const std::string& id, const std::string& label, float x, float y, float w, float h,
               Action fn, const std::string& tip) {
    const auto peer=PeerId(id,label,bool(fn));
    ui.Button(sink_, peer, label, x, y, w, h, std::move(fn), wz::ButtonStyle::Secondary, tip);
}

void View::radio(const std::string& id, const std::string& label, float x, float y, float w, float h,
                 bool selected, Action fn) {
    ui.TabButton(sink_, PeerId(id,label), label, x, y, w, h, selected, std::move(fn));
}

void View::button(const std::string& id, const std::string& label, float x, float y, float w, float h,
                  Action fn, Kind kind, wchar_t symbol, bool iconOnly) {
    const bool disabled = kind == Kind::Disabled;
    const bool hover = !disabled && HoveredControl(ui)==id;
    const float cy = y + h/2;
    const bool primary = kind == Kind::Primary;
    const float r = h >= 38 ? 10.f : 8.f;
    Color fg = t.text;
    if (primary) {
        c.FillRoundRect(x, y, x+w, y+h, r, blue);
        if (hover) c.FillRoundRect(x, y, x+w, y+h, r, 0xffffff, .12f);
        fg = t.accent_text;
    } else if (kind == Kind::Regular || kind == Kind::Selected || disabled) {
        Color fill = kind == Kind::Selected ? t.accent_bg : t.surface2;
        c.FillRoundRect(x, y, x+w, y+h, r, hover ? t.surface_hover : fill, disabled ? .65f : 1);
        if (!disabled) c.StrokeRoundRect(x, y, x+w, y+h, r, 1, hover ? t.accent : t.border, .8f);
        if (kind == Kind::Selected) fg = t.accent;
        if (disabled) fg = t.muted;
    } else {
        fg = kind == Kind::Danger ? t.danger : kind == Kind::Link ? t.accent : hover ? t.text : t.text2;
        if (hover) c.FillRoundRect(x, y, x+w, y+h, r, kind == Kind::Danger ? t.danger_bg : t.surface_hover);
    }
    if (iconOnly) {
        icon(symbol, x + w/2, cy, h >= 36 ? 18.f : 16.f, fg);
    } else {
        const float size = h >= 38 ? 14.f : 13.f;
        const float gap = symbol ? (h >= 38 ? 25.f : 22.f) : 0;
        float start = x + 5;
        float tw = w - 10;
        if (symbol) {
            tw = std::min(tw - gap, c.MeasureTextWidthUtf8(label, size, true) + 2);
            start = x + (w - tw - gap)/2;
            icon(symbol, start + 8, cy, gap - 7, fg);
            start += gap;
        }
        text(label, start, cy, tw, size, fg, Medium, Align::Center);
    }
    hit(id, label, x, y, w, h, disabled ? Action{} : std::move(fn), iconOnly ? label : "");
}

void View::tool(const std::string& id, const std::string& label, float x, float y, float side, wchar_t symbol,
                Action fn, Kind kind) {
    button(id, label, x, y, side, side, std::move(fn), kind, symbol, true);
}

void View::segments(const std::string& id, float x, float y, float w, const std::vector<std::string>& labels,
                    int selected, std::function<void(int)> set, float h) {
    if (labels.empty()) return;
    Color track = t.is_dark ? (h >= 40 ? t.surface : t.bg) : t.surface2;
    c.FillRoundRect(x, y, x+w, y+h, 9, track, .9f);
    const float sw = (w-6) / static_cast<float>(labels.size());
    int index = 0;
    for (const auto& label : labels) {
        const int i = index++;
        const auto key = id + std::to_string(i);
        const float left = x + 3 + i*sw;
        bool active = i == selected;
        if (active || HoveredControl(ui)==key) {
            c.FillRoundRect(left, y+3, left+sw, y+h-3, 7, active ? (t.is_dark ? t.accent_bg : t.surface) : t.surface_hover);
            if (active) c.StrokeRoundRect(left, y+3, left+sw, y+h-3, 7, 1, t.accent, t.is_dark ? .36f : .28f);
        }
        text(label, left+2, y+h/2, sw-4, 13, active ? t.accent : t.text2, active ? Medium : Normal, Align::Center);
        radio(key, label, left, y, sw, h, active, [set, i] { set(i); });
    }
}

void View::toggle(const std::string& id, const std::string& label, float x, float y, float w, bool on, Action fn) {
    ui.Toggle(sink_, PeerId(id,label), label, x, y, w, on, std::move(fn));
    const bool hover = HoveredControl(ui)==id;
    text(label, x, y+14, w-49, 13.5f, hover ? t.accent : t.text);
    c.FillRoundRect(x+w-37, y+3.5f, x+w, y+24.5f, 11, on ? blue : t.muted, on || hover ? 1.f : .55f);
    c.FillCircle(x+w-(on ? 10.5f : 26.5f), y+14, 7.5f, 0xffffff);
}

void View::copies(const std::string& prefix, float x, float y, int count, Lang lang, std::function<void(int)> change) {
    c.FillRoundRect(x, y, x+116, y+36, 9, t.surface2);
    tool(prefix+"_dec", Tr(lang,"Меньше копий","Fewer copies"), x, y, 36, glyph::Remove,
         [=] { change(std::max(count-1, 1)); });
    text(std::to_string(count), x+36, y+18, 44, 14, t.text, Medium, Align::Center);
    tool(prefix+"_inc", Tr(lang,"Больше копий","More copies"), x+80, y, 36, glyph::Add,
         [=] { change(std::min(count+1, 99)); });
}
}  // namespace hpc::ui

#include "i18n.h"

#include <winspool.h>
#include <cstdio>

namespace hpc {

std::string FormatBytes(uint64_t bytes, Lang lang) {
    char buf[64];
    if (bytes < 1024) {
        std::snprintf(buf, sizeof(buf), "%llu %s",
                      (unsigned long long)bytes, Tr(lang, "Б", "B"));
    } else if (bytes < 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f %s",
                      (double)bytes / 1024.0, Tr(lang, "КБ", "KB"));
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f %s",
                      (double)bytes / (1024.0 * 1024.0), Tr(lang, "МБ", "MB"));
    }
    return buf;
}

std::string FormatUptime(int64_t seconds, Lang lang) {
    if (seconds < 0) return Tr(lang, "—", "—");
    int64_t days = seconds / 86400;
    int64_t hours = (seconds % 86400) / 3600;
    int64_t mins = (seconds % 3600) / 60;
    char buf[64];
    if (days > 0) {
        std::snprintf(buf, sizeof(buf), Tr(lang, "%lldд %lldч %lldм", "%lldd %lldh %lldm"),
                      (long long)days, (long long)hours, (long long)mins);
    } else if (hours > 0) {
        std::snprintf(buf, sizeof(buf), Tr(lang, "%lldч %lldм", "%lldh %lldm"),
                      (long long)hours, (long long)mins);
    } else {
        std::snprintf(buf, sizeof(buf), Tr(lang, "%lldм", "%lldm"), (long long)mins);
    }
    return buf;
}

const char* PaperSizeName(PaperSize p) {
    switch (p) {
        case PaperSize::A4: return "A4";
        case PaperSize::A5: return "A5";
        case PaperSize::Letter: return "Letter";
        case PaperSize::Legal: return "Legal";
        case PaperSize::B5: return "B5";
        case PaperSize::Env10: return "Env #10";
    }
    return "A4";
}

const char* OrientationName(Orientation o, Lang lang) {
    return o == Orientation::Landscape ? Tr(lang, "Альбомная", "Landscape")
                                       : Tr(lang, "Книжная", "Portrait");
}

const char* DuplexModeName(DuplexMode d, Lang lang) {
    switch (d) {
        case DuplexMode::Simplex: return Tr(lang, "Одностор.", "One-sided");
        case DuplexMode::LongEdge: return Tr(lang, "Длин. край", "Long edge");
        case DuplexMode::ShortEdge: return Tr(lang, "Корот. край", "Short edge");
    }
    return Tr(lang, "Одностор.", "One-sided");
}

const char* QualityName(PrintQuality q, Lang lang) {
    switch (q) {
        case PrintQuality::Draft: return Tr(lang, "Черновик", "Draft");
        case PrintQuality::Normal: return Tr(lang, "Обычное", "Normal");
        case PrintQuality::High: return Tr(lang, "Высокое", "High");
    }
    return Tr(lang, "Обычное", "Normal");
}

const char* MediaTypeName(MediaType m, Lang lang) {
    switch (m) {
        case MediaType::Plain: return Tr(lang, "Обычная", "Plain");
        case MediaType::Thick: return Tr(lang, "Плотная", "Thick");
        case MediaType::Thin: return Tr(lang, "Тонкая", "Thin");
        case MediaType::Recycled: return Tr(lang, "Вторичная", "Recycled");
        case MediaType::Labels: return Tr(lang, "Наклейки", "Labels");
        case MediaType::Cardstock: return Tr(lang, "Картон", "Cardstock");
        case MediaType::Glossy: return Tr(lang, "Глянцевая", "Glossy");
    }
    return Tr(lang, "Обычная", "Plain");
}

std::string LocalizeStateCode(const std::string& code, Lang lang) {
    if (code == "idle") return Tr(lang, "Готов", "Ready");
    if (code == "printing") return Tr(lang, "Печать...", "Printing...");
    if (code == "sleeping") return Tr(lang, "Сон", "Sleep");
    if (code == "warning") return Tr(lang, "Внимание", "Warning");
    if (code == "error") return Tr(lang, "Ошибка", "Error");
    return Tr(lang, "Не в сети", "Offline");
}

std::string LocalizeSupplyName(const SupplyItem& item, Lang lang) {
    if (item.kind == SupplyKind::Toner || item.kind == SupplyKind::Ink) {
        const char* base = (item.kind == SupplyKind::Ink) ? Tr(lang, "Чернила", "Ink")
                                                          : Tr(lang, "Тонер", "Toner");
        if (item.color_key == "K") return std::string(Tr(lang, "Чёрный", "Black")) + " " + base;
        if (item.color_key == "C") return std::string(Tr(lang, "Голубой", "Cyan")) + " " + base;
        if (item.color_key == "M") return std::string(Tr(lang, "Пурпурный", "Magenta")) + " " + base;
        if (item.color_key == "Y") return std::string(Tr(lang, "Жёлтый", "Yellow")) + " " + base;
    }
    if (item.kind == SupplyKind::Drum) {
        std::string n = Tr(lang, "Фотобарабан", "Imaging Drum");
        if (!item.color_key.empty()) n += " (" + item.color_key + ")";
        return n;
    }
    if (item.kind == SupplyKind::TransferBelt) return Tr(lang, "Ремень переноса", "Transfer Belt");
    if (item.kind == SupplyKind::Fuser) return Tr(lang, "Печка (фьюзер)", "Fuser Unit");
    if (item.kind == SupplyKind::WasteToner) return Tr(lang, "Бункер отработки", "Waste Toner");
    return item.name;
}

std::string TranslateSpoolerStatus(DWORD s, Lang lang) {
    if (s == 0) return Tr(lang, "Готов", "Ready");
    std::string out;
    auto add = [&](const char* ru, const char* en) {
        if (!out.empty()) out += " · ";
        out += Tr(lang, ru, en);
    };
    if (s & PRINTER_STATUS_ERROR) add("Ошибка", "Error");
    if (s & PRINTER_STATUS_PAPER_JAM) add("Замятие бумаги", "Paper jam");
    if (s & PRINTER_STATUS_PAPER_OUT) add("Нет бумаги", "Paper out");
    if (s & PRINTER_STATUS_DOOR_OPEN) add("Открыта крышка", "Door open");
    if (s & PRINTER_STATUS_OFFLINE) add("Не в сети", "Offline");
    if (s & PRINTER_STATUS_NO_TONER) add("Нет тонера", "No toner");
    if (s & PRINTER_STATUS_TONER_LOW) add("Мало тонера", "Low toner");
    if (s & PRINTER_STATUS_PRINTING) add("Печать", "Printing");
    if (s & PRINTER_STATUS_PROCESSING) add("Обработка", "Processing");
    if (s & PRINTER_STATUS_PAUSED) add("Пауза", "Paused");
    if (s & PRINTER_STATUS_POWER_SAVE) add("Режим сна", "Power save");
    if (s & PRINTER_STATUS_WARMING_UP) add("Прогрев", "Warming up");
    if (out.empty()) out = Tr(lang, "Активен", "Active");
    return out;
}

}  // namespace hpc

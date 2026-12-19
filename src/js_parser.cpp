#include "js_parser.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace hpc {

namespace {

constexpr int kMaxDepth = 64;

void AppendUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back((char)cp);
    } else if (cp <= 0x7FF) {
        out.push_back((char)(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back((char)(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back((char)(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

int HexDigit(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

class Parser {
public:
    explicit Parser(std::string_view src) : s_(src) {}

    std::optional<JsValue> ParseRoot() {
        SkipWs();
        // Strip UTF-8 BOM if present
        if (pos_ + 3 <= s_.size() &&
            (uint8_t)s_[pos_] == 0xEF &&
            (uint8_t)s_[pos_ + 1] == 0xBB &&
            (uint8_t)s_[pos_ + 2] == 0xBF) {
            pos_ += 3;
            SkipWs();
        }
        // Optional `var foo =` or `window.foo =` prefix
        if (MatchKeywordPrefix("var ") || MatchKeywordPrefix("let ") || MatchKeywordPrefix("const ")) {
            SkipWs();
            while (pos_ < s_.size() && s_[pos_] != '=') {
                if (s_[pos_] == '{' || s_[pos_] == '[') break;
                ++pos_;
            }
            if (pos_ < s_.size() && s_[pos_] == '=') {
                ++pos_;
                SkipWs();
            }
        }
        // Optional outer parentheses wrapper: ({ ... })
        bool wrapped = false;
        if (pos_ < s_.size() && s_[pos_] == '(') {
            wrapped = true;
            ++pos_;
            SkipWs();
        }
        auto val = ParseValue(0);
        if (!val) return std::nullopt;
        SkipWs();
        if (wrapped && pos_ < s_.size() && s_[pos_] == ')') {
            ++pos_;
        }
        return val;
    }

private:
    std::string_view s_;
    size_t pos_ = 0;

    bool MatchKeywordPrefix(std::string_view kw) {
        if (pos_ + kw.size() > s_.size()) return false;
        if (s_.substr(pos_, kw.size()) != kw) return false;
        pos_ += kw.size();
        return true;
    }

    void SkipWs() {
        while (pos_ < s_.size()) {
            unsigned char ch = (unsigned char)s_[pos_];
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
                ++pos_;
                continue;
            }
            if (ch == '/' && pos_ + 1 < s_.size()) {
                if (s_[pos_ + 1] == '/') {
                    pos_ += 2;
                    while (pos_ < s_.size() && s_[pos_] != '\n') ++pos_;
                    continue;
                }
                if (s_[pos_ + 1] == '*') {
                    pos_ += 2;
                    while (pos_ + 1 < s_.size() && !(s_[pos_] == '*' && s_[pos_ + 1] == '/')) ++pos_;
                    pos_ = std::min(s_.size(), pos_ + 2);
                    continue;
                }
            }
            break;
        }
    }

    static bool IsIdentStart(unsigned char c) {
        return std::isalpha(c) || c == '_' || c == '$';
    }

    static bool IsIdentChar(unsigned char c) {
        return std::isalnum(c) || c == '_' || c == '$' || c == '-';
    }

    std::optional<JsValue> ParseValue(int depth) {
        if (depth > kMaxDepth) return std::nullopt;
        SkipWs();
        if (pos_ >= s_.size()) return std::nullopt;

        char c = s_[pos_];
        if (c == '{') return ParseObject(depth + 1);
        if (c == '[') return ParseArray(depth + 1);
        if (c == '"' || c == '\'') {
            auto str = ParseString();
            if (!str) return std::nullopt;
            JsValue v;
            v.type = JsValue::Type::String;
            v.str_val = std::move(*str);
            return v;
        }
        if (c == '-' || c == '+' || (c >= '0' && c <= '9') || c == '.') {
            return ParseNumber();
        }
        if (IsIdentStart((unsigned char)c)) {
            size_t start = pos_;
            while (pos_ < s_.size() && IsIdentChar((unsigned char)s_[pos_])) ++pos_;
            std::string_view word = s_.substr(start, pos_ - start);
            JsValue v;
            if (word == "true") {
                v.type = JsValue::Type::Bool;
                v.bool_val = true;
                return v;
            }
            if (word == "false") {
                v.type = JsValue::Type::Bool;
                v.bool_val = false;
                return v;
            }
            if (word == "null" || word == "undefined" || word == "NaN") {
                v.type = JsValue::Type::Null;
                return v;
            }
            // Treat bare identifier as string only if not a syntax token
            return std::nullopt;
        }
        return std::nullopt;
    }

    std::optional<std::string> ParseString() {
        char quote = s_[pos_++];
        std::string out;
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == quote) return out;
            if (c == '\\') {
                if (pos_ >= s_.size()) return std::nullopt;
                char esc = s_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\'': out.push_back('\''); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > s_.size()) return std::nullopt;
                        uint32_t cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            int d = HexDigit(s_[pos_ + i]);
                            if (d < 0) return std::nullopt;
                            cp = (cp << 4) | (uint32_t)d;
                        }
                        pos_ += 4;
                        // Handle UTF-16 surrogate pair
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 6 <= s_.size() &&
                            s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
                            uint32_t lo = 0;
                            bool ok = true;
                            for (int i = 0; i < 4; ++i) {
                                int d = HexDigit(s_[pos_ + 2 + i]);
                                if (d < 0) { ok = false; break; }
                                lo = (lo << 4) | (uint32_t)d;
                            }
                            if (ok && lo >= 0xDC00 && lo <= 0xDFFF) {
                                pos_ += 6;
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                            }
                        }
                        AppendUtf8(out, cp);
                        break;
                    }
                    default:
                        out.push_back(esc);
                        break;
                }
            } else {
                out.push_back(c);
            }
        }
        return std::nullopt;
    }

    std::optional<JsValue> ParseNumber() {
        size_t start = pos_;
        bool neg = false;
        if (s_[pos_] == '-') { neg = true; ++pos_; }
        else if (s_[pos_] == '+') { ++pos_; }

        // Hex integer support: 0x... / 0X...
        if (pos_ + 2 <= s_.size() && s_[pos_] == '0' &&
            (s_[pos_ + 1] == 'x' || s_[pos_ + 1] == 'X')) {
            pos_ += 2;
            uint64_t val = 0;
            size_t digits = 0;
            while (pos_ < s_.size()) {
                int d = HexDigit(s_[pos_]);
                if (d < 0) break;
                val = (val << 4) | (uint64_t)d;
                ++pos_;
                ++digits;
            }
            if (digits == 0) return std::nullopt;
            JsValue v;
            v.type = JsValue::Type::Number;
            v.num_val = neg ? -(double)val : (double)val;
            return v;
        }

        while (pos_ < s_.size()) {
            char c = s_[pos_];
            if ((c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' ||
                ((c == '+' || c == '-') && pos_ > start && (s_[pos_ - 1] == 'e' || s_[pos_ - 1] == 'E'))) {
                ++pos_;
            } else {
                break;
            }
        }
        std::string tmp(s_.substr(start, pos_ - start));
        char* end = nullptr;
        double num = std::strtod(tmp.c_str(), &end);
        if (!end || end == tmp.c_str() || !std::isfinite(num)) return std::nullopt;
        JsValue v;
        v.type = JsValue::Type::Number;
        v.num_val = num;
        return v;
    }

    std::optional<std::string> ParseKey() {
        SkipWs();
        if (pos_ >= s_.size()) return std::nullopt;
        if (s_[pos_] == '"' || s_[pos_] == '\'') return ParseString();
        if (IsIdentStart((unsigned char)s_[pos_])) {
            size_t start = pos_;
            while (pos_ < s_.size() && IsIdentChar((unsigned char)s_[pos_])) ++pos_;
            return std::string(s_.substr(start, pos_ - start));
        }
        // Numeric object keys are occasionally emitted by legacy embedded devices
        if (s_[pos_] >= '0' && s_[pos_] <= '9') {
            size_t start = pos_;
            while (pos_ < s_.size() && std::isdigit((unsigned char)s_[pos_])) ++pos_;
            return std::string(s_.substr(start, pos_ - start));
        }
        return std::nullopt;
    }

    std::optional<JsValue> ParseObject(int depth) {
        if (depth > kMaxDepth) return std::nullopt;
        ++pos_;  // '{'
        JsValue obj;
        obj.type = JsValue::Type::Object;
        for (;;) {
            SkipWs();
            if (pos_ >= s_.size()) return std::nullopt;
            if (s_[pos_] == '}') {
                ++pos_;
                return obj;
            }
            auto key = ParseKey();
            if (!key) return std::nullopt;
            SkipWs();
            if (pos_ >= s_.size() || s_[pos_] != ':') return std::nullopt;
            ++pos_;
            auto val = ParseValue(depth);
            if (!val) return std::nullopt;
            obj.obj_val[*key] = std::move(*val);
            SkipWs();
            if (pos_ >= s_.size()) return std::nullopt;
            if (s_[pos_] == ',') {
                ++pos_;
                continue;  // Allows trailing comma
            }
            if (s_[pos_] == '}') {
                ++pos_;
                return obj;
            }
            return std::nullopt;
        }
    }

    std::optional<JsValue> ParseArray(int depth) {
        if (depth > kMaxDepth) return std::nullopt;
        ++pos_;  // '['
        JsValue arr;
        arr.type = JsValue::Type::Array;
        for (;;) {
            SkipWs();
            if (pos_ >= s_.size()) return std::nullopt;
            if (s_[pos_] == ']') {
                ++pos_;
                return arr;
            }
            auto val = ParseValue(depth);
            if (!val) return std::nullopt;
            arr.arr_val.push_back(std::move(*val));
            SkipWs();
            if (pos_ >= s_.size()) return std::nullopt;
            if (s_[pos_] == ',') {
                ++pos_;
                continue;  // Allows trailing comma
            }
            if (s_[pos_] == ']') {
                ++pos_;
                return arr;
            }
            return std::nullopt;
        }
    }
};

std::string_view LocalName(std::string_view tag) {
    size_t colon = tag.rfind(':');
    return colon == std::string_view::npos ? tag : tag.substr(colon + 1);
}

bool TagMatches(std::string_view fullName, std::string_view localTag) {
    std::string_view ln = LocalName(fullName);
    if (ln.size() != localTag.size()) return false;
    for (size_t i = 0; i < ln.size(); ++i) {
        if (std::tolower((unsigned char)ln[i]) != std::tolower((unsigned char)localTag[i])) return false;
    }
    return true;
}

bool IsTagNameChar(char c) {
    return std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == ':' || c == '.';
}

struct TagSpan {
    size_t inner_start = 0;
    size_t inner_end = 0;
    size_t next_pos = 0;
};

bool FindNextXmlElement(std::string_view xml, std::string_view localTag, size_t from, TagSpan& out) {
    size_t p = from;
    while (p < xml.size()) {
        size_t lt = xml.find('<', p);
        if (lt == std::string_view::npos) return false;
        if (lt + 1 >= xml.size()) return false;

        // Skip comments, processing instructions, CDATA, closing tags
        if (xml.substr(lt, 4) == "<!--") {
            size_t end = xml.find("-->", lt + 4);
            p = (end == std::string_view::npos) ? xml.size() : end + 3;
            continue;
        }
        if (xml[lt + 1] == '?' || xml[lt + 1] == '!' || xml[lt + 1] == '/') {
            size_t gt = xml.find('>', lt + 2);
            p = (gt == std::string_view::npos) ? xml.size() : gt + 1;
            continue;
        }

        size_t ns = lt + 1;
        size_t ne = ns;
        while (ne < xml.size() && IsTagNameChar(xml[ne])) ++ne;
        std::string_view name = xml.substr(ns, ne - ns);
        if (!TagMatches(name, localTag)) {
            size_t gt = xml.find('>', ne);
            p = (gt == std::string_view::npos) ? xml.size() : gt + 1;
            continue;
        }

        // Find end of opening tag (respecting quotes)
        size_t q = ne;
        char inQuote = 0;
        while (q < xml.size()) {
            char ch = xml[q];
            if (inQuote) {
                if (ch == inQuote) inQuote = 0;
            } else {
                if (ch == '"' || ch == '\'') inQuote = ch;
                else if (ch == '>') break;
            }
            ++q;
        }
        if (q >= xml.size()) return false;

        // Self-closing tag <tag ... />
        if (q > ne && xml[q - 1] == '/') {
            out.inner_start = q + 1;
            out.inner_end = q + 1;
            out.next_pos = q + 1;
            return true;
        }

        size_t innerStart = q + 1;
        // Walk forward tracking nesting depth for matching localTag
        int depth = 1;
        size_t scan = innerStart;
        while (scan < xml.size() && depth > 0) {
            size_t nlt = xml.find('<', scan);
            if (nlt == std::string_view::npos) break;
            if (nlt + 1 >= xml.size()) break;
            if (xml.substr(nlt, 4) == "<!--") {
                size_t end = xml.find("-->", nlt + 4);
                scan = (end == std::string_view::npos) ? xml.size() : end + 3;
                continue;
            }
            if (xml[nlt + 1] == '/') {
                size_t cs = nlt + 2;
                size_t ce = cs;
                while (ce < xml.size() && IsTagNameChar(xml[ce])) ++ce;
                size_t cgt = xml.find('>', ce);
                if (cgt == std::string_view::npos) break;
                if (TagMatches(xml.substr(cs, ce - cs), localTag)) {
                    --depth;
                    if (depth == 0) {
                        out.inner_start = innerStart;
                        out.inner_end = nlt;
                        out.next_pos = cgt + 1;
                        return true;
                    }
                }
                scan = cgt + 1;
                continue;
            }
            if (xml[nlt + 1] == '?' || xml[nlt + 1] == '!') {
                size_t gt = xml.find('>', nlt + 2);
                scan = (gt == std::string_view::npos) ? xml.size() : gt + 1;
                continue;
            }
            size_t os = nlt + 1;
            size_t oe = os;
            while (oe < xml.size() && IsTagNameChar(xml[oe])) ++oe;
            size_t ogt = xml.find('>', oe);
            if (ogt == std::string_view::npos) break;
            bool selfClose = (ogt > oe && xml[ogt - 1] == '/');
            if (!selfClose && TagMatches(xml.substr(os, oe - os), localTag)) {
                ++depth;
            }
            scan = ogt + 1;
        }
        return false;
    }
    return false;
}

}  // namespace

std::optional<JsValue> ParseJsObject(std::string_view src) {
    Parser p(src);
    return p.ParseRoot();
}

std::string XmlUnescape(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '&') {
            size_t semi = s.find(';', i + 1);
            if (semi != std::string_view::npos && semi - i <= 10) {
                std::string_view ent = s.substr(i + 1, semi - i - 1);
                if (ent == "amp") { out.push_back('&'); i = semi; continue; }
                if (ent == "lt") { out.push_back('<'); i = semi; continue; }
                if (ent == "gt") { out.push_back('>'); i = semi; continue; }
                if (ent == "quot") { out.push_back('"'); i = semi; continue; }
                if (ent == "apos") { out.push_back('\''); i = semi; continue; }
                if (ent.size() >= 2 && ent[0] == '#') {
                    uint32_t cp = 0;
                    if (ent[1] == 'x' || ent[1] == 'X') {
                        for (size_t j = 2; j < ent.size(); ++j) {
                            int d = HexDigit(ent[j]);
                            if (d >= 0) cp = (cp << 4) | (uint32_t)d;
                        }
                    } else {
                        for (size_t j = 1; j < ent.size(); ++j) {
                            if (std::isdigit((unsigned char)ent[j])) cp = cp * 10 + (uint32_t)(ent[j] - '0');
                        }
                    }
                    if (cp > 0 && cp <= 0x10FFFF) {
                        AppendUtf8(out, cp);
                        i = semi;
                        continue;
                    }
                }
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

std::string XmlEscape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

std::optional<std::string> XmlFindTagText(std::string_view xml, std::string_view localTag) {
    TagSpan span{};
    if (!FindNextXmlElement(xml, localTag, 0, span)) return std::nullopt;
    std::string raw(xml.substr(span.inner_start, span.inner_end - span.inner_start));
    // Trim surrounding whitespace
    while (!raw.empty() && std::isspace((unsigned char)raw.front())) raw.erase(raw.begin());
    while (!raw.empty() && std::isspace((unsigned char)raw.back())) raw.pop_back();
    return XmlUnescape(raw);
}

std::vector<std::string> XmlFindAllTagTexts(std::string_view xml, std::string_view localTag) {
    std::vector<std::string> out;
    size_t pos = 0;
    TagSpan span{};
    while (FindNextXmlElement(xml, localTag, pos, span)) {
        std::string raw(xml.substr(span.inner_start, span.inner_end - span.inner_start));
        while (!raw.empty() && std::isspace((unsigned char)raw.front())) raw.erase(raw.begin());
        while (!raw.empty() && std::isspace((unsigned char)raw.back())) raw.pop_back();
        out.push_back(XmlUnescape(raw));
        pos = span.next_pos;
    }
    return out;
}

std::vector<std::string> XmlFindAllTagBlocks(std::string_view xml, std::string_view localTag) {
    std::vector<std::string> out;
    size_t pos = 0;
    TagSpan span{};
    while (FindNextXmlElement(xml, localTag, pos, span)) {
        out.emplace_back(xml.substr(span.inner_start, span.inner_end - span.inner_start));
        pos = span.next_pos;
    }
    return out;
}

}  // namespace hpc

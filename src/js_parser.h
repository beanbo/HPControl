#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hpc {

struct JsValue {
    enum class Type { Null = 0, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool bool_val = false;
    double num_val = 0.0;
    std::string str_val;
    std::vector<JsValue> arr_val;
    std::map<std::string, JsValue> obj_val;

    bool IsNull() const { return type == Type::Null; }
    bool IsBool() const { return type == Type::Bool; }
    bool IsNumber() const { return type == Type::Number; }
    bool IsString() const { return type == Type::String; }
    bool IsArray() const { return type == Type::Array; }
    bool IsObject() const { return type == Type::Object; }

    const JsValue* Get(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = obj_val.find(key);
        return it == obj_val.end() ? nullptr : &it->second;
    }

    const JsValue* GetPath(std::initializer_list<const char*> keys) const {
        const JsValue* cur = this;
        for (const char* k : keys) {
            if (!cur || !k) return nullptr;
            cur = cur->Get(k);
        }
        return cur;
    }

    std::string AsString(const std::string& fallback = "") const {
        if (type == Type::String) return str_val;
        if (type == Type::Bool) return bool_val ? "true" : "false";
        if (type == Type::Number) {
            char buf[64];
            if (num_val == (double)(int64_t)num_val) {
                std::snprintf(buf, sizeof(buf), "%lld", (long long)(int64_t)num_val);
            } else {
                std::snprintf(buf, sizeof(buf), "%.4g", num_val);
            }
            return buf;
        }
        return fallback;
    }

    int AsInt(int fallback = -1) const {
        if (type == Type::Number) return (int)num_val;
        if (type == Type::Bool) return bool_val ? 1 : 0;
        if (type == Type::String && !str_val.empty()) {
            char* end = nullptr;
            long v = std::strtol(str_val.c_str(), &end, 0);
            if (end && end != str_val.c_str()) return (int)v;
        }
        return fallback;
    }

    bool AsBool(bool fallback = false) const {
        if (type == Type::Bool) return bool_val;
        if (type == Type::Number) return num_val != 0.0;
        if (type == Type::String) {
            if (str_val == "true" || str_val == "1" || str_val == "on" || str_val == "yes") return true;
            if (str_val == "false" || str_val == "0" || str_val == "off" || str_val == "no") return false;
        }
        return fallback;
    }

    std::string GetString(const std::string& key, const std::string& fallback = "") const {
        const auto* v = Get(key);
        return v ? v->AsString(fallback) : fallback;
    }

    int GetInt(const std::string& key, int fallback = -1) const {
        const auto* v = Get(key);
        return v ? v->AsInt(fallback) : fallback;
    }

    bool GetBool(const std::string& key, bool fallback = false) const {
        const auto* v = Get(key);
        return v ? v->AsBool(fallback) : fallback;
    }
};

// Parses strict JSON AND Samsung/HP SWS JS object literals:
// - unquoted keys, single/double quotes, // and /* */ comments, trailing commas
// - optional leading `var name =` or outer `(...)` wrapper
// - hex integers (0x...), \uXXXX escapes -> UTF-8
// Safe against malformed/truncated HTML and enforces depth limit (64).
std::optional<JsValue> ParseJsObject(std::string_view src);

// Namespace-tolerant XML helpers (matches <scan:Tag> or <Tag> by local name)
std::string XmlUnescape(std::string_view s);
std::optional<std::string> XmlFindTagText(std::string_view xml, std::string_view localTag);
std::vector<std::string> XmlFindAllTagTexts(std::string_view xml, std::string_view localTag);
std::vector<std::string> XmlFindAllTagBlocks(std::string_view xml, std::string_view localTag);
std::string XmlEscape(std::string_view s);

}  // namespace hpc

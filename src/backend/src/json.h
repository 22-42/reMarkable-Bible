#pragma once

// Minimaler JSON-Parser/Serializer (header-only, keine Abhängigkeiten).
// Ausreichend für das AppLoad-Nachrichtenprotokoll der Bibel-App:
// Objekte, Arrays, Strings, Zahlen, Booleans, null.

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace bible {

struct JsonValue {
    enum Type { Null, Bool, Number, String, Array, Object };

    Type type = Null;
    bool boolValue = false;
    double numberValue = 0.0;
    std::string stringValue;
    std::vector<JsonValue> arrayValue;
    std::vector<std::pair<std::string, JsonValue>> objectValue;

    static JsonValue makeNull() { return JsonValue{}; }
    static JsonValue makeBool(bool b) { JsonValue v; v.type = Bool; v.boolValue = b; return v; }
    static JsonValue makeNumber(double n) { JsonValue v; v.type = Number; v.numberValue = n; return v; }
    static JsonValue makeInt(int64_t n) { return makeNumber(static_cast<double>(n)); }
    static JsonValue makeString(std::string s) { JsonValue v; v.type = String; v.stringValue = std::move(s); return v; }
    static JsonValue makeArray() { JsonValue v; v.type = Array; return v; }
    static JsonValue makeObject() { JsonValue v; v.type = Object; return v; }

    bool isNull() const { return type == Null; }
    bool isObject() const { return type == Object; }
    bool isArray() const { return type == Array; }
    bool isString() const { return type == String; }
    bool isNumber() const { return type == Number; }

    double asNumber(double def = 0.0) const { return type == Number ? numberValue : def; }
    int asInt(int def = 0) const { return type == Number ? static_cast<int>(numberValue) : def; }
    bool asBool(bool def = false) const { return type == Bool ? boolValue : def; }
    const std::string& asString() const { static const std::string empty; return type == String ? stringValue : empty; }
    std::string asString(const std::string& def) const { return type == String ? stringValue : def; }

    const JsonValue* find(const std::string& key) const {
        if (type != Object) return nullptr;
        for (const auto& kv : objectValue) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }

    JsonValue& operator[](const std::string& key) {
        if (type != Object) { type = Object; objectValue.clear(); }
        for (auto& kv : objectValue) {
            if (kv.first == key) return kv.second;
        }
        objectValue.emplace_back(key, JsonValue{});
        return objectValue.back().second;
    }

    void push(JsonValue v) {
        if (type != Array) { type = Array; arrayValue.clear(); }
        arrayValue.push_back(std::move(v));
    }

    std::string dump() const {
        std::string out;
        dumpTo(out);
        return out;
    }

private:
    static void escapeTo(const std::string& s, std::string& out) {
        out += '"';
        for (unsigned char c : s) {
            switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20) {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                        out += buf;
                    } else {
                        out += static_cast<char>(c);
                    }
            }
        }
        out += '"';
    }

    void dumpTo(std::string& out) const {
        switch (type) {
            case Null: out += "null"; break;
            case Bool: out += boolValue ? "true" : "false"; break;
            case Number: {
                std::ostringstream oss;
                oss.precision(15);
                oss << numberValue;
                out += oss.str();
                break;
            }
            case String: escapeTo(stringValue, out); break;
            case Array: {
                out += '[';
                for (size_t i = 0; i < arrayValue.size(); ++i) {
                    if (i) out += ',';
                    arrayValue[i].dumpTo(out);
                }
                out += ']';
                break;
            }
            case Object: {
                out += '{';
                for (size_t i = 0; i < objectValue.size(); ++i) {
                    if (i) out += ',';
                    escapeTo(objectValue[i].first, out);
                    out += ':';
                    objectValue[i].second.dumpTo(out);
                }
                out += '}';
                break;
            }
        }
    }
};

namespace detail {

class JsonParser {
public:
    explicit JsonParser(const std::string& text) : s(text) {}

    bool parse(JsonValue& out, std::string* err) {
        skipWs();
        if (!parseValue(out)) {
            if (err) *err = error.empty() ? "JSON parse error at offset " + std::to_string(pos) : error;
            return false;
        }
        skipWs();
        if (pos != s.size()) {
            if (err) *err = "trailing characters at offset " + std::to_string(pos);
            return false;
        }
        return true;
    }

private:
    const std::string& s;
    size_t pos = 0;
    std::string error;

    void skipWs() {
        while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
    }

    bool fail(const std::string& msg) {
        if (error.empty()) error = msg + " at offset " + std::to_string(pos);
        return false;
    }

    bool parseValue(JsonValue& out) {
        skipWs();
        if (pos >= s.size()) return fail("unexpected end of input");
        const char c = s[pos];
        if (c == '{') return parseObject(out);
        if (c == '[') return parseArray(out);
        if (c == '"') { out = JsonValue::makeString(""); return parseString(out.stringValue); }
        if (c == 't') return parseLiteral("true", JsonValue::makeBool(true), out);
        if (c == 'f') return parseLiteral("false", JsonValue::makeBool(false), out);
        if (c == 'n') return parseLiteral("null", JsonValue::makeNull(), out);
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return parseNumber(out);
        return fail(std::string("unexpected character '") + c + "'");
    }

    bool parseLiteral(const char* lit, JsonValue v, JsonValue& out) {
        const size_t n = std::char_traits<char>::length(lit);
        if (s.compare(pos, n, lit) != 0) return fail("invalid literal");
        pos += n;
        out = v;
        return true;
    }

    bool parseNumber(JsonValue& out) {
        const size_t start = pos;
        if (pos < s.size() && s[pos] == '-') ++pos;
        while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        if (pos < s.size() && s[pos] == '.') {
            ++pos;
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        }
        if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
            ++pos;
            if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) ++pos;
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        }
        if (start == pos) return fail("invalid number");
        try {
            out = JsonValue::makeNumber(std::stod(s.substr(start, pos - start)));
        } catch (...) {
            return fail("invalid number");
        }
        return true;
    }

    static void appendUtf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool parseHex4(uint32_t& out) {
        if (pos + 4 > s.size()) return fail("truncated \\u escape");
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s[pos++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
            else return fail("invalid hex digit in \\u escape");
        }
        out = v;
        return true;
    }

    bool parseString(std::string& out) {
        if (pos >= s.size() || s[pos] != '"') return fail("expected string");
        ++pos;
        out.clear();
        while (pos < s.size()) {
            const char c = s[pos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos >= s.size()) return fail("truncated escape");
                const char e = s[pos++];
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        uint32_t cp;
                        if (!parseHex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos + 1 < s.size() && s[pos] == '\\' && s[pos + 1] == 'u') {
                            const size_t save = pos;
                            pos += 2;
                            uint32_t lo;
                            if (!parseHex4(lo)) return false;
                            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            } else {
                                pos = save;
                            }
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: return fail("invalid escape sequence");
                }
            } else if (static_cast<unsigned char>(c) < 0x20) {
                return fail("unescaped control character in string");
            } else {
                out += c;
            }
        }
        return fail("unterminated string");
    }

    bool parseArray(JsonValue& out) {
        ++pos; // '['
        out = JsonValue::makeArray();
        skipWs();
        if (pos < s.size() && s[pos] == ']') { ++pos; return true; }
        for (;;) {
            JsonValue v;
            if (!parseValue(v)) return false;
            out.arrayValue.push_back(std::move(v));
            skipWs();
            if (pos >= s.size()) return fail("unterminated array");
            if (s[pos] == ',') { ++pos; continue; }
            if (s[pos] == ']') { ++pos; return true; }
            return fail("expected ',' or ']' in array");
        }
    }

    bool parseObject(JsonValue& out) {
        ++pos; // '{'
        out = JsonValue::makeObject();
        skipWs();
        if (pos < s.size() && s[pos] == '}') { ++pos; return true; }
        for (;;) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (pos >= s.size() || s[pos] != ':') return fail("expected ':' in object");
            ++pos;
            JsonValue v;
            if (!parseValue(v)) return false;
            out.objectValue.emplace_back(std::move(key), std::move(v));
            skipWs();
            if (pos >= s.size()) return fail("unterminated object");
            if (s[pos] == ',') { ++pos; continue; }
            if (s[pos] == '}') { ++pos; return true; }
            return fail("expected ',' or '}' in object");
        }
    }
};

} // namespace detail

inline bool jsonParse(const std::string& text, JsonValue& out, std::string* err = nullptr) {
    detail::JsonParser p(text);
    return p.parse(out, err);
}

} // namespace bible

#pragma once

// Minimaler, toleranter XML-Parser (header-only, keine Abhängigkeiten).
// Ausreichend für Zefania-XML-Bibelmodule: Elemente, Attribute (einfach/
// doppelt quotiert), Text, CDATA, Kommentare, Verarbeitungsanweisungen,
// DOCTYPE und die fünf vordefinierten Entities sowie numerische Referenzen.
// Der gesamte Text verschachtelter Elemente wird im Elternknoten akkumuliert
// (relevant für <VERS>, das z.B. <STYLE>/<GR>/<XREF>-Tags enthalten kann).

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace bible {

struct XmlNode {
    std::string name;
    std::map<std::string, std::string> attrs;
    std::string text; // akkumulierter Zeichenketten-Inhalt in Dokumentreihenfolge
    std::vector<XmlNode> children;

    const XmlNode* child(const std::string& childName) const {
        for (const auto& c : children) {
            if (c.name == childName) return &c;
        }
        return nullptr;
    }

    std::string attr(const std::string& key, const std::string& def = "") const {
        const auto it = attrs.find(key);
        return it != attrs.end() ? it->second : def;
    }
};

namespace detail {

class XmlParser {
public:
    // skipText: Elementnamen, deren gesamter Unterbaum NICHT in den text des
    // Elternknotens akkumuliert wird (z.B. NOTE/XREF in <VERS>), wohl aber als
    // children erhalten bleibt.
    explicit XmlParser(const std::string& text, std::vector<std::string> skipText = {})
        : s(text), skipText(std::move(skipText)) {}

    bool parse(XmlNode& root, std::string* err) {
        if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF &&
            static_cast<unsigned char>(s[1]) == 0xBB && static_cast<unsigned char>(s[2]) == 0xBF) {
            pos = 3; // UTF-8 BOM überspringen (z.B. Schlachter-1951-Module)
        }
        skipMisc();
        if (!parseElement(root)) {
            if (err) *err = error.empty() ? "XML parse error at offset " + std::to_string(pos) : error;
            return false;
        }
        skipMisc();
        if (pos != s.size()) {
            if (err) *err = "trailing content at offset " + std::to_string(pos);
            return false;
        }
        return true;
    }

private:
    const std::string& s;
    std::vector<std::string> skipText;
    size_t pos = 0;
    std::string error;

    bool isSkipped(const std::string& name) const {
        for (const auto& sk : skipText) if (sk == name) return true;
        return false;
    }

    bool fail(const std::string& msg) {
        if (error.empty()) error = msg + " at offset " + std::to_string(pos);
        return false;
    }

    bool startsWith(const char* lit) const {
        const size_t n = std::char_traits<char>::length(lit);
        return s.compare(pos, n, lit) == 0;
    }

    void skipMisc() {
        for (;;) {
            while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) ++pos;
            if (startsWith("<?")) {
                const size_t end = s.find("?>", pos + 2);
                if (end == std::string::npos) { pos = s.size(); return; }
                pos = end + 2;
            } else if (startsWith("<!--")) {
                const size_t end = s.find("-->", pos + 4);
                if (end == std::string::npos) { pos = s.size(); return; }
                pos = end + 3;
            } else if (startsWith("<!DOCTYPE") || startsWith("<!doctype")) {
                // DOCTYPE inkl. möglicher interner Teilmenge [...] überspringen
                size_t i = pos + 9;
                int depth = 0;
                while (i < s.size()) {
                    if (s[i] == '[') ++depth;
                    else if (s[i] == ']') --depth;
                    else if (s[i] == '>' && depth <= 0) break;
                    ++i;
                }
                pos = (i < s.size()) ? i + 1 : s.size();
            } else {
                return;
            }
        }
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

    bool decodeEntity(std::string& out) {
        // pos zeigt auf '&'
        const size_t semi = s.find(';', pos + 1);
        if (semi == std::string::npos || semi - pos > 12) return fail("unterminated entity");
        const std::string ent = s.substr(pos + 1, semi - pos - 1);
        pos = semi + 1;
        if (ent == "amp") out += '&';
        else if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else if (ent == "quot") out += '"';
        else if (ent == "apos") out += '\'';
        else if (!ent.empty() && ent[0] == '#') {
            uint32_t cp = 0;
            try {
                if (ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X')) {
                    cp = static_cast<uint32_t>(std::stoul(ent.substr(2), nullptr, 16));
                } else {
                    cp = static_cast<uint32_t>(std::stoul(ent.substr(1), nullptr, 10));
                }
            } catch (...) {
                return fail("invalid numeric entity");
            }
            appendUtf8(out, cp);
        } else {
            return fail("unknown entity &" + ent + ";");
        }
        return true;
    }

    bool parseName(std::string& name) {
        const size_t start = pos;
        while (pos < s.size()) {
            const char c = s[pos];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                c == '_' || c == '-' || c == '.' || c == ':') {
                ++pos;
            } else {
                break;
            }
        }
        if (pos == start) return fail("expected element/attribute name");
        name = s.substr(start, pos - start);
        return true;
    }

    void skipWs() {
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) ++pos;
    }

    bool parseElement(XmlNode& node) {
        if (pos >= s.size() || s[pos] != '<') return fail("expected '<'");
        ++pos;
        if (!parseName(node.name)) return false;

        // Attribute
        for (;;) {
            skipWs();
            if (pos >= s.size()) return fail("unterminated tag");
            if (s[pos] == '>') { ++pos; break; }
            if (s[pos] == '/' && pos + 1 < s.size() && s[pos + 1] == '>') {
                pos += 2;
                return true; // selbstschließend
            }
            std::string attrName;
            if (!parseName(attrName)) return false;
            skipWs();
            if (pos >= s.size() || s[pos] != '=') return fail("expected '=' after attribute");
            ++pos;
            skipWs();
            if (pos >= s.size() || (s[pos] != '"' && s[pos] != '\'')) return fail("expected quoted attribute value");
            const char quote = s[pos++];
            std::string value;
            while (pos < s.size() && s[pos] != quote) {
                if (s[pos] == '&') {
                    if (!decodeEntity(value)) return false;
                } else {
                    value += s[pos++];
                }
            }
            if (pos >= s.size()) return fail("unterminated attribute value");
            ++pos; // schließendes Quote
            node.attrs[attrName] = value;
        }

        // Inhalt: Text, CDATA, verschachtelte Elemente bis zum schließenden Tag
        for (;;) {
            if (pos >= s.size()) return fail("unterminated element <" + node.name + ">");
            if (startsWith("</")) {
                pos += 2;
                std::string closeName;
                if (!parseName(closeName)) return false;
                skipWs();
                if (pos >= s.size() || s[pos] != '>') return fail("expected '>' in closing tag");
                ++pos;
                if (closeName != node.name) return fail("mismatched closing tag </" + closeName + "> for <" + node.name + ">");
                return true;
            }
            if (startsWith("<!--")) {
                const size_t end = s.find("-->", pos + 4);
                pos = (end == std::string::npos) ? s.size() : end + 3;
                continue;
            }
            if (startsWith("<![CDATA[")) {
                const size_t end = s.find("]]>", pos + 9);
                if (end == std::string::npos) return fail("unterminated CDATA");
                node.text += s.substr(pos + 9, end - pos - 9);
                pos = end + 3;
                continue;
            }
            if (s[pos] == '<') {
                XmlNode childNode;
                if (!parseElement(childNode)) return false;
                if (!isSkipped(childNode.name)) {
                    node.text += childNode.text; // verschachtelten Text in Reihenfolge übernehmen
                }
                node.children.push_back(std::move(childNode));
                continue;
            }
            // reiner Text
            size_t start = pos;
            while (pos < s.size() && s[pos] != '<') {
                if (s[pos] == '&') {
                    node.text += s.substr(start, pos - start);
                    if (!decodeEntity(node.text)) return false;
                    start = pos; // decodeEntity hat pos hinter das ';' verschoben
                    continue;
                }
                ++pos;
            }
            node.text += s.substr(start, pos - start);
        }
    }
};

} // namespace detail

inline bool xmlParse(const std::string& content, XmlNode& root, std::string* err = nullptr,
                     const std::vector<std::string>& skipText = {"NOTE", "XREF", "GR", "GRAMMAR"}) {
    detail::XmlParser p(content, skipText);
    return p.parse(root, err);
}

} // namespace bible

#include "store.h"

#include "json.h"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace bible {

Store::Store(std::string path) : path_(std::move(path)) {}

bool Store::load() {
    std::ifstream in(path_, std::ios::binary);
    if (!in) return true; // Datei existiert noch nicht -> leerer Store
    std::ostringstream ss;
    ss << in.rdbuf();

    JsonValue root;
    if (!jsonParse(ss.str(), root) || !root.isObject()) return true; // ungültig -> leerer Store

    bookmarks_.clear();
    notes_.clear();
    nextNoteId_ = 1;

    if (const JsonValue* bms = root.find("bookmarks")) {
        if (bms->isArray()) {
            for (const auto& v : bms->arrayValue) {
                Bookmark bm;
                bm.module = v.find("module") ? v.find("module")->asString() : "";
                bm.bookName = v.find("bookName") ? v.find("bookName")->asString() : "";
                bm.book = v.find("book") ? v.find("book")->asInt() : 0;
                bm.chapter = v.find("chapter") ? v.find("chapter")->asInt() : 0;
                bm.verse = v.find("verse") ? v.find("verse")->asInt() : 0;
                bm.label = v.find("label") ? v.find("label")->asString() : "";
                bm.ts = v.find("ts") ? static_cast<int64_t>(v.find("ts")->asNumber()) : 0;
                bookmarks_.push_back(std::move(bm));
            }
        }
    }
    if (const JsonValue* ns = root.find("notes")) {
        if (ns->isArray()) {
            for (const auto& v : ns->arrayValue) {
                Note n;
                n.id = v.find("id") ? static_cast<int64_t>(v.find("id")->asNumber()) : 0;
                n.module = v.find("module") ? v.find("module")->asString() : "";
                n.bookName = v.find("bookName") ? v.find("bookName")->asString() : "";
                n.book = v.find("book") ? v.find("book")->asInt() : 0;
                n.chapter = v.find("chapter") ? v.find("chapter")->asInt() : 0;
                n.verse = v.find("verse") ? v.find("verse")->asInt() : 0;
                n.text = v.find("text") ? v.find("text")->asString() : "";
                n.ts = v.find("ts") ? static_cast<int64_t>(v.find("ts")->asNumber()) : 0;
                if (n.id >= nextNoteId_) nextNoteId_ = n.id + 1;
                notes_.push_back(std::move(n));
            }
        }
    }
    return true;
}

bool Store::save() const {
    JsonValue root = JsonValue::makeObject();

    JsonValue bms = JsonValue::makeArray();
    for (const auto& bm : bookmarks_) {
        JsonValue v = JsonValue::makeObject();
        v["module"] = JsonValue::makeString(bm.module);
        v["bookName"] = JsonValue::makeString(bm.bookName);
        v["book"] = JsonValue::makeInt(bm.book);
        v["chapter"] = JsonValue::makeInt(bm.chapter);
        v["verse"] = JsonValue::makeInt(bm.verse);
        v["label"] = JsonValue::makeString(bm.label);
        v["ts"] = JsonValue::makeInt(bm.ts);
        bms.push(std::move(v));
    }
    root["bookmarks"] = std::move(bms);

    JsonValue ns = JsonValue::makeArray();
    for (const auto& n : notes_) {
        JsonValue v = JsonValue::makeObject();
        v["id"] = JsonValue::makeInt(n.id);
        v["module"] = JsonValue::makeString(n.module);
        v["bookName"] = JsonValue::makeString(n.bookName);
        v["book"] = JsonValue::makeInt(n.book);
        v["chapter"] = JsonValue::makeInt(n.chapter);
        v["verse"] = JsonValue::makeInt(n.verse);
        v["text"] = JsonValue::makeString(n.text);
        v["ts"] = JsonValue::makeInt(n.ts);
        ns.push(std::move(v));
    }
    root["notes"] = std::move(ns);

    const std::string tmp = path_ + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << root.dump();
    }
    return std::rename(tmp.c_str(), path_.c_str()) == 0;
}

void Store::addBookmark(const Bookmark& bm) {
    // Duplikate (gleiche Stelle) ersetzen
    removeBookmark(bm.module, bm.book, bm.chapter, bm.verse);
    bookmarks_.push_back(bm);
}

bool Store::removeBookmark(const std::string& module, int book, int chapter, int verse) {
    const auto oldSize = bookmarks_.size();
    bookmarks_.erase(std::remove_if(bookmarks_.begin(), bookmarks_.end(),
                                    [&](const Bookmark& bm) {
                                        return bm.module == module && bm.book == book &&
                                               bm.chapter == chapter && bm.verse == verse;
                                    }),
                     bookmarks_.end());
    return bookmarks_.size() != oldSize;
}

int64_t Store::addNote(Note note) {
    note.id = nextNoteId_++;
    notes_.push_back(std::move(note));
    return note.id;
}

bool Store::removeNote(int64_t id) {
    const auto oldSize = notes_.size();
    notes_.erase(std::remove_if(notes_.begin(), notes_.end(),
                                [id](const Note& n) { return n.id == id; }),
                 notes_.end());
    return notes_.size() != oldSize;
}

} // namespace bible

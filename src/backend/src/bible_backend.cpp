#include "bible_backend.h"

#include "json.h"

#include <algorithm>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

#include <fcntl.h>
#include <unistd.h>

namespace {

int g_logFd = -1;

std::string timestamp() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

// Wie im Demo-Backend: stderr (AppLoad leitet es ins Journal weiter) + Logdatei.
// AppLoad setzt das Arbeitsverzeichnis des Backends auf den App-Root.
void blog(const std::string& msg) {
    const std::string line = "[" + timestamp() + "] bible-backend: " + msg + "\n";
    std::fwrite(line.data(), 1, line.size(), stderr);
    std::fflush(stderr);
    if (g_logFd >= 0) {
        const ssize_t r = write(g_logFd, line.data(), line.size());
        (void) r;
    }
}

void crashHandler(int sig) {
    if (g_logFd >= 0) {
        static const char msg[] = "!!! backend received a fatal signal and is crashing !!!\n";
        const ssize_t r = write(g_logFd, msg, sizeof(msg) - 1);
        (void) r;
        fsync(g_logFd);
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

std::string toLowerAscii(std::string s) {
    for (auto& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

bible::JsonValue parsePayload(const appload::Message& message, bool& ok) {
    bible::JsonValue v;
    ok = true;
    if (message.contents.empty()) return v = bible::JsonValue::makeObject();
    std::string err;
    if (!bible::jsonParse(message.contents, v, &err)) {
        ok = false;
        blog("invalid JSON payload (type " + std::to_string(message.msg_type) + "): " + err);
    }
    return v;
}

} // namespace

namespace bible {

BibleBackend::BibleBackend() : store_([&] {
    const char* env = std::getenv("BIBLE_DATA_FILE");
    return (env && *env) ? env : "bible-data.json";
}()) {
    const char* envDir = std::getenv("BIBLE_MODULES_DIR");
    modulesDir_ = (envDir && *envDir) ? envDir : "modules";

    const char* envPath = std::getenv("APPLOAD_LOG_FILE");
    const std::string path = (envPath && *envPath) ? envPath : "backend.log";
    g_logFd = open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
    for (int sig : {SIGSEGV, SIGABRT, SIGILL, SIGFPE, SIGBUS}) {
        signal(sig, crashHandler);
    }
    store_.load();
    blog("backend started; modules dir = " + modulesDir_);
}

const Module* BibleBackend::current() const {
    if (currentModule_.empty()) return nullptr;
    const auto it = modules_.find(currentModule_);
    return it != modules_.end() ? &it->second : nullptr;
}

const Module* BibleBackend::resolveModule(const JsonValue& payload) {
    if (const JsonValue* m = payload.find("module")) {
        const std::string& file = m->asString();
        if (!file.empty()) {
            std::string err;
            if (ensureModule(file, &err)) return &modules_.at(file);
            return nullptr;
        }
    }
    return current();
}

bool BibleBackend::ensureModule(const std::string& fileName, std::string* err) {
    const auto it = modules_.find(fileName);
    if (it != modules_.end()) return true;
    Module m;
    const std::string path = modulesDir_ + "/" + fileName;
    if (!loadZefaniaModule(path, m, err)) {
        blog("failed to load module " + path + ": " + (err ? *err : "unknown error"));
        return false;
    }
    blog("loaded module " + fileName + " (" + m.name + ", " + std::to_string(m.books.size()) + " books)");
    modules_.emplace(fileName, std::move(m));
    return true;
}

void BibleBackend::reply(const appload::BackendReplier& replier, uint32_t type, const std::string& json) const {
    const bool ok = replier.sendMessage(type, json);
    blog("reply type=" + std::to_string(type) + " bytes=" + std::to_string(json.size()) +
         (ok ? "" : " (SEND FAILED)"));
}

void BibleBackend::replyStatus(const appload::BackendReplier& replier, bool ok, const std::string& message) const {
    JsonValue v = JsonValue::makeObject();
    v["level"] = JsonValue::makeString(ok ? "ok" : "error");
    v["message"] = JsonValue::makeString(message);
    reply(replier, MSG_STATUS, v.dump());
}

std::string BibleBackend::moduleListJson() {
    JsonValue root = JsonValue::makeObject();
    JsonValue arr = JsonValue::makeArray();
    for (const auto& fileName : listModuleFiles(modulesDir_)) {
        // Metadaten ohne vollständiges Parsen: nur Header/INFORMATION lesen ist
        // aufwändig; wir laden das Modul (Cache), da die App sowieso eines auswählt.
        std::string err;
        if (!ensureModule(fileName, &err)) continue;
        const Module& m = modules_.at(fileName);
        JsonValue v = JsonValue::makeObject();
        v["file"] = JsonValue::makeString(m.fileName);
        v["name"] = JsonValue::makeString(m.name);
        v["identifier"] = JsonValue::makeString(m.identifier);
        v["language"] = JsonValue::makeString(m.language);
        v["books"] = JsonValue::makeInt(static_cast<int64_t>(m.books.size()));
        arr.push(std::move(v));
    }
    root["modules"] = std::move(arr);
    return root.dump();
}

std::string BibleBackend::bookListJson(const Module& m) const {
    JsonValue root = JsonValue::makeObject();
    root["module"] = JsonValue::makeString(m.fileName);
    root["name"] = JsonValue::makeString(m.name);
    JsonValue arr = JsonValue::makeArray();
    for (const auto& b : m.books) {
        JsonValue v = JsonValue::makeObject();
        v["bnumber"] = JsonValue::makeInt(b.number);
        v["bname"] = JsonValue::makeString(b.name);
        v["bsname"] = JsonValue::makeString(b.shortName);
        v["chapters"] = JsonValue::makeInt(static_cast<int64_t>(b.chapters.size()));
        arr.push(std::move(v));
    }
    root["books"] = std::move(arr);
    return root.dump();
}

std::string BibleBackend::chapterJson(const Module& m, int bookNr, int chapterNr) const {
    JsonValue root = JsonValue::makeObject();
    root["module"] = JsonValue::makeString(m.fileName);
    root["book"] = JsonValue::makeInt(bookNr);
    root["chapter"] = JsonValue::makeInt(chapterNr);
    const Book* book = m.findBook(bookNr);
    root["bookName"] = JsonValue::makeString(book ? book->name : "");
    JsonValue verses = JsonValue::makeArray();
    if (book) {
        if (const Chapter* ch = book->findChapter(chapterNr)) {
            for (const auto& v : ch->verses) {
                JsonValue vv = JsonValue::makeObject();
                vv["n"] = JsonValue::makeInt(v.number);
                vv["t"] = JsonValue::makeString(v.text);
                verses.push(std::move(vv));
            }
        }
    }
    root["verses"] = std::move(verses);
    return root.dump();
}

std::string BibleBackend::verseJson(const Module& m, int bookNr, int chapterNr, int verseNr) const {
    JsonValue root = JsonValue::makeObject();
    root["module"] = JsonValue::makeString(m.fileName);
    root["book"] = JsonValue::makeInt(bookNr);
    root["chapter"] = JsonValue::makeInt(chapterNr);
    root["verse"] = JsonValue::makeInt(verseNr);
    const Book* book = m.findBook(bookNr);
    root["bookName"] = JsonValue::makeString(book ? book->name : "");
    root["text"] = JsonValue::makeString(book ? (book->findVerse(chapterNr, verseNr)
                                                      ? book->findVerse(chapterNr, verseNr)->text
                                                      : "")
                                              : "");
    return root.dump();
}

std::string BibleBackend::referenceLabel(const Module* m, int book, int chapter, int verse) const {
    const Book* b = m ? m->findBook(book) : nullptr;
    const std::string name = b ? b->name : canonicalBookName(book, m ? m->language : "");
    return name + " " + std::to_string(chapter) + "," + std::to_string(verse);
}

std::string BibleBackend::bookmarksJson() const {
    JsonValue root = JsonValue::makeObject();
    JsonValue arr = JsonValue::makeArray();
    for (const auto& bm : store_.bookmarks()) {
        JsonValue v = JsonValue::makeObject();
        v["bookName"] = JsonValue::makeString(bm.bookName);
        v["book"] = JsonValue::makeInt(bm.book);
        v["chapter"] = JsonValue::makeInt(bm.chapter);
        v["verse"] = JsonValue::makeInt(bm.verse);
        v["label"] = JsonValue::makeString(bm.label);
        v["ts"] = JsonValue::makeInt(bm.ts);
        arr.push(std::move(v));
    }
    root["bookmarks"] = std::move(arr);
    return root.dump();
}

std::string BibleBackend::notesJson(int book, int chapter, int verse) const {
    JsonValue root = JsonValue::makeObject();
    JsonValue arr = JsonValue::makeArray();
    for (const auto& n : store_.notes()) {
        if (book > 0 && (n.book != book || n.chapter != chapter || n.verse != verse)) continue;
        JsonValue v = JsonValue::makeObject();
        v["id"] = JsonValue::makeInt(n.id);
        v["bookName"] = JsonValue::makeString(n.bookName);
        v["book"] = JsonValue::makeInt(n.book);
        v["chapter"] = JsonValue::makeInt(n.chapter);
        v["verse"] = JsonValue::makeInt(n.verse);
        v["text"] = JsonValue::makeString(n.text);
        v["ts"] = JsonValue::makeInt(n.ts);
        arr.push(std::move(v));
    }
    root["notes"] = std::move(arr);
    return root.dump();
}

void BibleBackend::handleMessage(const appload::BackendReplier& replier,
                                 const appload::Message& message) {
    blog("message type=" + std::to_string(message.msg_type) +
         " length=" + std::to_string(message.contents.size()));

    switch (message.msg_type) {
        case appload::MSG_SYSTEM_NEW_COORDINATOR: {
            blog("system: a frontend has connected (NEW_COORDINATOR)");
            JsonValue w = JsonValue::makeObject();
            w["app"] = JsonValue::makeString("remarkable-bible");
            w["modulesDir"] = JsonValue::makeString(modulesDir_);
            reply(replier, MSG_WELCOME, w.dump());
            reply(replier, MSG_MODULE_LIST, moduleListJson());
            break;
        }

        case appload::MSG_SYSTEM_LOST_COORDINATOR:
            blog("system: a frontend disconnected (LOST_COORDINATOR)");
            break;

        case appload::MSG_SYSTEM_TERMINATE:
            blog("system: TERMINATE received, shutting down after " +
                 std::to_string(messagesReceived) + " handled message(s)");
            break;

        case REQ_LIST_MODULES: {
            ++messagesReceived;
            reply(replier, MSG_MODULE_LIST, moduleListJson());
            break;
        }

        case REQ_SELECT_MODULE: {
            ++messagesReceived;
            bool ok = false;
            JsonValue p = parsePayload(message, ok);
            const std::string file = ok ? (p.find("module") ? p.find("module")->asString() : "") : "";
            std::string err;
            if (file.empty() || !ensureModule(file, &err)) {
                replyStatus(replier, false, "unbekanntes Modul: " + (file.empty() ? std::string("(leer)") : file) +
                                              (err.empty() ? "" : " (" + err + ")"));
                break;
            }
            currentModule_ = file;
            reply(replier, MSG_BOOK_LIST, bookListJson(modules_.at(file)));
            replyStatus(replier, true, "Modul geladen: " + modules_.at(file).name);
            break;
        }

        case REQ_CHAPTER: {
            ++messagesReceived;
            bool ok = false;
            JsonValue p = parsePayload(message, ok);
            const Module* m = resolveModule(p);
            if (!m) {
                replyStatus(replier, false, "kein Modul ausgewählt");
                break;
            }
            const int book = p.find("book") ? p.find("book")->asInt() : 0;
            int chapter = p.find("chapter") ? p.find("chapter")->asInt() : 0;
            const Book* bookPtr = m->findBook(book);
            if (!bookPtr) {
                replyStatus(replier, false, "Buch nicht gefunden: " + std::to_string(book));
                break;
            }
            // Kapitel weich auf vorhandene clampen (z.B. Kapitel 0 aus einem
            // NT-only-Modul existiert in der Vollbibel nicht)
            if (bookPtr->chapters.empty()) {
                replyStatus(replier, false, "Buch hat keine Kapitel: " + bookPtr->name);
                break;
            }
            if (!bookPtr->findChapter(chapter)) {
                if (chapter < bookPtr->chapters.front().number) chapter = bookPtr->chapters.front().number;
                else chapter = bookPtr->chapters.back().number;
            }
            reply(replier, MSG_CHAPTER, chapterJson(*m, book, chapter));
            break;
        }

        case REQ_VERSE: {
            ++messagesReceived;
            bool ok = false;
            JsonValue p = parsePayload(message, ok);
            const Module* m = resolveModule(p);
            if (!m) {
                replyStatus(replier, false, "kein Modul ausgewählt");
                break;
            }
            const int book = p.find("book") ? p.find("book")->asInt() : 0;
            int chapter = p.find("chapter") ? p.find("chapter")->asInt() : 0;
            int verse = p.find("verse") ? p.find("verse")->asInt() : 0;
            const Book* bookPtr = m->findBook(book);
            if (!bookPtr) {
                replyStatus(replier, false, "Buch nicht gefunden: " + std::to_string(book));
                break;
            }
            if (bookPtr->chapters.empty()) {
                replyStatus(replier, false, "Buch hat keine Kapitel: " + bookPtr->name);
                break;
            }
            if (!bookPtr->findChapter(chapter)) {
                if (chapter < bookPtr->chapters.front().number) chapter = bookPtr->chapters.front().number;
                else chapter = bookPtr->chapters.back().number;
            }
            const Chapter* chPtr = bookPtr->findChapter(chapter);
            bool verseExists = false;
            for (const auto& v : chPtr->verses) {
                if (v.number == verse) { verseExists = true; break; }
            }
            if (!chPtr->verses.empty() && !verseExists) {
                // Vers weich clampen
                if (verse < chPtr->verses.front().number) verse = chPtr->verses.front().number;
                else verse = chPtr->verses.back().number;
            }
            reply(replier, MSG_VERSE, verseJson(*m, book, chapter, verse));
            break;
        }

        case REQ_SEARCH: {
            ++messagesReceived;
            bool ok = false;
            JsonValue p = parsePayload(message, ok);
            const Module* m = resolveModule(p);
            if (!m) {
                replyStatus(replier, false, "kein Modul ausgewählt");
                break;
            }
            const std::string query = p.find("query") ? p.find("query")->asString() : "";
            int limit = p.find("limit") ? p.find("limit")->asInt() : 100;
            limit = std::max(1, std::min(limit, 500));
            if (query.empty()) {
                replyStatus(replier, false, "leere Suchanfrage");
                break;
            }
            const std::string needle = toLowerAscii(query);
            JsonValue root = JsonValue::makeObject();
            root["query"] = JsonValue::makeString(query);
            JsonValue results = JsonValue::makeArray();
            bool truncated = false;
            int count = 0;
            for (const auto& b : m->books) {
                for (const auto& ch : b.chapters) {
                    for (const auto& v : ch.verses) {
                        if (toLowerAscii(v.text).find(needle) != std::string::npos) {
                            if (count >= limit) {
                                truncated = true;
                                break;
                            }
                            JsonValue r = JsonValue::makeObject();
                            r["book"] = JsonValue::makeInt(b.number);
                            r["bookName"] = JsonValue::makeString(b.name);
                            r["chapter"] = JsonValue::makeInt(ch.number);
                            r["verse"] = JsonValue::makeInt(v.number);
                            r["text"] = JsonValue::makeString(v.text);
                            results.push(std::move(r));
                            ++count;
                        }
                    }
                    if (truncated) break;
                }
                if (truncated) break;
            }
            root["results"] = std::move(results);
            root["count"] = JsonValue::makeInt(count);
            root["truncated"] = JsonValue::makeBool(truncated);
            reply(replier, MSG_SEARCH_RESULTS, root.dump());
            break;
        }

        case REQ_ADD_BOOKMARK:
        case REQ_REMOVE_BOOKMARK:
        case REQ_LIST_BOOKMARKS: {
            ++messagesReceived;
            bool ok = false;
            JsonValue p = parsePayload(message, ok);
            const Module* m = resolveModule(p);
            const int book = p.find("book") ? p.find("book")->asInt() : 0;
            const int chapter = p.find("chapter") ? p.find("chapter")->asInt() : 0;
            const int verse = p.find("verse") ? p.find("verse")->asInt() : 0;
            if (message.msg_type != REQ_LIST_BOOKMARKS && (!m || book < 1 || chapter < 0 || verse < 1)) {
                replyStatus(replier, false, "ungültige Versangabe für Lesezeichen");
                break;
            }
            bool changed = false;
            if (message.msg_type == REQ_ADD_BOOKMARK) {
                // übersetzungsübergreifend: nur (book, chapter, verse) ist die Identität
                Bookmark bm;
                bm.book = book;
                bm.chapter = chapter;
                bm.verse = verse;
                bm.bookName = m && m->findBook(book) ? m->findBook(book)->name
                                                     : canonicalBookName(book, m ? m->language : "");
                bm.label = p.find("label") ? p.find("label")->asString() : "";
                if (bm.label.empty()) bm.label = referenceLabel(m, book, chapter, verse);
                bm.ts = static_cast<int64_t>(std::time(nullptr));
                store_.addBookmark(bm);
                changed = true;
                blog("bookmark added: " + bm.label);
            } else if (message.msg_type == REQ_REMOVE_BOOKMARK) {
                changed = store_.removeBookmark(book, chapter, verse);
                if (changed) blog("bookmark removed: " + std::to_string(book) + " " +
                                  std::to_string(chapter) + ":" + std::to_string(verse));
            }
            if (changed && !store_.save()) {
                replyStatus(replier, false, "Lesezeichen konnten nicht gespeichert werden");
            }
            reply(replier, MSG_BOOKMARKS, bookmarksJson());
            break;
        }

        case REQ_ADD_NOTE:
        case REQ_REMOVE_NOTE:
        case REQ_LIST_NOTES: {
            ++messagesReceived;
            bool ok = false;
            JsonValue p = parsePayload(message, ok);
            const Module* m = resolveModule(p);
            const int book = p.find("book") ? p.find("book")->asInt() : 0;
            const int chapter = p.find("chapter") ? p.find("chapter")->asInt() : 0;
            const int verse = p.find("verse") ? p.find("verse")->asInt() : 0;
            if (message.msg_type == REQ_ADD_NOTE && (!m || book < 1 || chapter < 0 || verse < 1)) {
                replyStatus(replier, false, "ungültige Versangabe für Notiz");
                break;
            }
            bool changed = false;
            if (message.msg_type == REQ_ADD_NOTE) {
                // übersetzungsübergreifend: nur (book, chapter, verse) ist die Identität
                Note n;
                n.book = book;
                n.chapter = chapter;
                n.verse = verse;
                n.bookName = m && m->findBook(book) ? m->findBook(book)->name
                                                     : canonicalBookName(book, m ? m->language : "");
                n.text = p.find("text") ? p.find("text")->asString() : "";
                if (n.text.empty()) {
                    replyStatus(replier, false, "Notiztext ist leer");
                    break;
                }
                n.ts = static_cast<int64_t>(std::time(nullptr));
                const int64_t id = store_.addNote(std::move(n));
                changed = true;
                blog("note added id=" + std::to_string(id));
            } else if (message.msg_type == REQ_REMOVE_NOTE) {
                const int64_t id = p.find("id") ? static_cast<int64_t>(p.find("id")->asNumber()) : 0;
                changed = store_.removeNote(id);
                if (changed) blog("note removed id=" + std::to_string(id));
            }
            if (changed && !store_.save()) {
                replyStatus(replier, false, "Notizen konnten nicht gespeichert werden");
            }
            reply(replier, MSG_NOTES, notesJson(book, chapter, verse));
            break;
        }

        default:
            blog("unknown message type " + std::to_string(message.msg_type));
            replyStatus(replier, false, "unbekannter Nachrichtentyp " + std::to_string(message.msg_type));
            break;
    }
}

} // namespace bible

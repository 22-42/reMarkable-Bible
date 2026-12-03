#pragma once

// Backend der reMarkable-Bibel-App.
//
// Verantwortlich für:
//   * Laden und Cachen von Zefania-XML-Bibelmodulen aus dem modules/-Ordner
//     der App (BIBLE_MODULES_DIR, Default "modules" relativ zum App-Root)
//   * Ausliefern von Modul-/Buch-/Kapitel-/Vers-Daten als JSON
//   * Volltextsuche im aktuell geladenen Modul
//   * Persistente Lesezeichen und Notizen (BIBLE_DATA_FILE, Default
//     "bible-data.json" im App-Root)
//
// Protokoll (Payloads sind JSON, siehe bible_backend.cpp):
//   frontend -> backend:  1 LIST_MODULES, 2 SELECT_MODULE, 3 CHAPTER, 4 VERSE,
//                         5 SEARCH, 6 ADD_BOOKMARK, 7 REMOVE_BOOKMARK,
//                         8 LIST_BOOKMARKS, 9 ADD_NOTE, 10 REMOVE_NOTE, 11 LIST_NOTES
//   backend -> frontend:  100 WELCOME, 101 MODULE_LIST, 102 BOOK_LIST,
//                         103 CHAPTER, 104 VERSE, 105 SEARCH_RESULTS,
//                         106 BOOKMARKS, 107 NOTES, 108 STATUS

#include "appload_client.h"
#include "json.h"
#include "store.h"
#include "zefania.h"

#include <map>
#include <string>

namespace bible {

constexpr uint32_t REQ_LIST_MODULES    = 1;
constexpr uint32_t REQ_SELECT_MODULE   = 2;
constexpr uint32_t REQ_CHAPTER         = 3;
constexpr uint32_t REQ_VERSE           = 4;
constexpr uint32_t REQ_SEARCH          = 5;
constexpr uint32_t REQ_ADD_BOOKMARK    = 6;
constexpr uint32_t REQ_REMOVE_BOOKMARK = 7;
constexpr uint32_t REQ_LIST_BOOKMARKS  = 8;
constexpr uint32_t REQ_ADD_NOTE        = 9;
constexpr uint32_t REQ_REMOVE_NOTE     = 10;
constexpr uint32_t REQ_LIST_NOTES      = 11;

constexpr uint32_t MSG_WELCOME         = 100;
constexpr uint32_t MSG_MODULE_LIST     = 101;
constexpr uint32_t MSG_BOOK_LIST       = 102;
constexpr uint32_t MSG_CHAPTER         = 103;
constexpr uint32_t MSG_VERSE           = 104;
constexpr uint32_t MSG_SEARCH_RESULTS  = 105;
constexpr uint32_t MSG_BOOKMARKS       = 106;
constexpr uint32_t MSG_NOTES           = 107;
constexpr uint32_t MSG_STATUS          = 108;

class BibleBackend : public appload::AppLoadBackend {
public:
    BibleBackend();

    void handleMessage(const appload::BackendReplier& replier,
                       const appload::Message& message) override;

private:
    std::string modulesDir_;
    Store store_;
    std::map<std::string, Module> modules_; // Cache, Schlüssel = Dateiname
    std::string currentModule_;             // Dateiname des aktiven Moduls
    unsigned long messagesReceived = 0;

    const Module* current() const;
    // Modul aus dem optionalen "module"-Feld der Anfrage auflösen
    // (für Splitscreen mit zwei Übersetzungen); fällt auf das aktive Modul zurück.
    const Module* resolveModule(const JsonValue& payload);
    bool ensureModule(const std::string& fileName, std::string* err);

    void reply(const appload::BackendReplier& replier, uint32_t type, const std::string& json) const;
    void replyStatus(const appload::BackendReplier& replier, bool ok, const std::string& message) const;

    std::string moduleListJson(); // füllt ggf. den Modul-Cache
    std::string bookListJson(const Module& m) const;
    std::string chapterJson(const Module& m, int book, int chapter) const;
    std::string verseJson(const Module& m, int book, int chapter, int verse) const;
    std::string bookmarksJson() const;
    std::string notesJson(int book, int chapter, int verse) const; // book==0 -> alle Notizen
    std::string referenceLabel(const Module* m, int book, int chapter, int verse) const;
};

} // namespace bible

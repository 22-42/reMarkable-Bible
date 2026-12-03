#pragma once

// Persistenz für Lesezeichen und Notizen als JSON-Datei im App-Verzeichnis
// (AppLoad setzt das Arbeitsverzeichnis des Backends auf den App-Root).

#include <cstdint>
#include <string>
#include <vector>

namespace bible {

// Lesezeichen und Notizen sind übersetzungsübergreifend: sie werden nur nach
// (book, chapter, verse) keyed — die bnumber ist in Zefania-Modulen stabil
// (66 Bücher: 1-66, NT-only-Module: 40-66). bookName dient nur der Anzeige.
struct Bookmark {
    std::string bookName;
    int book = 0;
    int chapter = 0;
    int verse = 0;
    std::string label;
    int64_t ts = 0;        // Unix-Zeitstempel
};

struct Note {
    int64_t id = 0;
    std::string bookName;
    int book = 0;
    int chapter = 0;
    int verse = 0;
    std::string text;
    int64_t ts = 0;
};

class Store {
public:
    explicit Store(std::string path);

    // Lädt die Datei; eine fehlende/ungültige Datei ist kein Fehler (leerer Store).
    bool load();
    bool save() const;

    const std::vector<Bookmark>& bookmarks() const { return bookmarks_; }
    void addBookmark(const Bookmark& bm);
    bool removeBookmark(int book, int chapter, int verse);

    const std::vector<Note>& notes() const { return notes_; }
    int64_t addNote(Note note); // vergibt die id, gibt sie zurück
    bool removeNote(int64_t id);

private:
    std::string path_;
    std::vector<Bookmark> bookmarks_;
    std::vector<Note> notes_;
    int64_t nextNoteId_ = 1;
};

} // namespace bible

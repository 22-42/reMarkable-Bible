#pragma once

// Datenmodell und Loader für Zefania-XML-Bibelmodule.
// Format: https://github.com/biblenerd/Zefania-XML-Preservation
//   <XMLBIBLE biblename="...">
//     <INFORMATION><title/><identifier/><language/>...</INFORMATION>
//     <BIBLEBOOK bnumber="1" bname="Genesis" bsname="Gen">
//       <CHAPTER cnumber="1">
//         <VERS vnumber="1">Text ...</VERS>

#include <string>
#include <vector>

namespace bible {

struct Verse {
    int number = 0;
    std::string text;
};

struct Chapter {
    int number = 0;
    std::vector<Verse> verses;
};

struct Book {
    int number = 0;
    std::string name;
    std::string shortName;
    std::vector<Chapter> chapters;

    const Chapter* findChapter(int chapterNumber) const;
    const Verse* findVerse(int chapterNumber, int verseNumber) const;
};

struct Module {
    std::string fileName;   // Basisname der XML-Datei, z.B. "LUT1912.xml"
    std::string path;       // vollständiger Pfad
    std::string name;       // biblename-Attribut
    std::string identifier; // INFORMATION/identifier
    std::string language;   // INFORMATION/language
    std::vector<Book> books;

    const Book* findBook(int bookNumber) const;
};

// Lädt ein Zefania-XML-Modul vollständig in den Speicher.
bool loadZefaniaModule(const std::string& path, Module& module, std::string* err = nullptr);

// Listet alle *.xml-Dateien in einem Verzeichnis (nur Dateinamen, sortiert).
std::vector<std::string> listModuleFiles(const std::string& dir);

// Kanonischer Buchname nach bnumber (1-66). language "ENG*" -> englisch,
// sonst deutsch. Für Module ohne bname/bsname (z.B. Schlachter 1951) und für
// übersetzungsübergreifende Referenzen (Lesezeichen/Notizen).
std::string canonicalBookName(int bnumber, const std::string& language = "");

} // namespace bible

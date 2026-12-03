#include "zefania.h"

#include "xml.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include <dirent.h>

namespace bible {

namespace {

std::string readFile(const std::string& path, bool& ok) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        ok = false;
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    ok = true;
    return ss.str();
}

std::string collapseWhitespace(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    bool inWs = false;
    for (const char c : in) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            inWs = true;
        } else {
            if (inWs && !out.empty()) out += ' ';
            out += c;
            inWs = false;
        }
    }
    return out;
}

int toInt(const std::string& s, int def = 0) {
    if (s.empty()) return def;
    return std::atoi(s.c_str());
}

// Kanonische Buchnamen nach bnumber (1-66). Viele Zefania-Module (z.B. Schlachter
// 1951) liefern keine bname/bsname-Attribute — laut XSD sind sie optional.
const char* kBookNamesDe[67] = {
    "", "1. Mose", "2. Mose", "3. Mose", "4. Mose", "5. Mose", "Josua", "Richter", "Rut",
    "1. Samuel", "2. Samuel", "1. Könige", "2. Könige", "1. Chronik", "2. Chronik", "Esra",
    "Nehemia", "Esther", "Hiob", "Psalm", "Sprüche", "Prediger", "Hoheslied", "Jesaja",
    "Jeremia", "Klagelieder", "Hesekiel", "Daniel", "Hosea", "Joel", "Amos", "Obadja", "Jona",
    "Micha", "Nahum", "Habakuk", "Zefanja", "Haggai", "Sacharja", "Maleachi", "Matthäus",
    "Markus", "Lukas", "Johannes", "Apostelgeschichte", "Römer", "1. Korinther", "2. Korinther",
    "Galater", "Epheser", "Philipper", "Kolosser", "1. Thessalonicher", "2. Thessalonicher",
    "1. Timotheus", "2. Timotheus", "Titus", "Philemon", "Hebräer", "Jakobus", "1. Petrus",
    "2. Petrus", "1. Johannes", "2. Johannes", "3. Johannes", "Judas", "Offenbarung"};

const char* kBookNamesEn[67] = {
    "", "Genesis", "Exodus", "Leviticus", "Numbers", "Deuteronomy", "Joshua", "Judges", "Ruth",
    "1 Samuel", "2 Samuel", "1 Kings", "2 Kings", "1 Chronicles", "2 Chronicles", "Ezra",
    "Nehemiah", "Esther", "Job", "Psalms", "Proverbs", "Ecclesiastes", "Song of Solomon",
    "Isaiah", "Jeremiah", "Lamentations", "Ezekiel", "Daniel", "Hosea", "Joel", "Amos",
    "Obadiah", "Jonah", "Micah", "Nahum", "Habakkuk", "Zephaniah", "Haggai", "Zechariah",
    "Malachi", "Matthew", "Mark", "Luke", "John", "Acts", "Romans", "1 Corinthians",
    "2 Corinthians", "Galatians", "Ephesians", "Philippians", "Colossians",
    "1 Thessalonians", "2 Thessalonians", "1 Timothy", "2 Timothy", "Titus", "Philemon",
    "Hebrews", "James", "1 Peter", "2 Peter", "1 John", "2 John", "3 John", "Jude",
    "Revelation"};

} // namespace

std::string canonicalBookName(int bnumber, const std::string& language) {
    if (bnumber < 1 || bnumber > 66) return "";
    const bool english = language.size() >= 3 &&
                         (language[0] == 'E' || language[0] == 'e') &&
                         (language[1] == 'N' || language[1] == 'n') &&
                         (language[2] == 'G' || language[2] == 'g');
    return english ? kBookNamesEn[bnumber] : kBookNamesDe[bnumber];
}

namespace {

} // namespace

const Chapter* Book::findChapter(int chapterNumber) const {
    for (const auto& ch : chapters) {
        if (ch.number == chapterNumber) return &ch;
    }
    return nullptr;
}

const Verse* Book::findVerse(int chapterNumber, int verseNumber) const {
    const Chapter* ch = findChapter(chapterNumber);
    if (!ch) return nullptr;
    for (const auto& v : ch->verses) {
        if (v.number == verseNumber) return &v;
    }
    return nullptr;
}

const Book* Module::findBook(int bookNumber) const {
    for (const auto& b : books) {
        if (b.number == bookNumber) return &b;
    }
    return nullptr;
}

bool loadZefaniaModule(const std::string& path, Module& module, std::string* err) {
    bool ok = false;
    const std::string content = readFile(path, ok);
    if (!ok) {
        if (err) *err = "cannot read file: " + path;
        return false;
    }

    XmlNode root;
    if (!xmlParse(content, root, err)) {
        if (err) *err = path + ": " + *err;
        return false;
    }
    if (root.name != "XMLBIBLE") {
        if (err) *err = path + ": root element is <" + root.name + ">, expected <XMLBIBLE>";
        return false;
    }

    module = Module{};
    module.path = path;
    const size_t slash = path.find_last_of('/');
    module.fileName = (slash == std::string::npos) ? path : path.substr(slash + 1);
    module.name = root.attr("bilename", module.fileName);

    if (const XmlNode* info = root.child("INFORMATION")) {
        if (const XmlNode* t = info->child("title")) module.name = collapseWhitespace(t->text);
        if (const XmlNode* id = info->child("identifier")) module.identifier = collapseWhitespace(id->text);
        if (const XmlNode* lang = info->child("language")) module.language = collapseWhitespace(lang->text);
    }

    for (const auto& bookNode : root.children) {
        if (bookNode.name != "BIBLEBOOK") continue;
        Book book;
        book.number = toInt(bookNode.attr("bnumber"));
        book.name = bookNode.attr("bname");
        book.shortName = bookNode.attr("bsname");
        if (book.name.empty() || book.shortName.empty()) {
            // Modul ohne bname/bsname (z.B. Schlachter 1951) -> Kanonischer Name
            const std::string fallback = canonicalBookName(book.number, module.language);
            if (book.name.empty()) book.name = fallback;
            if (book.shortName.empty()) book.shortName = fallback;
        }

        for (const auto& chapterNode : bookNode.children) {
            if (chapterNode.name != "CHAPTER") continue;
            Chapter chapter;
            chapter.number = toInt(chapterNode.attr("cnumber"));

            for (const auto& verseNode : chapterNode.children) {
                if (verseNode.name != "VERS") continue;
                Verse verse;
                verse.number = toInt(verseNode.attr("vnumber"));
                // xmlParse schließt NOTE/XREF/GR/GRAMMAR per skipText aus dem
                // akkumulierten Text aus, daher ist verseNode.text schon korrekt
                verse.text = collapseWhitespace(verseNode.text);
                if (verse.number > 0) chapter.verses.push_back(std::move(verse));
            }
            if (chapter.number > 0 && !chapter.verses.empty()) book.chapters.push_back(std::move(chapter));
        }
        if (book.number > 0 && !book.chapters.empty()) module.books.push_back(std::move(book));
    }

    std::sort(module.books.begin(), module.books.end(),
              [](const Book& a, const Book& b) { return a.number < b.number; });

    // NT-only-Module (z.B. Volxbibel NT) nummerieren oft 1-27 statt kanonisch
    // 40-66. Nur bei komplettem NT (27 Bücher, lückenlos 1-27) auf kanonische
    // bnumber verschieben, damit Referenzen (Lesezeichen/Notizen) zwischen
    // NT-only- und Vollbibel-Modulen matchen. Teilmodule (z.B. 2 Bücher) bleiben unverändert.
    if (module.books.size() == 27 && module.books.front().number == 1 &&
        module.books.back().number == 27) {
        for (auto& b : module.books) b.number += 39;
    }

    if (module.books.empty()) {
        if (err) *err = path + ": no BIBLEBOOK elements found";
        return false;
    }
    return true;
}

std::vector<std::string> listModuleFiles(const std::string& dir) {
    std::vector<std::string> files;
    DIR* d = opendir(dir.c_str());
    if (!d) return files;
    while (dirent* entry = readdir(d)) {
        const std::string name = entry->d_name;
        if (name.size() > 4 && name.compare(name.size() - 4, 4, ".xml") == 0) {
            files.push_back(name);
        }
    }
    closedir(d);
    std::sort(files.begin(), files.end());
    return files;
}

} // namespace bible

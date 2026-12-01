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
        book.shortName = bookNode.attr("bsname", book.name);
        if (book.name.empty()) book.name = book.shortName;
        if (book.shortName.empty()) book.shortName = book.name;

        for (const auto& chapterNode : bookNode.children) {
            if (chapterNode.name != "CHAPTER") continue;
            Chapter chapter;
            chapter.number = toInt(chapterNode.attr("cnumber"));

            for (const auto& verseNode : chapterNode.children) {
                if (verseNode.name != "VERS") continue;
                Verse verse;
                verse.number = toInt(verseNode.attr("vnumber"));
                verse.text = collapseWhitespace(verseNode.text);
                if (verse.number > 0) chapter.verses.push_back(std::move(verse));
            }
            if (chapter.number > 0 && !chapter.verses.empty()) book.chapters.push_back(std::move(chapter));
        }
        if (book.number > 0 && !book.chapters.empty()) module.books.push_back(std::move(book));
    }

    std::sort(module.books.begin(), module.books.end(),
              [](const Book& a, const Book& b) { return a.number < b.number; });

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

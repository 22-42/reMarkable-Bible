import QtQuick 2.5
import net.asivery.AppLoad 1.0

// reMarkable-Bibel-App (AppLoad, id "remarkable-bible").
// QML-Frontend: Navigation (Buch/Kapitel/Vers), Übersetzungswahl,
// Lesezeichen, Notizen, Suche und Splitscreen. Das C++-Backend liefert
// alle Bibeltexte und verwaltet die Persistenz.
Rectangle {
    id: root
    anchors.fill: parent
    color: "white"

    signal close

    function unloading() {
        console.log("bible: unloading frontend, terminating backend");
        endpoint.terminate();
    }

    // Nachrichtentypen (spiegeln backend/src/bible_backend.h)
    property int reqListModules: 1
    property int reqSelectModule: 2
    property int reqChapter: 3
    property int reqVerse: 4
    property int reqSearch: 5
    property int reqAddBookmark: 6
    property int reqRemoveBookmark: 7
    property int reqListBookmarks: 8
    property int reqAddNote: 9
    property int reqRemoveNote: 10
    property int reqListNotes: 11
    property int msgModuleList: 101
    property int msgBookList: 102
    property int msgChapter: 103
    property int msgVerse: 104
    property int msgSearchResults: 105
    property int msgBookmarks: 106
    property int msgNotes: 107
    property int msgStatus: 108

    // ---- Zustand ----
    property var modules: []        // [{file, name, identifier, language, books}]
    property bool splitMode: false
    property int activePane: 0
    property var panes: [newPane(), newPane()]
    property var bookmarks: []
    property var notes: []
    property var searchResults: []
    property bool searchTruncated: false
    property string searchQuery: ""
    property string statusMessage: ""
    property int pendingBook: 0     // Buchauswahl -> danach Kapitelwahl
    property var noteTarget: null   // {book, chapter, verse} für den Notiz-Editor

    function newPane() {
        return { module: "", moduleName: "", books: [], book: 0, bookName: "", chapter: 0,
                 verses: [], selVerse: -1, pending: null };
    }

    // Pane aktualisieren und Bindings neu auslösen (neues Array erzeugen)
    function setPane(i, props) {
        var p = panes[i];
        for (var k in props) p[k] = props[k];
        var arr = [panes[0], panes[1]];
        arr[i] = p;
        panes = arr;
    }

    function pane(i) { return panes[i]; }

    // Lesezeichen/Notizen sind übersetzungsübergreifend (nur book/chapter/verse)
    function paneBookmarks(i) {
        var p = panes[i], out = [];
        for (var j = 0; j < bookmarks.length; ++j) {
            var b = bookmarks[j];
            if (b.book === p.book && b.chapter === p.chapter) out.push(b);
        }
        return out;
    }

    function paneNotes(i) {
        var p = panes[i], out = [];
        for (var j = 0; j < notes.length; ++j) {
            var n = notes[j];
            if (n.book === p.book && n.chapter === p.chapter) out.push(n);
        }
        return out;
    }

    function isBookmarked(i, verse) {
        var p = panes[i];
        for (var j = 0; j < bookmarks.length; ++j) {
            var b = bookmarks[j];
            if (b.book === p.book && b.chapter === p.chapter && b.verse === verse) return true;
        }
        return false;
    }

    // ---- Backend-Kommunikation ----
    function send(type, obj) {
        endpoint.sendMessage(type, JSON.stringify(obj));
    }

    function selectModuleForPane(i, file, pending) {
        var name = file;
        for (var j = 0; j < modules.length; ++j) {
            if (modules[j].file === file) name = modules[j].name;
        }
        setPane(i, { module: file, moduleName: name, books: [], book: 0, chapter: 0, verses: [], selVerse: -1, pending: pending || null });
        send(reqSelectModule, { module: file });
    }

    function requestChapter(i) {
        var p = panes[i];
        if (p.module === "" || p.book <= 0 || p.chapter <= 0) return;
        send(reqChapter, { module: p.module, book: p.book, chapter: p.chapter });
    }

    function navigateTo(i, module, book, chapter) {
        if (panes[i].module !== module) {
            selectModuleForPane(i, module, { book: book, chapter: chapter });
        } else {
            navigateCurrent(i, book, chapter);
        }
    }

    // Sprung innerhalb der aktuell geladenen Übersetzung der Pane
    function navigateCurrent(i, book, chapter) {
        setPane(i, { book: book, chapter: chapter, verses: [], selVerse: -1 });
        requestChapter(i);
    }

    function onBookList(msg) {
        for (var i = 0; i < 2; ++i) {
            if (panes[i].module !== msg.module) continue;
            var p = panes[i];
            // Zielbuch: pending (falls gültig), sonst aktuelles Buch, sonst erstes Buch
            var targetBook = 0, targetChapter = 1;
            if (p.pending && p.pending.book > 0) {
                targetBook = p.pending.book;
                targetChapter = p.pending.chapter > 0 ? p.pending.chapter : 1;
            } else if (p.book > 0) {
                targetBook = p.book;
            }
            var found = false;
            for (var j = 0; j < msg.books.length; ++j) {
                if (msg.books[j].bnumber === targetBook) found = true;
            }
            if (!found && msg.books.length > 0) {
                targetBook = msg.books[0].bnumber;
                targetChapter = 1;
            }
            // immer neu laden: keine Verse der vorherigen Übersetzung stehen lassen
            setPane(i, { books: msg.books, moduleName: msg.name, pending: null,
                         book: targetBook, chapter: targetChapter, verses: [], selVerse: -1 });
            requestChapter(i);
        }
    }

    function onChapter(msg) {
        // Backend clamped das Kapitel ggf. -> tatsächliches Kapitel übernehmen
        for (var i = 0; i < 2; ++i) {
            var p = panes[i];
            if (p.module === msg.module && p.book === msg.book) {
                setPane(i, { verses: msg.verses, bookName: msg.bookName, chapter: msg.chapter, selVerse: -1 });
            }
        }
    }

    function handleBackendMessage(type, contents) {
        var msg = contents.length > 0 ? JSON.parse(contents) : {};
        switch (type) {
            case 100: // WELCOME
                console.log("bible: backend welcome: " + contents);
                break;
            case msgModuleList:
                modules = msg.modules;
                if (modules.length > 0 && panes[0].module === "") {
                    // erstes Modul automatisch wählen; pending=null -> onBookList
                    // wählt erstes Buch, Kapitel 1 (book=0/chapter=0 wäre ungültig)
                    selectModuleForPane(0, modules[0].file, null);
                }
                break;
            case msgBookList:
                onBookList(msg);
                break;
            case msgChapter:
                onChapter(msg);
                break;
            case msgVerse:
                console.log("bible: verse " + msg.bookName + " " + msg.chapter + "," + msg.verse + ": " + msg.text);
                break;
            case msgSearchResults:
                searchResults = msg.results;
                searchTruncated = msg.truncated;
                break;
            case msgBookmarks:
                bookmarks = msg.bookmarks;
                break;
            case msgNotes:
                notes = msg.notes;
                break;
            case msgStatus:
                statusMessage = msg.message;
                statusTimer.restart();
                break;
            default:
                console.log("bible: unknown message type " + type);
                break;
        }
    }

    AppLoad {
        id: endpoint
        applicationID: "remarkable-bible"
        onMessageReceived: (type, contents) => root.handleBackendMessage(type, contents)
    }

    // ---- Werkzeugleiste ----
    Rectangle {
        id: toolbar
        width: parent.width
        height: 76
        color: "#f4f4f4"
        border.width: 1
        border.color: "#cccccc"

        Row {
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 10

            Repeater {
                model: [
                    { label: "Buch", action: function() { bookPicker.visible = true } },
                    { label: "Kapitel", action: function() { openChapterPicker() } },
                    { label: "Übersetzung", action: function() { modulePicker.visible = true } },
                    { label: "Suche", action: function() { searchQuery = ""; searchResults = []; searchPanel.visible = true; searchInput.focus = true } },
                    { label: "Lesezeichen", action: function() { send(reqListBookmarks, {}); bookmarkPanel.visible = true } },
                    { label: "Notizen", action: function() { send(reqListNotes, {}); notesPanel.visible = true } },
                    { label: root.splitMode ? "1 Fenster" : "2 Fenster", action: function() { toggleSplit() } }
                ]
                delegate: Rectangle {
                    width: btnLabel.width + 28
                    height: 52
                    border.width: 1
                    border.color: "#999999"
                    color: "white"
                    Text {
                        id: btnLabel
                        anchors.centerIn: parent
                        text: modelData.label
                        font.pointSize: 17
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: modelData.action()
                    }
                }
            }
        }

        Text {
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            text: "reMarkable Bible"
            font.pointSize: 18
            font.bold: true
            color: "#444444"
        }
    }

    // ---- Navigationsleiste (vorheriges/nächstes Kapitel der aktiven Pane) ----
    Rectangle {
        id: navBar
        anchors.top: toolbar.bottom
        width: parent.width
        height: 64
        color: "white"
        border.width: 1
        border.color: "#dddddd"

        Row {
            anchors.centerIn: parent
            spacing: 24

            Rectangle {
                width: 56; height: 44; border.width: 1; border.color: "#999999"
                Text { anchors.centerIn: parent; text: "◀"; font.pointSize: 18 }
                MouseArea { anchors.fill: parent; onClicked: stepChapter(-1) }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: pane(activePane).bookName !== "" ? pane(activePane).bookName + " " + pane(activePane).chapter : "–"
                font.pointSize: 20
                font.bold: true
            }
            Rectangle {
                width: 56; height: 44; border.width: 1; border.color: "#999999"
                Text { anchors.centerIn: parent; text: "▶"; font.pointSize: 18 }
                MouseArea { anchors.fill: parent; onClicked: stepChapter(1) }
            }
        }
    }

    function bookOf(i, bnumber) {
        var p = panes[i];
        for (var j = 0; j < p.books.length; ++j) {
            if (p.books[j].bnumber === bnumber) return p.books[j];
        }
        return null;
    }

    function stepChapter(dir) {
        var i = activePane, p = panes[i];
        var b = bookOf(i, p.book);
        if (!b) return;
        var ch = p.chapter + dir;
        if (ch >= 1 && ch <= b.chapters) {
            setPane(i, { chapter: ch, verses: [], selVerse: -1 });
            requestChapter(i);
        } else if (ch > b.chapters) {
            // nächstes Buch
            var next = null;
            for (var j = 0; j < p.books.length; ++j) {
                if (p.books[j].bnumber > p.book) { next = p.books[j]; break; }
            }
            if (next) {
                setPane(i, { book: next.bnumber, chapter: 1, verses: [], selVerse: -1 });
                requestChapter(i);
            }
        } else if (ch < 1) {
            var prev = null;
            for (var k = p.books.length - 1; k >= 0; --k) {
                if (p.books[k].bnumber < p.book) { prev = p.books[k]; break; }
            }
            if (prev) {
                setPane(i, { book: prev.bnumber, chapter: prev.chapters, verses: [], selVerse: -1 });
                requestChapter(i);
            }
        }
    }

    function openChapterPicker() {
        var b = bookOf(activePane, pane(activePane).book);
        if (b) { pendingBook = b.bnumber; chapterPicker.visible = true; }
    }

    function toggleSplit() {
        if (!splitMode) {
            // zweite Pane übernimmt Modul und Stelle der ersten
            var p0 = panes[0];
            selectModuleForPane(1, p0.module === "" && modules.length > 0 ? modules[0].file : p0.module,
                                 { book: p0.book, chapter: p0.chapter });
            splitMode = true;
        } else {
            splitMode = false;
        }
    }

    // ---- Inhalt: eine oder zwei Lese-Panen ----
    Row {
        anchors.top: navBar.bottom
        anchors.bottom: parent.bottom
        width: parent.width

        BiblePane {
            id: pane0
            width: root.splitMode ? parent.width / 2 : parent.width
            height: parent.height
            paneIndex: 0
            location: pane(0).bookName !== "" ? pane(0).bookName + " " + pane(0).chapter : ""
            moduleName: pane(0).moduleName
            verses: pane(0).verses
            selVerse: pane(0).selVerse
            bookmarks: root.paneBookmarks(0)
            notes: root.paneNotes(0)
            onVerseTapped: root.onVerseTapped(paneIndex, verseNumber)
            onPaneTapped: root.activePane = paneIndex
        }

        BiblePane {
            id: pane1
            visible: root.splitMode
            width: parent.width / 2
            height: parent.height
            paneIndex: 1
            location: pane(1).bookName !== "" ? pane(1).bookName + " " + pane(1).chapter : ""
            moduleName: pane(1).moduleName
            verses: pane(1).verses
            selVerse: pane(1).selVerse
            bookmarks: root.paneBookmarks(1)
            notes: root.paneNotes(1)
            onVerseTapped: root.onVerseTapped(paneIndex, verseNumber)
            onPaneTapped: root.activePane = paneIndex
        }
    }

    function onVerseTapped(i, verseNumber) {
        activePane = i;
        setPane(i, { selVerse: verseNumber });
        verseMenu.visible = true;
    }

    function verseReference(i, n) {
        var p = panes[i];
        return (p.bookName !== "" ? p.bookName : "?") + " " + p.chapter + "," + n;
    }

    // ---- Vers-Menü (Lesezeichen / Notiz) ----
    Rectangle {
        id: verseMenu
        visible: false
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: navBar.bottom
        anchors.topMargin: 12
        width: 620
        height: verseMenuCol.height + 32
        color: "white"
        border.width: 2
        border.color: "black"
        z: 10

        Column {
            id: verseMenuCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 16
            spacing: 14

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: root.verseReference(root.activePane, pane(root.activePane).selVerse)
                font.pointSize: 22
                font.bold: true
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12
                Rectangle {
                    width: 170; height: 52; border.width: 1; border.color: "#999999"
                    Text { anchors.centerIn: parent; text: root.isBookmarked(root.activePane, pane(root.activePane).selVerse) ? "Lesez. entfernen" : "Lesezeichen"; font.pointSize: 16 }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            var p = pane(root.activePane), n = p.selVerse;
                            if (root.isBookmarked(root.activePane, n)) {
                                send(reqRemoveBookmark, { book: p.book, chapter: p.chapter, verse: n });
                            } else {
                                send(reqAddBookmark, { book: p.book, chapter: p.chapter, verse: n, label: root.verseReference(root.activePane, n) });
                            }
                            verseMenu.visible = false;
                        }
                    }
                }
                Rectangle {
                    width: 170; height: 52; border.width: 1; border.color: "#999999"
                    Text { anchors.centerIn: parent; text: "Notiz"; font.pointSize: 16 }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            var p = pane(root.activePane);
                            noteTarget = { book: p.book, chapter: p.chapter, verse: p.selVerse };
                            noteInput.text = "";
                            noteEditor.visible = true;
                            verseMenu.visible = false;
                            noteInput.focus = true;
                        }
                    }
                }
                Rectangle {
                    width: 170; height: 52; border.width: 1; border.color: "#999999"
                    Text { anchors.centerIn: parent; text: "Schließen"; font.pointSize: 16 }
                    MouseArea { anchors.fill: parent; onClicked: verseMenu.visible = false }
                }
            }
        }
    }

    // ---- Notiz-Editor ----
    Rectangle {
        id: noteEditor
        visible: false
        anchors.fill: parent
        color: "#ccffffff"
        z: 20

        MouseArea { anchors.fill: parent; onClicked: noteEditor.visible = false }

        Rectangle {
            width: 900
            height: 560
            anchors.centerIn: parent
            color: "white"
            border.width: 2
            border.color: "black"

            Column {
                anchors.fill: parent
                anchors.margins: 28
                spacing: 18

                Text {
                    text: "Notiz zu " + (noteTarget ? root.verseReference(root.activePane, noteTarget.verse) : "")
                    font.pointSize: 24
                    font.bold: true
                }
                Rectangle {
                    width: parent.width
                    height: 320
                    border.width: 1
                    border.color: "#999999"
                    TextInput {
                        id: noteInput
                        anchors.fill: parent
                        anchors.margins: 10
                        wrapMode: TextInput.Wrap
                        font.pointSize: 21
                    }
                }
                Row {
                    spacing: 14
                    Rectangle {
                        width: 180; height: 56; border.width: 1; border.color: "#999999"
                        Text { anchors.centerIn: parent; text: "Speichern"; font.pointSize: 18 }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                var p = pane(root.activePane), t = noteTarget;
                                if (t && noteInput.text.length > 0) {
                                    send(reqAddNote, { book: t.book, chapter: t.chapter, verse: t.verse, text: noteInput.text });
                                }
                                noteEditor.visible = false;
                            }
                        }
                    }
                    Rectangle {
                        width: 180; height: 56; border.width: 1; border.color: "#999999"
                        Text { anchors.centerIn: parent; text: "Abbrechen"; font.pointSize: 18 }
                        MouseArea { anchors.fill: parent; onClicked: noteEditor.visible = false }
                    }
                }
            }
        }
    }

    // ---- Übersetzungswahl ----
    Rectangle {
        id: modulePicker
        visible: false
        anchors.fill: parent
        color: "#ccffffff"
        z: 15

        MouseArea { anchors.fill: parent; onClicked: modulePicker.visible = false }

        Rectangle {
            width: 760; height: Math.min(900, moduleList.contentHeight + 130)
            anchors.centerIn: parent
            color: "white"; border.width: 2; border.color: "black"

            Column {
                anchors.fill: parent; anchors.margins: 24; spacing: 14
                Text { text: "Übersetzung wählen"; font.pointSize: 24; font.bold: true }
                ListView {
                    id: moduleList
                    width: parent.width
                    height: parent.height - 110
                    clip: true
                    model: root.modules
                    delegate: Rectangle {
                        width: moduleList.width; height: 84; color: "white"
                        border.width: 1; border.color: "#dddddd"
                        Column {
                            anchors.left: parent.left; anchors.leftMargin: 14; anchors.verticalCenter: parent.verticalCenter
                            Text { text: modelData.name; font.pointSize: 20; font.bold: true }
                            Text { text: modelData.identifier + (modelData.language !== "" ? " · " + modelData.language : "") + " · " + modelData.books + " Bücher"; font.pointSize: 15; color: "#666666" }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                root.selectModuleForPane(root.activePane, modelData.file, null);
                                modulePicker.visible = false;
                            }
                        }
                    }
                }
                Text {
                    visible: root.modules.length === 0
                    text: "Keine Bibelmodule gefunden. Bitte XML-Dateien (Zefania-XML) in den modules/-Ordner der App kopieren."
                    wrapMode: Text.Wrap; width: parent.width; font.pointSize: 17; color: "#aa3333"
                }
            }
        }
    }

    // ---- Buchauswahl ----
    Rectangle {
        id: bookPicker
        visible: false
        anchors.fill: parent
        color: "#ccffffff"
        z: 15

        MouseArea { anchors.fill: parent; onClicked: bookPicker.visible = false }

        Rectangle {
            width: 1000; height: parent.height - 160
            anchors.centerIn: parent
            color: "white"; border.width: 2; border.color: "black"

            Column {
                anchors.fill: parent; anchors.margins: 24; spacing: 14
                Text { text: "Buch wählen"; font.pointSize: 24; font.bold: true }
                GridView {
                    id: bookGrid
                    width: parent.width
                    height: parent.height - 80
                    clip: true
                    cellWidth: width / 4
                    cellHeight: 76
                    model: pane(root.activePane).books
                    delegate: Rectangle {
                        width: bookGrid.cellWidth - 10; height: bookGrid.cellHeight - 10
                        border.width: 1; border.color: "#bbbbbb"
                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 12
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            text: modelData.bname
                            font.pointSize: 17
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                root.pendingBook = modelData.bnumber;
                                bookPicker.visible = false;
                                chapterPicker.visible = true;
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- Kapitelauswahl ----
    Rectangle {
        id: chapterPicker
        visible: false
        anchors.fill: parent
        color: "#ccffffff"
        z: 15

        MouseArea { anchors.fill: parent; onClicked: chapterPicker.visible = false }

        Rectangle {
            width: 1000; height: parent.height - 160
            anchors.centerIn: parent
            color: "white"; border.width: 2; border.color: "black"

            Column {
                anchors.fill: parent; anchors.margins: 24; spacing: 14
                Text {
                    text: "Kapitel wählen" + (bookOf(root.activePane, root.pendingBook) ? " – " + bookOf(root.activePane, root.pendingBook).bname : "")
                    font.pointSize: 24; font.bold: true
                }
                GridView {
                    id: chapterGrid
                    width: parent.width
                    height: parent.height - 80
                    clip: true
                    cellWidth: width / 8
                    cellHeight: 76
                    model: chapterModel()
                    delegate: Rectangle {
                        width: chapterGrid.cellWidth - 10; height: chapterGrid.cellHeight - 10
                        border.width: 1; border.color: "#bbbbbb"
                        Text { anchors.centerIn: parent; text: modelData; font.pointSize: 20 }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                var i = root.activePane;
                                root.setPane(i, { book: root.pendingBook, chapter: modelData, verses: [], selVerse: -1 });
                                root.requestChapter(i);
                                chapterPicker.visible = false;
                            }
                        }
                    }
                }
            }
        }
    }

    function chapterModel() {
        var b = bookOf(activePane, pendingBook);
        var arr = [];
        if (b) {
            for (var c = 1; c <= b.chapters; ++c) arr.push(c);
        }
        return arr;
    }

    // ---- Lesezeichen ----
    Rectangle {
        id: bookmarkPanel
        visible: false
        anchors.fill: parent
        color: "#ccffffff"
        z: 15

        MouseArea { anchors.fill: parent; onClicked: bookmarkPanel.visible = false }

        Rectangle {
            width: 900; height: parent.height - 160
            anchors.centerIn: parent
            color: "white"; border.width: 2; border.color: "black"

            Column {
                anchors.fill: parent; anchors.margins: 24; spacing: 14
                Text { text: "Lesezeichen"; font.pointSize: 24; font.bold: true }
                ListView {
                    width: parent.width; height: parent.height - 80; clip: true
                    model: root.bookmarks
                    delegate: Rectangle {
                        width: parent.width; height: 92; border.width: 1; border.color: "#dddddd"
                        Row {
                            anchors.fill: parent; anchors.margins: 12; spacing: 14
                            Column {
                                width: parent.width - 140
                                anchors.verticalCenter: parent.verticalCenter
                                Text { text: modelData.label; font.pointSize: 19; font.bold: true }
                                Text { text: modelData.bookName + " " + modelData.chapter + "," + modelData.verse; font.pointSize: 15; color: "#666666" }
                            }
                            Rectangle {
                                width: 110; height: 56; border.width: 1; border.color: "#999999"
                                anchors.verticalCenter: parent.verticalCenter
                                Text { anchors.centerIn: parent; text: "Entfernen"; font.pointSize: 14 }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: {
                                        mouse.accepted = true;
                                        root.send(reqRemoveBookmark, { book: modelData.book, chapter: modelData.chapter, verse: modelData.verse });
                                    }
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            propagateComposedEvents: true
                            onClicked: {
                                root.navigateCurrent(root.activePane, modelData.book, modelData.chapter);
                                bookmarkPanel.visible = false;
                            }
                        }
                    }
                }
                Text { visible: root.bookmarks.length === 0; text: "Noch keine Lesezeichen. Tippe auf einen Vers und wähle „Lesezeichen“."; font.pointSize: 17; color: "#888888" }
            }
        }
    }

    // ---- Notizen ----
    Rectangle {
        id: notesPanel
        visible: false
        anchors.fill: parent
        color: "#ccffffff"
        z: 15

        MouseArea { anchors.fill: parent; onClicked: notesPanel.visible = false }

        Rectangle {
            width: 900; height: parent.height - 160
            anchors.centerIn: parent
            color: "white"; border.width: 2; border.color: "black"

            Column {
                anchors.fill: parent; anchors.margins: 24; spacing: 14
                Text { text: "Notizen"; font.pointSize: 24; font.bold: true }
                ListView {
                    width: parent.width; height: parent.height - 80; clip: true
                    model: root.notes
                    delegate: Rectangle {
                        width: parent.width; height: Math.max(92, noteText.height + 40); border.width: 1; border.color: "#dddddd"
                        Row {
                            anchors.fill: parent; anchors.margins: 12; spacing: 14
                            Column {
                                width: parent.width - 140
                                anchors.verticalCenter: parent.verticalCenter
                                Text { text: modelData.bookName + " " + modelData.chapter + "," + modelData.verse; font.pointSize: 16; font.bold: true; color: "#555555" }
                                Text {
                                    id: noteText
                                    width: parent.width
                                    wrapMode: Text.Wrap
                                    text: modelData.text
                                    font.pointSize: 18
                                }
                            }
                            Rectangle {
                                width: 110; height: 56; border.width: 1; border.color: "#999999"
                                anchors.verticalCenter: parent.verticalCenter
                                Text { anchors.centerIn: parent; text: "Löschen"; font.pointSize: 14 }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: {
                                        mouse.accepted = true;
                                        root.send(reqRemoveNote, { id: modelData.id });
                                    }
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            propagateComposedEvents: true
                            onClicked: {
                                root.navigateCurrent(root.activePane, modelData.book, modelData.chapter);
                                notesPanel.visible = false;
                            }
                        }
                    }
                }
                Text { visible: root.notes.length === 0; text: "Noch keine Notizen. Tippe auf einen Vers und wähle „Notiz“."; font.pointSize: 17; color: "#888888" }
            }
        }
    }

    // ---- Suche ----
    Rectangle {
        id: searchPanel
        visible: false
        anchors.fill: parent
        color: "#ccffffff"
        z: 15

        MouseArea { anchors.fill: parent; onClicked: searchPanel.visible = false }

        Rectangle {
            width: 1000; height: parent.height - 160
            anchors.centerIn: parent
            color: "white"; border.width: 2; border.color: "black"

            Column {
                anchors.fill: parent; anchors.margins: 24; spacing: 14
                Text { text: "Suche in " + (pane(root.activePane).moduleName !== "" ? pane(root.activePane).moduleName : "aktuellem Modul"); font.pointSize: 24; font.bold: true }
                Rectangle {
                    width: parent.width; height: 56; border.width: 1; border.color: "#999999"
                    TextInput {
                        id: searchInput
                        anchors.fill: parent; anchors.margins: 10
                        font.pointSize: 20
                        text: root.searchQuery
                        onTextChanged: root.searchQuery = text
                        onAccepted: {
                            send(reqSearch, { module: pane(root.activePane).module, query: text, limit: 100 });
                        }
                    }
                }
                ListView {
                    width: parent.width; height: parent.height - 190; clip: true
                    model: root.searchResults
                    delegate: Rectangle {
                        width: parent.width; height: resultText.height + 36; border.width: 1; border.color: "#dddddd"
                        Column {
                            anchors.left: parent.left; anchors.leftMargin: 14; anchors.right: parent.right; anchors.rightMargin: 14
                            anchors.verticalCenter: parent.verticalCenter
                            Text { text: modelData.bookName + " " + modelData.chapter + "," + modelData.verse; font.pointSize: 15; font.bold: true; color: "#555555" }
                            Text {
                                id: resultText
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: modelData.text
                                font.pointSize: 18
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                root.navigateTo(root.activePane, pane(root.activePane).module, modelData.book, modelData.chapter);
                                searchPanel.visible = false;
                            }
                        }
                    }
                }
                Text {
                    visible: root.searchResults.length > 0
                    text: root.searchResults.length + " Treffer" + (root.searchTruncated ? " (abgeschnitten)" : "")
                    font.pointSize: 15; color: "#666666"
                }
                Text { visible: root.searchResults.length === 0 && root.searchQuery !== ""; text: "Keine Treffer."; font.pointSize: 17; color: "#888888" }
            }
        }
    }

    // ---- Statusanzeige ----
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 24
        width: statusText.width + 40
        height: 52
        color: "#eeeeee"
        border.width: 1
        border.color: "#999999"
        visible: statusMessage !== ""
        z: 30
        Text {
            id: statusText
            anchors.centerIn: parent
            text: root.statusMessage
            font.pointSize: 16
        }
    }

    Timer {
        id: statusTimer
        interval: 4000
        onTriggered: root.statusMessage = ""
    }
}

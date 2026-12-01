import QtQuick 2.5

// Eine Lese-Pane der Bibel-App: zeigt ein Kapitel mit Versnummern an.
// Wird im normalen Modus einmal (volle Breite) und im Splitscreen zweimal
// (je halbe Breite) verwendet.
Rectangle {
    id: pane

    property int paneIndex: 0
    property string location: ""      // z.B. "1. Mose 1"
    property string moduleName: ""    // z.B. "Lutherbibel 1912"
    property var verses: []           // [{n, t}, ...]
    property int selVerse: -1         // im Vers-Menü ausgewählter Vers
    property var bookmarks: []        // Referenzen der Lesezeichen (für Markierung)
    property var notes: []            // Referenzen der Notizen (für Markierung)

    signal verseTapped(int paneIndex, int verseNumber)
    signal paneTapped(int paneIndex)

    color: "white"
    border.width: paneIndex === 1 ? 1 : 0
    border.color: "#bbbbbb"

    function isBookmarked(n) {
        for (var i = 0; i < bookmarks.length; ++i) {
            if (bookmarks[i].verse === n) return true
        }
        return false
    }

    function hasNote(n) {
        for (var i = 0; i < notes.length; ++i) {
            if (notes[i].verse === n) return true
        }
        return false
    }

    // Klick auf die Pane (nicht auf einen Vers) macht sie zur aktiven Pane
    MouseArea {
        anchors.fill: parent
        onPressed: pane.paneTapped(pane.paneIndex)
    }

    Column {
        anchors.fill: parent

        Rectangle {
            width: parent.width
            height: 64
            color: "#eeeeee"

            Text {
                anchors.centerIn: parent
                text: pane.location + (pane.moduleName !== "" ? "  ·  " + pane.moduleName : "")
                font.pointSize: 20
                font.bold: true
                elide: Text.ElideRight
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
            }
        }

        Flickable {
            id: flick
            width: parent.width
            height: parent.height - 64
            contentWidth: width
            contentHeight: versesColumn.height
            clip: true

            Column {
                id: versesColumn
                width: parent.width
                spacing: 2

                Repeater {
                    model: pane.verses

                    delegate: Rectangle {
                        width: versesColumn.width
                        height: verseRow.height + 16
                        color: modelData.n === pane.selVerse ? "#dddddd" : "white"

                        Row {
                            id: verseRow
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 16
                            anchors.rightMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 10

                            Text {
                                width: 44
                                horizontalAlignment: Text.AlignRight
                                text: modelData.n
                                font.pointSize: 17
                                font.bold: pane.isBookmarked(modelData.n) || pane.hasNote(modelData.n)
                                color: "#666666"
                            }

                            Text {
                                width: parent.width - 54
                                wrapMode: Text.Wrap
                                text: modelData.t
                                font.pointSize: 21
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: pane.verseTapped(pane.paneIndex, modelData.n)
                        }
                    }
                }

                Text {
                    visible: pane.verses.length === 0
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: "Kein Text geladen"
                    font.pointSize: 22
                    color: "#888888"
                    anchors.horizontalCenter: parent.horizontalCenter
                }
            }
        }
    }
}

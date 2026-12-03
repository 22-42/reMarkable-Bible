# reMarkable-Bible App (`src/`)

Vollständige [AppLoad](https://github.com/asivery/rm-appload)-Bibel-App für reMarkable
Paper Tablets: **QML-Frontend + C++-Backend** (reines C++17, nur POSIX-Sockets, kein Qt
im Backend — siehe `AI-Example/` für die Protokoll-Grundlagen).

## Funktionen

- **Zefania-XML-Bibelmodule laden**: alle `*.xml`-Dateien im `modules/`-Ordner der App
  (`/home/root/xovi/exthome/appload/remarkable-bible/modules/` auf dem Tablet) werden
  beim Start automatisch erkannt (Format: <https://github.com/biblenerd/Zefania-XML-Preservation>)
- **Bibeltext anzeigen**: Kapitel-Ansicht mit Versnummern
- **Buch und Vers auswählen**: Buch-Raster -> Kapitel-Raster -> Vers antippen,
  dazu Vor/Zurück-Kapitel und Sprung über Lesezeichen/Suche direkt zum Vers
- **Übersetzung auswählen**: pro Lese-Pane unabhängig (im Splitscreen zwei Übersetzungen)
- **Lesezeichen setzen**: Vers antippen -> „Lesezeichen“; Liste mit Sprungfunktion
- **Notizen machen**: Vers antippen -> „Notiz“; Notiz-Editor, Liste mit Sprungfunktion
- **Splitscreen**: „2 Fenster“ teilt den Bildschirm in zwei unabhängige Lese-Panes
- **Volltextsuche** im aktuell geladenen Modul
- Persistenz von Lesezeichen/Notizen in `bible-data.json` im App-Verzeichnis —
  übersetzungsübergreifend, keyed nach `bnumber`/Kapitel/Vers (66-Buch- und
  NT-only-Module mit bnumber 40-66 werden unterstützt); alte Dateien mit
  Modul-Feld werden abwärtskompatibel eingelesen

## Verzeichnislayout

```
src/
|-> manifest.json            # App-Metadaten (id "remarkable-bible")
|-> icon.png.b64             # Launcher-Icon (base64; build scripts dekodieren es)
|-> application.qrc          # QML-Dateien
|-> ui/
|   |-> main.qml             # Root: Toolbar, Navigation, Overlays, Zustand
|   |-> BiblePane.qml        # eine Lese-Pane (Kapitelanzeige)
|-> modules/
|   |-> LUT1912-excerpt.xml  # Demo-Modul (public domain, Luther 1912 Auszug)
|-> backend/
|   |-> Makefile             # native / armv7 / aarch64 Builds -> ./entry
|   |-> src/
|   |   |-> protocol.h, appload_client.*   # AppLoad-Protokoll (aus AI-Example)
|   |   |-> json.h             # minimaler JSON-Parser/Serializer
|   |   |-> xml.h              # minimaler XML-Parser (Zefania-XML)
|   |   |-> zefania.*          # Modul-Modell + Loader
|   |   |-> store.*            # Lesezeichen/Notizen (JSON-Datei)
|   |   |-> bible_backend.*    # Nachrichten-Handler
|   |   |-> main.cpp
|-> build-pc.sh / build-rm.sh / build-rmpp.sh   # -> output/, output-rm/, output-rmpp/
|-> tests/protocol_test.py   # spielt den AppLoad-Koordinator und testet das Backend
```

## Bauen

```bash
./build-pc.sh     # PC-Emulator (nativ)          -> ./output
./build-rm.sh     # reMarkable 1/2 (armv7)       -> ./output-rm
./build-rmpp.sh   # reMarkable Paper Pro (aarch64) -> ./output-rmpp
```

Auf das Tablet kopieren:

```bash
scp -r output-rmpp/ root@<tablet-ip>:/home/root/xovi/exthome/appload/remarkable-bible/
```

Weitere Bibelübersetzungen als Zefania-XML (z.B. von
[SourceForge Zefania XML Bibles](https://sourceforge.net/projects/zefania-sharp/files/Bibles/))
als `*.xml` in den `modules/`-Ordner der App auf dem Tablet kopieren.

## Testen

```bash
make -C backend all
python3 tests/protocol_test.py --binary backend/entry     # nativ
python3 tests/protocol_test.py --binary backend/entry --qemu qemu-aarch64   # rMPP-Binary via qemu
```

Der Test startet das Backend mit einem temporären `BIBLE_MODULES_DIR`/`BIBLE_DATA_FILE`
und prüft Modul-Liste, Buchliste, Kapitel, Vers, Suche, Lesezeichen, Notizen,
Persistenz und sauberes Herunterfahren.

## Protokoll (QML <-> Backend)

Alle Payloads sind JSON. Typen siehe `backend/src/bible_backend.h`:

| Typ | Richtung | Payload | Antwort |
|-----|----------|---------|---------|
| 1 | -> backend | `{}` | 101 Modul-Liste |
| 2 | -> backend | `{"module":"LUT1912.xml"}` | 102 Buchliste + 108 Status |
| 3 | -> backend | `{"module","book","chapter"}` | 103 Kapitel mit Versen |
| 4 | -> backend | `{"module","book","chapter","verse"}` | 104 einzelner Vers |
| 5 | -> backend | `{"module","query","limit"}` | 105 Suchergebnisse |
| 6/7/8 | -> backend | Lesezeichen add/remove/list | 106 Lesezeichen-Liste |
| 9/10/11 | -> backend | Notiz add/remove/list | 107 Notiz-Liste |
| 100-108 | backend -> | Antworten | siehe `bible_backend.h` |

Umgebungsvariablen des Backends: `BIBLE_MODULES_DIR` (Default `modules`),
`BIBLE_DATA_FILE` (Default `bible-data.json`), `APPLOAD_LOG_FILE` (Default `backend.log`).

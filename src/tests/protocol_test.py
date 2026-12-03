#!/usr/bin/env python3
"""Protocol test for the reMarkable-Bible AppLoad C++ backend.

Plays the role of the AppLoad coordinator (mirrors src/management.cpp and
src/protocol.h of https://github.com/asivery/rm-appload):

  * creates an AF_UNIX / SOCK_SEQPACKET listening socket,
  * starts the backend binary with the socket path as argv[1]
    (optionally wrapped in qemu, e.g. --qemu qemu-aarch64, to test the
    aarch64/rMPP binary on an x86_64 machine),
  * checks the whole bible message exchange: module list, module select,
    book list, chapter, verse, search, bookmarks, notes, persistence,
    error handling, and clean shutdown on socket close.

The backend is pointed at the demo module in ../modules via BIBLE_MODULES_DIR
and at a temporary data file via BIBLE_DATA_FILE.

Usage:
    python3 tests/protocol_test.py --binary backend/entry
    python3 tests/protocol_test.py --binary backend/entry --qemu qemu-aarch64
"""

import argparse
import json
import os
import socket
import struct
import subprocess
import sys
import tempfile

MSG_SYSTEM_TERMINATE = 0xFFFFFFFF
MSG_SYSTEM_NEW_COORDINATOR = 0xFFFFFFFE
MSG_SYSTEM_LOST_COORDINATOR = 0xFFFFFFFD

# bible message types (see backend/src/bible_backend.h)
REQ_LIST_MODULES, REQ_SELECT_MODULE, REQ_CHAPTER, REQ_VERSE, REQ_SEARCH = 1, 2, 3, 4, 5
REQ_ADD_BOOKMARK, REQ_REMOVE_BOOKMARK, REQ_LIST_BOOKMARKS = 6, 7, 8
REQ_ADD_NOTE, REQ_REMOVE_NOTE, REQ_LIST_NOTES = 9, 10, 11
MSG_WELCOME, MSG_MODULE_LIST, MSG_BOOK_LIST, MSG_CHAPTER, MSG_VERSE = 100, 101, 102, 103, 104
MSG_SEARCH_RESULTS, MSG_BOOKMARKS, MSG_NOTES, MSG_STATUS = 105, 106, 107, 108


def check(cond, what):
    if not cond:
        print(f"FAIL: {what}")
        sys.exit(1)
    print(f"ok: {what}")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--binary", required=True, help="path to the backend binary (entry)")
    ap.add_argument("--qemu", default="", help="qemu wrapper for foreign-arch binaries, e.g. qemu-aarch64")
    ap.add_argument("--socket", default=None, help="socket path (default: temp dir)")
    ap.add_argument("--modules", default=None, help="modules dir (default: ../modules next to this test)")
    args = ap.parse_args()

    binary = os.path.abspath(args.binary)
    check(os.path.isfile(binary), f"binary exists: {binary}")

    here = os.path.dirname(os.path.abspath(__file__))
    demo_modules = os.path.abspath(args.modules or os.path.join(here, "..", "modules"))
    check(os.path.isdir(demo_modules), f"modules dir exists: {demo_modules}")

    tmpdir = tempfile.mkdtemp(prefix="bible-test-")
    # gestagtes Modulverzeichnis: Demo-Modul + Fixture im Stil von Schlachter 1951
    # (BIBLEBOOK ohne bname/bsname, VERS mit DIV/NOTE-Annotation)
    import shutil
    modules_dir = os.path.join(tmpdir, "modules")
    os.mkdir(modules_dir)
    shutil.copy(os.path.join(demo_modules, "LUT1912-excerpt.xml"), modules_dir)
    shutil.copy(os.path.join(here, "fixtures", "mini-noname.xml"), modules_dir)
    shutil.copy(os.path.join(here, "fixtures", "nt-only.xml"), modules_dir)
    data_file = os.path.join(tmpdir, "bible-data.json")
    log_file = os.path.join(tmpdir, "backend.log")
    sock_path = args.socket or os.path.join(tmpdir, "test.sock")
    if os.path.exists(sock_path):
        os.unlink(sock_path)

    srv = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    srv.bind(sock_path)
    srv.listen(1)

    env = dict(os.environ)
    env["BIBLE_MODULES_DIR"] = modules_dir
    env["BIBLE_DATA_FILE"] = data_file
    env["APPLOAD_LOG_FILE"] = log_file

    cmd = ([args.qemu] if args.qemu else []) + [binary, sock_path]
    print("starting backend:", " ".join(cmd))
    # backend stdout/stderr go to a file (not a PIPE) so chatty logging can never
    # block the backend on a full pipe
    errfile = tempfile.NamedTemporaryFile(prefix="bible-backend-", suffix=".log", delete=False)
    proc = subprocess.Popen(cmd, stdout=errfile, stderr=errfile, env=env)

    conn, _ = srv.accept()
    print("backend connected to the coordinator socket")

    def send_msg(msg_type, payload=b""):
        # like sendMessageTo() in src/management.cpp of rm-appload: the payload
        # packet is ALWAYS sent, even when empty (a zero-length send on
        # SOCK_SEQPACKET enqueues an empty packet that recv() reports as 0)
        if isinstance(payload, str):
            payload = payload.encode("utf-8")
        conn.send(struct.pack("<II", msg_type, len(payload)))
        conn.send(payload)

    def send_json(msg_type, obj):
        send_msg(msg_type, json.dumps(obj))

    def recv_msg():
        hdr = conn.recv(8)
        assert len(hdr) == 8, f"bad header packet: {hdr!r}"
        msg_type, length = struct.unpack("<II", hdr)
        if length == 0:
            return msg_type, b""
        data = conn.recv(length)
        assert len(data) == length, f"short payload: {len(data)} != {length}"
        return msg_type, data

    def recv_json():
        t, d = recv_msg()
        return t, json.loads(d.decode("utf-8")) if d else {}

    # 1) a frontend connects -> NEW_COORDINATOR -> WELCOME (100) + MODULE_LIST (101)
    send_msg(MSG_SYSTEM_NEW_COORDINATOR, b"1")
    t, d = recv_json()
    check(t == MSG_WELCOME and d.get("app") == "remarkable-bible", f"NEW_COORDINATOR -> welcome (type {t})")
    t, d = recv_json()
    check(t == MSG_MODULE_LIST, f"NEW_COORDINATOR -> module list (type {t})")
    files = [m["file"] for m in d["modules"]]
    check("LUT1912-excerpt.xml" in files, f"demo module listed: {files}")
    demo = next(m for m in d["modules"] if m["file"] == "LUT1912-excerpt.xml")
    check(demo["identifier"] == "LUT1912" and demo["language"] == "DEU" and demo["books"] == 2,
          f"module metadata parsed: {demo}")

    # 2) explicit module list request (empty payload is valid)
    send_msg(REQ_LIST_MODULES)
    t, d = recv_json()
    check(t == MSG_MODULE_LIST and len(d["modules"]) >= 1, "REQ_LIST_MODULES (empty payload) -> MODULE_LIST")

    # 3) select module -> BOOK_LIST (102) + STATUS ok (108)
    send_json(REQ_SELECT_MODULE, {"module": "LUT1912-excerpt.xml"})
    t, d = recv_json()
    check(t == MSG_BOOK_LIST and d["module"] == "LUT1912-excerpt.xml", f"SELECT_MODULE -> BOOK_LIST (type {t})")
    books = {b["bnumber"]: b for b in d["books"]}
    check(set(books) == {1, 19}, f"books of demo module: {sorted(books)}")
    check(books[1]["bname"] == "1. Mose" and books[1]["chapters"] == 1, f"book 1 metadata: {books[1]}")
    t, d = recv_json()
    check(t == MSG_STATUS and d["level"] == "ok", f"STATUS ok after select (type {t}: {d})")

    # 4) chapter -> CHAPTER (103) with 10 verses of 1. Mose 1
    send_json(REQ_CHAPTER, {"book": 1, "chapter": 1})
    t, d = recv_json()
    check(t == MSG_CHAPTER and d["bookName"] == "1. Mose" and d["chapter"] == 1, f"REQ_CHAPTER -> CHAPTER (type {t})")
    check(len(d["verses"]) == 10 and d["verses"][0]["n"] == 1 and
          "Am Anfang schuf Gott" in d["verses"][0]["t"], f"chapter verses parsed: {d['verses'][0]}")

    # 5) single verse -> VERSE (104)
    send_json(REQ_VERSE, {"book": 19, "chapter": 23, "verse": 1})
    t, d = recv_json()
    check(t == MSG_VERSE and d["bookName"] == "Psalm" and "HERR ist mein Hirte" in d["text"],
          f"REQ_VERSE -> VERSE (type {t}: {d.get('text', '')[:40]!r})")

    # 6) zu hohes Kapitel wird auf das letzte vorhandene geclampt (kein Fehler),
    #    unbekanntes Buch bleibt ein STATUS error
    send_json(REQ_CHAPTER, {"book": 1, "chapter": 99})
    t, d = recv_json()
    check(t == MSG_CHAPTER and d["chapter"] == 1 and len(d["verses"]) == 10,
          f"chapter 99 -> geclampt auf 1 (type {t}, chapter {d.get('chapter')})")
    send_json(REQ_CHAPTER, {"book": 99, "chapter": 1})
    t, d = recv_json()
    check(t == MSG_STATUS and d["level"] == "error", f"unbekanntes Buch -> STATUS error (type {t})")

    # 7) search -> SEARCH_RESULTS (105)
    send_json(REQ_SEARCH, {"query": "hirte"})
    t, d = recv_json()
    check(t == MSG_SEARCH_RESULTS and d["count"] == 1 and
          d["results"][0]["book"] == 19 and d["results"][0]["chapter"] == 23,
          f"search 'hirte' -> 1 hit in Psalm 23 (type {t})")

    # 8) bookmarks: add -> BOOKMARKS (106), list, remove
    #    übersetzungsübergreifend: kein Modul in der Identität, bnumber-basiert
    send_json(REQ_ADD_BOOKMARK, {"book": 19, "chapter": 23, "verse": 1, "label": "Lieblingsvers"})
    t, d = recv_json()
    check(t == MSG_BOOKMARKS and len(d["bookmarks"]) == 1 and
          d["bookmarks"][0]["label"] == "Lieblingsvers" and d["bookmarks"][0]["bookName"] == "Psalm" and
          "module" not in d["bookmarks"][0],
          f"ADD_BOOKMARK -> BOOKMARKS, ohne Modul-Feld (type {t})")
    check(os.path.isfile(data_file), "data file written after bookmark add")
    # 8b) Lesezeichen überlebt Übersetzungswechsel (anderes Modul auswählen)
    send_json(REQ_SELECT_MODULE, {"module": "mini-noname.xml"})
    recv_json(); recv_json()  # BOOK_LIST + STATUS
    send_msg(REQ_LIST_BOOKMARKS)
    t, d = recv_json()
    check(t == MSG_BOOKMARKS and len(d["bookmarks"]) == 1 and d["bookmarks"][0]["book"] == 19,
          "Lesezeichen ist übersetzungsübergreifend sichtbar")
    # 8c) Buchname per kanonischer Tabelle, wenn Modul keinen Namen liefert
    send_json(REQ_ADD_BOOKMARK, {"book": 43, "chapter": 1, "verse": 1})
    t, d = recv_json()
    check(len(d["bookmarks"]) == 2 and d["bookmarks"][1]["bookName"] == "Johannes",
          f"Buchname via Fallback-Tabelle: {d['bookmarks'][1].get('bookName')}")
    send_json(REQ_SELECT_MODULE, {"module": "LUT1912-excerpt.xml"})
    recv_json(); recv_json()
    send_msg(REQ_LIST_BOOKMARKS)
    t, d = recv_json()
    check(t == MSG_BOOKMARKS and len(d["bookmarks"]) == 2, "LIST_BOOKMARKS -> 2 bookmarks")
    send_json(REQ_REMOVE_BOOKMARK, {"book": 19, "chapter": 23, "verse": 1})
    t, d = recv_json()
    check(t == MSG_BOOKMARKS and len(d["bookmarks"]) == 1 and d["bookmarks"][0]["book"] == 43,
          "REMOVE_BOOKMARK entfernt nur die gewählte Stelle")
    send_json(REQ_REMOVE_BOOKMARK, {"book": 43, "chapter": 1, "verse": 1})
    t, d = recv_json()
    check(t == MSG_BOOKMARKS and len(d["bookmarks"]) == 0, "REMOVE_BOOKMARK -> empty list")

    # 9) notes: add -> NOTES (107), list all, list filtered, remove by id
    send_json(REQ_ADD_NOTE, {"book": 1, "chapter": 1, "verse": 1, "text": "Wichtig für die Predigt"})
    t, d = recv_json()
    check(t == MSG_NOTES and len(d["notes"]) == 1 and d["notes"][0]["id"] == 1 and
          d["notes"][0]["bookName"] == "1. Mose", f"ADD_NOTE -> NOTES (type {t})")
    note_id = d["notes"][0]["id"]
    send_msg(REQ_LIST_NOTES)  # no filter -> all notes
    t, d = recv_json()
    check(t == MSG_NOTES and len(d["notes"]) == 1, "LIST_NOTES (all) -> 1 note")
    send_json(REQ_LIST_NOTES, {"book": 19, "chapter": 23, "verse": 1})
    t, d = recv_json()
    check(t == MSG_NOTES and len(d["notes"]) == 0, "LIST_NOTES (filtered) -> 0 notes")
    send_json(REQ_REMOVE_NOTE, {"id": note_id})
    t, d = recv_json()
    check(t == MSG_NOTES and len(d["notes"]) == 0, "REMOVE_NOTE -> empty list")

    # 10) persistence: the data file contains valid JSON with the expected keys
    with open(data_file, encoding="utf-8") as f:
        persisted = json.load(f)
    check("bookmarks" in persisted and "notes" in persisted, f"data file structure: {sorted(persisted)}")

    # 11) unknown message type must not kill the backend
    send_msg(99, b"xyz")
    t, d = recv_json()
    check(t == MSG_STATUS and d["level"] == "error", f"unknown type -> STATUS error (type {t})")
    send_json(REQ_CHAPTER, {"book": 19, "chapter": 23})
    t, d = recv_json()
    check(t == MSG_CHAPTER and len(d["verses"]) == 6, "backend still responsive after unknown type")

    # 11b) Modul ohne bname/bsname (Stil Schlachter 1951): kanonische Buchnamen
    #      als Fallback; Noten-Markup darf nicht im Verstext landen
    send_json(REQ_SELECT_MODULE, {"module": "mini-noname.xml"})
    t, d = recv_json()
    check(t == MSG_BOOK_LIST, f"SELECT mini-noname -> BOOK_LIST (type {t})")
    names = {b["bnumber"]: b["bname"] for b in d["books"]}
    check(names.get(1) == "1. Mose" and names.get(43) == "Johannes",
          f"kanonische Buchnamen als Fallback: {names}")
    t, d = recv_json()  # STATUS ok nach SELECT_MODULE
    send_json(REQ_CHAPTER, {"module": "mini-noname.xml", "book": 1, "chapter": 1})
    t, d = recv_json()
    v2 = next(v for v in d["verses"] if v["n"] == 2)
    check(t == MSG_CHAPTER and "Zahl unsicher" not in v2["t"] and "vierzig" in v2["t"]
          and "Jahre alt" in v2["t"],
          f"NOTE-Text nicht im Vers, Rest korrekt: {v2['t']!r}")
    send_json(REQ_SELECT_MODULE, {"module": "LUT1912-excerpt.xml"})  # zurück fürs Shutdown
    recv_json(); recv_json()

    # 11c) NT-only-Modul (bnumber 1-27) wird kanonisch auf 40-66 normalisiert,
    #      Kapitel wird weich geclampt, Lesezeichen mit Kapitel 0 ist erlaubt
    send_json(REQ_SELECT_MODULE, {"module": "nt-only.xml"})
    t, d = recv_json(); recv_json()  # BOOK_LIST + STATUS
    bn = {b["bnumber"]: b["bname"] for b in d["books"]}
    check(len(bn) == 27 and bn.get(40) == "Matthäus" and bn.get(66) == "Offenbarung",
          f"NT-only bnumber normalisiert auf 40-66: {bn.get(40)}..{bn.get(66)} ({len(bn)} Bücher)")
    send_json(REQ_CHAPTER, {"module": "nt-only.xml", "book": 40, "chapter": 99})
    t, d = recv_json()
    check(t == MSG_CHAPTER and d["chapter"] == 1 and d["bookName"] == "Matthäus",
          f"Kapitel 99 wird auf letztes vorhandene geclampt (chapter={d.get('chapter')})")
    send_json(REQ_ADD_BOOKMARK, {"book": 40, "chapter": 0, "verse": 1})
    t, d = recv_json()
    check(t == MSG_BOOKMARKS and d["bookmarks"] and d["bookmarks"][-1]["bookName"] == "Matthäus"
          and d["bookmarks"][-1]["chapter"] == 0,
          f"Lesezeichen mit Kapitel 0 erlaubt: {d['bookmarks'][-1] if d.get('bookmarks') else None}")
    # gleiches Lesezeichen in einem Modul ohne Kapitel 0 öffnen -> Clamping
    send_json(REQ_SELECT_MODULE, {"module": "mini-noname.xml"})
    recv_json(); recv_json()
    send_json(REQ_CHAPTER, {"module": "mini-noname.xml", "book": 40, "chapter": 0})
    t, d = recv_json()
    check(t == MSG_CHAPTER and d["chapter"] == 1 and d["bookName"] == "Matthäus" and len(d["verses"]) == 1,
          f"cross-translation: Kapitel 0 in mini-noname -> geclampt auf 1 (chapter={d.get('chapter')}, book={d.get('bookName')})")
    send_json(REQ_SELECT_MODULE, {"module": "LUT1912-excerpt.xml"})
    recv_json(); recv_json()

    # 12) closing the socket -> backend delivers TERMINATE to itself and exits 0
    conn.close()
    srv.close()
    rc = proc.wait(timeout=15)
    errfile.close()
    with open(errfile.name, errors="replace") as f:
        err = f.read()
    os.unlink(errfile.name)
    print("--- backend stderr ---")
    print(err)
    print("-----------------------")
    check(rc == 0, f"backend exited cleanly on socket close (exit code {rc})")
    check("TERMINATE" in err, "backend logged the TERMINATE system message")

    if os.path.exists(sock_path):
        os.unlink(sock_path)
    print("ALL BIBLE BACKEND TESTS PASSED")


if __name__ == "__main__":
    main()

"""Compare uninterrupted native save decisions with fresh-process SQLite recovery."""

import json
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile

BIN = Path(sys.argv[1]).resolve()
OPEN = ("spell", "river", "9", "2")
SPEND = ("answer", "river", "spell", "1", "ward", "2")
DECLINE = ("answer", "river", "spell", "1", "-", "-")


def create(path):
    with sqlite3.connect(path) as db:
        db.executescript("""
            CREATE TABLE budget(slots INTEGER NOT NULL CHECK(slots>=0));
            INSERT INTO budget VALUES(2);
            CREATE TABLE live(origin TEXT PRIMARY KEY, spell TEXT, kind INTEGER, caster TEXT,
                              applied INTEGER, expires INTEGER, recipient TEXT);
            INSERT INTO live VALUES('ward','resistance',1,'pine',5,20,'river'),
                                   ('bless','bless',1,'oak',0,60,'river'),
                                   ('other','resistance',0,'river',0,30,'river');
            CREATE TABLE frozen AS SELECT * FROM live WHERE 0;
            CREATE TABLE journal(id TEXT PRIMARY KEY, payload TEXT NOT NULL,
                                 receipt TEXT NOT NULL CHECK(json_valid(receipt)));
            CREATE TABLE pending(singleton INTEGER PRIMARY KEY CHECK(singleton=1),
                                 id TEXT NOT NULL REFERENCES journal(id) DEFERRABLE INITIALLY DEFERRED,
                                 dc INTEGER NOT NULL, seconds INTEGER NOT NULL);
        """)
    return path


def run(path, *request, error=None):
    result = subprocess.run([BIN, path, *request], capture_output=True, text=True, timeout=10)
    if error is not None:
        assert result.returncode == 1 and not result.stdout and error in result.stderr, (request, result)
        return
    assert result.returncode == 0, (request, result.stderr)
    return result.stdout.splitlines()


def state(path):
    with sqlite3.connect(path) as db:
        assert not db.execute("PRAGMA foreign_key_check").fetchall()
        return {table: db.execute(f"SELECT * FROM {table} ORDER BY 1").fetchall()
                for table in ("budget", "live", "frozen", "journal", "pending")}


def reject(path, request, message):
    before = state(path)
    run(path, *request, error=message)
    assert state(path) == before, request


def replay(path, request, original):
    before = state(path)
    assert run(path, *request) == [original]
    assert state(path) == before


def branches(root):
    for label, response, extra in (("decline", DECLINE, 0), ("fail", SPEND[:-1] + ("1",), 1),
                                   ("equal", SPEND, 2), ("other", SPEND[:-2] + ("other", "4"), 4)):
        direct = create(root / f"{label}-direct.sqlite")
        control = run(direct, *OPEN, *response)
        resumed = create(root / f"{label}-reopened.sqlite")
        offer, = run(resumed, *OPEN)
        assert [offer] == control[:1]
        preview = json.loads(offer)
        assert (preview["first"], preview["next"], preview["natural"], preview["subtotal"]) == (1, 3, 9, 11)
        assert preview["dice"] == "d6:5 d20:9 d4:2"
        assert not {"dc", "total", "saved", "spent"} & preview.keys()
        assert preview["options"] == [{"origin": name, "sides": 4} for name in ("other", "ward")]
        assert state(resumed)["pending"] == [(1, "spell", 13, 10)]
        replay(resumed, OPEN, offer)
        final, = run(resumed, *response)
        assert [offer, final] == control and state(resumed) == state(direct)
        result = json.loads(final)
        assert result["parent"] == "spell" and result["first"] == 1
        assert result["total"] == 11 + extra and result["saved"] == (extra >= 2)
        assert result["spent"] == (response[4] if extra else "") and result["bonus"] == extra
        assert result["dice"] == preview["dice"] + (f" d4:{extra}" if extra else "")
        assert result["events"][:1] == preview["events"]
        assert [(e["origin_cast_id"], e["die_index"], e["face"]) for e in result["events"]] == (
            [("bless", 2, 2)] + ([(response[4], 3, extra)] if extra else []))
        after = state(resumed)
        assert not after["pending"] and not after["frozen"] and after["budget"] == [(1,)]
        assert {row[0] for row in after["live"]} == {"ward", "other", "bless"} - {result["spent"]}
        replay(resumed, OPEN, offer)
        replay(resumed, response, final)
        reject(resumed, ("duplicate", *response[1:]), "Missing or invalid pending")
        reject(resumed, (*OPEN[:2], "10", "2"), "Changed request")
        reject(resumed, (*response[:-1], "3"), "Changed request")


def failures(path):
    create(path)
    with sqlite3.connect(path) as db:
        db.executescript("""
            CREATE TRIGGER abort_open BEFORE INSERT ON journal WHEN NEW.id='spell'
            BEGIN SELECT RAISE(ABORT,'late open failure'); END;
        """)
    reject(path, OPEN, "late open failure")
    with sqlite3.connect(path) as db:
        db.execute("DROP TRIGGER abort_open")
    offer, = run(path, *OPEN)
    reject(path, ("another", *OPEN[1:]), "Pending save")
    for index, replacement, expected in ((1, "pine", "Wrong save or responder"),
                                         (2, "old", "Wrong save or responder"),
                                         (3, "0", "Wrong save or responder"),
                                         (4, "bless", "no longer available"),
                                         (5, "-", "Missing a manual d4"),
                                         (5, "5", "A d4 needs")):
        request = list(SPEND)
        request[index] = replacement
        reject(path, request, expected)
    reject(path, (*DECLINE[:-1], "2"), "Unexpected face")
    with sqlite3.connect(path) as db:
        db.executescript("""
            CREATE TRIGGER abort_answer BEFORE INSERT ON journal WHEN NEW.id='answer'
            AND NOT EXISTS (SELECT 1 FROM pending) AND NOT EXISTS (SELECT 1 FROM live WHERE origin='ward')
            BEGIN SELECT RAISE(ABORT,'late answer failure'); END;
        """)
    reject(path, SPEND, "late answer failure")
    replay(path, OPEN, offer)
    with sqlite3.connect(path) as db:
        db.execute("DROP TRIGGER abort_answer")
    final, = run(path, *SPEND)
    assert json.loads(final)["dice"] == "d6:5 d20:9 d4:2 d4:2"
    assert state(path)["budget"] == [(1,)]
    replay(path, SPEND, final)


def replacement(path):
    create(path)
    offer, = run(path, *OPEN)
    # An expired cast and a reused ID with another owner are both stale.
    with sqlite3.connect(path) as db:
        db.execute("UPDATE live SET expires=10 WHERE origin='ward'")
    reject(path, SPEND, "no longer available")
    with sqlite3.connect(path) as db:
        db.execute("UPDATE live SET expires=20, caster='ash' WHERE origin='ward'")
    reject(path, SPEND, "no longer available")
    with sqlite3.connect(path) as db:
        db.execute("UPDATE live SET origin='new' WHERE origin='ward'")
    reject(path, SPEND, "no longer available")
    reject(path, (*SPEND[:4], "new", "2"), "no longer available")
    replay(path, OPEN, offer)
    # The unchanged second offer remains usable.
    final, = run(path, *SPEND[:4], "other", "2")
    assert json.loads(final)["spent"] == "other"
    assert [row[0] for row in state(path)["live"]] == ["bless", "new"]


def later_save(path):
    create(path)
    initial, = run(path, *OPEN)
    declined, = run(path, *DECLINE)
    new, = run(path, "next", "river", "8", "1")
    assert json.loads(new)["subtotal"] == 9
    replay(path, OPEN, initial)
    replay(path, DECLINE, declined)
    reject(path, ("late", *SPEND[1:]), "Wrong save or responder")
    final, = run(path, "later", "river", "next", "1", "ward", "4")
    assert json.loads(final)["total"] == 13 and state(path)["budget"] == [(0,)]


def malformed(root):
    for i, sql in enumerate(("DELETE FROM frozen WHERE origin='ward'",
                             "UPDATE frozen SET expires=0 WHERE origin='other'",
                             "UPDATE pending SET seconds=4294967296",
                             "UPDATE journal SET receipt=json_set(receipt,'$.next',64)",
                             "UPDATE journal SET receipt=json_set(receipt,'$.subtotal',20)",
                             "UPDATE journal SET receipt=json_set(receipt,'$.dice','d6:5 d20:10 d4:2')",
                             "UPDATE journal SET receipt=json_set(receipt,'$.events[0].die_index',1)",
                             "UPDATE journal SET receipt=json_set(receipt,'$.events[0].origin_cast_id','fake')")):
        path = create(root / f"bad-{i}.sqlite")
        run(path, *OPEN)
        with sqlite3.connect(path) as db:
            db.execute(sql)
        reject(path, SPEND, "invalid pending")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="treedale-pending-") as folder:
        root = Path(folder)
        branches(root)
        failures(root / "failure.sqlite")
        replacement(root / "replace.sqlite")
        later_save(root / "later.sqlite")
        malformed(root)
    print("Pending save reopening, decline, spend, stale answers, replay and late rollback passed.")

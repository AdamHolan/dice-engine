"""Exercise the C executable through separate processes and SQLite files."""

import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
BIN = Path(sys.argv[1]).resolve()
BUNDLE = ROOT / "fixtures/village.odm.workshop"
def fixture_pack(folder):
    path = Path(folder) / "catalog.sqlite"
    with sqlite3.connect(path) as db:
        db.executescript((ROOT / "fixtures/catalog.sql").read_text())
    return path


if pack := os.getenv("TREEDALE_TEST_PACK"):
    PACK = Path(pack).resolve()
else:
    CATALOG_DIRECTORY = tempfile.TemporaryDirectory(prefix="treedale-test-catalog-")
    PACK = fixture_pack(CATALOG_DIRECTORY.name)


def run(*args, fail=False):
    result = subprocess.run([BIN, *args], capture_output=True, text=True, timeout=15)
    assert (result.returncode != 0) == fail, (args, result.stdout, result.stderr)
    return result.stderr if fail else result.stdout


def digest(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").digest()


def catalog_tests():
    before = digest(PACK)
    counts = dict(line.split(maxsplit=1) for line in run("catalog", PACK).splitlines()
                  if not line.startswith("Pack revision"))
    with sqlite3.connect(PACK.as_uri() + "?mode=ro", uri=True) as db:
        for table in ("spells", "monsters", "items", "classes", "documents", "readings"):
            assert int(counts[table]) == db.execute(f"SELECT count(*) FROM {table}").fetchone()[0]
    wish = run("spell", PACK, "wish")
    assert "Wish (wish), level 9" in wish and "wotc-srd" in wish
    assert "Native spell execution: pending" in wish
    giant_rat = run("entry", PACK, "monsters", "giant-rat")
    heading, data = giant_rat.splitlines()[:2]
    assert "Giant Rat (giant-rat)" in heading and isinstance(json.loads(data), dict)
    assert "unknown catalog kind" in run("entry", PACK, "arbitrary-table", "wish", fail=True)
    assert digest(PACK) == before, "catalog queries changed the original pack"


def workshop_tests(folder, save):
    run("init", save, BUNDLE)
    assert save.stat().st_mode & 0o777 == 0o600
    run("init", save, BUNDLE)
    public_view = run("world", save)
    assert "Willowbank" in public_view and "Mara Venn" in public_view
    assert "A hidden test marker" not in public_view
    assert "Test encounter" not in public_view
    gm_view = run("world", save, "--gm")
    assert "A hidden test marker [GM]" in gm_view and "Test encounter [GM]" in gm_view

    modified = folder / "modified.workshop"
    modified.write_text(BUNDLE.read_text() + "\n", encoding="utf-8")
    assert "different workshop" in run("init", save, modified, fail=True)

    invalid = folder / "invalid.workshop"
    malformed_save = folder / "malformed.sqlite"
    invalid.write_text("{", encoding="utf-8")
    assert "workshop bundle" in run("init", malformed_save, invalid, fail=True)
    malformed = json.loads(BUNDLE.read_text())
    malformed["lore"].append({"title": "Private", "visibility": "typo"})
    invalid.write_text(json.dumps(malformed), encoding="utf-8")
    assert "Invalid entries" in run("init", malformed_save, invalid, fail=True)
    with sqlite3.connect(malformed_save) as db:
        assert db.execute("PRAGMA application_id").fetchone() == (0,)
        assert db.execute("SELECT count(*) FROM sqlite_schema").fetchone() == (0,)
    run("init", malformed_save, BUNDLE)

    foreign = folder / "foreign.sqlite"
    with sqlite3.connect(foreign) as db:
        db.execute("CREATE TABLE own_data (name TEXT)")
        db.execute("INSERT INTO own_data VALUES ('keep')")
    original = digest(foreign)
    assert "existing database" in run("init", foreign, BUNDLE, fail=True)
    assert digest(foreign) == original


def checks(save):
    actor = run("actor-add", save, "reed", "Ilyan Reed", "1", "9", "14", "14", "16",
                "12", "10", "perception")
    assert "Passive Perception 13" in actor
    assert "athletics        -1" in run("actor", save, "reed"), "odd score must round down"

    passive = ("check", save, "orchard", "reed", "perception", "13", "--passive")
    first = run(*passive)
    assert "10 +3 = 13  success" in first
    assert run(*passive) == first.rstrip() + " (replayed)\n"
    assert "different command" in run("check", save, "orchard", "reed", "perception",
                                      "14", "--passive", fail=True)
    result = run("check", save, "dim", "reed", "perception", "13", "--passive", "--disadvantage")
    assert "10 +3 -5 = 8  failure" in result
    result = run("check", save, "search", "reed", "perception", "15", "--advantage", "--dice", "5", "12")
    assert "[5, 12] kept 12 +3 = 15  success" in result
    result = run("check", save, "slippery", "reed", "athletics", "12", "--disadvantage", "--dice", "20", "13")
    assert "[20, 13] kept 13 -1 = 12  success" in result
    assert "23  failure" in run("check", save, "natural20", "reed", "arcana", "24", "--dice", "20")
    assert "4  success" in run("check", save, "natural1", "reed", "perception", "3", "--dice", "1")
    run("check", save, "invalid", "reed", "arcana", "13", "--advantage", "--dice", "12", fail=True)
    run("check", save, "unknown", "nobody", "arcana", "13", fail=True)

    active = ("check", save, "concurrent", "reed", "perception", "13", "--advantage")
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
        results = [pool.submit(run, *active) for _ in range(2)]
        lines = [result.result().rstrip() for result in results]
    assert sum(line.endswith(" (replayed)") for line in lines) == 1
    assert lines[0].removesuffix(" (replayed)") == lines[1].removesuffix(" (replayed)")
    assert run("history", save).count("concurrent  ") == 1
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT count(*) FROM check_event").fetchone() == (7,)
        assert db.execute("PRAGMA integrity_check").fetchone() == ("ok",)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


def main():
    catalog_tests()
    with tempfile.TemporaryDirectory(prefix="treedale-smoke-") as directory:
        folder = Path(directory)
        save = folder / "willowbank.sqlite"
        workshop_tests(folder, save)
        checks(save)
    print("Treedale smoke tests passed.")


if __name__ == "__main__":
    main()

"""Persistent beast profiles and temporary spell forms use the same physical rules."""
from pathlib import Path
import sqlite3
import tempfile

from clouds import position
from conditions import actor_view
from healing import spell_result
from smoke import run, digest
from spell_slots import start_caster
from willowbank import play


def bite(save, profile, nearby, faces, sides, damage):
    start_caster(save, 7)
    run("npc-add", save, "lead", "Scout", "Willowbank", profile)
    run("npc-add", save, "other", "Guard", "Willowbank", "guard")
    spell_result(save, "open", "fight", "lead,other", 10, 18, 1)
    position(save, "lead", 4, 4)
    position(save, "other", 3 if nearby else 7, 3)
    lead = actor_view(save, "lead")
    assert not lead.get("form") and lead["movement_feet"] == (40 if profile=="wolf" else 30), lead
    before = digest(save)
    play(save, "bad", "npc-melee", "player:worker", "--dice", *map(str,faces[:-1]), fail=True)
    assert digest(save) == before
    result = spell_result(save, "bite", "npc-melee", "player:worker", *faces)
    assert [r["sides"] for r in result["rolls"]] == sides, result
    assert result["details"]["melee"]["damage"] == damage, result
    assert actor_view(save, "worker")["prone"] == (profile=="wolf" and faces[-1]==1)
    assert spell_result(save, "bite", "npc-melee", "player:worker", *faces)["replayed"]


def overlay(save):
    start_caster(save, 7)
    run("npc-add", save, "scout", "Scout", "Willowbank", "wolf", "7", "0", "0")
    spell_result(save, "open", "fight", "scout", 19, 1)
    assert "humanoid" in play(save, "hold", "cast", "hold-person scout", fail=True)
    spell_result(save, "poly", "cast", "polymorph scout giant-rat", 1)
    assert actor_view(save, "scout")["form"]["slug"] == "giant-rat"
    hit = spell_result(save, "rat", "npc-melee", "player:worker", 17, 2, 20)
    assert hit["details"]["melee"]["damage"] == 4
    spell_result(save, "end", "end-concentration", "")
    assert not actor_view(save, "scout").get("form")
    assert "HP 7/11" in run("npc", save, "scout")
    spell_result(save, "wait", "end-turn", "")
    hit = spell_result(save, "wolf", "npc-melee", "player:worker", 16, 1, 1, 20)
    assert hit["details"]["melee"]["damage"] == 4


def boundaries(save):
    start_caster(save, 7)
    run("npc-add", save, "watch", "Watch", "Willowbank", "guard")
    run("npc-add", save, "scout", "Scout", "Willowbank", "wolf")
    run("npc-add", save, "small", "Small", "Willowbank", "giant-rat")
    run("npc-support", save, "scout", "watch", fail=True)
    run("npc-support", save, "watch", "small", fail=True)
    for issuer, rival in [("scout", "watch"), ("watch", "small")]:
        run("npc-purse", save, issuer, "50")
        run("offer-delivery", save, "job", "Test", issuer, rival, "South Road", "20", "120", fail=True)
    spell_result(save, "open", "fight", "scout,small", 19, 1, 2)
    assert "challenge rating" in play(save, "bad", "cast", "polymorph small wolf", fail=True)
    spell_result(save, "same", "cast", "polymorph scout wolf", 1)
    assert actor_view(save, "scout")["form"]["slug"] == "wolf"


def reaction(save):
    start_caster(save, 7)
    run("npc-add", save, "watch", "Watch", "Willowbank", "wolf")
    spell_result(save, "open", "fight", "watch", 18, 1)
    result = spell_result(save, "leave", "step", "2,4", 17, 1, 1, 20)
    assert [r["sides"] for r in result["rolls"]] == [20, 4, 4, 20]
    assert result["details"]["hp_delta"] == -4


def migration(save):
    start_caster(save, 7)
    run("npc-add", save, "watch", "Watch", "Willowbank", "guard", "5", "0", "0")
    spell_result(save, "open", "fight", "watch", 18, 1)
    with sqlite3.connect(save) as db:
        db.executescript("ALTER TABLE npc_combatant DROP COLUMN natural_kind; PRAGMA user_version=78;")
    assert "HP 5/11" in run("npc", save, "watch")
    assert spell_result(save, "open", "fight", "watch", 18, 1)["replayed"]
    with sqlite3.connect(save) as db:
        assert db.execute("PRAGMA user_version").fetchone()==(81,)
        assert db.execute("SELECT DISTINCT natural_kind FROM npc_combatant").fetchall()==[(0,)]
        assert not db.execute("PRAGMA foreign_key_check").fetchall()


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    bite(root/"wolf", "wolf", True, [1,16,2,3,1], [20,20,4,4,20], 7)
    bite(root/"alone", "wolf", False, [16,2,3,20], [20,4,4,20], 7)
    bite(root/"rat", "giant-rat", True, [1,16,2], [20,20,4], 4)
    overlay(root/"overlay")
    boundaries(root/"roles")
    reaction(root/"reaction")
    migration(root/"old")
print("Natural creatures, pack tactics, saves, transformation, migration and replay passed.")

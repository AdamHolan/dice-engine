"""DM action contract and reproducible byte comparisons on disposable Willowbank saves."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
import json
import os
from pathlib import Path
import shlex
import sqlite3
import subprocess
import tempfile

from encounters import create
from hazards import add_mage
from scenes import MILL, props
from smoke import BIN, digest, run
from spell_slots import look, start_caster
from willowbank import start


def dm(save, *args, fail=False):
    result = subprocess.run([BIN, "dm", save, *args], capture_output=True, text=True, timeout=15)
    for private in ('"worker"', "granary-rat", "location/index", "secret-canary"):
        assert private not in (result.stdout + result.stderr).lower(), result
    if fail:
        assert result.returncode and result.stderr and not result.stdout, result
    else:
        assert result.returncode == 0 and not result.stderr, result
    return result.stdout


def action(key, *args):
    return ("act", key, "worker", *args)


def act(save, key, *args):
    raw = dm(save, *action(key, *args))
    data = json.loads(raw)
    assert data["id"] == key and data["action"] == args[0], data
    assert data["elapsed"] >= 0 and data["next"], data
    before = digest(save)
    assert dm(save, "receipt", key) == raw
    assert digest(save) == before
    return data


def reject(save, *args):
    before = digest(save)
    dm(save, *args, fail=True)
    assert digest(save) == before


def work(save):
    start(save)
    reject(save, "receipt", "unknown")
    reject(save, "receipt", "arrival")  # legacy game_event has no public snapshot
    reject(save, *action("arrival", "start"))
    reject(save, *action("arrival", "check", "perception", "10"))
    reject(save, *action("arrival", "start"))  # existing developer event
    reject(save, "act", "wrong", "secret-canary", "accept")
    reject(save, *action("bad", "move", "Orchard Ditch"))
    reject(save, *action("bad", "report"))
    assert act(save, "advance", "accept")["cpDelta"] == 20
    assert json.loads(dm(save, "look", "work"))["work"][0]["balanceCp"] == 40
    walk = act(save, "walk", "move", "Willowbank Granary")
    assert walk["location"] == "Willowbank Granary" and walk["elapsed"] == 60
    reject(save, *action("walk", "move", "Willowbank"))
    reject(save, *action("walk", "check", "perception", "10"))
    reject(save, *action("seal", "secure"))
    assert "tracks" in act(save, "inspect", "inspect")["event"]
    assert act(save, "seal", "secure")["elapsed"] == 120
    act(save, "home", "move", "Willowbank")

    # Competing retries serialize and return the same committed payment.
    request = action("pay", "report")
    with ThreadPoolExecutor(max_workers=2) as pool:
        paid, retry = pool.map(lambda _: dm(save, *request), range(2))
    assert paid == retry == dm(save, "receipt", "pay")
    assert json.loads(paid)["cpDelta"] == 40
    reject(save, *action("double", "report"))
    assert not json.loads(dm(save, "look", "work"))["work"]
    act(save, "supper", "move", "Willowbank Cookhouse")

    # Force an error after the underlying engine has applied a purchase.
    with closing(sqlite3.connect(save)) as db:
        db.execute("""CREATE TRIGGER fail_write BEFORE INSERT ON dm_receipt
                      BEGIN SELECT RAISE(ABORT,'secret-canary'); END""")
    meal = action("meal", "buy", "stew")
    reject(save, *meal)
    reject(save, "receipt", "meal")
    with closing(sqlite3.connect(save)) as db:
        db.execute("DROP TRIGGER fail_write")

    # Simulate losing the response after commit. The next process knows only the ID.
    subprocess.run([BIN, "dm", save, *meal], stdout=subprocess.DEVNULL, check=True, timeout=15)
    original = dm(save, "receipt", "meal")
    data = json.loads(original)
    assert data["cpDelta"] == -2 and data["items"] == [["Bowl of stew", 1]], data
    act(save, "later", "move", "Willowbank")
    before = digest(save)
    assert dm(save, *meal) == original
    assert digest(save) == before
    final = json.loads(dm(save, "resume"))
    assert final["time"] == "17:46:00" and final["self"]["cp"] == 60
    assert [i[1:] for i in final["inventory"]["items"] if i[1] == "Bowl of stew"] == [["Bowl of stew", 1]]
    with closing(sqlite3.connect(save)) as db:
        assert db.execute("SELECT stew_stock FROM play_state").fetchone() == (5,)
        assert db.execute("SELECT count(*) FROM game_event WHERE action='report'").fetchone() == (1,)
        assert not db.execute("PRAGMA foreign_key_check").fetchall()


def checks(save):
    start(save)
    fail = ("check", "perception", "12", "--dice", "1")
    success = ("check", "perception", "12", "--advantage", "--dice", "2", "9")
    result = act(save, "miss", *fail)
    assert result["total"] == 4 and result["success"] is False and result["elapsed"] == 0
    reject(save, *action("miss", *success))
    reject(save, *action("miss", *fail[:-1], "2"))
    reject(save, *action("miss", "wait", "1"))
    reject(save, *action("bad", "check", "secret-canary", "10"))
    reject(save, *action("bad", "check", "perception", "12", "--passive", "--dice", "1"))
    hit = act(save, "hit", *success)
    assert hit["total"] == 12 and hit["success"] is True
    assert hit["dice"] == [2, 9] and hit["roll"] == 9 and hit["modifier"] == 3 and hit["dc"] == 12
    assert act(save, "listen", "check", "perception", "13", "--passive")["total"] == 13
    random = action("random", "check", "perception", "12")
    original = dm(save, *random)
    assert original == dm(save, *random) == dm(save, "receipt", "random")
    assert act(save, "miss", *fail) == result
    with closing(sqlite3.connect(save)) as db:
        assert db.execute("SELECT count(*) FROM check_event").fetchone() == (4,)


def combat(save):
    start(save)
    act(save, "walk", "move", "Willowbank Granary")
    opening = act(save, "engage", "fight", "granary-rat", "--dice", "7", "14")
    assert opening["combat"] is True
    assert [(v["name"], v["initiative"]) for v in opening["visible"]] == [("Giant Rat", 16), ("self", 9)]
    resumed = json.loads(dm(save, "resume"))
    assert resumed["next"] == opening["next"] and resumed["self"]["combat"] is True
    reject(save, *action("early", "attack", "granary-rat"))
    reject(save, *action("bite", "enemy-turn", "--dice", "13"))  # missing damage die
    bite = ("bite", "enemy-turn", "--dice", "13", "2")
    result = act(save, *bite)
    assert result["hpDelta"] == -4 and result["next"] != opening["next"]
    assert result["attack"]["hit"] and result["attack"]["damage"] == 4
    reject(save, *action("bite", "enemy-turn", "--dice", "13", "3"))
    victory = act(save, "win", "attack", "granary-rat", "--dice", "20", "3", "2")
    assert victory["combat"] is False and victory["effects"][0]["defeated"]
    assert victory["attack"]["critical"] and victory["attack"]["damage"] == 7
    assert json.loads(dm(save, *action(*bite))) == result
    final = json.loads(dm(save, "resume"))
    assert final["self"]["hp"] == 4 and final["self"]["combat"] is False
    assert final["time"] == "17:41:06"


def escape(save):
    start(save)
    act(save, "walk", "move", "Willowbank Granary")
    act(save, "engage", "fight", "granary-rat", "--dice", "7", "14")
    result = act(save, "leave", "enemy-escape", "Willowbank")
    assert "escapes" in result["event"]
    assert result["combat"] is False and "wounded" not in json.dumps(result).lower()
    assert "escape" in result["event"] and "Willowbank" not in result["event"]
    with closing(sqlite3.connect(save)) as db:
        assert db.execute("SELECT hp, location_id FROM npc_combatant WHERE id='granary-rat'").fetchone() == (
            7, db.execute("SELECT id FROM world_record WHERE title='Willowbank'").fetchone()[0])
    assert act(save, "leave", "enemy-escape", "Willowbank") == result


def reaction(save):
    create(save)
    run("npc-add", save, "wizard", "Visiting Wizard", "Willowbank", "archmage", "16", "0", "1")
    act(save, "challenge", "fight", "wizard", "--dice", "17", "3")
    counter = act(save, "spell", "cast", "magic-missile")
    assert counter["cast"] == "countered" and counter["slots1"] == 1
    assert act(save, "spell", "cast", "magic-missile") == counter
    assert "Third-level slots 0  Reaction unavailable" in run("npc", save, "wizard")


def visible_spell(save):
    create(save)
    run("npc-add", save, "wizard", "Visiting Wizard", "Willowbank", "archmage", "16", "0", "0")
    act(save, "challenge", "fight", "wizard", "--dice", "17", "3")
    hit = act(save, "spell", "cast", "magic-missile", "--dice", "4", "4", "4")
    assert hit["effects"] == [{"name": "Visiting Wizard", "hpDelta": -15}]


def millrace(save):
    start(save)
    run("scene-prepare", save, MILL)
    assert act(save, "road", "move", "South Road")["area"] == "covered-walk"
    reject(save, *action("early", "open-water", "sluice"))
    shift = act(save, "clear", "shift-prop", "timber 9,3", "--dice", "15")
    assert shift["check"]["total"] == 17
    assert act(save, "steps", "approach", "side-channel")["area"] == "side-channel"
    water = act(save, "open", "open-water", "sluice")
    changes = {p["name"]: p for p in water["props"]}
    assert changes["Sluice handle"]["open"] is True
    assert changes["Oil lamp"]["wet"] is True and changes["Oil lamp"]["lit"] is False
    assert "gauge" not in json.dumps(water).lower()
    assert props(save)["lamp"]["wet"] and "gauge" not in props(save)
    assert act(save, "open", "open-water", "sluice") == water


def obscurity(save):
    start_caster(save, 5)
    add_mage(save, 9)
    slots = look(save)["spell_slots"][0]
    fog = act(save, "fog", "cast", "fog-cloud 8,4")
    hold = act(save, "hold", "enemy-turn")
    # Developer text gives the wizard's exact square despite the obscuring fog.
    for receipt in (fog, hold):
        assert [v["name"] for v in receipt["visible"]] == ["self"]
        raw = json.dumps(receipt).replace(" ", "")
        assert all(secret not in raw for secret in ('"mage"', 'Wizard', '9,4')), raw
    reject(save, *action("target", "cast", "sacred-flame mage"))
    assert act(save, "fog", "cast", "fog-cloud 8,4") == fog
    assert fog["slots1"] == look(save)["spell_slots"][0] == slots - 1


def pending(save):
    start(save)
    # Seed a pending choice using the same schema as the lifecycle tests.
    with closing(sqlite3.connect(save)) as db, db:
        db.execute("INSERT INTO contagion_effect VALUES('worker','secret-canary',1,0,90000,12,0,3)")
    before = act(save, "observe", "check", "perception", "10", "--passive")
    assert before["next"] == json.loads(dm(save, "resume"))["next"] == "choose-disease"
    decision = act(save, "choice", "choose-disease", "worker blinding-sickness")
    assert decision["next"] == "choose an action"
    assert decision["conditions"][0]["disease"] == "blinding-sickness"
    assert json.loads(dm(save, "receipt", "observe")) == before
    assert json.loads(dm(save, "resume"))["next"] == decision["next"]


def unsupported(save):
    dm(save, *action("missing", "accept"), fail=True)
    assert not save.exists()
    start(save)
    with closing(sqlite3.connect(save)) as db:
        db.execute("PRAGMA user_version=1")
    reject(save, *action("old", "accept"))
    reject(save, "receipt", "old")
    assert not list(save.parent.glob(save.name + ".v*-backup.*"))


def compare(root):
    # Same initialized actors and action order. Include developer inventory lookup
    # with buy because play-json has no structured inventory deltas.
    old, new = root / "old.sqlite", root / "new.sqlite"
    start(old)
    start(new)

    def measure(save, commands):
        inputs = outputs = 0
        for command in commands:
            label, *args = command
            line = shlex.join(["treedale", label, "copy.sqlite", *args])
            inputs += len((line + "\n").encode())
            outputs += len(run(label, save, *args).encode())
        return len(commands), inputs, outputs

    totals = [[0, 0, 0], [0, 0, 0]]
    print("DM benchmark (calls, input bytes, output bytes)  developer  DM")
    for key, args in [
        ("roll", ("check", "perception", "12", "--dice", "1")),
        ("walk", ("move", "Willowbank Cookhouse")),
        ("meal", ("buy", "stew")),
        ("back", ("move", "Willowbank")),
        ("enter", ("move", "Willowbank Granary")),
        ("engage", ("fight", "granary-rat", "--dice", "7", "14")),
        ("bite", ("enemy-turn", "--dice", "13", "2")),
        ("win", ("attack", "granary-rat", "--dice", "20", "3", "2")),
    ]:
        legacy = [("check", key, "worker", *args[1:]) if args[0] == "check"
                  else ("play-json", key, "worker", *args)]
        if key == "meal":
            legacy.append(("inventory",))
        pair = measure(old, legacy), measure(new, [("dm", *action(key, *args))])
        print(key, *pair)
        for total, row in zip(totals, pair):
            for i, value in enumerate(row):
                total[i] += value
    print("Total", *totals)
    assert json.loads(dm(old, "resume")) == json.loads(dm(new, "resume"))


os.environ.pop("TREEDALE_PACK", None)  # exercise standalone gameplay even on a developer machine
with tempfile.TemporaryDirectory(prefix="treedale-dm-act-") as temp:
    root = Path(temp)
    unsupported(root / "unsupported.sqlite")
    work(root / "work.sqlite")
    checks(root / "checks.sqlite")
    combat(root / "combat.sqlite")
    escape(root / "escape.sqlite")
    obscurity(root / "fog.sqlite")
    reaction(root / "reaction.sqlite")
    millrace(root / "millrace.sqlite")
    visible_spell(root / "spell.sqlite")
    pending(root / "pending.sqlite")
    compare(root)
print("DM action tests passed.")

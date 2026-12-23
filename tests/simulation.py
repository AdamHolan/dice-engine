"""Exercise schedules and witness knowledge against the same clock as combat."""

from pathlib import Path
import sqlite3
import tempfile

from encounters import create
from smoke import run
from willowbank import play, remove_simulation_schema


def setup(save):
    create(save)
    run("npc-add", save, "watch", "Watch Officer", "Willowbank", "guard")
    run("npc-add", save, "deputy", "Road Deputy", "South Road", "guard")
    run("npc-add", save, "porter", "Porter", "Willowbank", "guard")
    run("npc-add", save, "courier", "Courier", "Willowbank", "guard")
    run("npc-schedule", save, "courier", "South Road", "0")
    assert "on the road from Willowbank" in run("npc", save, "courier")
    assert "Courier" not in run("look", save)
    assert "absent or dead" in play(save, "missing", "fight", "courier", fail=True)
    play(save, "engage", "fight", "watch", "--dice", "18", "2")
    notes = run("witnesses", save)
    assert "Watch Officer  Took part" in notes and "Porter  Was nearby" in notes
    assert "Road Deputy" not in notes and "Courier" not in notes
    assert "(replayed)" in play(save, "engage", "fight", "watch", "--dice", "18", "2")
    assert run("witnesses", save) == notes


def on_time(save):
    setup(save)
    run("npc-add", save, "dead", "Dead Deputy", "Willowbank", "guard", "0", "0", "0")
    run("npc-support", save, "watch", "dead")
    run("npc-support", save, "watch", "deputy")
    play(save, "leave-reach", "disengage")
    play(save, "stand-clear", "step", "3,8")
    play(save, "pass-call", "end-turn")
    call = play(save, "dispatch", "enemy-turn")
    assert "Watch Officer calls for help. Road Deputy is on the way." in call
    assert "(replayed)" in play(save, "dispatch", "enemy-turn")
    assert "on the road from South Road" in run("npc", save, "deputy")
    for i in range(8):
        play(save, f"pass-{i}", "end-turn")
        assert "holds position" in play(save, f"hold-{i}", "enemy-turn")
    assert "Day 1, 17:40:54" in run("look", save)
    assert "Road Deputy" not in run("look", save)
    play(save, "pass-final", "end-turn")
    turn = play(save, "arrives", "enemy-turn", "--dice", "10")
    assert "Road Deputy arrives and joins the fight (initiative 11)" in turn
    board = run("look", save)
    assert "Road Deputy (deputy) at 8,1, initiative 11" in board
    assert "Day 1, 17:41:00" in board
    assert "Courier (courier) in South Road" in run("npc", save, "courier")
    assert "(replayed)" in play(save, "arrives", "enemy-turn", "--dice", "10")
    assert run("journal", save).count("Road Deputy arrives") == 1


def too_late(save):
    setup(save)
    with sqlite3.connect(save) as db:
        remove_simulation_schema(db)
        db.execute("PRAGMA user_version=6")
    run("npc-schedule", save, "deputy", "Willowbank", "0", "reinforce")
    assert "withdraw to Willowbank Granary" in play(save, "leave", "withdraw", "Willowbank Granary")
    assert "joins the fight" not in play(save, "watch-clock", "wait", "1")
    assert "Road Deputy (deputy) in Willowbank" in run("npc", save, "deputy")
    play(save, "return", "move", "Willowbank")
    assert "has no fight" in play(save, "ask-new", "ask-witness", "deputy")
    play(save, "engage-again", "fight", "watch", "--dice", "18", "2")
    play(save, "leave-again", "withdraw", "Willowbank Granary")
    play(save, "return-again", "move", "Willowbank")
    assert "I was nearby" in play(save, "ask-porter", "ask-witness", "porter")
    assert "I was in it" in play(save, "ask-watch", "ask-witness", "watch")


def delivery_jobs(save):
    create(save)
    run("npc-add", save, "farmer", "Orchard Grower", "Willowbank", "guard")
    run("npc-add", save, "porter", "Porter", "Willowbank", "guard")
    run("npc-add", save, "carter", "Carter", "Willowbank", "guard")

    def offer(job, rival, reward, window="120", fail=False):
        return run("offer-delivery", save, job, "Orchard seed", "farmer", rival, "South Road",
                   reward, window, fail=fail)

    assert "cannot cover" in offer("unfunded", "porter", "40", fail=True)
    run("npc-purse", save, "farmer", "50")
    assert "reward set aside" in offer("first", "porter", "24")
    assert "Orchard seed (first) [open]" in run("jobs", save)
    assert "You decline" in play(save, "declined", "decline-job", "first")
    assert "Porter (porter) on the road" in run("npc", save, "porter")
    assert "(replayed)" in play(save, "declined", "decline-job", "first")
    assert "reward set aside" in offer("second", "carter", "16")
    assert "cannot cover" in offer("insufficient", "carter", "11", fail=True)
    assert "for 16 cp" in play(save, "claim", "take-job", "second")
    assert "1 x Parcel (second)" in run("inventory", save)
    assert "unavailable" in play(save, "wrong-dest", "deliver", "second", fail=True)
    play(save, "road", "move", "South Road")
    assert "Porter (porter) in South Road" in run("npc", save, "porter")
    assert "receive 16 cp" in play(save, "payment", "deliver", "second")
    assert "(replayed)" in play(save, "payment", "deliver", "second")
    assert "Parcel" not in run("inventory", save)
    play(save, "back", "move", "Willowbank")
    assert "rival-delivered" in run("jobs", save)
    assert "reward set aside" in offer("timeout", "carter", "10", window="60")
    play(save, "wait-on-board", "wait", "2")
    assert "(timeout) [rival-delivered]" in run("jobs", save)
    with sqlite3.connect(save) as db:
        assert db.execute("SELECT npc_id,copper FROM npc_purse WHERE npc_id IN ('carter','farmer','porter')"
                          " ORDER BY npc_id").fetchall() == [
            ("carter", 10), ("farmer", 0), ("porter", 24)
        ]
        assert db.execute("SELECT copper FROM play_state").fetchone() == (18,)
        assert db.execute("PRAGMA foreign_key_check").fetchall() == []


def main():
    with tempfile.TemporaryDirectory(prefix="treedale-simulation-") as directory:
        folder = Path(directory)
        on_time(folder / "on-time.sqlite")
        too_late(folder / "too-late.sqlite")
        delivery_jobs(folder / "deliveries.sqlite")
    print("Scheduled journeys, witness reports, reinforcements and funded delivery jobs passed.")


if __name__ == "__main__":
    main()

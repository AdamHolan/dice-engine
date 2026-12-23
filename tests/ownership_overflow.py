"""Exercise command-level rollback when receipt ownership capacity is exhausted."""

from pathlib import Path
import sqlite3
import sys
import tempfile

from hazards import add_mage
from healing import spell_result
from smoke import run
from spell_slots import start_caster
from willowbank import play


def durable_state(save):
    tables = ("play_state", "encounter", "encounter_fighter", "encounter_cloud",
              "encounter_hazard", "encounter_condition", "game_event")
    with sqlite3.connect(save) as db:
        return tuple(db.execute(f"SELECT * FROM {table} ORDER BY rowid").fetchall()
                     for table in tables)


def command_overflow_rolls_back(save):
    start_caster(save, 5)
    add_mage(save, 9)
    run("npc-defense", save, "mage", "piercing", "resistance")
    spell_result(save, "thorns", "cast", "spike-growth 11,4")
    spell_result(save, "hold", "enemy-turn", "")
    spell_result(save, "approach", "step", "6,4")

    before = durable_state(save)
    error = play(save, "ownership-overflow", "cast", "thunderwave 15,4",
                 "--dice", *map(str, (1, 1, 1, 1, 2, 3, 4)), fail=True)
    assert "receipt ownership limit" in error.lower(), error
    assert durable_state(save) == before


if __name__ == "__main__":
    binary = Path(sys.argv[1]).resolve()
    sys.argv[1] = str(binary)
    with tempfile.TemporaryDirectory(prefix="treedale-ownership-overflow-") as directory:
        command_overflow_rolls_back(Path(directory) / "capacity.sqlite")
    print("Command-level receipt ownership overflow rollback passed.")

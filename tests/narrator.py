"""A stub model can fail narration and retry without charging the actor twice."""

import json
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile

from encounters import create
from actor_effects import caster
from smoke import run
from willowbank import play


def model(log, fail):
    request = json.load(sys.stdin)
    with open(log, "a", encoding="utf-8") as output:
        output.write(request["phase"] + "\n")
    if fail == "cast":
        target = {"kind": "npc", "id": "helper"}
        if request["phase"] == "propose":
            assert request["state"]["concentration"] is None
            print(json.dumps({"cast": {"spell": "enlarge-reduce", "variant": "enlarge", "target": target}}))
        else:
            assert request["resolution"]["details"]["events"][0]["target"] == target
            assert request["resolution"]["rolls"] == []
            assert request["state"]["effect_target"]["id"] == "helper"
            print("The helper grows taller.")
        return
    if request["phase"] == "propose":
        assert "Reed" not in request["jobs"] and "[player]" in request["jobs"]
        print(json.dumps({"action": "deliver", "target": "seed"}))
    elif request["phase"] == "draft-delivery":
        print(json.dumps({"title": "Orchard seed", "issuer": "farmer", "rival": "porter",
                          "destination": "South Road", "reward": 16, "window": 120}))
    else:
        assert "receive 16 cp" in request["recorded_outcome"]
        if fail == "fail":
            sys.exit(1)
        print("The buyer takes the seed parcel and counts coins into your hand.")


def main():
    root = Path(__file__).resolve().parents[1]
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="treedale-narration-") as directory:
        save = Path(directory) / "world.sqlite"
        log = Path(directory) / "model.log"
        create(save)
        run("npc-add", save, "farmer", "Orchard Grower", "Willowbank", "guard")
        run("npc-add", save, "porter", "Porter", "Willowbank", "guard")
        adapter = [sys.executable, root / "narrator.py", "--engine", binary, "--model", sys.executable,
                   f"--model-arg={Path(__file__).resolve()}", "--model-arg=stub", f"--model-arg={log}"]
        offer = [*adapter, "--model-arg=ok", "--draft-delivery", save, "worker", "seed",
                 "The grower needs a parcel delivered."]
        unfunded = subprocess.run(offer, check=False, capture_output=True, text=True)
        assert unfunded.returncode == 1 and "cannot cover" in unfunded.stderr
        run("npc-purse", save, "farmer", "16")
        funded = subprocess.run(offer, check=False, capture_output=True, text=True)
        assert funded.returncode == 0 and "reward set aside" in funded.stdout
        play(save, "claim", "take-job", "seed")
        play(save, "road", "move", "South Road")

        def turn(fail):
            return subprocess.run(
                [*adapter, f"--model-arg={fail}", save, "worker", "pay-for-seed", "Hand the parcel over."],
                check=False, capture_output=True, text=True,
            )

        failure = turn("fail")
        assert failure.returncode == 1 and "receive 16 cp" in failure.stdout, failure
        retry = turn("ok")
        assert retry.returncode == 0 and "buyer takes the seed parcel" in retry.stdout, retry
        assert log.read_text(encoding="utf-8").splitlines() == [
            "draft-delivery", "draft-delivery", "propose", "narrate", "narrate",
        ]
        with sqlite3.connect(save) as db:
            assert db.execute("SELECT copper FROM play_state").fetchone() == (18,)
            assert db.execute("SELECT count(*) FROM game_event WHERE id='pay-for-seed'").fetchone() == (1,)
        magic_save = Path(directory) / "magic.sqlite"
        caster(magic_save)
        run("npc-add", magic_save, "helper", "Helper", "Willowbank", "guard")
        run("npc-size-consent", magic_save, "helper", "yes")
        outcome = subprocess.run(
            [*adapter, "--model-arg=cast", magic_save, "worker", "enlarge-helper", "Make the helper larger."],
            check=False, capture_output=True, text=True,
        )
        assert outcome.returncode == 0 and "helper grows taller" in outcome.stdout, outcome
    print("Model proposals and narration retry against the journal passed.")


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "stub":
        model(*sys.argv[2:])
    else:
        main()

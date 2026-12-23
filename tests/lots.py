"""Independent M17 lots, carrying, knowledge and settlement boundaries."""
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import sqlite3
import sys
import tempfile

from smoke import BIN, run

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from rehearsal import Rehearsal

WORLD = ROOT/'fixtures/independent.odm.workshop'
DRAFT = ROOT/'fixtures/discovery.json'


def draft(path, **patch):
    doc = json.loads(DRAFT.read_text())
    lot = dict(lot="scales", coins=12000, unitCp=1, taxPercent=0)
    lot.update(patch)
    doc["layout"]["discoveries"][0].update(lot)
    path.write_text(json.dumps(doc))


def reject(t, action, arg):
    t.run("dm","act","invalid","guest",action,arg,fail=True)


def build(root):
    path = root/"map.json"
    save = root/"test.sqlite"
    t = Rehearsal(BIN,save,"guest")
    t.run("init",WORLD)
    for bad in [dict(coins=0),dict(coins=True),dict(lot="bad id"),dict(lot="x\0y"),
                dict(unitCp=5),dict(taxPercent=9),dict(collector="unused"),
                dict(taxPercent=10,collector="missing"),dict(taxPercent=100,collector="desk"),dict(lot=None)]:
        draft(path,**bad)
        t.run("scene-prepare",path,fail=True)
    draft(path)
    t.run("scene-prepare",path)
    t.run("actor-add","guest","Walker","1","10","14","14","14","10","10")
    t.act("start","start")
    t.act("go","move","North Track")
    t.run("npc-add","pip","Pip","North Track","guard")
    t.run("npc-side","pip","party")
    t.act("join","recruit","pip")
    return t


def test(t):
    assert "scales" not in str(t.state())
    reject(t,"recover-lot","scales 1")
    t.act("sighted","investigate","npc:pip prop:scale","--dice","20")
    reject(t,"recover-lot","scales 1")
    t.act("found","investigate","player prop:scale","--dice","20")
    t.act("step","approach","bay")
    reject(t,"recover-lot","scales 1")
    t.act("back","approach","hall")
    for amount in ("0","-1","100x","12001","12000","9999999999999"):
        reject(t,"recover-lot","scales "+amount)
    before = t.run("load")
    got=t.act("first","recover-lot","scales 5000")
    assert got["lot"]["heldCp"]==5000 and got["lot"]["stamped"]
    assert "Carrying 103.20" in t.run("load"), (before,t.run("load"))
    assert t.dm("look","inventory")["inventory"] == t.state()["inventory"]
    reject(t,"declare-lot","scales")
    reject(t,"settle-lot","scales npc:pip 5001")
    reject(t,"settle-lot","scales npc:pip 0")
    reject(t,"settle-lot","scales npc:ghost 5")
    t.act("away","stay","pip")
    t.act("walk","move","Haven")
    reject(t,"settle-lot","scales npc:pip 2000")
    t.act("rejoin","move","North Track")
    args=("act","divide","guest","settle-lot","scales npc:pip 2000")
    with sqlite3.connect(t.save) as db:
        db.execute("CREATE TRIGGER stop BEFORE INSERT ON dm_receipt BEGIN SELECT RAISE(ABORT,'stop'); END")
    t.run("dm",*args,fail=True)
    with sqlite3.connect(t.save) as db:
        db.execute("DROP TRIGGER stop")
    with ThreadPoolExecutor(2) as workers:
        pair=list(workers.map(lambda _: t.dm(*args),range(2)))
    assert pair[0]==pair[1]==t.dm("receipt","divide")
    assert pair[0]["lot"]["recipient"]=="Pip"
    assert pair[0]["cpDelta"]==3000 and pair[0]["lot"]["shareCp"]==2000
    assert t.state()["self"]["cp"]==3037
    assert "lots" not in t.state()["inventory"]
    reject(t,"settle-lot","scales")
    reject(t,"recover-lot","scales 7001")
    t.act("rest","recover-lot","scales 7000")
    t.act("pay","settle-lot","scales")
    reject(t,"recover-lot","scales 1")
    assert t.dm(*args)==pair[0] and t.state()["self"]["cp"]==10037
    with sqlite3.connect(t.save) as db:
        assert db.execute("SELECT taken,held,paid,settled FROM coin_lot").fetchone()==(12000,0,0,12000)
        assert db.execute("SELECT copper FROM npc_purse WHERE npc_id='pip'").fetchone()==(2000,)
        assert not db.execute("PRAGMA foreign_key_check").fetchall()


def batches(root):
    # Fractional copper tax rounds once across trips. A zero net first
    # collection still leaves all other coins available.
    path=root/"batches.json"
    draft(path,coins=17,taxPercent=10,collector="desk")
    doc=json.loads(path.read_text())
    doc["layout"]["services"]=[dict(id="desk",name="Office",area="hall",priceCp=5,validSeconds=3600)]
    path.write_text(json.dumps(doc))
    t=Rehearsal(BIN,root/"batches.sqlite","guest")
    t.prepare_world(WORLD,[path],["Walker","1","10","14","14","14","10","10"])
    t.act("go","move","North Track")
    t.act("find","investigate","player prop:scale","--dice","20")
    for i,(count,due) in enumerate([(1,1),(7,0),(9,1)]):
        t.act(f"take-{i}","recover-lot",f"scales {count}")
        receipt=t.act(f"declare-{i}","declare-lot","scales")
        assert receipt["lot"]["taxCp"]==due
        reject(t,"declare-lot","scales")
        if count>due:
            reject(t,"recover-lot","scales 1")
            assert t.act(f"cash-{i}","settle-lot","scales")["cpDelta"]==count-due
    assert t.state()["self"]["cp"]==52


def migration(root):
    t=Rehearsal(BIN,root/"old.sqlite","guest")
    t.run("init",WORLD)
    t.run("actor-add","guest","Walker","1","10","14","14","14","10","10")
    t.act("open","start")
    before=t.state()
    with sqlite3.connect(t.save) as db:
        db.executescript("DROP TABLE coin_lot; PRAGMA user_version=80;")
    t.run("load")
    assert before==t.state()
    with sqlite3.connect(t.save) as db:
        assert db.execute("PRAGMA user_version").fetchone()==(81,)
        assert db.execute("SELECT count(*) FROM coin_lot").fetchone()==(0,)


with tempfile.TemporaryDirectory(prefix="lots-") as tmp:
    root=Path(tmp)
    test(build(root))
    batches(root)
    migration(root)
    print("Coin lots, load, evidence, reunion, rollback, concurrent settlement and migration passed.")

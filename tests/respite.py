"""Nested location, reversible travel, world clock, scene handoff and replay."""
import json
from pathlib import Path
import sqlite3
import tempfile
from smoke import run, BUNDLE
from willowbank import play
from spell_slots import look
from hazards import add_mage

fixture = Path(__file__).resolve().parents[1] / 'fixtures' / 'vessel-interior.json'
vessel = "Genie's Vessel"


def start(name, profile='dao-v8'):
    s = root / (name + '.sqlite')
    run('init', s, BUNDLE)
    run('actor-add', s, 'worker', 'Trial', '3', '8', '14', '14', '8', '12', '18', 'deception')
    play(s,'start','start',profile)
    return s


def dm(s,*args):
    return json.loads(run('dm',s,*args))


def query(s,sql):
    with sqlite3.connect(s) as db:
        return db.execute(sql).fetchall()


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    s = start('old','dao-v7')
    play(s,'old','enter-vessel',fail=True)
    assert 'respite' not in look(s)
    s = start('first')
    brief = dm(s,'look','vessel')['interior']
    assert not brief['opened'] and not brief['prepared'] and brief['limitSeconds'] == 14400
    assert brief['carried'] and brief['entrances'] == []
    original = query(s,'SELECT * FROM inventory ORDER BY id')
    play(s,'armor','cast','armor-of-agathys')
    play(s,'abort','enter-vessel','--dice','1',fail=True)
    assert dm(s,'look','vessel')['interior'] == brief
    cmd = ('act','enter','worker','enter-vessel')
    receipt = dm(s,*cmd)
    assert receipt == dm(s,*cmd)
    v = dm(s,'resume')
    assert v['surroundings']['location'] == brief['location'] and v['respite']['returnTo'] == 'Willowbank'
    inside = dm(s,'look','vessel')['interior']
    assert inside['vessel'] == brief['vessel'] == vessel and inside['maxAreaSpan'] == 8
    assert not v['vesselCarried'] and v['respite']['remaining'] == 14400
    assert json.loads(run('scene-draft',s,brief['location'])) == json.loads(fixture.read_text())
    play(s,'examine','examine-prop','lamp')
    for i, (action,target) in enumerate([('enter-vessel',''),('move','Willowbank'),('long-rest',''),
                                        ('fight','foe'),('remove-item',vessel),('accept','')]):
        play(s,f'bad{i}',action,target,fail=True)
    play(s,'rest','short-rest')
    assert look(s)['spell_slots'][1] == 2 and 'temporary_hp' not in look(s)
    assert dm(s,'resume')['respite']['remaining'] == 10800
    leave = ('act','leave','worker','exit-vessel')
    assert dm(s,*leave) == dm(s,*leave)
    assert query(s,'SELECT * FROM inventory ORDER BY id') == original
    assert look(s)['location'] == 'Willowbank'
    play(s,'early','enter-vessel',fail=True)
    play(s,'long','long-rest')
    play(s,'again','enter-vessel')
    assert dm(s,'look','vessel')['interior']['opened']
    print('Pinned default, entry, DM replay, isolation, rest, exit and reuse passed')

    from scenes import props, scene, WASH
    s = start('custom')
    handoff = dm(s,'look','vessel')['interior']
    draft = json.loads(fixture.read_text())
    draft.update(location=handoff['location'],scene_id='test-chamber',revision=7)
    draft['layout']['entrances'] = handoff['entrances']
    draft['objects'][2]['description'] = 'Light spills from a carved crystal.'
    custom = root / 'chamber.json'
    custom.write_text(json.dumps(draft))
    run('scene-prepare',s,custom)
    prepared = dm(s,'look','vessel')['interior']
    assert prepared['sceneId'] == 'test-chamber' and prepared['revision'] == 7 and not prepared['opened']
    run('scene-prepare',s,WASH)
    play(s,'travel','move','Willowbank Cookhouse')
    play(s,'clear','shift-prop','cabinet')
    play(s,'store','approach','linen-store')
    assert scene(s)['area'] == 'linen-store'
    play(s,'enter','enter-vessel')
    assert dm(s,'resume')['surroundings']['scene'] == 'test-chamber'
    assert set(props(s)) == {'lamp','table','cushions'}
    play(s,'dark','douse-prop','lamp')
    assert not props(s)['lamp']['lit']
    run('scene-prepare',s,fixture,fail=True)
    play(s,'leave','exit-vessel')
    assert scene(s)['area'] == 'linen-store' and props(s)['cabinet']['moved']
    play(s,'cross','approach','wash-floor')
    play(s,'back','move','Willowbank')
    play(s,'rest','long-rest')
    play(s,'again','enter-vessel')
    assert not props(s)['lamp']['lit'] and json.loads(run('scene-draft',s,'test-chamber')) == draft
    play(s,'return','exit-vessel')
    assert look(s)['location'] == 'Willowbank'
    print('Generated draft, persistent prop changes, movable anchor and exact area return passed')

    s = start('expiry')
    play(s,'enter','enter-vessel')
    initial = look(s)['seconds']
    for i in range(3):
        play(s,f'rest{i}','short-rest')
    play(s,'wait','wait','1')
    play(s,'long','short-rest',fail=True)
    assert look(s)['respite']['remaining'] == 3540
    end = (initial + 14400) % 86400
    cmd = ('act','time','worker','wait-until',f'{end//3600:02}:{end//60%60:02}')
    ret = dm(s,*cmd)
    assert ret == dm(s,*cmd) and ret['respite']['remaining'] == 0
    assert look(s)['seconds'] == initial+14400 and look(s)['location'] == 'Willowbank'
    play(s,'again','enter-vessel',fail=True)
    print('Clock boundary, forced return and interrupted rest rejection passed')

    s = start('bounded')
    bad = json.loads(fixture.read_text())
    bad['layout']['areas'][0]['width'] = 9
    custom.write_text(json.dumps(bad))
    run('scene-prepare',s,custom,fail=True)
    assert not dm(s,'look','vessel')['interior']['prepared']
    play(s,'enter','enter-vessel')
    play(s,'short','short-rest')
    play(s,'short2','short-rest')
    play(s,'short3','short-rest')
    for i in range(5):
        play(s,f'ten{i}','wait','10')
    play(s,'dark','douse-prop','lamp')
    before = look(s)
    assert before['respite']['remaining'] == 594
    play(s,'clock','wait','10')
    assert look(s)['seconds'] - before['seconds'] == 594
    assert look(s)['location'] == 'Willowbank'
    print('Draft bounds and exact ejection during a longer wait passed')

    s = start('identity')
    play(s,'lost','remove-item',vessel)
    with sqlite3.connect(s) as db:
        db.execute("INSERT INTO inventory(name,quantity) VALUES(?,1)",(vessel,))
    assert not dm(s,'resume')['vesselCarried']
    play(s,'copy','enter-vessel',fail=True)
    add_mage(s,9)
    play(s,'copy-wrath','cast','eldritch-blast wrath mage',fail=True)
    s = start('battle')
    add_mage(s,9)
    play(s,'combat','enter-vessel',fail=True)
    assert not look(s)['respite']['spent']
    print('Bound identity and combat guard passed')

    s = start('upgrade','dao-v7')
    with sqlite3.connect(s) as db:
        db.executescript('DROP TABLE vessel_space; PRAGMA user_version=65;')
    play(s,'upgrade','wait','1')
    assert 'respite' not in look(s) and look(s)['vessel_carried']
    assert query(s,'PRAGMA user_version') == [(81,)]
    print('Schema 65 upgrade retains the earlier vessel behavior')

    s = start('outside-clock')
    run('npc-add',s,'courier','Courier','Willowbank','guard')
    run('npc-schedule',s,'courier','South Road','0')
    play(s,'enter','enter-vessel')
    assert 'on the road from Willowbank' in run('npc',s,'courier')
    play(s,'wait','wait','2')
    assert 'South Road' in run('npc',s,'courier') and 'on the road' not in run('npc',s,'courier')
    assert 'Courier' not in run('look',s)
    play(s,'bad-exit','exit-vessel','--dice','1',fail=True)
    assert look(s)['respite']['remaining'] == 14280 and not look(s)['vessel_carried']
    play(s,'exit','exit-vessel')
    assert look(s)['vessel_carried'] and look(s)['location'] == 'Willowbank'
    print('Exterior NPC travel and failed exit rollback passed')

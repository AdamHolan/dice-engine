"""Additional standalone continuity tests. Only temporary files and subprocesses."""
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
import json
import os
import sqlite3
import subprocess
import tempfile
from pathlib import Path

from scenes import MILL
from smoke import BIN, digest, run
from willowbank import start


def dm(*args, fail=False, doc=None):
    before = digest(save)
    data = json.dumps(doc) if doc is not None else None
    p = subprocess.run([BIN, 'dm', save, *args], input=data, text=True, capture_output=True, timeout=15)
    if fail:
        assert p.returncode and not p.stdout and digest(save) == before, p
        assert 'secret' not in p.stderr and 'worker' not in p.stderr, p
        return
    assert not p.returncode and not p.stderr, p
    if args[0] not in ('remember', 'act'):
        assert digest(save) == before
    if 'gm' not in args:
        assert 'secret' not in p.stdout and '"worker"' not in p.stdout, p
    return json.loads(p.stdout)


def remember(key, *facts, fail=False):
    return dm('remember', key, '-', doc={'facts': list(facts)}, fail=fail)


def act(key, *args, fail=False):
    return dm('act', key, 'worker', *args, fail=fail)


def known(who='player'):
    return {r['key']: r['value'] for r in dm('facts', who)}


def knowledge():
    start(save)
    assert dm('journal') == dm('facts') == []
    rumor = dict(kind='knowledge', key='news', value='The cart is late.', audience=['player','npc:len'])
    private = dict(kind='knowledge', key='cause', value='secret', audience=['gm'])
    for bad in (dict(private, audience=[]), dict(private, audience=['everyone']),
                dict(private, audience=[None]), dict(private, audience=['npc:']),
                dict(private, event='not-real'), dict(private, kind='hp'),
                dict(private, replaces='missing'), dict(private, unexpected=1)):
        remember('bad', rumor, bad, fail=True)
    remember('bad', rumor, rumor, fail=True)
    first = remember('word', rumor, private)
    assert first == dm('receipt','word') == remember('word', rumor, private)
    remember('word', rumor, fail=True)
    act('word', 'wait', '1', fail=True)
    dm('act', 'word', 'worker', 'check', 'perception', '12', fail=True)
    with closing(sqlite3.connect(save)) as db:
        db.execute("CREATE TRIGGER abort_memory BEFORE INSERT ON dm_receipt BEGIN SELECT RAISE(ABORT,'secret'); END")
    remember('abort',dict(rumor,key='another'),fail=True)
    with closing(sqlite3.connect(save)) as db:
        db.execute('DROP TRIGGER abort_memory')
    assert known() == known('npc:len') == {'news':rumor['value']}
    assert not known('npc:mara') and 'secret' in str(dm('facts','gm'))
    assert 'secret' in str(dm('journal','gm'))
    assert 'word' not in str(dm('journal','npc:len'))
    act('minute','wait','1')
    correction = dict(rumor, value='The cart arrived.', audience=['player'], summary='Heard at the gate.')
    remember('revision', correction, fail=True)
    remember('revision', dict(correction, replaces='stale'), fail=True)
    correction['replaces'] = 'word'
    assert remember('revision', correction) == dm('receipt','revision')
    assert known('npc:len') == {'news':rumor['value']} and known() == {'news':correction['value']}
    assert dm('checkpoint') == dm('resume')
    assert dm('resume')['surroundings']['knowledge'] == known()
    assert [r.get('value', r.get('action')) for r in dm('journal')] == [rumor['value'], 'wait', correction['value']]
    assert dm('journal')[-1]['summary'] == correction['summary']
    remember('remove', dict(correction, replaces='revision', value=None))
    assert not known() and known('npc:len')['news'] == rumor['value']
    assert len(dm('journal','npc:len')) == 1
    assert dm('journal','npc:mara') == []
    dm('facts','invalid',fail=True)


def recovery():
    start(save)
    run('scene-prepare',save,MILL)
    act('road','move','South Road')
    act('discard','remove-item','Quarterstaff|1')
    note = dict(kind='drop', key='tool', audience=['player'], event='discard',
                scene='south-road-millrace', revision=1, area='covered-walk',
                value=dict(item='Quarterstaff', where='Under the roof', recoverable=True))
    for bad in (dict(note,area='side-channel'), dict(note,area='unknown'), dict(note,revision=3), dict(note,event='road'),
                dict(note,value=dict(note['value'],item='Diamond'))):
        remember('drop',bad,fail=True)
    remember('drop', note, dict(note,key='duplicate'),fail=True)
    remember('drop',note)
    remember('duplicate',dict(note,key='duplicate'),fail=True)
    act('retrieve','recover-drop','tool','--dice','1',fail=True)
    assert 'tool' in known()
    with ThreadPoolExecutor(max_workers=2) as pool:
        a,b = pool.map(lambda _: act('retrieve','recover-drop','tool'),range(2))
    assert a == b and a['items'] == [['Quarterstaff',1]]
    assert not known()
    act('second','recover-drop','tool',fail=True)
    with closing(sqlite3.connect(save)) as db:
        assert not db.execute('pragma foreign_key_check').fetchall()
        assert db.execute('select count(*) from dm_recovery').fetchone() == (1,)


os.environ.pop('TREEDALE_PACK',None)
with tempfile.TemporaryDirectory() as root:
    for test in (knowledge, recovery):
        save = Path(root) / (test.__name__+'.sqlite')
        test()
print('DM memory, knowledge separation, journal and recovery passed.')

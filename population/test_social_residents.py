"""Compare generated E6 residents to gameplay, reopening the file on every call."""
from copy import deepcopy
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from preferences import Experiment, FIT

BUILD = Path(sys.argv[1]).resolve()
ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT/'fixtures/green-residents.json'


def source_profiles(seed, size, ids):
    rows = []
    for wide in (0, 1):
        e = Experiment(size, seed, BUILD, wide=wide)
        state = e.start()
        e.step(state, FIT)
        sample = []
        for i in ids:
            traits = e.inspect(state, i)['temperament']
            traits['risk'] = traits.pop('risk_tolerance')
            sample.append(traits)
        rows.append(sample)
    assert rows[0] == rows[1]
    return rows[0]


def run(save):
    def cli(op, *args, doc=None, reject=False):
        result = subprocess.run([BUILD/'treedale', op, save, *args], text=True, capture_output=True,
                                input=json.dumps(doc) if doc else None, timeout=10)
        if reject:
            assert result.returncode == 1 and not result.stdout, (args, result)
            assert 'Continuity conflict' in result.stderr or 'DM action rejected' in result.stderr
        else:
            assert result.returncode == 0 and not result.stderr, (args, result)
            if op == 'dm':
                return json.loads(result.stdout)

    def remember(request, doc, reject=False):
        return cli('dm', 'remember', request, '-', doc=doc, reject=reject)

    def act(key, *args, reject=False):
        return cli('dm', 'act', key, 'worker', *args, reject=reject)

    def profiles():
        return {v['npc']:v for entry in cli('dm', 'facts', 'gm')
                if entry['fact']['kind']=='temperament' for v in [entry['fact']['value']]}

    cli('init', ROOT/'fixtures/village.odm.workshop')
    cli('actor-add', 'worker', 'Traveler', '1', '14', '14', '14', '10', '12', '10', 'perception')
    village = json.loads((ROOT/'fixtures/village.odm.workshop').read_text())
    for site, place in (('green','Willowbank'), ('granary','Willowbank Granary')):
        exits = next(row['connections'] for row in village['locations'] if row['name'] == place)
        scene = save.parent / f'{site}.json'
        scene.write_text(json.dumps({
            'scene_id': 'willowbank-'+site, 'schema_version': 1, 'revision': 1,
            'location': place, 'description': 'A meeting place.', 'ambient_light': True, 'objects': [],
            'layout': {
                'start_area': 'square', 'links': [], 'placements': [],
                'areas': [dict(id='square', name='Square', x=1, y=1, width=6, height=6)],
                'entrances': [dict(destination=name, area='square', x=x, y=2)
                              for x, name in enumerate(exits, 1)],
            },
        }))
        cli('scene-prepare', scene)
    cli('play', 'arrival', 'worker', 'start')
    for npc in ('guide','porter','other','last'):
        cli('npc-add', npc, npc.title(), 'Willowbank', 'guard')
    cli('npc-side', 'guide', 'party')
    assert cli('dm', 'resume')['surroundings']['scene'] == 'willowbank-green'
    doc = json.loads(FIXTURE.read_text())
    # The first participant must not be written if the second is invalid.
    for change in ({'resident':2}, {'count':4}, {'count':1000001}, {'seed':-1},
                   {'seed':2**32}, {'seed':True}, {'resident':100}, {'resident':-1},
                   {'resident':4294967297}, {'resident':1.0}, {'resident':'1'}, {'extra':1}):
        invalid = deepcopy(doc)
        invalid['facts'][1]['value']['e6'].update(change)
        remember('prep', invalid, reject=True)
    for change in ({'attitude':4}, {'precision':8}, {'e6':None}, {'npc':'missing'}):
        invalid = deepcopy(doc)
        invalid['facts'][1]['value'].update(change)
        remember('prep', invalid, reject=True)
    assert cli('dm','journal','gm') == []
    receipt = remember('prep', doc)
    expected = {f['value']['npc']:dict(f['value'], **traits)
                for f,traits in zip(doc['facts'], source_profiles(42,100,[2,1]), strict=True)}
    assert profiles() == expected
    assert cli('dm','facts','player') == cli('dm','facts','npc:guide') == []
    first = act('green1','social','guide directions ask','--dice','12')
    other = act('green2','social','porter directions ask','--dice','12')
    assert (first['dc'],first['response']) == (10,'answers')
    assert (other['dc'],other['response']) == (14,'asks-for-assurance')
    act('join','recruit','guide')
    act('travel','move','Willowbank Granary')
    view = cli('dm','resume')
    assert view['surroundings']['scene'] == 'willowbank-granary'
    assert remember('prep',doc) == receipt
    assert profiles() == expected
    assert act('green1','social','guide directions ask','--dice','12') == first
    act('again','social','guide directions ask','--dice','20',reject=True)
    act('absent','social','porter bins ask','--dice','20',reject=True)
    second = act('inside','social','guide bins ask','--dice','9')
    assert (second['dc'],second['success']) == (9,True)
    assert cli('dm','receipt','green1') == first
    public = json.dumps([view,cli('dm','journal','player')])
    assert not any(s in public for s in ('temperament','sociability','precision','attitude','resident','"e6"'))
    changed = deepcopy(doc)
    changed['facts'][0]['value']['e6']['resident'] = 0
    remember('prep',changed,reject=True)
    remember('new',changed,reject=True)
    # A different declared population size cannot create a second identity.
    new = deepcopy(doc['facts'][0])
    new['key'] = 'other-profile'
    new['value']['npc'] = 'other'
    new['value']['e6']['count'] = 101
    remember('double',dict(facts=[new]),reject=True)
    assert profiles() == expected
    for seed,npc,index in ((0,'other',0),(2**32-1,'last',4)):
        value = dict(npc=npc,attitude=-1,e6=dict(count=5,seed=seed,resident=index))
        fact = dict(key=npc+'-profile',kind='temperament',value=value,audience=['gm'])
        remember('edge-'+npc,dict(facts=[fact]))
        assert profiles()[npc] == dict(value,**source_profiles(seed,5,[index])[0])


if __name__ == '__main__':
    with TemporaryDirectory() as tmp:
        run(Path(tmp)/'social.sqlite')
    print('PASS E6 packed and wide profiles, two scenes, attitude, replay, privacy and invalid batches')

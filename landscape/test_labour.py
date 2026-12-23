"""Independent checks on the generic calculator and the Treedale adapter."""
import hashlib
import json
import sqlite3
import sys
from labour import ROOT, Plot, PROFILE, engine, calculate, analyse, batches

fn=engine(sys.argv[1])
# Independent single-plot example with enough daylight for just three
# hours on site after a two-hour walk.
rates=dict(PROFILE['rates'],hours_per_day=5,walk_speed=2,loaded_speed=1,
           establish_per_ha=3,tend_per_ha=8,harvest_per_ha=4,rounds=2,
           payload=10,food_mass=25)
w=calculate(fn,[Plot(1,1,2,1)],True,rates=rates)
assert w['loads']==3 and w['visits']==7 and w['walking']==14
assert w['carrying']==9 and w['peak']==17 and w['total']==38
assert calculate(fn,[Plot(1,1,2,1)],False,rates=rates)['total']==33
assert calculate(fn,[],True)['total']==0
for changes in [dict(payload=0),dict(rounds=2.5),dict(hours_per_day=2),dict(walk_speed=float('nan'))]:
    try:
        calculate(fn,[Plot(1,1,2,1)],True,rates=dict(rates,**changes))
    except ValueError:
        pass
    else:
        raise AssertionError(changes)
assert len(batches([[1],[8],[10]],{1:1,8:2,10:3},[(500,)]*11,True))==2

payload=(ROOT/'labour_results.json').read_text()
with sqlite3.connect((ROOT/'labour.sqlite').as_uri()+'?mode=ro',uri=True) as db:
    assert db.execute('SELECT report FROM trials WHERE id=?',
                      (hashlib.sha256(payload.encode()).hexdigest(),)).fetchone()==(payload,)
report=json.loads(payload)
original=json.loads((ROOT/'subsistence.json').read_text())
assert len(report['maps'])==len(original)==3
for m,meta in zip(report['maps'],original):
    assert analyse(fn,meta)==m
    for cases,t in zip(m['cases'],meta['trials']):
        for k,a in enumerate(cases):
            assert a['plans'][1]['batches']<=a['patches']
            for mode in a['plans']:
                baseline,poor,cart=mode['scenarios']
                first,late=baseline
                assert abs(first['total']-sum(first[x] for x in ['setup','tending','harvest','walking','carrying']))<.0001
                assert first['total']>=late['total'] and late['setup']==0
                assert first['peak']==late['peak'] and first['peak']<=first['total']
                assert abs(poor[0]['food']-.8*first['food'])<.0001
                assert cart[0]['food']==first['food'] and cart[0]['loads']<=first['loads']
                if k<5:
                    expected=sum(v*n for v,n in zip(PROFILE['food_per_ha'],t['options'][k]['counts']))/400
                    assert abs(expected-first['food'])<.0001
            assert a['plans'][0]['scenarios'][0][0]['food']==a['plans'][1]['scenarios'][0][0]['food']
        assert cases[-1]['small']==0 and cases[-1]['patches']<=cases[-2]['patches']
print('Generic trip accounting, workload sensitivity, all archived yields and replay passed')

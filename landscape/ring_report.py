"""Check paired trials and draw the local comparison without a web server."""
import json
import math
import statistics as st

import settlement as s


def shape(points):
    radii=[math.hypot(x,y) for x,y in points]
    angles=sorted(math.degrees(math.atan2(y,x))%360 for x,y in points)
    gaps=[b-a for a,b in zip(angles,angles[1:]+[angles[0]+360])]
    return dict(points=points,cv=st.pstdev(radii)/st.mean(radii),gap=max(gaps),
                near=round(min(radii)),far=round(max(radii)))


def passes(r,limits):
    return r['cv']<=limits[0] and r['gap']<=limits[1]


def report():
    assert shape([(1,0),(0,1),(-1,0),(0,-1)])['gap']==90
    assert shape([(1,0),(0,1),(1,1)])['gap']==270
    rows=json.loads((s.ROOT/'rings.json').read_text())
    baseline=json.loads((s.ROOT/'settlement.json').read_text())
    assert len(rows)==306
    data=[]
    orders=None
    modes=['original','free']
    for src,rec in zip(baseline,s.subsistence.SURVEYS):
        world=s.woods(rec)
        assert src['parent']==world['parent']
        w=world['w']
        y,x=divmod(world['common'],w)
        group=[row for row in rows if row['detail']==src['detail']]
        current=[tuple(row['order']) for row in group]
        assert len(set(current))==len(group)==102 and (orders is None or current==orders)
        orders=current
        for i,row in enumerate(group):
            assert sorted(row['order'])==list(range(1,8))
            if i<2:
                history=src['runs'][i]['history']
                assert row['original']==[r['site'] for r in history]
                assert row['order']==[r['id'] for r in history]
            for mode in modes:
                sites=row[mode]
                assert len(sites)==7
                used=world['reserved']|{world['bank']}
                for site in sites:
                    assert 0<=site<w*world['h'] and world['quality'][site]
                    patch=s.square(site,w,2)
                    assert used.isdisjoint(patch) and not any(world['water'][a] for a in patch)
                    used.update(patch)
                row[mode]=shape([((a%w-x)*world['metres'],(a//w-y)*world['metres']) for a in sites])
        data.append(group)
    ref=data[0][0]['original']
    print('Forest 7 forward',data[0][0])
    for limits in [(.2,90),(.3,120),(ref['cv'],ref['gap'])]:
        print('limits',limits)
        for group in data:
            counts=[sum(passes(row[k],limits) for row in group[2:]) for k in modes]
            both=sum(all(passes(row[k],limits) for k in modes) for row in group[2:])
            print(group[0]['detail'],counts,'both',both)
    for group in data:
        for mode in modes:
            print(group[0]['detail'],mode,'medians',
                  [round(st.median(row[mode][key] for row in group[2:]),3) for key in ('cv','gap')],
                  'distinct',len({tuple(sorted(row[mode]['points'])) for row in group[2:]}))
    template=(s.ROOT/'ring_template.html').read_text()
    (s.ROOT/'rings.html').write_text(template.replace('__DATA__',json.dumps(data,separators=(',',':'))))


if __name__=='__main__':
    report()

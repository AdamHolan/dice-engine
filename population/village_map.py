"""Render a portable inspector from actual C1 route and simulation results."""
import json
from pathlib import Path

from village import paired, SITES


def export(v,row):
    routes = {h:[[v.walk.cost(h,x),v.walk.path(h,x)] for x in v.work[:6]] for h in v.homes}
    freight = [[v.cart.cost(y,x),v.cart.path(y,x)] for y,x in zip(v.yards,v.work)]
    edges = [[a,b,bool(cost[1]),*[round(flow[a,b]/v.t.days,2) for flow in v.paths]]
             for (a,b),cost in v.roads.items()]
    return dict(routes=routes,freight=freight,edges=edges,visits=v.visits,fees=v.fees,
                stats={k:round(x,2) for k,x in row.items() if not k.endswith('_ms')})


def render(seed=42):
    a,b,rows,_ = paired(seed)
    data = dict(seed=seed,homes=a.homes,work=a.work,names=SITES,
                runs=[export(a,rows[0]),export(b,rows[1])])
    source = Path(__file__).with_name('village_template.html').read_text()
    return source.replace('/*VILLAGE*/',json.dumps(data,separators=(',',':')))


if __name__=='__main__':
    Path(__file__).with_name('village.html').write_text(render())

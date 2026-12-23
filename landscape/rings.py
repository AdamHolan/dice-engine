"""Matched arrival orders on three saved forest surfaces."""
import itertools
import json
import multiprocessing
from pathlib import Path
import random
import sys

import settlement as s


def init(path):
    global fn, worlds
    fn=s.library(path)
    worlds=[s.woods(rec) for rec in s.subsistence.SURVEYS]


def pair(job):
    index,order=job
    world=worlds[index]
    row=dict(detail=world['detail'],order=order)
    for mode in ('original','free'):
        history=s.place(fn,world,order=order,unrestricted=mode=='free')['history']
        row[mode]=[r['site'] for r in history]
    return row


if __name__=='__main__':
    possible=list(itertools.permutations(range(1,8)))
    orders=random.Random(735).sample(possible[1:-1],100)
    jobs=list(itertools.product(range(3),[possible[0],possible[-1],*orders]))
    with multiprocessing.get_context("fork").Pool(6,init,(Path(sys.argv[1]).resolve(),)) as pool:
        rows=[]
        for row in pool.imap(pair,jobs):
            rows.append(row)
            if len(rows)%20==0:
                print(len(rows),flush=True)
    (s.ROOT/'rings.json').write_text(json.dumps(rows,separators=(',',':')))

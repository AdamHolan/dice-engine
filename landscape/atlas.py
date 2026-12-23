"""Portable local viewer. Use --id to render an existing snapshot without native code."""
import argparse
import base64
import json
from pathlib import Path
from terrain import HERE, generate, load, save


def export(db,keys):
    maps = []
    for key in keys:
        seed,data = load(db,key)
        maps.append(dict(seed=seed,key=key,body=base64.b64encode(data).decode()))
    return (HERE/'atlas_template.html').read_text().replace('/*TERRAIN*/',json.dumps(maps))


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--db',type=Path,default=HERE/'snapshots.sqlite')
    choices = parser.add_mutually_exclusive_group()
    choices.add_argument('--id',nargs='+')
    choices.add_argument('--seeds',nargs='+',type=int,default=[42,0,1,3])
    parser.add_argument('--out',type=Path,default=HERE/'atlas.html')
    args=parser.parse_args()
    keys=args.id or [save(args.db,s,generate(s)) for s in args.seeds]
    if args.out.resolve()==args.db.resolve():
        parser.error('choose a different path for the atlas')
    args.out.write_text(export(args.db,keys))
    print(args.out,*keys,sep='\n')

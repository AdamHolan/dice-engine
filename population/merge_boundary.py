"""Diagnostic probes only. Deliberately exercise ambiguous venue IDs."""
import json
import sys

from merge_audit import ROOT,setup,f


def forced(build,first,second,label):
    # Exactly two eligible diners. Keep all other residents at home.
    t=setup(256,1,build)
    for i,j in ((first,second),(second,first)):
        t.t.state[10*i+4]=4
        t.visits[15*i+11]=label
        assert t.p.data[16*i]!=t.p.data[16*j]
        assert j not in t.p.data[16*i+10:16*i+12]
    t.update(t.p.data,t.t.state,256,t.p.seed,1,t.mode|t.pairing,t.actions,
             t.meetings,t.data,t.history,t.visits)
    return sum(bool(x) for x in t.meetings)


def paired(build,unique,wide=0):
    # Twenty 85-person settlement copies, two supper sites per copy.
    size=85
    t=setup(20*size,60,build,wide,packed=True)
    p=t.p
    for i in range(p.n):
        for slot in (0,1,2):
            t.visits[15*i+3*slot+2]=0
        if unique:
            # Any one contact block can intersect at most three copies.
            t.visits[15*i+11]+=2*((i//size)%3)
    total=invalid=0
    for day in range(t.days):
        t.step()
        for i,peer in enumerate(t.meetings[day*p.n:(day+1)*p.n]):
            if not peer:
                continue
            j=i//128*128+peer-1
            total+=1
            invalid+=i//size!=j//size
            assert t.actions[i]==t.actions[j]==4
    t.validate()
    reports=[bool(p.data[p.size//4*i+12]) for i in range(p.n)]
    reports.extend(map(bool,p.news[::2]))
    return dict(eligible=total,wrong_place=invalid),reports


def experiment(build,wide=0):
    bad,x=paired(build,False,wide)
    scoped,y=paired(build,True,wide)
    return dict(ambiguous=bad,scoped=scoped,changed_reports=sum(a!=b for a,b in zip(x,y)),
                report_slots=len(x),within=forced(build,1,80,1),
                across=forced(build,1,152,1),seventh=forced(build,1,80,7))


if __name__=='__main__':
    result=experiment(f.Path(sys.argv[1]) if len(sys.argv)>1 else f.BUILD)
    print(result)
    (ROOT/'merge_boundary.json').write_text(json.dumps(result,indent=2)+'\n')

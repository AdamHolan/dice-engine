import struct
import subprocess
import sys
from environment import IDS, N, SITE, STRIDE, W, means, simulate, surface

binary = sys.argv[1]
assert len(set(IDS))==12
for seed in range(12):
    raw = surface(seed)
    water = raw[16::SITE.size]
    result = simulate(binary,seed,raw)
    assert simulate(binary,seed,raw)==result
    for i,values in enumerate(struct.iter_unpack('12B',result)):
        if water[i]:
            assert not any(values)
        else:
            assert values[9]>=values[0] and values[10]>=values[3] and values[11]>=values[6]
            assert values[7]<=values[1] and values[4]<=values[8]<=raw[i*SITE.size+17]
    assert all(min(result[k::STRIDE])<max(result[k::STRIDE]) for k in range(STRIDE))
    if seed==7:
        a,b = (means(result,water,point) for point in [(25,24),(26.25,23.75)])
        print('Seed 7 oak A / B',a,b)

# Change only the stand at a single site, then change the local drainage.
i = W*200+200
def trial(cover,water=0,rise=0):
    raw = bytearray(SITE.pack(0,0,0,1,0,0,0,0)*N)
    SITE.pack_into(raw,i*SITE.size,rise,rise,i+1,1,0,cover,0,0)
    SITE.pack_into(raw,(i+1)*SITE.size,0,0,i+1,5000,water,0,0,0)
    return simulate(binary,7,raw)[i*STRIDE:(i+1)*STRIDE]

open_land,forest = trial(0),trial(100)
assert not open_land[8] and forest[8]>0 and forest[4]>0
assert forest[7]<open_land[7] and forest[6]>open_land[6]
bank,high = trial(0,2),trial(0,2,1000)
assert bank[3]>high[3] and bank[0]>high[0]
assert bank[11]>bank[6]
bad = bytearray(raw)
struct.pack_into('=I',bad,8,N)
for malformed in [bad,b'']:
    assert subprocess.run([binary,'7'],input=malformed,stdout=subprocess.PIPE).returncode==2
print('12 snapshots, replay, masking, wet spell, canopy, bank height and input checks passed')

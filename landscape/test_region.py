import sys
from region import generate, evaluate, SITE, PROFILE, W, N

binary = sys.argv[1]
for seed in range(12):
    raw = generate(binary, seed)
    stats = evaluate(raw)
    assert 0 < stats['sea'] < 30 and 20 < stats['tip'] < 45, stats
    assert stats['flat'] > 65 and stats['nw'] > 100, stats
    assert stats['west'] > 65 and stats['south'] > 30, stats
    assert stats['wet'] and stats['lakes']
    area = 0
    east = False
    for i,(bed,surface,parent,count,water,woods,meadow,slope) in enumerate(SITE.iter_unpack(raw)):
        assert surface >= bed and count <= N and parent < N
        assert max(woods,meadow,slope) <= 100 and water <= 5
        if water == 4:
            assert bed < 0 and surface == 0
            east |= i%W == W-1
        if i == parent:
            assert i%W in (0,W-1) or i//W in (0,W-1)
            area += count
        else:
            assert abs(i%W-parent%W)<=1 and abs(i//W-parent//W)<=1
            downstream = SITE.unpack_from(raw, parent*SITE.size)
            assert downstream[1] <= surface and downstream[3] > count
    assert east and area == N
assert generate(binary,11) == raw
assert evaluate(generate(binary,11,dict(PROFILE,sea_tip_km=29)))['tip'] < stats['tip']
print('12 regional landscapes passed drainage, profile, replay and perturbation checks')

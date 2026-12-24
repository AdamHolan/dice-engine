# The Kiln Cut · Staggered entrances

[Open the offline atlas](../../build/env1a/atlas.html)

From the repository root on a little-endian host with Make, Python 3.10+ and a C17 compiler, use the default build folder.

```sh
make env1 env1a
make test-env1 test-env1a
python3 -B landscape/env1a/test_atlas.py --browser
```

The last command adds three optional Chromium interaction tests. The offline atlas requires JavaScript. No server, network connection or game save is involved. Select a seed, focus on the mouths, then select the same traveler and phase in both panels with a single click. Yellow marks the selected journey. The diamond keeps showing where staging was, even after removal. The summary measures the informed walker's gain from clearance.

## Audit a journey

[results.json](../../build/env1a/results.json) records the summary, atlas cases and matching evidence in seed order. The evidence contains ENV1 inputs to the route solver, the histories and event lists, all answers and the terrain digest. Terrain pixels are embedded only in the HTML. Rebuild placements with pairs.make_pair. This example replays a shift on seed 86.

```sh
PYTHONPATH=landscape/env1a python3 -B - <<'PY'
import json, pairs
data = json.loads((pairs.BUILD / 'env1a/results.json').read_text())
case = data['evidence'][86]['shifted']
site = pairs.make_pair(86)['shifted']
assert site['id'] == case['site']
phase = case['phases']['cleared']
answers = pairs.baseline.travel.compare(case['surface'], case['histories'][phase['history']],
                                        phase['events'], data['queries'])
assert answers == phase['answers']
print(answers[0]['chosen'])
PY
```

The original ENV1 records are the full control. Summary counts use only jointly qualifying placements, except total and the two rejection lists. The hand-built examples have a separate dataset. Keep the recorded controls when testing future rules.

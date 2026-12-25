# ENV1 · The Kiln Cut

This is an offline experiment in how the purpose of an excavation affects travel. It uses the local terrain generator, two independent excavation decisions and the population route solver. It never opens a campaign save.

## Generate sites in C17

From the repository root on a little-endian host, use Make, a C17 toolchain, libm and OpenSSL 3 libcrypto. The site library, command and default site checks run without Python, an atlas or previously generated data.

```sh
make -f landscape/env1/native.mk check
build/env1-native/site 42 >build/env1-native/demo.json
build/env1-native/site --sample >build/env1-native/sites.jsonl
```

The command writes one canonical v1 JSON object per line. `--sample` emits seeds 0–99 before any listed decimal uint32 seeds. A site with no qualifying ridge has an ID and a rejection reason. Invalid arguments fail before output. Discard any partial output on a write failure.

For a C caller, link `build/env1-native/libenv1_site.a` with libm and libcrypto. See [site.h](site.h) for the caller-owned result and [test_site.c](test_site.c) for the regression cases. Treat the result as immutable. Check `west` before accessing the profile or clay. Native code can use the fields directly without JSON parsing.

## Open the experiment

From the repository root on a little-endian system with Python 3, Make and a C17 compiler, run

```sh
make test-env1
make env1
```

Open [the local atlas](../../build/env1/atlas.html) in a modern browser. The single HTML file includes all maps and comparisons. No server or network access is needed. [The raw results](../../build/env1/results.json) contain the cases, queries, events, graph parts, selected paths and summary. Regenerate the terrain using the recorded seed and verify its digest. The generated files are replaced on rebuild. The tests assume the default build directory.

## A short tour

1. The initial map is seed 42. Try **Underground** to see the two blind drives against the clay richness field. Neither helped the other crew choose a direction. The section only draws segments in the plane between the mouths.
2. Choose **Faster walk** to open seed 3. In **Abandoned**, clear the fallen staging. Select each traveler. The walker changes course, the cart cannot fit and the resident needs a report. Turn on the report and reverse the trip. The return costs differ from the outward costs.
3. Compare **First crossing** (43), **Slower cut** (24) and **No ridge** (9). Go back to **All**, then choose 67 to inspect the largest measured saving. The choice of alignment for the outer road matters here.
4. Drag the map to pan, scroll to zoom, use **At hill** to inspect the mouths and **Fit route** to include long detours. Amber traces the selected journey. A cross marks staging. The surface uses shaded relief and contours. Underground shading shows the interpolated richness of the synthetic seam. The route solver uses sampled cells and recorded graph junctions. Smooth colors and intersecting lines on screen do not create new passages.

## Implementation boundaries

- [Shared inputs](inputs.py) pin the selected ridge, units and limits. The [worked example](example.json) has invented times and is tested separately from the sample.
- [Surface](surface.py) and [native search](surface.c) minimize the round trip for one alignment per link. The road skirts high ground between the mouths. Water is impassable. Cart-capable tracks take priority, with a foot fallback. Travelers compare those surveyed tracks. Unrestricted cross-country movement could yield very different savings.
- [Excavation](workings.py) calls the [native digger](workings.c) once per face. Each selects a full cardinal advance by local clay yield less a turn cost, under budget, grade and cover constraints. Exact shared stations connect drives. A covered interior station can hold a removable obstruction. Abandonment preserves the worked geometry.
- [Travel](travel.py) calls the native village solver on the directed graph for each mode and set of accessible edges. [The comparison](experiment.py) supplies matched inspections and one explicit report. No autonomous rumor propagation or NPC scheduling occurs. The atlas switches recorded counterfactuals. It does not write back to the data.
- [Integration tests](test_experiment.py) independently enumerate the small graphs, replay JSON and event retries, check knowledge boundaries, test the hand-built example and freeze this sample's counts. Revisit these expectations if deliberately changing the experiment. Keep baseline results for comparison.

For a fresh replay, run from the native folder after building.

```sh
python3 -B - <<'PY'
import json, sys
from pathlib import Path
sys.path.insert(0, 'landscape/env1')
import inputs, travel
data = json.loads(Path('build/env1/results.json').read_text())
case = data['cases'][3]
assert inputs.make_site(3)['id'] == case['site']
stage = case['phases']['cleared']
rows = travel.compare(case['surface'], case['histories'][stage['history']],
                      stage['events'], data['queries'])
assert rows == stage['answers']
print(rows[0])
PY
```

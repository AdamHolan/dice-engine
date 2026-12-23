# C3 · Incremental household siting

[Open the offline atlas](settlement.html) · [Paired results](settlement.json) · [Trial assumptions](settlement_profiles.json)

Run `make test-settlement` from the repository root with the C2 archives present. The settlement target rebuilds the atlas and report and adds missing content-addressed trials to settlement.sqlite. Identify a site by trial, order and cell index. Resolve the index using the recorded width, origin and metres per cell. Household IDs and half-open resident ranges stay fixed across orders.

The shared C search scores eligible centres by 1,000 times quality minus weighted walking effort in centimetres and a distance penalty from the preferred site. It tries four entrances. Each needs a clear shortest walk to the meeting point, bank and assigned field. A cached approach crossing the proposed home is rejected even if a detour exists. Earlier homes block walking. Their paths and diagonal clearances prohibit construction but allow shared travel. The atlas shows the earliest claimant per protected cell when explaining a lost first choice.

The forest adapter uses 85 residents, mature trees, 25 m square reservations and a 180 m search around each prior centre. It protects all 14 field areas and assigns the first seven as destinations. The seed 42 control uses 43 residents, 30 m squares and a 480 m search around a terrain-selected meeting point. It shares one field. Search bounds use the larger axis distance. Sizes and priorities are experimental inputs. Group size does not yet affect land demand.

| Surface | Households changing centre | Forward home area occupied again | Identical centres regardless of occupant |
|---|---:|---:|---:|
| Forest 7 | 6/7 | 39% | 2 |
| Forest 8 | 6/7 | 51% | 3 |
| Forest 9 | 7/7 | 37% | 1 |
| Control 42 | 8/9 | 57% | 2 |

Compare H3 on forest 7. Its preferred ground overlaps protected walks in one order and an earlier home in the other. The effect depends on permanent protection of the initial paths. Two orders expose sensitivity without estimating how common these results are. The squares reserve land only. Actual houses, daily activity and road formation remain open.

# C2 · Local landscape before settlement

[Read the C2 exit review](REVIEW.md) for the sensitivity tests, lossless storage measurements and C3 integration boundary.
[Open the offline atlas](atlas.html) in a modern browser. Pick a seed and layer, click a sample or use arrow keys. Orange traces the selected runoff route. Gold dots mark possible ford samples when enabled. Markers at adjacent points may describe one crossing. The four included maps are exact copies of the saved data. The HTML requires no database connection.

This is the procedural first stage of a generic village experiment. No settlers, roads, plots, founding tree, gameplay saves or campaign history are generated. Local coordinates in metres start at the northwest corner. North is up. The regional height function combines a tilt with warped smooth noise at four scales. Sampling is independent of the eventual street layout. The 161 × 129 raster spans 1,600 × 1,280 m. It is a numerical approximation with visible directional biases, especially on flat water. Buildings need not occupy sample centres.

## Reproduce

Run from the repository root.

```sh
make landscape test-landscape
python3 landscape/terrain.py --sweep 100
python3 landscape/atlas.py
node landscape/test_atlas.js
```

To create a separate collection or render a stored snapshot without running the generator, use

```sh
python3 landscape/atlas.py --seeds 17 24 --db build/trial.sqlite --out build/trial.html
python3 landscape/atlas.py --id 4414268328290ae69dc7b684c17a2834b1d8cab65ad601270b2de0c8cdfc31f2 --out build/seed42.html
```

Default seeds are 42, 0, 1 and 3. Rebuilding the atlas replaces the HTML. Snapshot writes only insert missing IDs into `landscape/snapshots.sqlite`, outside the build folder. IDs cover version, extent, sampling interval, seed and raw bytes. The driver reads back and verifies records. `terrain.load(path, key)` returns the stored seed and surface bytes. `terrain.sample(data, x, y)` interpolates scalar layers, resolves network and water attributes at the nearest sample and zeros land suitability on water. Heights are centimetres in the data and metres in the atlas. Archive the bytes for exact recovery. Floating-point regeneration is tested on this host only.

## What the layers mean

* Water leaves through open edges. A priority flood computes spill heights and directs flats to earlier parents. Elsewhere runoff follows the steepest descent over eight neighbours. A sample contributes one unit to its catchment. There is no inflow from beyond the map. Depressions at least 40 cm deep fill as ponds. Otherwise 180 upstream samples give a stream and 1,400 give a river. These are uncalibrated area thresholds. No seasonal flow, erosion, groundwater or evaporation.
* Distance uses an approximate eight-direction transform. Flood exposure falls with distance and height above nearby water. Ford candidates are lower-flow stream samples with gentle descent and dry, low banks on opposite sides. No actual wading depth, continuous path or load rating is established.
* Soil depends on moisture, aspect, rock and local variation. Woodland depends on soil, moisture, flooding and two scales of local variation. Timber potential uses woodland density. Stone is an exposure proxy. Travel resistance combines slope, woodland and flooding. Treat water as a separate crossing constraint.
* Housing and farming score potential based on terrain. Access estimates ease of approach before paths exist. Mill potential favours usable banks near concentrated drainage. Grove potential favours dense vegetation. Lookout potential compares elevation with eight points about 120–170 m away. These layers cannot establish demand, sacred significance, water power or actual visibility. Scores are relative indices, not probabilities. The six layers are available separately so later cultures can value them differently.

## First sweep

Seeds 0–99, one sequential run. Native generation plus library lookup and buffer copying took 13.14 ms median, 11.46–20.31 ms range. Each surface occupies 664,608 bytes unpacked. Timings exclude Python statistics, storage and display.

| Measure | Minimum | Median | Maximum |
|---|---:|---:|---:|
| Relief in m | 72.18 | 107.19 | 139.83 |
| Stream samples | 81 | 356.5 | 733 |
| River samples | 26 | 110.5 | 216 |
| Pond samples | 0 | 1,097.5 | 7,311 |
| Ford candidates | 16 | 57 | 139 |
| Woodland density ≥65, % of samples | 10.84 | 20.66 | 38.12 |
| Housing score ≥50 | 225 | 924.5 | 2,422 |
| Farm score ≥45 | 0 | 149 | 605 |

Seed 1 peaks at 44 for farming. Seed 3 has 2,738 pond samples versus 427 for seed 1. All 100 surfaces had mapped streams, rivers and candidate fords under these parameters. This sample is biased toward hilly, well-watered terrain. Scores and counts are diagnostics. They do not guarantee contiguous buildable land or agricultural capacity.

Tests check downhill or level flow, strict catchment growth, contributing-area conservation, outlet location, crossing banks, bounds, sub-sample lookup, deterministic replay, snapshot isolation and tamper detection. The optional Node smoke test exercises the atlas script with a canvas stub.

## Stage boundaries

A future constraint pass can score candidate snapshots and record accepted and rejected inputs. Authored geography will also need separate records for existing structures, routes, parcels, owners and dates. Preserve the authored baseline, distinguish fixed from editable elements, and create child stages with parent IDs and generation settings. Later stages must carry social, economic and historical state forward. A terrain snapshot alone cannot resume a populated village. None of those future imports or history transitions is implemented in C2.

## C2b.1 · Sweetwater regional terrain

[Open the regional atlas](region.html) locally. Pick a seed, inspect a point, then step between seeds at the same coordinates. Run `make region` from the repository root to rebuild or `make test-region` for both landscape test sets and the regional Node smoke test. The Python driver and browser use no external packages. Edit [treedale.json](treedale.json) to vary the trial profile. Keep values near the defaults. These are trusted experiment inputs. The sea tip, width and axis guide an inlet before warping. The peak and basin control relief in metres. The two woodland coefficients bias canopy. The generator does not search or reject seeds.

The C generator shares noise and priority flood with C2. 401 × 401 samples span 50 km on each axis. Each content ID covers the experiment tag, seed, profile and surface bytes. Read the zlib-compressed surface from regions.sqlite by ID and use region.SITE.iter_unpack on the decompressed bytes (host byte order). Fields are bed and filled surface in cm, downstream index, catchment sample count, water class (land, stream, river, lake, sea, marsh), canopy, meadow and grade (0.2 percentage points per unit, capped at 20%). The offline atlas rounds bed to decimetres. Seeds alone do not identify snapshots across revisions.

Edges drain out of frame with a zero minimum water level. Submerged cells connected to the east edge define Sweetwater. Local contributing areas of 2.5 and 20 km² mark streams and rivers. Filled depressions from 40 cm to under 145 cm represent marsh, deeper ones lakes. These are trial thresholds. No upstream inflow from beyond the frame, erosion, climate, soil, navigability or flood seasons. Eight-way drainage can leave angular runs. Woodland and gentle open land are provisional regional cues. Review seaward access and available dry ground together before choosing a site.

## C2b.2 · Ground conditions

[Open the environmental atlas](environment.html) in a local browser. Start with Oak A and Oak B at 1 km and again at 3 km. Both maps share the focus and radius. A cropped circle uses only in-frame samples. The regional and local averages exclude water and marsh, so inspect the land count before inferring how much land is available. The wet comparison pairs moisture, exposure or walking with its wet equivalent. Other layers switch to walking for this comparison.

Run `make test-environment` from the repository root for build, generation, Python checks and Node canvas smoke tests. `make environment` rebuilds just the artifact and database records. survey_ids.json pins the twelve C2b.1 survey hashes in seed order. The driver verifies those snapshots from regions.sqlite read-only before invoking the C executable with seed and raw surface on stdin. Changing the regional generator does not silently move these sites. Use a separate manifest for a new terrain cohort.

habitats.sqlite stores version, parent ID and zlib-compressed row-major bytes. IDs hash the concatenation of the UTF-8 version, terrain ID and uncompressed output. Each site stores twelve 0–100 indices in Habitat declaration order (12 bytes, 1,929,612 bytes per survey). Water and marsh have zero placeholders, always mask using the parent. No campaign state is read or written.

- A bounded walk follows drainage up to about 3 km to the first mapped water. Path distance and height above that water, local runoff and ponding contribute to moisture and exposure. Edge inflow, erosion, flood extent and seasonal water levels are unresolved. Raster drainage can produce angular streaks.
- Seeded spatial variation represents provisional rock exposure, retention and disturbance. The latter is a stand maturity proxy. Soil fertility describes substrate, whereas field potential discounts moisture stress, canopy clearance, slope and flood exposure. No actual crops or forest ages are simulated.
- Canopy and maturity drive timber and collection under uniform ambient magic. These two scores are correlated. Avoid double-counting shared drivers in settlement decisions. Walking reflects grade, stone, cover, wetness and flood exposure. It does not compute a path or assign travel times.
- A synthetic wet spell increases moisture and runoff pressure while holding terrain, mapped water and long-term traits fixed. Scores are uncalibrated design tools. A value of 70 does not imply a 70% chance of flooding.

## C2b.3 · Seven households

[Open the founding survey](founding.html). Seed 7 starts at the strongest ordinary adaptation site within 3 km of A. Choose A, B, Edge or the regional best. Clicking any sample or using arrow keys recentres both maps. Changing the weather or house strategy holds the location fixed. Click a best-site button again to jump to the new winner. The table compares the four independently optimized layouts at one point. The wet scenario reselects sites under stress, so it is not a time simulation of existing homes.

Run `make test-founding` from the repository root. Uses the existing terrain and habitat archives read-only. `make founding` prints comparisons, including water convenience sensitivity, and regenerates the offline HTML. The Python driver verifies the source IDs, stores zlib-compressed native plans in founding.sqlite and checks readback. Runs are keyed by SHA-256 of C2b.3/, habitat ID, weather name and output bytes concatenated. For each row-major candidate, two 112-byte records (grow, allow adaptation) encode total, Oak, housing and field points as floats, then bank index, adjusted walking metres, adaptation count, seven home and fourteen field indices as int32. A zero score indicates exclusion. See founding.py for the reader. The atlas rounds totals to hundredths and stores relative offsets.

### Trial rules

- All 160,801 samples are considered. The kernel receives no preferred points. Dijkstra walks over dry land in eight directions with no diagonal corner cutting. Each 125 m or 177 m step costs its length times one plus mean endpoint walking difficulty divided by 100, rounded down to whole metres. Water collection requires reaching dry land sharing an edge with a stream, river, lake or Sweetwater. The 2,200 adjusted metre limit also applies to fields. No river crossing, off-map resources, water quality or magical water supply assumed.
- The Oak and seven distinct home samples require exposure below 50 and grade at most 8%. Home reach is 850 adjusted metres. Reserve the Oak, then choose seven best homes, then fourteen best remaining field samples with positive potential and exposure below 60. The bank can coincide with a reserved use. These are greedy shared choices of sampling areas, without household preferences, actual tree locations, contiguous plot requirements or a food sufficiency test. All walking starts at the Oak.
- Oak points average fertility and flood safety. Housing averages 35% fertility, 35% safety, 15% gentle terrain and 15% living collection, less 0.028 points per adjusted metre. Adapting a stand with maturity at least 60 and canopy at least 50 adds 22% of its timber score. This is a hypothetical labour saving. It can lift housing above 100. Field points average the C2b.2 field index divided by (1 + adjusted metres / 1450). Final points combine 20% Oak, 35% housing, 30% fields and up to 15 points for water access decreasing linearly to zero at the limit. Scores are trial utilities, not percentages. Timber and collection share inputs. Varying the bonus tests convenience only, retaining the water requirement.
- Baseline feasible sites 103,946. Wet 94,177. Ordinary grow-only winner (11.625, 40.875), adaptation winner (3.375, 15.625). Both choices persist under wet conditions. Ordinary nearest comparison within 3 km of A favours (24.375, 25.5) in both runs. Reducing water convenience to 7.5 points changes the adaptation local winner to (24.125, 22). The central comparison radius is a reporting choice only.

## C2b.3b · Working location

[Refined atlas](refined.html) · [founding proposal](founders.json). From the repository root use `make test-refine`. Seed 7's terrain and environmental snapshots stay fixed. The C program adds mixed and mixed-wet assignments alongside the original grow-only control. The driver saves paired records in refined.sqlite, using the C2b.3 wire layout. The JSON coordinates are km east and south from the northwest corner. Homes and fields identify 125 m samples for later local generation. The ordinary layout is the starting proposal. Wet is a counterfactual rerun.

1. **Scouting.** Try entries 20, 25 and 30 km along the north edge. Require two to reach a candidate within 40 km of adjusted walking effort. In the permissive trial an expedition can cross a single orthogonal brook or river sample at 600 or 1,800 m effort. No local household walks use these shortcuts. Test again with no crossings. The trial measures potential reach, without simulating a particular migration or knowledge of every site.
2. **Households.** Seven bids respectively emphasize fertility, flood safety, gentle grade, collection, timber, ease of walking and proximity to the Oak. Each adds 20% of its preference index above or below 60 to the existing adaptation score. Allocate the household with the greatest loss from taking its second choice first, repeating until all seven have a site. These are trial differences without canon family assignments. Keep field selection and a reachable water source. Limited magic halves the bank convenience weight from 15 to 7.5 without changing the walk. Lower absolute totals under the reduced weighting are a scale effect. Average the four scores across both weather and water assumptions.
3. **Separate city review.** 40,705 candidates passed scouting and both weather tests. The strongest (5.5 E, 13.375 S) lies far from Sweetwater. Require the full 6 km disc in frame, the previous ferry landing within that disc, eastern Sweetwater 4–6 km away, and suitable samples covering at least 90% of the inner 1 km and 75% of the whole disc. Suitable means dry, grade at most 5%, wet flood index below 50. These provisional author thresholds test area, not population capacity, connected streets or bridge costs.
4. **Decision.** 196 sites passed, 85 still qualified without crossings. Take the best dry-access score. The three displayed finalists come from descending scores with at least 1.5 km separation. The recommendation at 25.75 E, 20.5 S is the strongest screened candidate in both searches. Five of seven home areas repeat in wet optimization. All seven original homes and fourteen field areas independently pass the wet walking and exposure limits without relocation. The two alternatives need an unconfirmed river crossing within the scouting budget. The earlier A and B remain accessible for comparison.

## C2b.4 · City access before development

[From the Oak to Sweetwater](viability.html) · [results](viability.json). Run `make test-viability` from the repository root. Reads the working founders.json, verifies the terrain ID and loads the matching frozen C2b.2 environment. Each result stores reached indices, suitable-only reach, stage counts, bank routes and effort for ordinary and wet conditions. Indices use the original 401-wide survey. Link pairs give a water index and axis (1 east–west, 2 north–south).

**Experiment.** Keep the Oak fixed. Count suitable dry cells (grade at most 5%, wet exposure below 50) by 1, 4 and 6 km bands. Compare normal walks across dry land against paths entirely on suitable ground. Repeat with expansion constrained to each band's outer radius to catch detours through a future ring. Water and marsh block ordinary travel. No diagonal corner cutting. Native Dijkstra uses the C2b.3 effort weights. A trial link crosses one brook or river sample between opposite dry neighbours, adding 100 or 300 effort metres respectively to the 250 m step. This is coarse terrain sampling, not a bridge length. Exposure does not close existing links under wet weather.

**Sequence.** Select a fixed dry bank nearest the earlier ferry water sample by four-directional sea steps among dry-access options. The 375 m offset is a raster measure including the step to land. At (29.625, 24.5), wet exposure is 88/100. All eight in-footprint banks on this water component exceed the suitability threshold. No dock, flood protection or boat route from the new bank has been established. The first two links come from the least-effort brook-only walk to this bank. Greedily add the largest new suitable component reachable via suitable ground, first at radius 4 km and three times at 6 km. Break ties by lower worst-bank exposure, then lower approach effort and grid order. The optional seventh shortcut maximizes ordinary reach within 4 km. The final control permits all single-cell brook and channel links. These are alternatives, not construction instructions.

**Interpretation.** Of 5,680 suitable samples (88.75 km²), 2,198 connect by dry paths alone. Six links connect 5,627, including 5,596 via suitable ground alone. Requiring suitable-only paths during link selection matters. An earlier pass optimizing dry access alone reached the same 5,627 with only 3,657 linked via suitable ground. Density is a gross land demand check using the provisional ring populations. This does not demonstrate housing capacity, food supply, structural viability, traffic capacity or seasonal safety. Test the brook near the Oak and the exposed waterfront at finer scale before fixing crossings.

## C2b.5 · The founding woods

[Open the local atlas](glade.html) or read the [site measures and routes](glade.json). Run `make test-glade` from the repository root to build, regenerate and test. The offline atlas starts with detail 7. Compare 8 and 9 at the same location. Choose an H or F to inspect a 125 m square. The four scale buttons give viewport width. Toggle outlines and paths to see unoccupied land. Each 5 m sample is a routing approximation.

**Fixed inputs.** founders.json and its pinned seed 7 terrain and habitat snapshots. Origin is 24.75 E, 19.5 S in regional km. Local (1000,1000) m is the proposed Oak. Use the ordinary home, field and water approach samples. The three local seeds vary fine terrain and stands without changing the proposal. The C kernel currently accepts a single linked north-to-south brook with one mapped sample per parent row. It rejects branches, lakes and other unsupported layouts. No campaign data or future crossings enter the generator.

**Surface and water.** Bilinear elevation plus correlated residual detail constrained to zero at the 289 regional samples. The brook follows successive downstream links with bounded bends, an illustrative 3.5–5.5 m half-width before rasterization, and raised banks. The continuous raster covers abrupt bends. Each row uses the interpolated channel bed height. Local water depth, seasonal stage and tributary formation are unresolved. The 244–249 m route goes to a dry bank adjacent to water near the earlier coarse access sample. The earlier 175 adjusted metres only reached that sample's centre.

**Trees and fields.** Interpolated canopy tendencies and habitat indices guide patch noise and jittered tree placement with 3.5 m minimum trunk spacing. The Oak point is reserved for planting. Tree centres vary within 5 m samples. A crown radius of 5 m or more with maturity index 65 or higher marks a stand candidate. Trunk dimensions, species, health and adaptation feasibility are unknown. Crown-free ground counts accessible nonbank samples outside projected circular crowns. The stricter clearing test also requires canopy tendency below 40. At 25 m² per sample the fourteen field areas total 21.875 ha. Neither count establishes contiguous arable acreage, yield or food security.

**Access.** Eight-neighbour walking costs use length adjusted by mean resistance plus three times absolute height change. Resistance reflects canopy, brush, banks and trees. Water is impassable, with diagonal corner cutting disabled. Atlas paths trace predecessors from survey centres and a bank to the Oak. These are possible approaches, not established trails.

**Replay.** glade.sqlite stores compressed 401 × 401 row-major samples linked to the habitat ID, detail seed and proposal JSON. SHA-256 covers version, habitat ID, decimal seed, sorted proposal JSON and raw data in order. RECORD in glade.py decodes 20 little-endian bytes per sample. Bed is in centimetres, parent is a local flat index (-1 unreachable), followed by water, canopy, maturity, field potential, resistance, bank, signed east/south trunk offsets and crown radius in decimetres, then padding. Crown radius zero means no tree. The direct browser payload omits predecessors and includes the crown mask.

## C2b.6 · The first harvest

[Interactive trials](subsistence.html) · [measures](subsistence.json). Run `make test-subsistence` from the repository root. The driver checks the three C2b.5 snapshot identities, habitat parent and founders.json before reading glade.sqlite in read-only mode. The C pass emits one 12-byte record per 5 m sample (CELL in subsistence.py). Records give route metres, original open component ID, land classes before and after thinning, removal flag and reservation. subsistence.sqlite stores compressed records with a SHA-256 identity over version, parent and bytes. Scenarios are disposable overlays.

- Exclude the Oak and seven home squares, water, banks and inaccessible land. Walking distance follows the archived least-effort paths, one way. Open means outside projected crowns, no trunk in the cell and canopy tendency below 40. A gap has a higher tendency. Shade includes crown-covered ground without a trunk. All trunk cells are excluded even when the crown misses the sample centre (one extra exclusion in detail 9's fields).
- Four-way connected openings need 40 samples (0.1 ha) to qualify as clearing plots. Recompute after clipping to the original fourteen squares or to the additional scouting range. The area of a chain of gaps can exaggerate its value as a broad field. The interior overlay removes one 5 m boundary layer including diagonal contacts and shows the largest remaining component of the biggest scouted opening. The route ends inside that component when possible.
- Woodland cultivation uses reachable nontrunk land in the reservations, including small openings. The thinning trial removes at most 10% of field trees, skipping crowns at least 5 m in radius or maturity at least 65. Prefer trees uniquely shading extra samples. Ties follow raster order. Cover is recomputed without changing the existing walk paths. The crop model ignores clearing costs, stumps and regrowth.
- Mixed cultivation takes scouted openings first, then distinct woodland samples in the reservations, capped at the original 21.875 ha. The scout range applies to newly sought openings. Both cap settings prefer open, then gap, then shade, breaking ties with shorter walks. Smaller caps can split patches. The 12 ha setting limits total area and leaves smaller plans smaller. The mixed policy has more choices by design. It optimizes for light without charging for fragmentation or travel.
- Per 400 samples, trial effective hectares equal (open + 0.65 × gaps + 0.30 × shade) / 400 when the terms count samples. Annual food equivalents multiply effective hectares by the assumed net open yield (default 5 people/ha). Required yield divides population by effective hectares. These are adjustable fictional parameters, not measured agriculture. No guarantee of soil quality, specific crop survival, available labour, seasonal reliability or first-year food supply. No forced magical bonus or extra sources of food.

## C2b.7 · Harvest crews

[Interactive comparison](labour.html) · [trial inputs](labour.json) · [measures](labour_results.json). From the repository root run `make test-labour`. The driver reads the three verified C2b.6 records read-only, reconstructs their full-area plans, then stores the report in labour.sqlite with its SHA-256 ID. Rebuilding with edited rates replaces the displayed results while retaining older reports. Tests use the shipped profile.

**Boundary.** labour.c accepts generic plot areas in hectares, annual food equivalents, one-way distances in kilometres, sites per work group and explicit rates. It has no map, magic, settlement or household rules. labour.py handles the Treedale data and policy choices. A sixth alternative drops four-connected mixed patches smaller than 0.1 ha after allocation, without backfilling. For coordinated visits only, fragments smaller than 0.1 ha wholly inside the same 50 m square can share a work round and combine loads. This accounting grid has an arbitrary origin. It changes no paths or fields. Distance is the area-weighted mean existing walking route from the Oak. The 25 m transfer per additional fragment per round is an assumption, not a measured tour.

**Accounting.** Per-hectare task hours are configurable. Each visit allows the shift length minus the round trip, with visits rounded up per group per round. Setup and harvest run once, tending uses twelve rounds by default. First-year setup also charges thinning time and access to the average cut location. Hauling separately charges an empty outward trip and loaded return for each whole or partial load. Harvest pressure includes harvesting, its travel and hauling. Crew demand is the larger of annual and harvest hours divided by the corresponding available hours per worker, rounded up. This is a lower bound under perfect scheduling. It does not check concurrent tasks, crop growth delays, food before first harvest, individual availability, household distribution or other occupations.

**Interpretation.** Defaults are illustrative. The sensitivity cases lower all yields by 20% or double payload without changing walking speed. In the first year with coordinated visits, 1.25 km scouting and 85 residents, mixed cultivation supplies 95.9–101.3 annual equivalents and takes 2,255–2,328 harvest hours. At 20 workers × 8 h × 14 days the harvest budget is 2,240 h. Keeping only larger patches supplies 85.7–93.8 equivalents and requires 1,934–2,107 harvest hours. Both lose food sufficiency under the lower yield at that range. Neither policy is a settled historical choice.

## C3 follow-up · Does the Oak attract a ring?

[Paired viewer](rings.html) · [Home cell indices in arrival order](rings.json)

Run `make rings` on Linux from the repository root to simulate again with six worker processes. Use `make ring-report` to rebuild the viewer and check saved results. The original atlas and default search remain in place.

Each pair uses the same households and priorities. The free search considers eligible trees throughout the glade with zero inherited location penalty. All other constraints persist, including the protected central area, early walks, bank, and inherited field reservations and assignments. Seed 735 samples 100 distinct permutations without replacement from 5,038 orders after excluding forward and reverse. All three details share these orders and one regional location. Counts describe the chance under this choice of arrival orders. Different orders can yield identical ground plans.

A ring needs a small population standard deviation of radii relative to the mean and a small maximum angular gap including wraparound. These are descriptive choices. The viewer also compares directly with forest 7 forward (13.73% spread and 90° gap, using unrounded values for comparisons).

| Detail | 20% / 90° inherited → free | 30% / 120° inherited → free | Match 7 forward inherited → free |
|---|---:|---:|---:|
| 7 | 32 → 0 | 44 → 0 | 16 → 0 |
| 8 | 0 → 0 | 72 → 60 | 0 → 0 |
| 9 | 5 → 0 | 26 → 0 | 0 → 0 |

On detail 7 the median largest gap held at 90° while median relative spread grew from 29.3% to 58.3%. The free forward layout spans 45–183 m. Keep the original as a plausible constrained founding, with no assumption of circular growth in later years.

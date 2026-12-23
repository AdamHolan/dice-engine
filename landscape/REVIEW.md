# C2 exit review · from surveys to households

**Proceed to a small C3 settlement. Keep the seed 7 Oak at 25.75 E, 20.5 S as the working proposal.** Its neighbourhood is a defensible choice under our stated constraints. The exact seven home areas and fourteen field reservations should remain revisable. No survey establishes that a mature tree can house a family or that 85 people survive their first winter.

[Reproducible measurements](review_results.json) · [Founding atlas](refined.html) · [City access](viability.html) · [Local woods](glade.html) · [Harvest crews](labour.html)

## What changes the decision?

The most consequential choice is which landscapes the author accepts. The strongest scouted location before the retrospective city screen is at 5.5 E, 13.375 S. The city screen asks for enough usable ground, space to reach the existing ferry point and Sweetwater between 4 and 6 km to the east. This is information available to the author. Founders never see those criteria. The following comparisons retain the same regions, shore window, household rules and environmental maps.

| Single change from 90% core, 75% footprint, 40 km dry access | Remaining sites | Winner E, S in km |
|---|---:|---|
| Baseline | 85 | 25.75, 20.5 |
| 85% suitable inner core | 160 | 25.75, 20.625 |
| 95% suitable inner core | 6 | 27.125, 20 |
| 70% suitable full footprint | 85 | unchanged |
| 80% suitable full footprint | 0 | none |
| 30 km dry access | 0 | none |
| 35 km dry access | 81 | unchanged |
| 45 km dry access | 85 | unchanged |

The last three rows change the final dry check only. The earlier permissive scout filter remains at 40 km of terrain-adjusted effort from at least two of three northern entry points. The jumps show why a failed search needs an explanation of the binding constraint. Keep ideals as preferences unless the author genuinely requires a cutoff.

### Matched native founding reruns

Re-evaluated the same 196 city-compatible candidates in ordinary and wet conditions, 392 plans per treatment. Each column intervention replaces that habitat input with its regional dry-land mean, keeping water masked. The engine reassigns homes and fields and recomputes paths. It does **not** regenerate downstream environmental relationships or choose a new candidate set. Rank uses the 85 dry-access candidates and the mean of the two hauling weights. Baseline batch output matched the archived plans byte for byte. No treatment invalidated a plan in this sample.

| Intervention | Home sets changed | Household assignments changed | Field sets changed | Original Oak rank |
|---|---:|---:|---:|---:|
| Collection | 236 | 375 | 192 | 1 |
| Timber | 275 | 372 | 221 | 1 |
| Both | 313 | 391 | 279 | 1 |
| Walking resistance | 125 | 330 | 246 | 1 |
| Flood exposure | 312 | 385 | 257 | 1 |
| Fertility | 258 | 377 | 192 | 2 |
| Field potential | 0 | 0 | 392 | 1 |
| Moisture, rock and wet moisture together | 0 | 0 | 0 | 1 |
| Rebuild timber and collection from rounded canopy and maturity | 80 | 208 | 45 | 1 |

**The Oak and the details tell different stories.** Fertility moved the winner 125 m north. Removing the bank convenience bonus moved it 125 m west, with water access still required. Across the earlier full-region ordinary trials, changing identical household preferences to distinct bids changed the selected home set in 33,870 of 103,946 feasible plans. The mixed branch also changes who gets which site. The seven preferences are trial inputs, not founder biographies.

- Keep travel, exposure, fertility, tree resources and collective allocation. Shared woodland inputs influence more than one score. The joint result is not the sum of the separate effects. Keep their weights visible.
- Field potential drives which ground gets reserved. Flattening it changed all 392 field sets even though the Oak stayed first. That is a good reason to revisit the actual field locations after local detail is available.
- Moisture and stone can stay outside a narrow founding-query payload. They already influence other derived layers. Their absence as direct ranking inputs does not establish that the environmental calculations are disposable.
- Reconstructing the two tree scores from rounded values loses information and can change tie-breaking. Retain exact inputs. The reconstruction uses Python rounding on the stored bytes. It is a diagnostic of this specific shortcut.

### Household work and geography

Moving the origin of the experimental 50 m grouping squares through all 100 offsets of the 5 m grid in each local detail changes the work groups, never the crop allocation. First year, mixed strategy, 1.25 km, baseline harvest.

| Detail | Separate harvest hours | Coordinated range |
|---|---:|---:|
| 7 | 2,362 | 2,248–2,260 |
| 8 | 2,408 | 2,300–2,311 |
| 9 | 2,376 | 2,324–2,331 |

All 300 coordinated trials fit 2,400 hours and exceed 2,240. This only tests sensitivity to the square origin. The closest trial exceeds the shorter budget by about eight hours, so the precise 14/15-day distinction is fragile. The 20% lower yield trial already fails the food test. Use peak demand as a scenario to explore, never a guaranteed calendar. A real annual budget needs competing work, food carried in, storage and plant establishment. Defer those mechanics until settlement integration.

## What to keep small

The [population review](../population/REVIEW.md) measured per-person storage. Terrain is shared. Never allocate a terrain layer per resident. These are compressed **file payloads** at zlib level 1. The reversible experiment groups the same byte position from each record before compression, then decodes and requires exact byte equality.

| Sample | Native bytes | Compressed rows | Compressed byte planes |
|---|---:|---:|---:|
| Seed 7 region | 3,216,020 | 1,458,186 | 835,549 |
| Seed 7 environmental layers | 1,929,612 | 1,222,009 | 1,020,405 |
| Three local glades | 9,648,060 | 4,281,782 | 2,255,880 |
| Three cultivation masks | 5,788,836 | 875,086 | 410,056 |
| **Total** | **20,582,528** | **7,837,063** | **4,521,890** |

That's **42.3% less** than compressed rows on this sample. There is no measured live RAM reduction or latency win. Use byte planes as a future versioned archive option, retaining native structs for computation. No saved records were migrated.

- The grow-new arm in C2b.3 and C2b.3b matched exactly across 160,801 cells in both weather runs. Reusing the control and storing just the refined mixed arms projects a change from 15,813,167 to 10,161,112 compressed payload bytes for the two refined runs. Pin the control identity and validate replay before changing layouts.
- The current offline HTML files total about 103 MB and SQLite files about 86 MB, including historical trials. These are separate copies serving different purposes. Retain source snapshots, generate views on demand when scaling the seed count, and keep a small decision record for gameplay.
- Reuse terrain adjacency, path semantics and immutable identities. The walk heap is already shared. Keep different edge policies explicit: scouts may hypothesize crossings, ordinary walks cannot enter water, and future bridges are alternatives. The height, path and area units differ between 125 m and 5 m grids. Raw indices are ambiguous because both grids are 401 × 401.

## What blocks a portable village?

| Boundary | Already reusable | Details to isolate or extend |
|---|---|---|
| Land | Noise, flood fill, reachability | Regional generator assumes a western head of an eastern inlet. Local refinement accepts one connected north–south brook. Reject unsupported drainage until another case justifies it. |
| Ecology | Layer inputs and scenario comparisons | Disturbance, retention, stone, timber and magical collection formulas are hypotheses. A setting without living magic should omit that benefit. |
| Settlement | Bounded walks, exclusive reservations, competing bids | Seven homes, fourteen fields, communal planting, adaptation threshold, identical water limits and ring screen are specific choices. |
| Food and work | Native rate-based task accounting | The adapter supplies crops, clearing threshold, block grouping and assumptions about available workers. Do not charge a resident again for walking already accounted for in a task. |
| Residents | Explicit household field, relationships, activity and news machinery | Construction, links, daily transfers, checks and home bindings still infer groups of four. Encounter blocks and six venue labels are additional prototype limits. |
| History | Linked terrain, plans and trial snapshots | No common history yet records household moves, building work, ownership, resource consumption or route changes. |

Author decisions belong in supplied definitions. Astra can suggest uncertain values, ranges and explanations to review before running a branch. Record the accepted parameters with seed and implementation version. Changes to physical capabilities such as excavation need actual operations. Tuning a preference cannot produce a tunnel.

## C3 handoff

Start with **one incremental placement experiment on two inputs**. Use the saved Treedale proposal and one generic C2 landscape without an Oak requirement. Keep the Peaks and other setting tests for later.

1. Give the placement kernel explicit household IDs and member ranges, a site reference including terrain identity, a scale and a world origin, local access rules and a list of task destinations. Check every resident belongs to exactly one household. Keep existing benchmark defaults.
2. Place one footprint at a time. Preserve previous occupations and record conflicts, water access, routes, and rejected alternatives. A stand is not yet a habitable house. Allow a rejection or relocation when a detailed stand is unsuitable. Compare identical inputs under two placement orders.
3. Return stable household-to-site bindings and destination route costs. Verify no overlap, no unapproved crossing, conservation of membership, reproducible replay and no writes to the parent or gameplay saves. Show the placement history and paths in an offline view.

**Population integration boundary.** At 85 residents the current population initializer creates 22 household groups. Changing a label alone would leave [settle_day](../population/population.c) pooling funds in consecutive fours and [village.py](../population/village.py) assigning visits the same way. Test uneven groups and shuffled resident order before trusting the daily loop. Use an explicit membership adapter, then compare a food or travel consequence in C4.

[C1 routing](../population/village.inc) caps its dense matrix at 512 nodes. Scaling its two travel modes, seconds and next hops directly to 160,801 terrain samples would require about 414 GB before any simulation. Keep the raster for terrain and cache paths between occupied sites or on a small destination graph. Recalculate affected bindings when routes change.

### Reproduce

Run `make review-c2` from the repository root with the existing landscape archives. [review.py](review.py) verifies the baseline, tests lossless decoding, evaluates 13 matched comparisons and eight screening combinations, and checks the labour grid offsets. It rewrites only [review_results.json](review_results.json) in the landscape directory. This is a review of the pinned experiment. A changed cohort or profile calls for new baselines. The application and campaigns do not depend on the review.

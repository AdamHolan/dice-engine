# C1 · Canal village

Open [the offline route inspector](village.html) in a browser. It embeds both layouts for seed 42 and needs no network or running engine. Choose a household on the map and a destination in the menu. Freight selects the supplier serving that destination. Traffic widths reflect actual modelled traversals, including return journeys. This is a schematic of a disposable experiment with no campaign writes.

From the repository root run

```sh
make population
python3 population/village.py
python3 population/village_map.py
make test-population
```

## What is generated

For each seed, generate a 16 by 12 grid of frontage nodes with horizontal lanes, fixed canal-bank and connector roads, seeded side streets and walking paths. Each node fronts at most one occupied plot. Randomly assign 128 four-person homes and 19 ordinary workplaces outside eight reserved service plots. The eight largest seeded employers run those six destinations and two supply yards. The 512 residents and 27 workplaces are a small generic trial. No canonical village or principal settlement size is implied.

The northern road bridge and southern footbridge are fixed. The treatment adds just the central road bridge, in place from day one. Lots, menus, employers, starting stocks, households and daily random streams are paired. Walking a street takes 30 seconds, paths 36, road bridges 60 and the footbridge 45. Cart costs are 22 seconds on streets and 50 on road bridges. Carts cannot take paths or the footbridge. A native Floyd–Warshall table per travel mode returns time and next hop. Node order breaks ties. Every frontage must remain reachable.

The population loop uses the E8b four-bit variant. Replace the flat activity overhead with one score unit per four minutes walking round trip. Each household uses its nearest of two kitchens, with one fixed site for each other activity. A paid visit transfers the fee to a recurring employee at that workplace. Only attendees at the same destination can meet through the local encounter rule. The previous 128-person contact blocks remain a further constraint. They are independent of plot locations. Do not infer acquaintances from people using the same road. Commuting is measured on paid workdays but does not affect job selection. Work and activity visits count as separate out-and-back trips from home.

Each destination orders one cart per eight daily visitors rounded up from the nearest supply yard. Freight represents modelled delivery demand. No goods inventory, supplier payment, congestion, dispatch schedules, provider capacity, relocation or bridge construction cost. Travel costs influence activity choice. Travel time does not advance an individual clock. Through traffic excludes endpoints. No effect on rent or property value yet.

## Paired results

Six seeds (0–4 and 42), 60 days, no warmup. Differences are medians of within-seed differences, so may differ from subtraction of medians.

| Metric | Original median | With crossing | Paired change |
|---|---:|---:|---:|
| Assigned one-way commute, seconds | 313.54 | 294.72 | −18.33 |
| Home–destination pairs within five minutes | 53.39% | 60.42% | +7.03 pp |
| Daily walking minutes per resident | 17.50 | 16.67 | −0.86 |
| Daily cart minutes for the whole fleet | 244.35 | 207.55 | −36.80 |
| Daily service fees | 570.83 | 569.05 | −1.39 |
| Daily fees at destinations across the canal from home | 190.62 | 198.28 | +6.72 |
| Daily directed cross-bank encounters | 188.49 | 190.00 | +1.25 |
| Daily destination visits | 437.78 | 439.14 | +1.38 |
| Directed acquaintances met repeatedly | 4,193 | 4,205.5 | +3.5 |

Median new bridge traffic was 304.63 pedestrian and 28.75 cart traversals per day. Cross-bank spending rose in all six seeds. Total fees fell slightly in all six. Cross-bank contacts rose in five. No household changed its nearest kitchen. The near-constant encounter count hides different participants. A median of 12,215.5 directed pairs met in only one history. Changed activities can rearrange other pairings within the same venue. These figures do not establish lasting friendship or demand for new construction.

For seed 42, household 13 starts beside the new crossing at node 103. Reaching the archive at 105 via the southern footbridge takes 315 seconds. The new crossing cuts this to 90. Visits to the archive rise from 2,619 to 2,734. Both archive and south kitchen switch from east supply yard to west. Pedestrian traversals of the old road bridge fall from 25,058 to 17,824 and footbridge traversals from 23,372 to 15,174 over 60 days.

## Cost and checks

The two route tables together occupy 589,824 bytes per layout, independent of population. Five destination bindings at 12 bytes each add 60 bytes per person (30,720 bytes). Two native table builds together took about 8 ms per map. Binding took about 3 ms and the population loop with Python traffic collection about 1 ms per simulated day. Reconstructing traffic from aggregated trips took 7–8 ms per layout. These timings exclude population initialization, plot generation, validation, HTML export and Python container memory. The dense tables are limited to 512 nodes and would scale poorly to cities. Test source-based routing and household-shared destination caches before increasing size.

Independent Dijkstra checks cover all origins and destinations and verify each next hop for both travel modes on both seed-42 layouts. Tests check disconnected routes, unchanged plots, fee conservation, provider assignment, encounter locations, packed/wide replay and trip totals. The HTML is generated from those same route and traffic records.

Next proposed C2 compares crossing placement against equal-cost alternatives. Keep the landscape and initial occupants fixed. Track both banks and existing approaches, including which plots lose passing traffic. Revisit timing and displacement once plots can change over time.

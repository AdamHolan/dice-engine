# Stable venues and live recognition

Run `make venue-merge` for [results](venue.json) and `make test-venue-merge` for focused checks. This disposable experiment combines the [C8 daily economy](MERGE_AUDIT.md) and [native dormant archive](RECOGNITION.md). No gameplay or existing benchmark defaults change.

## What the boundary costs

Twelve 85-person copies of the forest fixture, seed 7, 240 days. Each run uses the same daily permutation of stable IDs. Pair consecutive attendees per group, skipping housemates and excluding existing contacts in slots 2 and 3 independently per direction. Zero labels mean no venue. The controls reproduce grouping restrictions with the same shuffle as the candidate, not historical benchmark totals.

| Group key | Directed encounters | Wrong town | Across 128 boundary | Reports reached | Different outcomes vs stable |
|---|---:|---:|---:|---:|---:|
| 128 block and local label | 132,740 | 75,924 | 0 | 1,853 | 307 |
| Block, town and site | 103,848 | 0 | 0 | 1,812 | 106 |
| Town and site | 120,171 | 0 | 35,606 | 1,820 | 0 |

Reports count resident–topic pairs reached across six subjects, including payroll. Differences count changes in either direction across 6,120 pairs. Compared with the scoped control, 57 gained a report and 49 lost one. Only encounter grouping changes directly. Later meetings can change through feedback. Other social channels can still cross towns.

## Daily contract

1. Record the contact used for this day's evidence. Run native household accounting, news, activity selection, travel costs, projects and fees.
2. Use the selected action's site and current town. Three matching household positions per town exchange catchments with a neighbouring town on day 81 and return on day 161. Home IDs, economic membership and equivalent trip costs stay fixed. This models temporary relocation for encounters only.
3. On each move drop separated unpromoted scores. Apply staggered fades and encounters using stable peer IDs. Write the strongest contact for tomorrow's reports, returning to the original seeded contact when memory empties. A move changes today's venue access after the morning report pass.
4. Compare the native result with independent permanent Python memory daily. Validate balances and report provenance against historical contacts at the end.

185 dormant reunions occurred, 31 decisive against a competing score of two. Peak dormant count was five per person. A cap of 32 never binds here, checked at fade time before reunion. This experiment cannot establish how lifetime retention performs in a large moving city.

## Storage and replay

Day 240 had 18,225 positive scores and 352 dormant IDs. The actual diagnostic rows use six header bytes, three bytes per positive tie and 1,288 total page bytes. That gives 62,083 bytes versus 61,851 with three-byte dormant IDs. Shuffling dense storage keys raised page bytes to 1,387. Prefer measuring a flat fallback for sparse rows before committing to a format. These rows include weak active ties and omit external indexing. They are not comparable directly with the earlier lifetime projection or process RAM.

Shuffling attendance input and archive keys preserved the digest of actions, encounters, routes and final economic and news state. Recreating the harness on day 120 from trusted in-memory buffers and serialized recognition rows reproduced the full digest, including final memory. The fixture regenerates static inputs and continues the independent oracle. There is no campaign save codec here.

Python still groups attendees, native diagnostic scratch is sized for at most 2,048 residents, and native economic history limits this trial to 255 days. No city-scale timing claim. Next compare a modest familiarity preference in attendance against this stable control, tracking travel cost, isolation, new meetings and information reach.

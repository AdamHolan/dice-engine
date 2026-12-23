# C7 · After reopening

[Timeline viewer](reopening.html) · [Trial records](reopening.json) · [C6 contacts and rumours](SUPPER_LINKS.md)

From the repository root run `make reopening` with the C3 and C6 reports present. Run `make test-reopening` for replay, control, counter-width and viewer checks. Reports are disposable. No campaign writes.

## Histories

Use the C6 sites serving at least two households, eight layouts and six population seeds per layout. Retain all four encounter opportunities. Everyone has two supper sites for days 1–60. One control continues unchanged. The other two histories combine diners at the common on day 61. Only the temporary closure history restores the original groups on day 121. Keep familiarity and the active learned contact throughout. Stop after day 180.

A single activity simulation drives the three contact histories. Daily activity traces must agree. Only eligible supper encounters change. The closure does not reprice trips, alter attendance or feed social changes back into the economy. Contacts are directed routing choices. A resident can remember many people while only one holds the active slot. Groups always refer to the homes served by each original site.

Each checkpoint repeats the C6 ten-day rumour probes on copies of the frozen networks. Every resident starts one independent rumour. Cross-group reach counts origin–recipient pairs on opposite sides of the original division. The same recipient can hear multiple rumours. The clock and random draws reset for each probe. No probe affects later activity. The C6 day 60 action hashes and rumour matrices must reproduce before accepting the comparison.

## Day 180

Totals cover 3,576 resident records in 48 paired trials. Layouts reuse populations. Comparisons describe the tested scenarios.

| Measure | Always open | Reopened | Stayed closed |
|---|---:|---:|---:|
| Active contact crosses groups | 349 | 584 | 1,219 |
| Different active contact from always open | 0 | 847 | 1,662 |
| Same active contact as day 60 | 906 | 913 | 842 |
| Same contact every day since day 60 | 350 | 350 | 353 |
| Day 60 contact absent on day 120 and active again | 255 | 296 | 234 |
| Cross-group rumour recipients | 965 | 1,099 | 1,360 |
| All rumour recipients | 6,611 | 6,640 | 6,662 |

By day 120, the two closure histories shared 1,068 cross-group contacts versus 444 with uninterrupted service. Sixty days after reopening the excess had shrunk from 624 to 235. Reopened settlements retained more cross-group contacts than uninterrupted ones in 44 comparisons, with four ties. Cross-group rumour reach was higher in 34, tied in ten and lower in four.

Of the 892 active cross-group contacts on day 120 that differed from day 60, 197 held the slot again on day 180 after reopening. These were not necessarily first encounters during closure. A return to the day 60 contact also happens under ordinary turnover, so the 296 returns should be read alongside the 255 in the uninterrupted control.

Four-bit counts saturate after 15 eligible encounters and never fade. Replaying with full byte counters changed the day 180 reopened disagreement count from 847 to 849 and left all three cross-group reach totals unchanged. This checks compression over this interval. It does not establish the right memory lifetime for a growing settlement.

## Next experiment

Compare cumulative familiarity with a fading policy on the same encounter streams. Measure which contacts survive both a closure and ordinary turnover before introducing feedback into attendance. Preserve the cumulative baseline.

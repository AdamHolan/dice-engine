# Eighty years of recognition

[Interactive comparison](lifetime.html) · [Annual counts and individual omissions](lifetime.json) · [Earlier migration fixture](LASTING.md)

Run `make lifetime` from the repository root to generate both traces and replay seven policies. This takes a few minutes. `make test-lifetime` checks the earlier Python rules against native replay, benchmark invariants, an isolated reunion and viewer controls. The native code is diagnostic. It uses dense scratch arrays to make comparison easy. No default or save format changes.

## Does permanent recognition level off?

Mean number of lasting records per resident, including recognised people whose current score is zero.

| Scenario | Year 5 | Year 20 | Year 40 | Year 60 | Year 70 | Year 80 |
|---|---:|---:|---:|---:|---:|---:|
| Settled | 22.3 | 44.5 | 55.5 | 61.4 | 63.6 | 65.4 |
| Annual household moves | 27.0 | 95.7 | 176.8 | 246.0 | 276.7 | 305.1 |

Growth slowed in both. Over the last decade it still added 1.8 or 28.4 records per person respectively. Neither result proves an eventual plateau within a lifetime. The prior three-point checkpoint formula (33 bytes per resident plus three per durable identity and one terminal four-byte offset per population) implies about 229 or 948 bytes per resident at year 80. These are payload estimates. Caps and timed eviction may need additional ordering or expiry data.

## How many records mattered?

The fixed population has 2,048 residents in 16 towns. Each year lasts 360 days. The first year of both scenarios follows the earlier move and return, and the settled run reproduces all five earlier annual permanent counts. From year two the mobile workload pairs towns afresh annually and exchanges three randomly selected whole household slots per pair. This is a mobility stress test. No deaths, births or new arrivals. The same 180-day activity schedule repeats with fresh daily shuffles. There is no choice-to-attendance feedback.

Three points promote a directed record. Scores lose one point every 60 days on staggered phases. When dormant recognition breaks a two-point tie, the immediate bonus causes a switch. Only about 28% of permanent settled records and 18% of mobile records directly decided such a switch at least once. This undercounts later effects. The extra point can affect subsequent meetings, and promotion can protect a positive score through a move.

To check later effects, sample the same 64 residents in each scenario with seed 305. For each of their promoted peers, rerun that resident from birth with promotion of just that peer disabled. Meetings still build ordinary familiarity. Stop at the first difference in daily preferred contact, or after 80 years. Holding attendance fixed makes this independent replay sufficient for that output. No effects on dialogue, knowledge or emotion are inferred.

| Scenario | Individual omissions | Never changed a choice | First changed a choice after more than 5 years | No change among records promoted by year 40 |
|---|---:|---:|---:|---:|
| Settled | 4,280 | 1,765 (41.2%) | 1,219 (28.5%) | 37.5% |
| Mobile | 20,282 | 11,955 (58.9%) | 3,906 (19.3%) | 49.8% |

Recent promotions have less observation time. The final column gives at least 40 years of follow-up. Removing many records simultaneously can change decisions even if each omission alone is harmless. The percentages do not identify a safe deletion list.

## What does a simpler rule preserve?

All policies keep promoted records while their scores are positive. Compare immediate removal at zero, expiry after one or five full years dormant, and eviction of the oldest dormant record above a cap. Simultaneous expirations enter the queue in active list order. A fresh encounter resets dormancy. The cap covers dormant entries only.

| Rule | Settled daily agreement | Mobile daily agreement | Settled reunion wins preserved | Mobile reunion wins preserved |
|---|---:|---:|---:|---:|
| Active only | 92.8% | 82.4% | 0% | 0% |
| One year | 91.3% | 86.6% | 29.8% | 34.3% |
| Five years | 99.8% | 88.6% | 98.1% | 46.6% |
| Keep 8 | 88.7% | 86.6% | 33.3% | 35.5% |
| Keep 32 | 98.2% | 89.1% | 90.7% | 52.3% |
| Keep 64 | 100.0% | 91.4% | 100.0% | 65.9% |

Daily agreement includes days when both policies have no active contact. Reunion wins preserved counts the same directed meeting at which the bonus is decisive in both histories, divided by permanent-history wins. Alternate policies can also create new wins because the incumbent changes. The 32-cap histories finish with 48.0 and 37.6 records per resident respectively. That cap is an inexpensive comparison for settled neighbourhoods but does not preserve many mobile reunions. Permanent and capped policies are simulations, not cognitive ground truth.

Keep the permanent reference and 32-cap control for the venue merge. Before considering an automatic deletion rule, test lossless separation of dormant IDs from frequently accessed scores. This keeps the decision rule independent of storage and avoids introducing additional character psychology solely to save memory.

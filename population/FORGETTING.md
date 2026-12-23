# C8 · Familiarity and forgetting

[Reunion viewer](forgetting.html) · [Results](forgetting.json) · [C7 histories](REOPENING.md)

Run `make forgetting` from the repository root to rebuild with the saved C3, C6 and C7 reports. `make test-forgetting` checks the deterministic results except timings, scalar count equivalence, malformed inputs, controlled reunions and the offline viewer. The native replay function in compact.inc takes day-major one-based peer IDs with zero for no meeting. It uses caller-owned scratch and outputs the strongest learned peer each day. Limits are one 128-resident block and 255 days.

## Comparison

48 matched trials follow the C7 schedule for 180 days. For each of the three histories we generate the encounters once and replay the identical stream under every policy. The cumulative policy reproduces C7 daily learned contacts and the four sampled news checkpoints. A resident with no remaining strength uses the original local contact for news and has no active learned contact. This differs from the legacy slot fallback. No campaign or default rule changes.

Packed memory stores four bits per possible peer, capped at 15. A fade subtracts one from all positive strengths every 30 or 60 days. The maintenance phase depends on resident ID. This is periodic decay, not a fixed expiry since the last encounter. Stronger counts last longer. Eight-slot policies evict the oldest weakest entry when full and use byte strengths. The fading version loses one point every 30 days. The two-tier model uses two weekly fading recent slots and four monthly fading durable slots, promoting a repeated recent encounter. Policies also differ in capacity and tie handling. Compare the three packed policies to isolate decay.

## Temporary closure, day 180

| Policy | Same learned peer as day 60 | Different peer from always open | Cross-group rumour reach | Prior history decided switch | Bytes | ns per resident-day |
|---|---:|---:|---:|---:|---:|---:|
| Cumulative | 913 | 847 | 1,099 | 11,057 | 64 | 10.83 |
| 60-day fade | 544 | 846 | 1,088 | 8,810 | 64 | 12.88 |
| 30-day fade | 238 | 464 | 1,099 | 2,721 | 64 | 14.22 |
| Eight slots | 1,322 | 843 | 1,103 | 5,920 | 16 | 33.17 |
| Eight fading | 227 | 415 | 1,140 | 935 | 16 | 31.50 |
| Two tiers | 206 | 322 | 1,237 | 719 | 12 | 28.49 |

The first three counts are checkpoint totals across 3,576 resident records. Same-peer counts allow intervening changes. Different-peer counts include switches between learned and empty. Each rumour probe counts recipients across the original supper division, summed over independent origins. These are reused populations and layouts.

The switch column covers all 180 days. Across 87,067 directed meetings after at least 30 full days without that peer, count switches from another peer or empty where removing the returning peer's prior strength would have prevented the switch. Hold other memories fixed. A fresh count wins a tie in the packed policy. For slots, replay the single update on a copy with that peer removed. This measures a local decision, not the long-term effect of erasing a relationship. The two-tier policy switched to returning peers 48,930 times but only 719 switches required retained familiarity.

Timing is the median of seven passes after warmup over 1,931,040 resident-days per policy on this host. Includes native initialization, replay and writing choices, plus call overhead. Excludes diagnostic replays, input generation, economic decisions and news. Bytes are per-resident familiarity storage only. Compact slots save space but require searches. Timings are indicative and can vary.

## Interpretation

The 60-day fade retains a similar aggregate closure effect to cumulative memory while changing individual contacts more readily. Similar totals can mask different people. The 30-day fade reduces disagreement with the uninterrupted history, yet produces the same aggregate cross-group reach as cumulative memory in the reopened history. No policy has been calibrated against real behaviour. Keep the baseline and try the 60-day fade alongside it when testing whether familiar company changes attendance.

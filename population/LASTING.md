# Familiarity and lasting recognition

[Reunion viewer](lasting.html) · [Measurements](lasting.json) · [Reference implementation](lasting.py)

From the repository root, run `make lasting` and `make test-lasting`. This is a Python research fixture using the native activity simulation. The checkpoint codec is experimental. The campaign, default population loop and previously saved experiments are unchanged.

## Rules under test

Every eligible meeting adds one point up to 15. Each resident loses one point per positive contact every 60 days, staggered by ID. The latest meeting wins a tie for the active contact. A two-, three- or four-point threshold promotes a peer into a permanent set. It is the current strength that matters. Repeated meetings separated by enough time may never qualify.

Unpromoted contacts expire when either person leaves their shared neighbourhood. Promoted contacts retain a stable ID through moves. Strength still fades to zero, at which point they are dormant and cannot occupy the active slot. The first encounter while dormant starts at two points in place of the ordinary one. A switch counts as bonus-dependent only when the extra point is necessary to match the incumbent. The one-point bonus, retention rule and thresholds are hypotheses about gameplay. They have no empirical calibration to human cognition.

Two controls omit promotion. Local-only clears separated contacts. Global 60-day fading keeps all current scores through moves until normal expiry. In all variants, deleting the active peer selects the strongest remaining positive contact, breaking equal strengths by lowest ID.

## Mobility and evidence

The 2,048 residents form 16 synthetic neighbourhoods of 128. The first 180 days of choices come from the merge audit fixture. Repeat that schedule with fresh daily shuffles through day 1,800. Three whole households per neighbourhood exchange places with equally sized counterparts on day 121 and return on day 241. All 584 movers stay home thereafter. Pairing sorts stable IDs before shuffling attendees within actual neighbourhood and activity, with a separate label for each supper site. Garden visits have no encounters. Eligibility excludes housemates and existing work or association links. This fixture changes pairing from the block-based C7 study. No direct historical comparison to C7 rates is intended.

The same schedules and meetings feed every policy. Movement changes who can meet. It does not rerun economic choices, jobs, news or travel costs. A remembered peer may still occupy the active slot at a distance until displaced or faded. The slot is a directional communication preference, not mutual friendship.

A reunion is the first eligible encounter on days 241–360 between a resident and a peer met before the move who spent the intervening period in a different neighbourhood. Of 42,262 directed relationships separated this way, 22,331 reunited. The final two columns compare the actual meeting with a fresh score of one, then with the same retained score but no recognition bonus. These are immediate decisions with the same incumbent.

| Policy | Permanent recognition at reunion | History decided switch | Bonus necessary |
|---|---:|---:|---:|
| Local only | 0 | 0 | 0 |
| Global fade | 0 | 69 | 0 |
| Two points | 5,140 | 1,276 | 1,220 |
| Three points | 1,060 | 289 | 223 |
| Four points | 213 | 65 | 15 |

At threshold three, resident 1682 encountered 1728 on days 13, 34, 96 and 107. The fourth encounter reached the threshold. Resident 1728 moved away. By day 240, 1682's score for 1728 was zero. On day 241 recognition supplied the deciding point. A fresh acquaintance would have lost to the incumbent.

## Checkpoint growth

Mean lasting records per resident and measured packed bytes per resident. The codec uses 3 bytes per shared roster ID, a four-byte offset per resident plus one terminal offset, and 3 bytes per durable record (20-bit stable ID and four-bit strength). Local strengths below the promotion threshold use 16, 26 or 32 bytes per person, packing eight binary, five ternary or four base-four digits per byte. Exact state and slot mapping are checked after reload at seven snapshots. The active contact already lives in the resident and is supplied separately. This is a payload measurement, excluding Python working memory, indexes for reverse lookup, and unrelated simulation state.

| Threshold | Ties day 360 | Bytes day 360 | Ties day 1,800 | Bytes day 1,800 |
|---|---:|---:|---:|---:|
| Two | 23.80 | 94.4 | 62.05 | 209.1 |
| Three | 5.54 | 49.6 | 22.31 | 99.9 |
| Four | 1.46 | 43.4 | 8.48 | 64.4 |

These totals include identity and offsets absent from the old 64-byte fixed-block counters. That old budget is a reference, not an equal-capability alternative. The repeated schedule and limited neighbourhoods constrain the range of possible relationships. More travel could expand it.

**Next experiment.** Keep threshold three as a comparison. Test slow expiry of dormant routine ties, with a separate protected category for explicitly consequential relationships. Measure loss of history-dependent reunions alongside storage. The native venue identity merge still needs arbitrary crowd sizes, stable identities outside this paired roster and source validation.

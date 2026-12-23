# C8 follow-up · How many bytes does familiarity need?

[Replay data](familiarity_audit.json) · [Native experiment](familiarity_audit.c) · [Integration audit](MERGE_AUDIT.md)

**64 bytes is one layout choice.** It indexes all 128 positions directly and budgets four bits for each strength. A fixed roster of N people needs only ceil(N/2) bytes per resident using the same counters and byte-aligned rows. Neither representation handles movement between groups by itself.

## What the replays used

Run `make audit-familiarity` from the repository root with the archived C3, C6 and C7 reports, then `make test-audit-familiarity`. This standalone experiment leaves population defaults and archived inputs unchanged.

C7 contributes 48 trials with three matched histories each. The scale audit adds 32 complete 128-person blocks from 4,096 residents, with the same run sampled at days 180 and 255. Those full blocks use repeated forest travel costs. They have no separate rumour probes. All alternatives see identical encounters. The 60-day fade loses one count per interval with maintenance staggered by resident.

| People per group | Days | Distinct peers met, mean | Peers at strength 4+, cumulative | Plain four-bit bytes | Adaptive cumulative bytes | Adaptive 60-day fade bytes |
|---:|---:|---:|---:|---:|---:|---:|
| 43 | 180 | 28.83 | 10.31 | 22 | 28.06 | 20.84 |
| 85 | 180 | 45.01 | 5.39 | 43 | 34.77 | 30.33 |
| 128 | 180 | 57.71 | 3.69 | 64 | 42.59 | 40.19 |
| 128 | 255 | 68.46 | 8.73 | 64 | 57.56 | 40.34 |

The table fixes eight extra bytes per resident in the adaptive layout. Each lower counter stores the remainder modulo four. Each extra byte stores a one-based peer ID worth another four points. Strength ten uses a low counter of two and two copies of the peer ID. Overflow permanently promotes that resident to a second packed array holding all the high digits. The pool grows four rows at a time. Totals include the pool header and allocated capacity, excluding allocator overhead, transient reallocation, shared routing state and diagnostic buffers. This is requested storage averaged across trials, not measured process RSS. A full block with every row promoted costs 72.25 bytes per person. A practical version could switch the whole block back to dense storage.

Six inline capacities from two to sixteen bytes reproduced **every daily active choice and every final counter** of the four-bit baseline under both policies. The active choice is the only familiarity output used by the frozen rumour probes, so identical choices preserve the probe inputs. In full blocks at 180 days the two-byte version with fading averaged 35.59 bytes. Under cumulative memory it took 54.81 bytes. The eight-byte version is a comparison point, not a universal optimum.

The mixed replay benchmark took 10.95 ns per resident-day for cumulative four-bit storage and 12.85 ns for the eight-extra-byte variant. With fading the respective times were 13.27 and 17.71 ns. Median of seven timed passes after warmup. Adaptive allocation and release included. Benchmark excludes trace generation, decoding final scores, news and the wider daily loop. Timings on shared hardware vary.

## Why truncating counters is risky

At 180 days, simply capping cumulative strength at seven changed the final active contact in 17 of 4,096 full-block records, 165 of 9,180 forest records and 432 of 1,548 small control records. In the small control it changed the household rumour matrix in 33 of 36 histories even though total reach changed only from 2,587 to 2,603. More repeated meetings with a smaller set of people make saturation matter. At 255 days 216 full-block records differed. Two-bit saturation performed worse. These are comparisons to the current rule, not measures of realism.

## Merge implication

Preserve the existing direct table as a control. In the next venue-identity experiment compare compact local dictionaries with a sparse set of stable resident IDs. A 20-bit identity and four-bit count cost three bytes per remembered person before indexing. Even the 19.34 positive counts per full-block resident after 180 days with fading would cost about 58 bytes in that layout. Shared identity tables and the cost of remembering people outside today's group belong in that benchmark. Do not make the array index a permanent identity. No campaign format change follows from this experiment.

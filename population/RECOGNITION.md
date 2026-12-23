# Lossless dormant recognition

Run `make recognition` in the repository root to regenerate [annual results](recognition.json) from the [lifetime scenarios](LIFETIME.md). Run `make test-recognition` for short fixtures. This is a standalone experiment.

When a promoted score reaches zero, keep only the person's stable ID. On meeting someone absent from the active list, consume their archived ID if present and apply the original reunion bonus. Ordinary fading and moving scan only positive scores. Each group of 128 IDs uses a two-byte group number, one count byte and either sorted byte offsets or a 16-byte bitmap from 16 members onward.

Both 2,048-person, 80-year traces matched permanent recognition across 117,964,800 resident-days, then matched again with shuffled storage keys. This includes preferred contacts and decisive reunions daily, plus identity, strength and promotion checks annually. Logical tie breaks stayed fixed. The traces reuse attendance schedules and do not feed choices back into movement.

## Year 80 checkpoint bytes per resident

| Population and ID layout | Original | Pages | Gap estimate | Packed 20-bit estimate | Scattered pages estimate |
|---|---:|---:|---:|---:|---:|
| Settled, local | 229.07 | 157.52 | 170.43 | 217.43 | 264.64 |
| Settled, shuffled | 229.07 | 208.37 | 173.16 | 217.43 | 264.61 |
| Mobile, local | 948.18 | 335.83 | 375.10 | 808.08 | 1222.52 |
| Mobile, shuffled | 948.18 | 342.29 | 375.05 | 808.08 | 1223.20 |

Original totals use 33 bytes per resident, a four-byte terminal offset and three bytes per promoted tie. Split totals replace dormant ties with archive bytes plus a second four-byte offset per resident and terminal offset. Page payloads were actually encoded. Gap estimates count seven data bits per byte on sorted ID differences from zero. Scattered estimates remap final identities across the entire 20-bit space. Only local and shuffled dense layouts ran through the full replay.

These are checkpoint projections. Runtime pays for archive descriptors, allocation slack and active storage. The diagnostic uses oversized scratch arrays. Annual capacity in the JSON includes allocation slack on archive payloads only.

## Lookup cost

Median nanoseconds per read over seven native batches on this machine, about 127,000 shuffled queries each, half hits. The control binary searches sorted three-byte IDs. Both use in-memory final snapshots. Timings exclude mutation, allocation and disk access.

| Scenario | Pages | Sorted |
|---|---:|---:|
| Settled local | 17.0 | 27.8 |
| Settled shuffled | 47.7 | 33.3 |
| Mobile local | 55.1 | 62.0 |
| Mobile shuffled | 56.2 | 64.4 |

Keep exact recognition for the venue merge. Test actual peer locality there before choosing the format. Scattered IDs can cost nearly four bytes each and force long page scans. A sorted fallback for sparse rows is worth testing. No retention ceiling or campaign changes.

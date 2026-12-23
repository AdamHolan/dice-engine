# E8c · What each population rule contributes

The baseline is E8b hierarchical pairing, four-bit familiarity, one deferred point on long activities and E7b's response to late pay. All trials are disposable. The existing defaults and save formats stay unchanged.

## Recommendations

* Keep household pooling, service payments, forecasting and the short commitment bonus. Dropping any one produced large changes while saving little resident storage. Without pooling, lower-wage households experienced 201.47 short days per 100 residents versus 2.30. The higher-wage group also went from zero to 87.19. This is partly a consequence of charging each person individually.
* Keep the distinction between satisfaction and enduring preferences. Ignoring present satisfaction increased completed projects but raised unmet points from 4.26 to 11.10. Temperament took measurable time here. It distinguishes ways of pursuing the same reward and reuses a social trait. Profile its score calculation if this becomes a bottleneck.
* Keep familiarity for continuity and use recent encounters as the cheap control. Almost identical news reach and weekly contact retention of 1.3% versus 76.2% illustrate why a single success metric is inadequate.
* Preserve source identity, day, eligibility and the shared communication budget. Notice boards contributed 4.59 percentage points of reach. The choice of origins changed who heard reports far more than it changed the audience size. Community affinity is a candidate for a simpler authoring rule.
* Treat financial stress, a response to payroll news and anticipation as optional experiment settings. Their small aggregate effects here depend on a single early payroll episode and low deferral. E6d found anticipation consequential at higher deferral. The stress counter costs only a byte and the other two use existing data. Recheck them with village events before permanently dropping anything.
* Test whether real travel, work and venue costs can replace the flat four-unit overhead in C1. Stamina and focus produced different outcomes. Removing both did not reproduce the sum of the two individual effects.

## Storage review

Bytes per packed-layout resident, excluding experiment history, shared tables, process overhead and allocation metadata. The two payroll words are grouped with news. Values in the last column are a tested sequential record layout for this pilot.

| Section | Live | Encoded | What it carries and possible simplifications |
|---|---:|---:|---|
| Demographics and personal ledger | 32 | 14 | Household from index, workplace 16 bits, wage and short days one byte each, earned/paid/spent two bytes each, balance four. Revisit household derivation when people can move. |
| Social links | 16 | 12 | Four 24-bit indices. Household, workplace and association links can be regenerated only under today's fixed seed and generation rules. Preserve changed local contacts. |
| Traits | 8 | 8 | Sixteen nibbles. Frugality, sociability, six topic interests, four motives and three further temperament axes use 15 slots. The spare half-byte cannot free a full byte alone. |
| Report memories | 48 | 7.79 mean | Six-bit presence mask in one byte and four bytes per known report (one day byte and 24-bit source including notices). Dense equivalent 24 bytes. |
| Community flags | 2 | 2 | Two bitsets. Recomputable for this static setup. Keep cached for daily lookups. |
| Activity state | 10 | 5 | Four satisfaction values and three resource values use four bits each. Last choice, bonus and progress take 3+2+2 bits. Cash here is a temporary spending limit. |
| Extra accounts | 16 | 8 | Keep receipts at 32 bits, two byte-sized shift counters and ten bits for absence, pending, delayed and stress. Check larger horizons before narrowing. |
| Familiarity | 64 | 64 | Four-bit counts already saturate. E8a found noticeable longer-horizon losses with three bits. |
| **Total** | **196** | **120.79 mean** | **38.4% smaller in the record experiment.** |

At 300,000 residents that projects to 58.8 MB live versus 36.24 MB of sequential records with the measured report occupancy. A dense 137-byte alternative would be 41.1 MB with predictable offsets. Sparse records need an index for fast random access. The additional saving over dense encoding is about 4.9 MB before indexing. Try dense reports first if daily access matters. Use sparse records for serialized histories if profiles warrant it.

The diagnostic encodes and decodes all fields for 30,000 final records and fails on overflow. It assumes little-endian packed resident data, at most one million people, fixed four-person household indexing and 255 days. The 255-day limit comes from this pilot. Long-lived saves require wider dates or window-relative dates and a separate archive. No native lookup-speed or migration guarantee follows from the Python round trip.

### Instrumentation is larger than the simulation

E8a/E8b Memory keeps a four-byte historical contact and a one-byte encounter per resident per day. At 180 days this is 900 bytes per resident, or 270 MB at 300,000, separate from live state. The runner also keeps a current action and cohort byte. The feedback runner stores daily actions instead of daily encounters. For long runs, prioritize streaming metrics and retaining delivery evidence only when someone actually learns a report. Preserve full traces for validation samples. Historical source validation currently depends on the contact trace. Removing it requires replacement evidence and tests.

## Matched comparisons

Medians over seeds 0–4 and 42, 5,000 residents per seed, 180 days with no closure. Changes are relative to the same seed's baseline. All figures are levels with the indicated rule removed, except Changed. Lower and higher split households by mean wage below 11 versus at least 11. Short days count missed living costs per 100 people in that group across the whole window. Finishes, switches and forced interruptions count events per 100 resident-days. Gap is the mean sum of unmet points after a decision. Week compares the final local contact with seven days earlier. Reach and Changed are percentages of all resident-report pairs, with Changed counting differences in either direction. Timing is wall milliseconds per day including audit capture, excluding setup and validation. Small timing differences are noisy. Removing a rule may leave bookkeeping in place.

### Projects and living costs

| Removed | Finish | Switch | Forced | Gap | Lower | Higher | ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| None | 19.55 | 56.50 | 0.27 | 4.26 | 2.30 | 0.00 | 1.43 |
| Temperament | 18.20 | 60.82 | 0.25 | 3.86 | 1.66 | 0.00 | 1.20 |
| Inertia | 5.00 | 90.62 | 0.28 | 4.47 | 1.97 | 0.00 | 1.49 |
| Forecast | 16.73 | 61.82 | 8.62 | 5.00 | 11.26 | 0.14 | 1.51 |
| Satisfaction | 23.31 | 36.04 | 0.11 | 11.10 | 4.40 | 0.00 | 1.35 |
| Anticipation | 19.13 | 57.16 | 0.28 | 4.32 | 1.90 | 0.00 | 1.46 |
| Deferral | 18.03 | 58.33 | 0.24 | 3.95 | 1.86 | 0.00 | 1.42 |
| Overhead | 22.01 | 50.56 | 0.28 | 3.69 | 2.00 | 0.00 | 1.48 |
| Stamina | 20.09 | 53.53 | 0.40 | 4.13 | 4.77 | 0.16 | 1.52 |
| Focus | 19.21 | 56.69 | 0.26 | 4.04 | 1.84 | 0.00 | 1.50 |
| Effort | 20.04 | 53.67 | 0.38 | 4.02 | 3.25 | 0.05 | 1.60 |
| Expenses | 19.50 | 56.66 | 0.44 | 4.13 | 4.48 | 0.00 | 1.52 |
| Circulation | 20.60 | 54.57 | 0.23 | 6.93 | 63.73 | 0.87 | 1.42 |
| Shifts | 19.36 | 57.00 | 0.14 | 3.88 | 0.29 | 0.00 | 1.53 |
| Stress | 19.55 | 56.50 | 0.27 | 4.26 | 2.51 | 0.00 | 1.43 |
| Warnings | 19.54 | 56.50 | 0.27 | 4.26 | 2.12 | 0.00 | 1.46 |
| Pooling | 19.52 | 56.55 | 0.25 | 4.21 | 201.47 | 87.19 | 1.45 |
| Decay | 19.55 | 56.50 | 0.27 | 4.26 | 2.36 | 0.00 | 1.46 |
| Relevance | 19.55 | 56.51 | 0.27 | 4.26 | 2.19 | 0.00 | 1.50 |
| Notices | 19.55 | 56.50 | 0.27 | 4.26 | 2.30 | 0.00 | 1.43 |
| Origins | 19.55 | 56.50 | 0.27 | 4.26 | 2.30 | 0.00 | 1.45 |
| Affinity | 19.55 | 56.50 | 0.27 | 4.26 | 2.30 | 0.00 | 1.47 |
| Attention | 19.55 | 56.50 | 0.27 | 4.26 | 2.30 | 0.00 | 1.46 |
| Familiarity | 19.55 | 56.50 | 0.27 | 4.26 | 2.30 | 0.00 | 1.44 |

### Contacts and reports

| Removed | Week | Reach | Changed |
|---|---:|---:|---:|
| None | 76.23 | 28.24 | 0.00 |
| Temperament | 75.90 | 28.16 | 4.62 |
| Inertia | 77.01 | 28.16 | 5.11 |
| Forecast | 76.29 | 28.31 | 4.82 |
| Satisfaction | 78.46 | 28.20 | 5.56 |
| Anticipation | 75.42 | 28.11 | 2.63 |
| Deferral | 75.85 | 28.18 | 4.26 |
| Overhead | 75.54 | 28.20 | 3.80 |
| Stamina | 76.31 | 28.26 | 4.11 |
| Focus | 75.82 | 28.20 | 3.65 |
| Effort | 76.11 | 28.26 | 4.52 |
| Expenses | 75.11 | 28.27 | 1.58 |
| Circulation | 76.38 | 28.27 | 2.83 |
| Shifts | 75.70 | 28.21 | 0.82 |
| Stress | 76.14 | 28.24 | 0.00 |
| Warnings | 75.58 | 28.20 | 0.54 |
| Pooling | 75.60 | 28.32 | 0.57 |
| Decay | 76.00 | 40.93 | 13.61 |
| Relevance | 76.45 | 54.14 | 29.82 |
| Notices | 76.23 | 23.65 | 4.84 |
| Origins | 76.26 | 31.12 | 21.32 |
| Affinity | 76.28 | 28.03 | 2.21 |
| Attention | 76.27 | 30.14 | 1.90 |
| Familiarity | 1.30 | 28.20 | 1.33 |

### Interpretation of switches

* Temperament drops interval weighting. Satisfaction scores enduring values while preserving temperament and measuring unmet needs. Inertia removes the repeat bonus. Forecast permits any project affordable today.
* Anticipation ignores the bank in scoring. Deferral pays all points immediately. Overhead zeros the base utility cost. Stamina, focus and effort remove the respective daily charges, with effort removing both.
* Expenses assumes eight per future day. Circulation discards fees. Shifts keeps wages during expeditions. Stress ignores hardship when scoring. Warnings ignores payroll information in budgeting. Pooling disables household help.
* Decay disables the extra age-based probability filter. Relevance removes the entire speaker/recipient relevance score and gate. Notices disables bulletins. Origins uses unclustered starting listeners. Affinity drops the household and group interest blend. Attention permits one transmission per topic instead of one shared daily slot. Familiarity substitutes the most recent eligible encounter.
* This is a sensitivity review. It does not establish which synthetic society is most realistic. Initial wages, schedules, seeded demographics, venue menus, the single incident and fixed household topology remain assumptions. Scarcity, private advance warnings, rate variants and extended commitments are outside the live baseline.

From the repository root after `make population` run

```sh
python3 population/review.py
python3 population/storage_review.py
```

The overhead, stamina and focus comparisons were timed separately with `--cases overhead stamina focus`. Their paired baseline outcomes were identical.

# C8 integration and complexity audit

[Offline timing and memory explorer](merge_audit.html) · [Scale measurements](merge_scale.json) · [Earlier loop](merge_legacy.json) · [Boundary probes](merge_boundary.json)

**Recommendation.** Merge the population state, explicit households, visit costs and daily transactions behind one tested interface. Resolve venue identity and encounter eligibility before adding familiarity-driven attendance. The current daily CPU cost looks workable for short active periods. Running this exact loop for every historical day would be expensive, and the current pilot cannot represent that horizon.

## How much runs together?

| Layer | What executes together today | Merge decision |
|---|---|---|
| Population and economy | [E7b](resilience.py) links wages, pooling, reports, satisfaction, projects, service fees and missed shifts. [E8](compact.py) can feed learned contacts back into subsequent reports. | Retain the packed native resident and explicit household index. Keep four-person fixtures for regression. |
| Physical settlement | C2 produces immutable terrain. C3 places homes and saves walking paths. C4 prices daily choices from those paths. C5 evaluates service alternatives. | Preserve the archives and adapters. Cache costs by home and service. Dynamic construction, changing paths, capacities and service operation still need ownership. |
| Daily encounters | C1 binds live visits on its own fixed canal map. This audit connects the C3/C6 prices and uneven homes to the live E8 loop with synthetic catchments. | Keep the shared daily order. Replace implicit identity by array range before arbitrary maps or movement. |
| Relationships | C6–C8 use controlled copies or replay. Familiarity affects the frozen news probes. C8's periodic fade is currently replay-only. | Cumulative four-bit familiarity stays the control. Keep 60-day fading as a candidate. Live fallback, decay and identity changes need a common contract. |
| Storage and gameplay | The older [codec](storage_review.py) rejects explicit homes. Pilot snapshots omit parts of this combined state. The native campaign does not execute these experiments. | Keep the codec as an experiment. Define versioned snapshots and reload equivalence before relying on persistent daily simulation. |

The population kernel is C, with Python orchestration, initialization and archive adapters. These measurements imply no campaign integration. There is no simulation of supply chains, house construction, migration, birth, death or evolving roads in the timed loop.

## Workload and measurements

Run `make audit-merge` from the repository root to regenerate measurements and viewer. Run `make test-audit-merge` for focused checks. Requires Linux, C17, Python, Node for the viewer tests, and the C3 and C6 reports. No campaign inputs. This run used the i7-8665U, GCC 14.2.1 with the existing -O2 build and Python 3.14.10. One sequential process per population, seed 7, 30 daily steps including payroll disruption and news. Timings are wall-clock samples on a shared laptop.

[Harness](merge_audit.py) repeats forest 7 forward travel and household patterns inside each 128-resident catchment. The 85-person pattern repeats for the remaining 43 positions. The final household can be smaller. The extra supper site uses the C6 two-home rule. Study, lectures, expeditions and the two supper sites have separate local labels. Gardening has travel cost but no encounters. As in C4, fee recipients are seeded population-wide. These are synthetic scale fixtures. The largest run does not construct a million-person geography.

| Residents | Setup (s) | Mean ms/day | Median ms/day | 30 days (s) | Live MB | Peak process MB |
|---:|---:|---:|---:|---:|---:|---:|
| 1,000 | 0.014 | 0.29 | 0.27 | 0.009 | 0.26 | 26.5 |
| 10,000 | 0.071 | 2.51 | 2.52 | 0.075 | 2.6 | 30.8 |
| 100,000 | 0.609 | 33.12 | 33.31 | 0.994 | 26 | 78.8 |
| 300,000 | 2.265 | 107.64 | 106.63 | 3.229 | 78 | 186.5 |
| 1,000,000 | 6.046 | 347.83 | 346.59 | 10.435 | 260 | 563.7 |

The million-resident repeat averaged 351.16 ms/day and reproduced the digest of final residents, news, accounts, project state, familiarity and day-by-day contacts and encounters. The older E8 loop at one million averaged 325.04 ms/day and peaked at 382.8 MB. Its fixed groups, costs, providers and encounter labels change behaviour, so the roughly 7% time difference describes two workloads. It cannot isolate any individual rule.

At one million, household accounting took 28.73 ms/day, news 34.06, activities and fee transfers 223.87, and pairing and memory 61.08. Timer and Python overhead account for the remainder. Setup, end validation (0.31 s), digesting, terrain generation, routing and save I/O are outside daily time. The activity pass is the first profiling target if daily time becomes limiting. Most resident passes are linear at bounded household and block sizes. Pooling can become quadratic within a large household. C1 dense routing is cubic in nodes and capped at 512. C3 path searches are separate from this cost.

**Historical scale.** At a constant 300,000 residents, naïvely multiplying this sample by 800 × 365 days gives about 8.7 hours per history before terrain, population change or saving. That is a cost illustration, not a supported run or a forecast. Use historical stages and aggregate distant populations. Reserve exact simulation for changes that warrant it.

## Storage

Decimal MB. Checked against ctypes sizes. Live buffers per resident are 64 bytes resident including contacts and payroll report, 40 additional news, 2 community, 10 worker, 16 account, 64 familiarity, 4 membership index and 60 for five visit records. Total **260 bytes**. The earlier 196-byte figure omitted the last two. The older 120.79-byte sequential record depends on implicit household membership and does not cover this state.

Scratch and cohort buffers add about 2.2 bytes per resident. The trace adds five bytes per resident per retained day. At one million, 30 days require 150 MB of trace and 180 days would require 900 MB. The 30-day live, scratch, menu and trace arrays total 412.2 MB. Peak RSS also reflects Python, temporary household lists and allocation overhead. The difference is not a leak measurement. The viewer's history slider estimates array costs only.

Keep full traces for verification samples. Replace all-population traces with bounded history and durable source evidence before long runs. The validator checks a sender's contact at delivery time. Dropping history without retaining that evidence would weaken validation. The Memory pilot currently caps runs at 255 days. Share repeated visit costs and venue bindings by home before squeezing more bits from familiarity. Unique fee recipients still require representation.

## The correctness boundary

[Fixture](merge_boundary.py) uses 20 copies of the 85-person pattern laid end to end for 60 days. Only supper creates learned encounters. Reusing the same two venue labels across settlements within each block intentionally violates identity. It yielded **12,753 wrong-place directed encounters out of 22,783**. Distinguishing up to three intersecting copies within each block reduced wrong-place encounters to zero out of 17,035. Whether a resident learned a report changed in 346 of 10,200 resident–topic pairs. Both histories passed financial and source checks. Those checks cannot detect a geographically impossible meeting.

A second probe forces exactly two eligible diners at one location. Within the same block both learn about each other. Across the block boundary neither does. A seventh label also produces zero encounters. This follows from [hierarchical pairing](encounters.inc), the six-label array and one-based block-relative peer IDs in [compact memory](compact.inc). These limits apply to encounters. Other communication routes can already cross blocks. The 85- and 43-person C6–C8 fixtures each fit one block. C1 explicitly used block-limited encounters.

## Proposed merge gate before C9

1. Give each place and resident a stable identity. Group attendees by actual venue, then assign bounded meeting groups inside that venue. A crowded market should permit new encounters across days without requiring all possible pairs.
2. Separate the identity remembered from the position in today's group. Test changing membership, a move away and return, two simultaneous venues with the same local label and more than six venues. Preserve existing eligibility and directed contact semantics.
3. Demonstrate the existing small fixture, the two-diner boundary cases and a shuffled storage order under the same logical IDs. Require zero wrong-place meetings, valid delivery evidence and deterministic reload. Measure cost against the aligned fixture before adopting a representation.
4. Then evaluate C9 attendance feedback with zero influence, cumulative familiarity and 60-day fading. Keep geography and social preference changes separate so errors can be attributed.

# Population pilots E1–E6

[C9 familiar company at supper](ATTENDANCE.md) · [Results](attendance.json)

[Stable venues and live recognition](VENUE.md) · [Results](venue.json)

[Lossless dormant recognition](RECOGNITION.md)

[Lifetime retention study](LIFETIME.md) · [Interactive comparison](lifetime.html)

[Local familiarity and lasting recognition](LASTING.md) · [Reunion viewer](lasting.html)

[C8 familiarity storage follow-up](FAMILIARITY_AUDIT.md) · [Measurements](familiarity_audit.json)

[C8 integration and scale audit](MERGE_AUDIT.md) · [Timing and memory explorer](merge_audit.html)

[C8 familiarity and forgetting](FORGETTING.md) · [Reunion viewer](forgetting.html)

[C7 temporary closure](REOPENING.md) · [Timeline viewer](reopening.html)

[C6 supper contacts and rumour reach](SUPPER_LINKS.md) · [Household viewer](supper_links.html)

[C5 supper locations](SUPPER.md) · [Offline map](supper.html)

[C4 founding households and daily travel](FOUNDING_DAY.md) · [Offline comparison](founding_day.html)

[Jump to E6](#e6-motivation-and-satisfaction). [Jump to E5](#e5-communities-and-notices). [Jump to E4](#e4-competing-stories). [Jump to E3](#e3-social-networks-and-news). [Jump to E2](#e2-household-sharing-and-news). The original E1 control below uses individual budgets and no journal.

Standalone disposable experiment. From the repository root on a little-endian Linux host with Python 3, SQLite support in Python and a C17 compiler, run

```sh
make test-population
python3 population/pilot.py --count 10000 --days 8 --late --inspect 0 1 2
python3 population/benchmark.py
```

Use `--save NEW.sqlite` to create a checkpoint. Existing files are refused. Use `--load NEW.sqlite --days 2` to continue for two more days in memory. Saving a branch requires a new path. Use only disposable pilot checkpoints. The simulation never looks up a campaign save. The benchmark uses temporary directories.

New runs default to 10,000 residents, seed 42, ten days, normal pay and packed traits. Use `--wide` for the reference layout. Bounds are 5 through 1,000,000 residents, an unsigned 32-bit seed and 0 through 100,000 total days. Residents are numbered from zero. The runner uses the default build directory. Tests also accept custom Make BUILD paths.

## Model

Python handles arguments, timing, SQLite and inspection. All generation and daily decisions run in single-threaded C. Each resident has a household (groups of four, last possibly smaller), workplace, wages, spending, four distinct outgoing contacts, sixteen traits and space for one payroll report. Two traits affect decisions. Others exercise storage and decoding. Both layouts use the same keyed draws. Packed uses four bits per trait and wide uses 32. This 64-byte test record has different fields from the design sketch.

Every resident earns daily wages and gets paid every seventh day. The late branch holds workplace zero's first payment until day ten. Unpaid counts all accrued wages, including those not yet due. Frugality affects discretionary spending. A short day means insufficient cash for eight units of essentials. Household statistics group individuals without pooling money.

Witnesses learn the missed payment on day seven. Each informed speaker tells a housemate first where available and may contact acquaintances over subsequent days based on sociability. At most one attempt per speaker per day. The first report wins in ascending speaker ID order. A new recipient cannot relay news until tomorrow. Later payment leaves the historical report intact. Residents 0 and 1 have fixed workplaces to ensure the example. Their other attributes are seeded.

With 10,000 residents and seed 42, compare day ten with and without --late. Both branches have paid out the same wages. Only the late branch has shortfalls, with 31 person-days across 16 households. There are 18 witnesses and 112 informed residents including those witnesses. Inspect day eight to distinguish resident 0's direct observation, resident 1's report from 0 and resident 2's lack of news. Inspection is a developer view.

## Timing on the laptop

Intel i7-8665U, 15 GiB RAM, GCC 14.2.1 -O2, Linux. Three separate 30-day late runs per layout. Generation includes library loading and allocation. Day time is the median of three within-run medians. Peak RSS includes Python and excludes the separate save and reload runs. Checkpoint timings are single observations and include validation and digest work. File sizes use decimal MB.

| Residents | Bytes each | Generate ms | Day ms | Peak RSS MiB | SQLite MB | Save / load ms |
|---:|---:|---:|---:|---:|---:|---:|
| 10,000 | 64 | 0.86 | 0.079 | 26.6 | 0.65 | 3 / 21 |
| 10,000 | 120 | 0.88 | 0.076 | 27.3 | 1.21 | 5 / 23 |
| 300,000 | 64 | 21.5 | 6.34 | 44.4 | 19.23 | 80 / 91 |
| 300,000 | 120 | 25.6 | 9.29 | 60.5 | 36.04 | 143 / 157 |
| 1,000,000 | 64 | 76.2 | 21.20 | 87.3 | 64.07 | 241 / 266 |
| 1,000,000 | 120 | 84.6 | 29.22 | 140.6 | 120.12 | 465 / 497 |

Each row checks bit-for-bit resident replay after a separate process reloads day eight and advances 22 days. Across layouts compare twenty sampled packets and totals. Unit tests compare all decoded fields on smaller runs.

The versioned SQLite snapshot stores one contiguous record blob with a digest covering metadata and records. It loads the whole population. It is a local benchmark format. No durable history beyond the one incident, migrations, indexed individual reads, travel, market clearing, births, deaths, pooled household decisions or language model calls. The delayed workplace averages roughly twenty employees even as population grows, so widespread news remains untested.

## E2 household sharing and news

From the repository root run

```sh
make test-population
python3 population/pilot.py --count 10000 --affected 50 --pooled --history --days 10 --inspect 0 1
python3 population/benchmark_e2.py
```

- `--affected K` delays the first week's payroll at workplace IDs 0 through K−1 inclusive. The available count is floor(N / 20) + 2. Zero means no delay and one is equivalent to `--late`. The model has one shared disruption. Reports convey that payroll was missed, without granting a list of affected workplaces, individual finances or knowledge of settlement. The original directed contacts and transmission rules still apply.
- `--pooled` shares essentials. Pay everyone in a household, then reserve eight units per donor. Rotate recipient priority daily, use donors in ID order and cover deficits with gifts before ordinary spending. Keep individual balances. The experiment assumes cooperation and immediate access to each other's cash. A single resident cannot share. Validation checks conservation per household and the exact payroll schedule.
- `--history` stores only missed wages, repayment, transfers, shortfalls and first reports. A 16-byte event has a tagged day, subject, related ID and quantity. Each resident can accumulate any number of events. One reusable anonymous memory mapping reserves up to four records per resident for a day. Only populated records are copied into the journal. The full history remains in RAM and the checkpoint. Restrict long runs accordingly.
- With history enabled, `--inspect` returns developer timelines separately from the resident packets. Inspecting a timeline linearly scans the journal. An observed transfer does not automatically grant knowledge of another person's wage or employer. No routine conversation transcripts are saved.
- Version 2 SQLite checkpoints protect policy, history and residents with a combined digest. The loader accepts version 1 snapshots using E1 defaults. The two SHA-256 values printed by the CLI describe resident bytes and journal bytes separately. History and policy are inherited on load.

The small example shows resident 0 missing 77 units and resident 1 missing 91 on day seven. On day nine resident 0 gives 1 three units. Both receive their wages on day ten. Omit --pooled to compare.

### Laptop measurements

Single thread on the same i7-8665U laptop, packed records, 300,000 people, seed 42, 30 days. Median of three run means, including the active news surge and journal copying. Excludes startup, final validation, storage I/O and inspection. Compare these with the E2 control measured here. The E1 table above used medians of daily timings. No-delay timings were collected separately with the same procedure.

| Delayed workplaces | Witnesses | Informed by day 30 | Short person-days separate / pooled | Mean ms/day separate / pooled / pooled + history | History bytes |
|---:|---:|---:|---:|---:|---:|
| 0 | 0 | 0 | 59,073 / 226 | 6.007 / 5.950 / 6.148 | 988,176 |
| 1 | 22 | 260,600 | 59,099 / 226 | 6.568 / 6.718 / 6.943 | 5,158,592 |
| 1,500 | 30,230 | 298,356 | 99,090 / 243 | 7.122 / 7.131 / 7.384 | 6,992,800 |
| 15,002 | 300,000 | 300,000 | 457,337 / 371,639 | 6.499 / 6.793 / 7.185 | 18,867,040 |

Each case matched a separate-process checkpoint replay from day eight. Enabling history left final resident bytes unchanged. A separate one-million-person check with 5,000 affected workplaces, pooling and history took 25.85 ms/day, with 23,261,056 journal bytes and median peak RSS of 113.5 MiB.

The no-delay case matters. Lower earners can spend discretionary money early in a pay cycle and run short later. Subtracting the control, the 1,500-workplace disruption added 40,017 short person-days with separate budgets and 17 with sharing. Universal delays leave far fewer households able to help. These results depend on universal willingness to give, four-person groups and assigned wages.

The single workplace story reached 151 residents by day ten, 12,776 by day twenty and 260,600 by day thirty. Six seeds (0–4 and 42) produced 218,710–267,777 informed residents. This is excessive for routine news. Random cross-city ties and unconditional relaying allow almost any report to travel far. In that run 260,578 of 322,412 events were first reports. A useful next control is to vary local contacts, interest and report age independently and measure both reach and storage before adding more events.

## E3 social networks and news

Run from the repository root. Without the new switches, E1 and E2 retain their contact and news rules.

```sh
make test-population
python3 population/pilot.py --count 300000 --seed 42 --days 30 --late --pooled --history --local --relevance --decay --inspect 0 1 2
python3 population/benchmark_e3.py
```

Each rule can be enabled independently. The numeric rules field is the sum of the enabled bits. Version 3 snapshots save and check these settings. Versions 1 and 2 load with all four bits clear.

- **1 · --local** keeps the four directed links and replaces the three random acquaintances with a neighbour from another household within a synthetic block of 128 residents, a workplace peer and a peer from a seeded association. Workplace and association lists link each member to the previous distinct available peer in ID order, wrapping at the start. If a group lacks a distinct contact, use a seeded fallback. The first slot remains a housemate where possible. Slot counts describe attempted link types and can include fallbacks. Blocks and associations stand in for future geography and institutions.
- **2 · --relevance** always permits a witness to warn a housemate. Otherwise the percentage threshold is 5 plus speaker sociability, speaker payroll interest, twice listener payroll interest, 10 for direct experience and 6 for a shared household. Trait values range from 0 to 15. Listener interest is assumed known between acquaintances. These are exploratory weights.
- **4 · --decay** applies an independent forwarding chance of 4 / (4 + days since day eight), starting at 100% on day eight. Everyone ages the same original incident. Hearing a report never resets its age or erases existing knowledge.
- **8 · --renew-on-payment** allows an affected employee who received back pay on day ten a fresh attempt to discuss the delay on day eleven. This bypasses the ordinary speaking window and freshness penalty for that attempt. Relevance still applies. The employee still gets at most one attempt per day. The news item remains the original missed payday. Recipients learn nothing about repayment from that report.

The pilot still tracks one binary historical fact. Speakers cannot send it to a resident who already knows it. A known report may remain in memory long after people stop sharing it. Audience aggregates exclude witnesses. Low interest means 0–7 and high means 8–15. Cross-block counts measure first reports whose endpoints lie in different synthetic blocks. Developer diagnostics stay separate from what an NPC can say.

### Matched results · laptop

300,000 residents, pooled budgets, history enabled, 30 days. Each row compares one delayed workplace with 1,500 of 15,002 workplaces. Reach includes witnesses. Each value is a median across seeds 0, 1, 2, 3, 4 and 42. Times are per-run mean daily milliseconds including journal copies, excluding generation and disk. History includes economic events. Every scenario replays the first seed from a day-eight checkpoint in a separate process. The benchmark checks economic outcomes and witness counts across treatments.

| Rules | Reach, one | Reach, 1,500 | ms/day, one / 1,500 | Journal bytes, one / 1,500 |
|---|---:|---:|---:|---:|
| E2 | 262632 | 298330 | 6.845 / 7.488 | 5193232 / 6989240 |
| Local | 248114 | 299328 | 6.798 / 7.481 | 4960944 / 7005080 |
| Relevance | 276 | 145617 | 6.025 / 7.626 | 996064 / 4549768 |
| Local + relevance | 253 | 143648.5 | 6.135 / 7.31 | 995168 / 4515072 |
| Decay | 409 | 193080 | 6.097 / 7.467 | 997568 / 5309432 |
| Local + decay | 325.5 | 188921.5 | 6.091 / 7.38 | 995976 / 5238808 |
| Relevance + decay | 86.5 | 97000.5 | 6.196 / 7.263 | 992504 / 3767712 |
| All three | 76 | 92872 | 6.039 / 7.058 | 992328 / 3701656 |
| All three + renewal | 87 | 99420 | 6.136 / 7.103 | 992512 / 3807056 |

Local contacts alone reduce cross-block first reports from a median of 99,631.5 to 62,032.5 in the small incident, but a large audience still learns about it. The model retains long-range workplace and association ties. The combined rules give 52–111 residents for the single workplace across seeds. For 1,500 workplaces, pooled across seeds, 25.43% of higher-interest nonwitnesses heard a report compared with 20.90% of lower-interest nonwitnesses. These demonstrate sensitivity to assumptions, not a calibrated estimate of human behaviour.

With seed 42 and one employer, inspect residents 0, 1 and 2 in the example above. Resident 0 witnessed the missed payroll, 1 heard about it on day eight and 2 still lacks the report on day thirty despite living in the same household. No physical distance model is involved yet.

## E4 competing stories

Run from the repository root. Omit --news for the earlier single-story controls. All E3 social switches remain explicit. Compare the example with --block 251 or --news parallel.

```sh
make test-population
python3 population/pilot.py --count 300000 --seed 42 --days 30 --affected 1500 --pooled --history --local --relevance --decay --news shared --block 250
python3 population/benchmark_e4.py
python3 population/benchmark_e4.py --affected 1
python3 population/benchmark_e4.py --count 1000000 --seeds 42
```

### What competes

On day seven five synthetic stories enter circulation alongside the actual payroll outcome. Each has an independently seeded 10% initial audience. This deliberately large exposure tests competition. It is unrelated to the number who would plausibly witness a particular burglary. Those five initial recipients know a report. The aristocratic rumour remains unverified throughout. No campaign events are generated.

In parallel mode every story gets its own E3 opportunity per speaker per day. Payroll keeps exactly its E3 draws. In shared mode choose the highest-scoring eligible report across all six topics for that speaker. Use a separate seeded tie break. The daily limit is one successful outgoing relay. Incoming messages and initial exposures do not consume this slot. First direct household pay warnings have priority with relevance on. Other reports use their own interest trait (indices 3–7) in the E3 score. Relevance off means equal ranking before the tie break. Back pay only renews the payroll story. First sources are retained. Nobody forwards news learned that day.

A version 4 snapshot adds an optional 40-byte extension per resident (five day/source pairs). The 64-byte packed resident remains intact. The extra memory is allocated for every resident in a multi-topic run, even when the resident hears no news. This fixed representation is a baseline for future sparse storage. Older checkpoints load in single-story mode. Records, journal and news extension have separate diagnostic digests. The checkpoint digest covers all three and the mode.

The optional 16-byte journal uses codes 6 and 7 for initial reports and relays, storing topic index in the last word. Payroll retains E2 event codes. Use --inspect for individual knowledge and developer timelines. The original audience, informed and witnesses fields still describe payroll. The topics and block fields count each story separately, including its initial audience. A person can appear in several counts.

### Matched observations

Laptop i7-8665U, 300,000 people, 30 days, pooled budgets and journal enabled, local ties, relevance and decay on, renewal off. Median reach across seeds 0–4 and 42, rounded to whole people. The first comparison delays 1,500 workplaces.

| Story | Parallel | Shared |
|---|---:|---:|
| Payroll | 92,872 | 89,857 |
| Festival | 75,647 | 68,836 |
| Burglary | 75,719 | 68,967 |
| Development | 75,716 | 69,102 |
| Musician | 75,795 | 69,122 |
| Household rumour | 75,676 | 69,046 |

When only one employer was delayed, payroll reached 76 people in parallel and 73 with sharing. The other five shared audiences rose to 71,266–71,517. Identical initial exposure rates and symmetric interest distributions make the five stories similar at city scale. Payroll's priority is a design assumption. These runs test displacement, not whether a particular kind of story is intrinsically popular.

Across full blocks of 128 people, measure the standard deviation of additional listeners per topic after excluding initial recipients. Compare with the same population regrouped by household ID modulo the number of full blocks, keeping households together. Median musician spread was 4.99 people across real simulation blocks and 4.56 across regrouped blocks. The other four non-payroll stories showed similarly modest differences. This comparison measures clustering and does not establish a distinct neighbourhood culture. One selected seed-42 example has 12 initial musician listeners in both blocks 250 and 251, ending at 38 and 21 respectively. Consecutive block IDs do not imply street adjacency.

Median daily update time for the large disruption was 6.44 ms for payroll alone, 11.08 ms parallel and 10.92 ms shared. Median shared journal size was 9.17 MB. The million-resident seed-42 run with 5,000 affected employers took 40.06 ms/day shared and 164 MiB peak process RSS. Timings include daily journal copying and exclude I/O and inspection. The benchmarks verify E3 resident bytes against parallel, economic aggregates across modes and day-eight checkpoint replay on seed 42.

The pilot stores only the first report per topic. Conflicting claims, later corrections, belief changes, persistent local institutions and a cap on incoming attention remain open.

## E5 communities and notices

From the repository root, run the full comparison or inspect one all-enabled run.

```sh
make test-population
python3 population/benchmark_e5.py
python3 population/pilot.py --count 300000 --seed 42 --affected 1500 --days 30 --pooled --history --news shared --local --relevance --decay --origins --interests --bulletins
```

Three independent switches use the existing E4 topics. No switches reproduces E4. For each non-payroll topic the seed selects approximately a quarter of the relevant groups as its focus. Festival and musician reports use association membership. Burglary uses synthetic blocks of 128. Development and the aristocratic rumour use workplaces. Different topics select different groups. Payroll still begins with the employees who missed payment.

- **1 · --origins** redistributes E4's initial listeners into the focus groups without replacement, preserving the exact initial count per topic and seed. If the focus groups are too small, excess listeners stay outside.
- **2 · --interests** requires --relevance. Effective interest weights individual taste, a shared household preference and group affinity in a 3 to 1 to 2 ratio. The group term is 15 inside and 5 outside. Approximate mean interest stays near 7.5 on the original 0–15 scale. This is a proxy for cultural influence, with no simulation of childhood yet.
- **4 · --bulletins** permits focus associations to publish festival and music reports and focus workplaces to publish development reports. On day nine a group needs a member who already knew the report before that day. Lowest eligible resident ID supplies it. Each uninformed member has a seeded 50% chance to read it. Notices precede conversations, cost no speaking slot and cannot be forwarded until tomorrow. No notices for the rumour, burglary or payroll.

Reports retain their first source. A resident packet identifies the notice channel. Only developer history reveals the contributor (event code 8). In memory, a source above N denotes a notice with contributor ID source − N − 1. The version 5 checkpoint pins the options and reconstructs cohort and exposure bits from the seed and stable group IDs. Versions 1–4 inherit no E5 switches. Membership and exposure cost two derived bytes per person, with temporary sampling and notice buffers. No additional per-story memories are allocated.

The CLI's cohorts table splits the population by topic and by inside/outside. Initial, personal and notice counts are disjoint. The benchmark computes secondary reach as (personal + notice) / (population − initial), pooled across seeds. This removes initial listeners from both numerator and denominator. In the control the cohorts are assigned only for diagnostic comparison. Counts across stories can overlap.

### Matched E5 results

300,000 residents, 1,500 delayed employers, 30 days, seeds 0–4 and 42. All eight combinations use E4 shared attention, local contacts, relevance, decay, pooled budgets and history. Secondary reach is a percentage inside / outside the focus groups. Daily milliseconds are medians across the six run means, excluding generation, validation, inspection and I/O. The same script checks starting counts and economic outcomes and replays seed 42 for each configuration from a separate day-eight SQLite checkpoint.

| Configuration | Burglary % | Musician % | Rumour % | ms/day |
|---|---:|---:|---:|---:|
| E4 control | 14.39 / 14.44 | 14.44 / 14.4 | 14.41 / 14.45 | 12.756 |
| Origins | 30.78 / 6.31 | 18.1 / 13.09 | 17.96 / 13 | 12.255 |
| Interests | 17.88 / 13.28 | 16.6 / 13.62 | 16.53 / 13.66 | 13.335 |
| Origins + interests | 37.66 / 6.34 | 21.31 / 12.78 | 20.99 / 12.67 | 13.059 |
| Bulletins | 14.3 / 14.34 | 58.49 / 19.46 | 14.31 / 14.35 | 14.792 |
| Origins + bulletins | 30.76 / 6.27 | 61.65 / 16.75 | 17.91 / 12.95 | 15.064 |
| Interests + bulletins | 17.83 / 13.19 | 60.61 / 18.7 | 16.47 / 13.55 | 15.743 |
| All three | 37.74 / 6.34 | 63.67 / 16.34 | 21.04 / 12.66 | 15.384 |

With all three switches, festival secondary reach was 63.56% inside and 16.27% outside. Development reached 63.47% and 16.23%. Notices reached a median of about 21,300 residents who first learned the musician report through their association. Some could otherwise have heard via personal links. Even with identical exposure counts, concentrating origins can leave fewer new readers for the notice. Compare musician reach of 108,848.5 with bulletins alone, 95,356 with all three and 69,122 in E4 (medians including initial recipients). Treat this as sensitivity to chosen group assignments and rules. No historical population data was used for calibration.

Seed 42 trace with all switches, visible with --inspect 163593 661 662 663 660. Resident 163593 in block 1278 received the musician report on day seven. Their association published it on day nine to resident 661 in block 5. Residents 662, 663 and 660 then learned it in that order on days ten through twelve. Their packets identify only their immediate source. The notice contributor is developer-only information.

The full laptop scenario used a median 10.29 MB journal and 70.3 MiB peak process RSS. A separate 1,000,000-person shared run (seed 42, 5,000 delayed employers, all three switches) replayed from day eight with identical results. The mean day cost 49.38 ms, the slowest 156.00 ms and peak process RSS was 171 MiB. These are six-report workloads. Group membership, interest weights and the bulletin date are experimental. Blocks are synthetic. Report acceptance, conflicting testimony, changing occupations and real travel remain outside this pilot.

## E6 motivation and satisfaction

From the repository root, build the disposable CPU experiment and inspect its matched branches. The program prints one JSON line per policy per seed. Adding --compare-news prints one additional comparison per seed.

```sh
make test-population
python3 population/preferences.py --count 100 --inspect 5
python3 population/preferences.py --count 300000 --seeds 0 1 2 3 4 42 --compare-news
```

### Choice model

Four enduring values use existing four-bit fields 8–11 (knowledge, recognition, belonging and beauty). Temperament uses 12, 1, 13 and 14 (patience, sociability, risk tolerance and precision). Each resident has four extra satisfaction bytes and one previous-choice byte in this experiment. All axes range from 0 to 15. The runner initializes separate state for each policy, leaving the original residents unchanged. These daily choices are independent of wages, movement and the game clock. No new save format or campaign integration.

A day fades each satisfaction by one, floors at zero, then offers five activities. See preferences.py for the menu's exact reward vectors and temperament intervals. Archive research and an expedition have equal rewards but different demands. Rest scores zero and wins when no other score is positive. Other ties use seeded resident and slot keys. Rewards replenish satisfaction up to 15. All scores are evaluated in fixed point.

- **values** scores an activity by the dot product of values and rewards minus four units of cost.
- **gap** substitutes max(value − satisfaction, 0) per axis. This is the restoring-force hypothesis. Saturation removes the motive to pursue more. Reward above the target has no explicit penalty.
- **fit** additionally multiplies appeal before costs by approximately 0.3 + 0.7 × 32 / (32 + D), where D sums squared distances outside temperament intervals. Unspecified axes span the full range.
- **routine** subtracts another four units for switching between active options. Rest costs nothing and clears the previous activity. This exploratory variant followed the high switching seen in the first run.

On day 13 clone the end of day 12, then remove six extra recognition points once in one branch. Compare days 13–24 against that policy's uninterrupted control. Deltas are treated minus control. The recognition gap is summed after daily choices. The loss can clip at zero and each policy has a different pre-intervention state. On day 25 add photography to the control menu using only existing fields. The stable slot order matters. The digest covers the final control state including this activity.

### Laptop results

Medians over seeds 0–4 and 42, 300,000 residents. Timings cover the native decision kernel averaged over the 24 control days. Switching includes changes into and out of rest from day two. Mean unmet points sum the four positive gaps per resident after decisions on control days 13–24.

| Policy | ms/day | Changed activity | Mean unmet points | Extra lectures on loss day | Photography choices |
|---|---:|---:|---:|---:|---:|
| Values | 23.07 | 0% | 13.20 | 0 | 11,654.5 |
| Gap | 26.30 | 92.42% | 1.31 | 194,034 | 7,506 |
| Fit | 38.40 | 91.70% | 1.53 | 190,623.5 | 21,520.5 |
| Routine | 38.77 | 87.77% | 2.96 | 182,056 | 25,381.5 |

Under fit, the median extra unmet recognition fell from 464,118 points just after the first response to 9,997.5 by the last day. Aggregate recovery allows individual overshoot. Seed 42 resident 5 values recognition at only 3, yet switches from archive research to a public lecture after losing recognition. A separate million-person seed-42 fit run averaged 127.99 ms/day.

All residents have identical free access to the menu and the same decay rates. Lectures dominate recognition rewards by design. Feedback controls aggregate shortfalls but produces frequent switching and a large synchronized response to a universal loss. A simple switching cost also increases shortfalls. These are synthetic responses, not calibrated predictions. Test slower, staggered needs and commitments before adopting a policy.

### Separate E5 comparison

Project values into the six base interest fields of an isolated E5 population using weighted averages of the NEWS definitions. Keep the original audience seeds, community modifiers, attention, timing and social rules. This tests generalization from enduring values alone. The satisfaction branch does not feed the news experiment. The six E5 memories still exist and new news subjects still require a schema change. The activity menu has no such dependency.

Median musician reach moved from 95,356 to 95,507, while a median 10,469.5 residents changed whether they heard it. The listener difference counts both directions. All six topics changed membership despite similar totals. This measures sensitivity and cannot establish which projection is more believable.

## E6b commitments and adaptation

Run from the repository root after `make population`.

```sh
python3 population/dynamics.py --bonus 0 3 6
python3 population/dynamics.py --streaks --bonus 0 3 6 -n 5000
python3 population/dynamics.py -n 300000 --seeds 42
```

Use E6 FIT and its five fixed options. A plan gives yesterday's activity twice the listed bonus on day two and once on day three, then expires. Any alternative can win. Rest resets the plan. A voluntary repeat after expiry starts another plan. The bonus can sustain an activity even when its own appeal has fallen to zero. Two additional bytes per resident hold remaining days and the older activity for measuring reversals.

Quarter-point satisfaction lets the slow condition apply half speed to knowledge and beauty, quarter speed to recognition and full speed to belonging. Scale daily fade and actual gains together. Keep nominal reward weights in the choice score, so residents still value a slow reward equally at equal deficit. This assumes no learning about delayed returns.

Warm up 32 days, clone including plan history, then compare 32 days with and without six points of recognition loss on day one (floor zero). Medians across seeds 0–4 and 42, 30,000 residents each. The longer warmup and sampling window differ from E6. Switching includes rest. Active switches count only adjacent active pairs. ABA counts immediate reversals among all active triples. Gap sums unmet points across motives per resident after rewards. Lecture change is the first day's attendance difference in percentage points. Excess is the signed mean recognition deficit above control. The separate streak sample uses 5,000 per seed and counts completed active runs wholly inside the window, excluding runs touching either edge.

| Rates | Bonus | Switch % | Active switch % | ABA % | Rest % | Gap | Lecture change | Excess day 12 | Exactly 3 days % |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Equal | 0 | 96.23 | 97.92 | 12.49 | 21.51 | 1.28 | +64.44 | −0.007 | 0.30 |
| Equal | 3 | 60.63 | 52.71 | 2.52 | 16.01 | 1.23 | +60.87 | −0.009 | 3.58 |
| Equal | 6 | 42.58 | 35.55 | 0.01 | 12.88 | 1.41 | +46.90 | +0.008 | 44.40 |
| Slow | 0 | 96.53 | 98.80 | 11.39 | 23.74 | 1.89 | +65.32 | 0.823 | 0.07 |
| Slow | 3 | 51.85 | 41.57 | 0.44 | 20.27 | 1.64 | +64.66 | 0.796 | 9.15 |
| Slow | 6 | 38.86 | 29.93 | <0.01 | 17.96 | 1.66 | +59.68 | 0.790 | 68.23 |

Slow variants still carry 0.10–0.12 extra points on day 32. Aggregate recovery can hide individual differences. The strong bonus imprints the plan length on activity runs. Keep equal rates and bonus 3 as a comparison for varying project duration. There is no target activity frequency yet. At 300,000 residents seed 42, the four corner cases took 45–49 ms per control day on this run, excluding startup, copying and streak analysis. This times only independent choices.

## E6c project budgets

From the repository root after `make population` run

```sh
python3 population/projects.py
python3 population/projects.py -n 300000 --seeds 42
for days in 2 3 4; do python3 population/projects.py --detail -n 5000 --expedition-days "$days"; done
```

Ten disposable bytes per resident include E6 needs, light inertia, progress and three stocks. Each stock starts at a seeded 0–15. Daily replenishment before choice is 3 stamina, 3 focus and 1 spending money capped at 15. The separate money allowance has no connection to the economy ledger. An optional one-off bill follows replenishment and floors cash at zero.

| Activity | Days | Stamina | Focus | Money per day |
|---|---:|---:|---:|---:|
| Archive | 3 | 1 | 6 | 1 |
| Expedition | 4 | 6 | 2 | 3 |
| Lecture | 2 | 2 | 5 | 2 |
| Supper | 1 | 1 | 1 | 2 |
| Garden | 2 | 5 | 1 | 0 |

One day of work pays all three costs. Retain E6's four utility units of overhead and E6b's light inertia across consecutive identical actions, including renewals. Defer one of the four primary reward points each day until completion. Switching or resting forfeits the accumulated points and resets progress. Score nominal daily rewards at current needs plus already banked rewards averaged over remaining days. Residents have no forecast of changing desire, no pause/resume and no comparison of alternative future schedules. The fixed menu assumes exactly one primary reward of four per entry.

Daily checks only today's payment. Forecast requires each balance to cover today's price plus any daily shortfall times remaining payments after today. With fixed replenishment and price, this covers every payment. Scarcity also subtracts each daily price divided by two plus the tightest post-payment balance for that resource, rounded down in basis points.

Medians over seeds 0–4 and 42, 30,000 residents each. Warm up 32 days then observe 32 more. Endings include completions and abandoned multi-day projects, including those underway at window start. Open projects at window end are excluded. Forced means the old project failed the policy's budget test. Finishes count multi-day projects per 100 resident-days. Gap is mean summed unmet points after reward.

| Policy | Switch % | Rest % | Gap | Finishes | Completed % of endings | Forced % of endings |
|---|---:|---:|---:|---:|---:|---:|
| E6b light replay | 60.63 | 16.01 | 1.23 | — | — | — |
| Duration only | 58.98 | 13.28 | 1.41 | 18.14 | 51.92 | 0 |
| Daily | 78.13 | 18.45 | 6.29 | 7.78 | 17.02 | 38.37 |
| Forecast | 65.47 | 18.46 | 4.43 | 16.00 | 47.86 | 0 |
| Scarcity | 65.05 | 19.74 | 4.32 | 16.04 | 48.88 | 0 |

An eight-unit bill on a clone on day 33 raised same-day forced exits among ongoing projects by 55.86 percentage points for forecast and 52.07 for scarcity. Policies have different project mixes. Zero ordinary forecast failures follows from known constant budgets. At 300,000 residents seed 42, daily, forecast and scarcity took 43, 47 and 51 ms per day respectively, excluding setup and detailed counts.

Duration sweep with 5,000 per seed, no resource charges, overhead retained. Two, three and four-day expeditions respectively started 4.98, 5.75 and 5.80 times per 100 resident-days but finished 3.92, 0.21 and 0.029 times. These are window counts, not matched cohorts. With forecast, four-day expeditions finished only 0.005 times per 100 resident-days. Test reward timing and expiring inertia separately before tuning costs. The scoring rule may encourage leaving once daily rewards reduce unmet need.

## E6d delayed rewards

After `make population` run `python3 population/delay.py` and `python3 population/delay.py --ignore-bank` from the repository root. Use the E6c forecast and unpriced duration controls. Six seeds (0–4 and 42), 5,000 residents each, 32 warmup days. Count starts over 32 days and follow those starts for up to three more days. With uninterrupted fixed durations, every finish maps to exactly one start day. Report median seed rates. Unlike E6c's window totals these completion fractions exclude earlier starts and include finishes beyond the window.

For three-day archive work and four-day expeditions vary how many of the four daily primary reward points are withheld until completion. Total nominal rewards stay fixed. Actual satisfaction still decays daily and caps at 15. Short activities retain E6c timing. Extension keeps a minimum three-unit continuation bonus during unfinished long work when the normal bonus expires. Ignoring the bank drops only the score for previously withheld points. Residents still score the nominal daily reward. No new per-resident state.

| Withheld | Extend | Forecast archive completed % | Forecast expedition completed % | Expedition starts / 100 days | Expedition finishes / 100 days | Mean unmet points |
|---|---|---:|---:|---:|---:|---:|
| 0 | No | 22.33 | 0.00 | 0.448 | 0.000 | 4.16 |
| 1 (E6c) | No | 22.81 | 1.28 | 0.402 | 0.005 | 4.38 |
| 1 | Yes | 22.78 | 2.55 | 0.402 | 0.011 | 4.39 |
| 2 | No | 42.11 | 3.54 | 0.335 | 0.013 | 4.65 |
| 3 | No | 87.49 | 97.52 | 0.221 | 0.215 | 4.71 |
| 3 | Yes | 87.49 | 97.67 | 0.222 | 0.217 | 4.71 |

With three held and no extension, ignoring banked points lowers expedition completion to 48.57%. With resource prices removed, completion moves from 0.52% at one held to 87.04% at three, or 17.87% at three ignoring the bank. A cloned eight-unit bill still raises immediate forced exits by 52.36 percentage points among active projects at three held with forecasting.

At three withheld, the remaining daily point matches daily fade. Knowledge can no longer accumulate during unfinished work, while the value of banked points grows. This threshold and the uncapped scoring of future gains can exaggerate persistence. The experiment changes both long activities together, so selection and competition also change. Keep one and three as sensitivity cases for integration. No general patience or time discount model selected.

## E7 integrated population benchmark

After `make population` run from the repository root

```sh
python3 population/integrated.py
python3 population/integrated.py -n 300000 --seeds 42
python3 population/integrated.py --windows --days 180
```

Each fresh trial projects E6 values into E5 interests once, then runs wages, pooling and living costs, six-topic communication and E6d project choice each day in that order. About 10% of workplaces miss day 7 pay and settle on day 10. E5 uses local links, shared attention, origins, interests and notices. Only the payroll topic affects choices. News propagation is independent of activity and balances. No history capture, checkpointing or campaign writes. All variants validate population accounting, news provenance and project counts.

* Separate runs both workloads on the same residents with E6c's independent activity allowance. Component timers give the unlinked cost baseline.
* Cash replaces the allowance with up to 15 units of current balance. Pay each day's fee once into the existing spending total. No further cash income is assumed when checking affordability over remaining work. Expected stamina and focus regeneration continue. Later living costs and household transfers can still interrupt projects.
* Reserve protects eight per day through the day before the next scheduled payday. Living costs can actually be ten, and transfers can use reserves. The rule can release cash as payday approaches without looking beyond it.
* Warning also holds eight per remaining day until settlement for residents already informed. This assumes a known settlement date. It is an experimental response to a temporary warning.

Medians of six seeds (0–4 and 42), 10,000 people, 32 days from initialization. Short counts resident-days unable to cover living costs per 100 residents over the whole window. Households counts the percentage ever short. Finishes and budget interruptions are multi-day project events per 100 resident-days. The gap covers four motivational needs only. Held is the E6d amount withheld per day.

| Held | Funding | Short | Households % | Finishes | Interruptions | Gap |
|---|---|---:|---:|---:|---:|---:|
| 1 | Separate | 0.065 | 0.10 | 19.14 | 0 | 4.29 |
| 1 | Cash | 7.260 | 6.00 | 19.79 | 1.29 | 3.53 |
| 1 | Reserve | 1.485 | 1.94 | 20.74 | 0.70 | 5.35 |
| 1 | Warning | 1.480 | 1.94 | 20.73 | 0.72 | 5.36 |
| 3 | Separate | 0.065 | 0.10 | 22.36 | 0 | 4.63 |
| 3 | Cash | 7.575 | 6.38 | 23.20 | 1.16 | 4.03 |
| 3 | Reserve | 1.460 | 2.04 | 23.64 | 0.67 | 5.70 |
| 3 | Warning | 1.455 | 2.04 | 23.62 | 0.70 | 5.71 |

Payroll reach was 29.68% by day 32. The warning rule applied for only 0.513 resident-days per person on average. Its small aggregate effect says little about earlier or repeated news. In the 180-day run with one held, cash saw 0.06 short days per 100 residents on days 7–9 and 117.47 on days 33–180. Reserve saw 0.045 and 24.66 respectively. Across all 180 days, households averaging below 11 daily wage units had 273.59 short days per 100 members with cash and 57.76 with reserve. At or above 11 the figures were 0.33 and 0.04. Eleven is the midpoint of the seeded wage range 8–14. Repeated shortages count repeatedly.

At 300,000 residents, seed 42, daily wall time over 32 days was 66.2 ms separate and 71.5 ms warning with one held. Warning spent 3.7 ms on economy, 8.9 on news and 58.8 on projects including ledger work. With three held, separate took 63.9 ms and warning 69.8 ms. Single-run timings exclude generation and final validation. No additional resident fields. Fees leave the economy, employment continues during activities and one news episode cannot establish long-run throughput.

E8 should compare simpler rules against these controls. Preserve shortage rates by wage group, project interruptions, completion and communication reach alongside runtime. Check the mismatch between fixed reserves and actual expenses before interpreting hardship as a property of a settlement.

## E7b circulation and financial resilience

After `make population`, run from the repository root

```sh
python3 population/resilience.py
python3 population/resilience.py --held 3 --cases reserve circulation shifts security late three
python3 population/resilience.py -n 300000 --days 32 --seeds 42 --cases reserve three
```

The 16-byte Account sidecar is disposable and must accompany every day of its trial. No persistence or campaign integration. E7b uses E7's pooled economy, news, project forecasts and activity menu. The Python driver checks household balances, employee pay, receipts, missed shifts, project counts and news provenance. The reserve control reproduces E7's native resident and worker bytes. Each row adds the indicated change, with the last two rows varying notice lead relative to late.

* Expenses work backwards from payday. The final two days need eight each. Earlier days require ten for people whose living costs rise at a balance of twenty. Does not predict pooling or changes in income.
* Circulation assigns every customer a stable seeded provider other than themselves per activity. Each fee transfers once after all choices are fixed. Providers have unlimited capacity, no overhead and no qualification requirement. Wages still come from outside and living costs still leave the population.
* Shifts give each day one paid shift. An expedition choice consumes tomorrow's shift even if the trip is later abandoned. All other activities fit around work. Pay reflects the actual shifts worked, including separate accounting for the late first week. The choice rule does not anticipate lost wages.
* Security reduces paid activity appeal by the daily price times seven on a shortage day, then six down to one, resetting on a new shortage. This is a temporary spending preference. The four-motive score remains comparable.
* Late uses E7's response to actual payroll news until day ten. One and three add private advance notice for affected employees, reserving through the day before settlement instead of the scheduled payday. Advance notice never seeds social news. The controls test an assumed guaranteed settlement date.

Medians across seeds 0–4 and 42, 10,000 residents each, 180 days. Short counts missed living expenses per 100 residents across the full period. Finishes count multi-day projects per 100 resident-days. Held varies long-project reward timing as in E6d.

| Policy | Short, held 1 | Short, held 3 | Finishes, held 1 | Finishes, held 3 |
|---|---:|---:|---:|---:|
| Reserve | 26.135 | 26.060 | 20.089 | 23.386 |
| Expenses | 17.150 | — | 20.419 | — |
| Circulation | 0.470 | 0.450 | 19.417 | 23.312 |
| Shifts | 1.320 | 4.680 | 19.610 | 23.158 |
| Security | 1.290 | 4.365 | 19.610 | 23.157 |
| Late | 1.265 | 4.185 | 19.609 | 23.156 |
| One | 1.220 | — | 19.615 | — |
| Three | 1.220 | 4.055 | 19.618 | 23.154 |

With three days' notice, mean missed shifts per resident rose from 10.42 to 11.85 between the two reward settings. Short days per 100 people in households averaging below 11 daily wage units rose from 2.71 to 8.73, compared with 0.00 to 0.13 for other households. The top tenth by service receipts took about 24% of gross fees in both cases. Long projects and affordability need joint evaluation. Stronger follow-through alone is a poor optimization target.

At 300,000 residents, seed 42, held 1, 32 days, the reserve control averaged 71.4 ms/day and the complete three-day warning variant 87.0 ms/day. Excludes initialization, validation and breakdowns. The sidecar adds 4.8 MB at that scale. These measurements cover a single payroll disruption. Early shortages were rare after circulation, limiting what the small warning effect can establish.

Keep the provider assignment, shift pricing, temporary security response and information timing independently testable. For E7c isolate activity-based encounters, then compare the combined result at E7d before removing features in E8.

## E7c activity encounters and familiarity

After `make population`, run from the repository root

```sh
python3 population/encounters.py
python3 population/encounters.py --held 3
python3 population/encounters.py -n 300000 --seeds 42
```

Use one E7b security history per seed and reward setting. No payroll response. Within each synthetic block of 128, shuffle active attendees daily and pair people doing the same activity. Odd attendees can go unmatched. Exclude same-household ties and candidates duplicating a workplace or association contact. Learn one directed neighbourhood contact per resident from the first 32 days. Retain the original if nobody qualifies. No change to the other three links or daily speech budget.

* Fixed retains E5 contacts. Recent uses the latest eligible encounter. Remember counts meetings but selects the same peer as recent, a negative control.
* Familiar chooses the most frequently encountered peer, breaking ties by recency. Shuffle applies that rule after independently permuting activity labels among active residents each day within blocks. It preserves attendance, daily group sizes and pairing order.

Freeze links before evaluating the next 14 days. Match compares the most frequently performed non-rest activity among pairs where both have a unique leader (about 55% of links with one held, 51% with three). Same day counts identical non-rest activities over all directed link-days. Mutual is the share selecting each other in this slot. Unchosen is the percentage no one selects in this slot. Cross measures links spanning the E7 household wage split. Separately replay a fresh 32-day E5 news episode with projected interests, original exposures and the frozen contacts. Reach counts informed resident-topic pairs across six reports. Changed counts differences in either direction from fixed. No feedback into the activity trace.

Medians across six seeds, 10,000 residents each, one reward point held. All figures are percentages.

| Contact | Match | Same day | Mutual | Unchosen | Cross | Reach | Changed |
|---|---:|---:|---:|---:|---:|---:|---:|
| Fixed | 29.37 | 16.49 | 0.82 | 36.64 | 49.30 | 28.03 | 0 |
| Recent | 31.66 | 18.67 | 81.28 | 17.43 | 49.12 | 28.08 | 5.80 |
| Remember | 31.66 | 18.67 | 81.28 | 17.43 | 49.12 | 28.08 | 5.80 |
| Familiar | 36.35 | 18.85 | 53.15 | 34.86 | 48.84 | 28.14 | 5.76 |
| Shuffle | 29.59 | 17.34 | 52.17 | 35.63 | 49.32 | 28.00 | 5.81 |

Familiar versus recent changed 4.46% of resident-topic pairs. Familiar reach was 28.10% below the wage midpoint and 28.07% at or above it. By leading activity it ranged from 27.41% for expeditions to 28.54% for suppers. With three held the match rates were 33.21% familiar, 29.22% recent and 26.54% shuffled. Cross-wage links remained near 49%. The single contact shows sorting by activity. Larger communities have yet to be demonstrated. Pairing itself encourages reciprocity. Even shuffled encounters produced repeat partners for 90.86% under the frequency rule.

At 300,000 residents seed 42, selecting familiar links took 191 ms once for 32 days, excluding trace collection, evaluation and replay. Native fitting uses one 128 by 128 byte matrix reused per block. The runner stores 46 trace bytes and 12 result bytes per resident plus Python diagnostics. No persistent network or campaign changes. Next compare recent and familiar in E7d using only past meetings for any live contact update.

## E7d live social and economic feedback

After `make population` run from the repository root

```sh
python3 population/feedback.py --linear
python3 population/feedback.py --linear --days 180
python3 population/feedback.py --linear --held 3
python3 population/feedback.py --linear --ignore-news
python3 population/feedback.py --linear --paired
python3 population/feedback.py --linear --paired --days 180
python3 population/feedback.py --paired --attendance-order
python3 population/feedback.py --linear -n 300000 --seeds 42
```

Each day settles wages and living expenses, sends news along yesterday's contacts, makes E7b project choices and pays providers, then pairs today's attendees to update tomorrow's local contact. Use E7b late (security for ignore-news), no private notice, one payroll incident, six topics and one deferred point unless specified. The neighbourhood slot alone changes. Static validation stays available. Live validation checks each relay against the sender's link on the delivery day. Encounter counts accumulate without forgetting. The pilot stops at 255 days to bound byte counters.

Medians of seeds 0–4 and 42, 10,000 residents. Retention compares endpoints seven days apart, allowing intervening changes. News difference compares final informed status against fixed across all resident-topic pairs. Cash difference counts people with different balances from fixed. All table entries are percentages.

| Rule | Week retention day 32 | Week retention day 180 | News reach day 32 | News difference | Cash difference day 32 | Cash difference day 180 |
|---|---:|---:|---:|---:|---:|---:|
| Fixed | 100 | 100 | 28.03 | 0 | 0 | 0 |
| Recent | 1.17 | 1.26 | 28.21 | 5.97 | 0.33 | 1.18 |
| Familiar | 36.98 | 76.07 | 28.23 | 6.03 | 0.33 | 1.21 |

Familiar versus fixed changed pre-settlement payroll awareness for 1.295% of residents. Choices differed for 0.11% on day 9, 0.07% on day 32 and 0.27% on day 180. Missed living costs over 180 days stayed close at 1.265 fixed and 1.270 familiar per 100 residents. With three deferred points day-32 news differences remained near 6% and cash differences below 0.4%. Ignoring payroll in decisions preserved every action and final balance across networks despite different audiences.

The paired test holds each network rule constant and toggles the response to payroll news. With familiarity, 1.805% chose different actions on day 32, 7.175% had different cash, 49.295% had different contacts and 1.399% of resident-topic pairs differed in awareness. By day 180 the contact difference was 72.655% while the audience difference was unchanged. No new shocks replenish news.

The original E7c attendance-based shuffle yielded 73.1% contact differences by day 32. An absence could reorder unrelated activities. E7d used shuffling the whole block daily before skipping absentees. Within an activity a changed attendee can still shift many pairings. Treat contact sensitivity as partly algorithmic. E8 should test bounded encounter memory and less disruptive matching against this control.

Seed 42 at 300,000 residents over 32 days averaged 91 ms fixed, 100 ms recent and 109 ms familiar per day. Single runs exclude setup, final validation and analysis. Familiarity adds 128 counter bytes per person (38.4 MB at this scale) plus one local index byte. Dynamic trials additionally retain four bytes per person per day for provenance auditing. All trials keep one action byte per person per day for analysis. These histories are benchmark instrumentation, not a proposed campaign format.

## E8a compact familiarity

After `make population` run from the repository root

```sh
python3 population/compact.py --linear
python3 population/compact.py --linear --packed-only
python3 population/compact.py --linear --days 255 --packed-only -n 4992 --seeds 0 1 42
python3 population/compact.py --linear --timing -n 300000 --days 32 --seeds 42
```

Compare the live E7d late-payment model with one deferred reward point. Fixed daily ordering, one possible meeting per resident per day. Six seeds (0–4 and 42), 5,000 residents each, medians over seeds. Each run repeats with access to communal supper removed on day 91 for a seeded quarter of residents. No campaign writes.

Each list entry uses a one-based local ID and strength byte. Strongest wins, with recent entries first within each tier and short first across tiers. An empty list keeps the existing routing contact without restoring its score.

* A uses eight slots. An unseen peer arriving at capacity decrements all strengths instead of gaining entry.
* B uses eight slots with monthly decrement and replaces the oldest weakest entry.
* C and D use 4+8 and 2+4 slots respectively. The second meeting before eviction or weekly clearing promotes a short-term contact with strength two. Long-term strengths decrease by one every 30 days. Weakest entries lose first, then oldest.
* Packed variants retain all 128 addresses. Two, three and four bits cap counts at 3, 7 and 15. A meeting tied with the leader takes priority. No decay. The byte matrix remains the control.

Week compares the chosen neighbour with seven days earlier. Agreement replays each resident's actual meetings through full counters and checks the final contact. It measures fidelity to the original rule, not realism. Old stored is the percentage of the intervention cohort still holding its day-90 contact in memory at day 180 in the uninterrupted run, excluding contacts never encountered. Storage excludes shared fields and temporary audit traces.

| Model | Bytes | Week day 179 % | Week day 180 % | Agreement % | Old stored % |
|---|---:|---:|---:|---:|---:|
| Matrix | 128 | 75.60 | 75.90 | 100 | 100 |
| A | 16 | 6.65 | 6.68 | 10.04 | 4.03 |
| B | 16 | 55.54 | 25.90 | 16.18 | 5.78 |
| C | 24 | 44.08 | 11.85 | 12.10 | 7.20 |
| D | 12 | 37.72 | 9.30 | 10.76 | 4.72 |
| Two bits | 32 | 15.72 | 15.82 | 22.23 | 100 |
| Three bits | 48 | 75.44 | 75.75 | 99.80 | 100 |
| Four bits | 64 | 75.53 | 75.83 | 99.91 | 100 |

Simultaneous monthly decay causes a sharp drop on day 180. List results conflate bounded capacity with forgetting and admission rules. News occurred early. Across all models at most 0.88% of resident-topic awareness differed from the matrix in the normal run. Median living-cost shortages stayed at 1.02 days per 100 residents and finishes at 19.55 per 100 resident-days.

Among affected residents with an observed prior contact, four-bit links to someone never met in the first half reached 0.08%, 1.38%, 3.23% and 5.31% after 7, 30, 60 and 90 days of closure. Without closure those figures were 0.31%, 1.54%, 3.06% and 5.43%. A–D ended around 53–54% with closure and 52–53% without. High churn says little about adaptation here. The cohort can still meet the same neighbours elsewhere. The sole news episode predates closure.

With 4,992 residents in full blocks, three seeds and 255 days, normal three-bit agreement was 97.22% and four-bit agreement 100%. This changes population as well as duration. Seed 42 timing at 300k for 32 days gave 109 ms/day matrix and 117–123 ms lists. A separate packed run gave 101 ms matrix, 101 ms two bits, 109 ms three and 106 ms four. Single-run wall times include history capture, exclude audit and allocation. These are memory savings with no demonstrated speedup.

Carry four bits as a candidate for subsequent short trials, preserving the original matrix. Longer horizons and repeated small groups can saturate counters. The harness caps runs at 255 days. No permanent storage policy selected.

## E8b local encounter pairing

After `make population` run from the repository root

```sh
python3 population/pairing.py
python3 population/pairing.py --days 180
python3 population/pairing.py --timing -n 300000 --seeds 42
```

Live feedback and compact trials now use hierarchical pairing. Use `--linear` for the previous E7d and E8a results. The frozen E7c experiment keeps its original rule.

Both rules shuffle the whole 128-person block daily before skipping absentees. Linear matches consecutive attendees per activity. Hierarchical matches within fixed groups of two positions, then four, eight and so on up to 128, passing only unmatched attendees upward. Group boundaries follow positions in the daily shuffle, so new people can meet each day. At most one attendee per activity remains unmatched per block before the same eligibility checks as E7d. The rule adds temporary stack storage and no per-resident fields.

Removing one attendee flips odd/even membership along a single path in one activity. At each level a single pair is added or removed, extending a chain starting with the absentee. At most seven other attendees in that block can change partners that day. Ineligible links can only reduce the observed count. Changing activities can affect two paths. The bound does not extend to later days.

Single-absence probe on the first block of the linear matrix run, six seeds (0–4 and 42), 5,000 residents, 180 days. Replay the same attendance and shuffle with each active resident removed individually. Count other residents whose eligible peer changes, including losing or gaining a meeting. Among 115,525 matched trials, median seed means fell from 13.45 to 2.87, median seed 95th percentiles from 30 to 5, and the largest observed count from 56 to 7.

Live runs toggle only the financial response to payroll news within each pairing policy. Link difference is the percentage whose neighbourhood contact differs between those two histories. Meetings count resident-days with an eligible peer. Week retention compares endpoints seven days apart. Medians across the same seeds.

| Counters | Pairing | Link difference day 32 | Link difference day 180 | Meetings over 180 days | Week retention day 180 |
|---|---|---:|---:|---:|---:|
| Byte | Linear | 48.88% | 72.89% | 78.45% | 75.90% |
| Byte | Hierarchical | 17.16% | 42.19% | 78.45% | 76.30% |
| Four bits | Linear | 48.88% | 72.91% | 78.45% | 75.83% |
| Four bits | Hierarchical | 17.16% | 42.22% | 78.45% | 76.23% |

With byte counts the day-180 cash difference was 18.57% linear and 18.63% hierarchical. Changed resident-topic awareness fell from 1.30% to 0.535%. Some longer-term divergence is expected when financial responses change actual activities. This experiment cannot separate every subsequent behavioural change from matching effects.

At 300,000 residents, 32 days, seed 42, daily wall time changed from 112 to 114 ms for byte counts and 101 to 118 ms for four bits. Single timing trials include history collection and exclude the absence diagnostic. No speedup assumed.

## E8c rule and storage review

[The full review](REVIEW.md) compares 23 one-rule changes and verifies a pilot-only sequential record encoding. Run `python3 population/review.py` and `python3 population/storage_review.py` after `make population` from the repository root. Existing live layouts and saves remain unchanged.

## C1 village

[Canal village experiment](VILLAGE.md) connects E8b decisions to plot access, local providers, co-located encounters and separate walking and freight routes. [Offline route inspector](village.html) compares seed 42 with and without the central crossing.

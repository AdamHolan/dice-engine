# W21a · Can a generated resident miss supper after combat?

Run `make test-village-probe` in the repository root. Uses temporary saves, existing locations and fixed dice. No campaign setup or quest content.

## What connects today

- [Settlement](../landscape/settlement.py) archives trials by digest with a parent, roster, layout variants and household routes. [Founding day](founding_day.py) verifies the JSON export and binds residents to homes by index range. Pin the trial digest, layout order, roster and simulation settings together. An index alone is unsafe across generations.
- [The benchmark](merge_audit.py) uses the first layout and its corresponding [second supper routes](supper_links.json). Seed 7 supplies 1,020 people in twelve copies of one 85-person layout. Fees can cross towns and households temporarily move between paired towns on days 81–160. Town zero on day 120 includes visitors. Changing the map requires rebuilding route costs and venue memberships.
- [The supper pilot](supper_scene.py) froze a seating and character cards. [NPC lookup](npc.py) combines those with live knowledge. The native campaign has no running copy of this population. A generated door or route has no automatic equivalent in a playable scene.
- [The probe](village_probe.py) assigns three people from the control gathering stable NPC IDs within this fixture. Guard stats, Willowbank and South Road are stand-ins. A test harness maps a combat result to the next gathering by hand. Only the unavailable ID crosses into the attendance decision.

## Observed

Two fresh saves start with the same dao-v13 Warlock. The control retains all three residents. In the other, Eldritch Blast reduces resident 4 to zero HP. Opening reports identify 4 as a participant and 5 as nearby. Resident 164 on South Road has no opening report. A separately recorded GM cause stays out of all three tested player and NPC fact views. Opening reports alone establish neither who dealt the blow nor what anyone later told others.

The first 119 days of venue and contact history match. Supper attendance falls from 11 to 10. Resident 164 meets 11 instead of 4. Reading the save again and rebuilding from seed reproduces every contact. Suppressing attendance for 4 without combat gives the same history.

Removing each guest individually changed 0–10 other people's directed contacts, median 6. The combat example was the maximum. [Pairing](venue.py) shuffles once and takes successive pairs per venue. Removing an early arrival can shift every later pairing. Treat these as opportunities for conversation. Preserve established meetings and use explicit observation or testimony for knowledge. No gossip, motives or accusations follow automatically.

## Limits and next experiment

The intervention runs after the daily economy has already acted. It tests one gathering. It does not stop future wages, remove household contributions, advance campaign time, simulate missed work or establish death from zero HP in general. Simulation history is rebuilt externally. Campaign persistence covers the native combat, reports and GM fact.

W21b should compare small single-village candidates with their own household routes and gathering sites. Inspect alternate approaches, ordinary activity, opportunities for observation and a shared dependency worth disrupting. Select geography before choosing a conflict. W21c needs a pinned identity and location mapping, a time boundary, durable availability changes and evidence scoped to observers. Leave tactical scene preparation and quest specifics to W21d.

## W21b · Village candidates

Open the [offline atlas](village_candidates.html). Run `make test-village-candidates` for exact regeneration and viewer checks. Use `make village-candidates` to replace the atlas intentionally. It embeds the records, including terrain digest, household membership ranges, placement order, paths, simulation settings and activity totals. The record ID covers the inputs and results before adding the terrain display layer. Regenerate terrain from its seed and check its parent digest before reuse.

[The survey](village_candidates.py) uses terrain seeds 1–8. For comparison each gets the same 27-household roster (three repetitions of the nine size and priority entries), one independent 129-person economy with population seed 7 and 60 days. The generic C3 placer selects a commons, bank and garden, then fits homes sequentially. Seed 3 failed to place households 19–27. This rules out that run under those choices, not the terrain under all choices.

| Seed | Bank visits | Via busiest eligible tile | Homes with higher cost | Longest extra walk one way | Bank visits with detour |
|---|---:|---:|---:|---:|---:|
| 1 | 380 | 174 | 16 | 0.2 s | 380 |
| 2 | 734 | 188 | 6 | 7.1 s | 733 |
| 4 | 518 | 119 | 8 | 26.3 s | 513 |
| 5 | 408 | 311 | 22 | 8.4 s | 400 |
| 6 | 483 | 182 | 10 | 1.3 s | 483 |
| 7 | 545 | 137 | 6 | 6.0 s | 545 |
| 8 | 318 | 176 | 15 | 13.4 s | 314 |

Each expedition counts once on its household's bank route. Exclude doors and tiles within two grid steps of destinations. Recompute least effort on settled terrain with the busiest eligible 10 m tile blocked, respecting diagonal clearance. Rerun from day one changing only bank travel cost. Other paths can still cross the marker. No one was stranded. The three destinations and five activities come from the founding-day experiment. A bank trip represents an expedition departure. There are no scheduled boats, freight loads, sightings or tactical lines of sight in this model. Visit totals do not imply simultaneous presence.

Seed 5 (record prefix `87f9ff4724`) is the provisional recommendation for observing traffic, bypassing a watcher and investigating a shared service. Seed 4 is a useful contrast for detour cost. Seed 2 has the most departures. For W21c, pin one trial, recover individual activity times or assign explicit windows and test a real absence at a scheduled handoff. Keep attendance, observation and attribution separate.

## W21c · Village 5 selected and pinned

Run `make test-village-link` in the repository root. [The pin](village5.json) records the selected trial, terrain hash, three site tiles, 27 door tiles, household ID by resident index and 60 days of individual activity choices. Each character in a day is the action index for that resident. [Rebuilding](pin_village.py) checks the original activity trace and the complete pinned file. These choices are a baseline. Future days cannot account for intervention without reconciliation.

[The adapter](village_link.py) binds the pin and named locations to a disposable campaign through GM facts. IDs use v5-r followed by the zero-based resident index. A participant must have a native NPC and the selected daily destination. A single GM calls sync between actions. The first sample in the 15-second appointment window checks living, non-petrified participants at the intended location who are neither travelling nor active fighters. It records the actual time, availability and outcome for the GM and a limited personal account for available participants in one DM batch. Reopening returns the recorded outcome. A skipped window fails explicitly. A late arrival cannot rewrite history. The interval tolerates one combat round of clock drift. It is a test parameter, not a general scheduling rule.

[Seven scratch cases](test_village_link.py) use the native Warlock and temporary workshop location stubs. The day-one bank group came from households 18, 21 and 27. The meeting roles and time are supplied. A scheduled arrival succeeded. A delay and a combat defeat gave the waiting person the same limited observation. The combat witness remained separate. The receiver leaving and both parties leaving gave one and zero personal observations respectively. A skipped window required review. A second handoff at the garden succeeded. Matching locations alone conveyed no facts to a bystander. Restart and replay retained one outcome.

Only three residents per test become NPCs. Guard profiles, direct one-minute journeys between survey sites and a single appointment are scaffolding. The handoff represents a cooperative exchange in continuity only. No physical item, interruptible interaction, tactical perception, automatic gossip, continuous population update or native appointment scheduler shipped. Before depending on appointments during play, integrate boundary checks with the DM command loop or use native timing hooks. Do not silently infer what happened during a long wait.

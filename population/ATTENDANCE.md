# C9 · Following familiar company to supper

Run `make attendance` for [24 runs](attendance.json) and `make test-attendance` for the focused checks. This adds an optional destination choice to the [stable venue experiment](VENUE.md). No campaign or default changes.

## One decision

After choosing supper, a diner can follow yesterday's reported supper site of their strongest active contact if the contact was there yesterday and remains in the same town today. The signal is assumed available, with no explicit message simulation. No fallback acquaintance, dormant memory or advance knowledge of today's plans qualifies. Decisions use yesterday's choices even if the contact also moves today. Pairing remains random within each site. Today's encounters can influence tomorrow's reports and preferences.

Use the two archived forest routes for each household. A diner accepts extra round-trip seconds up to the stated limit. Walking is measured separately. Activity scoring still uses nearest-site costs, so detours do not consume additional project time or money. This isolates destination choice. The smallest gap is 38 seconds, hence 30 reproduces the nearest-site digest in every run. Only two of seven home positions can switch at 60, all seven at 150.

## Results

Rounded means across three encounter permutations with the same population, map and move schedule. Each has 1,020 residents over 240 days and about 67,715 supper visits. Distinct counts directed diner–peer pairs once across the run. Shared counts visits alongside the preferred contact. Paired requires an eligible encounter with that contact. Low access counts diners with at least ten visits and fewer than half yielding an eligible peer.

| Extra seconds | Signal | Detours | Shared | Paired | Distinct | Low access | Changed reports |
|---|---|---:|---:|---:|---:|---:|---:|
| 0 or 30 | Nearest | 0 | 21,089 | 1,744 | 24,797 | 177 | 0 |
| 60 | Contact | 1,189 | 21,187 | 1,777 | 26,144 | 149 | 46 |
| 60 | Matched shuffle | 1,140 | 20,655 | 1,685 | 26,186 | 152 | 40 |
| 150 | Contact | 3,565 | 21,053 | 1,772 | 28,737 | 72 | 60 |
| 150 | Matched shuffle | 3,623 | 19,579 | 1,597 | 29,162 | 69 | 59 |

The matched shuffle redistributes yesterday's cues among eligible diners in the same town with identical routes. It preserves today's detour costs for a given incoming state. Feedback changes later states. A broader town shuffle in the JSON induces many more detours and makes a poor cost control.

At 60 seconds a detour cost 48 seconds on average. Holding the contact's actual choice fixed, roughly 609 detours put the diner alongside them and 29 took them away. That one-day comparison cannot predict the whole trajectory. Both people can switch, today's pairing changes tomorrow's preferred contact, and co-presence alone gives no priority in pairing. Versus nearest, preferred pairings changed by −9, +103 and +5 across the three seeds. The 60-second rule changed who received 46 of 6,120 resident–topic reports on average. Total reach fell by about three. About five diners still had no eligible encounter at supper.

The rise in distinct contacts also appears with matched shuffling. Mixing between sites is a plausible explanation. The personal signal helps preserve familiar company compared with similar random travel. This does not establish stable social groups. Next isolate a modest preference when pairing already present diners, with the same attendance controls and checks on newcomers and low access.

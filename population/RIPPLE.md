# Anonymous theft · first matched trial

[Explore all households offline](ripple.html) · [Raw results](ripple.json) · [Runner](ripple.py) · [Tests](test_ripple.py)

Run `make ripple` to regenerate the report and `make test-ripple` for ledger, intervention, replay and no-change checks. These are disposable population experiments. No campaign data is loaded or advanced.

## One trace worth following

With population seed 7, resident 87 in home 19 usually chooses a lecture on day one. This pays two units to resident 50 in home 11. Taking 40 from 87 before day one removes that visit. Resident 50 finishes the day with 48 instead of 50 and skips a lecture on day two, losing a payment for provider 84. The test redirects just two units from the visitor's purse to 50 before day two. The lecture choice returns. This isolates one transmission mechanism. Providers are stable seeded recipients, so the model does not imply a particular person teaches a class.

## Design

One village 5 layout and 129 residents. Three population seeds (7, 8, 9) each use nine different victim households. One resident per household is selected before simulation. Every seed gets its own no-theft baseline reused across its nine trials. Only seed 7 reproduces the exact W21c opening activity trace for 60 days. Longer runs are experimental projections. Households are sampled once, so household effects cannot be separated from seed effects.

Before day one an outsider takes 8 or 40 units (one or five days of basic expenses) and holds the money. Two more treatments start with the same 40-unit loss. Before day two the visitor pays a single seeded resident of another household or carries the money away. The local payment is a transfer only. Inventory and the visitor's subsequent behaviour are outside the model. Retaining and exporting are deliberately equivalent for residents. They matched across all 27 trials. News about the theft is absent. Existing background news and the first payday disruption remain in every arm.

The new native household validator accepts signed cumulative net flows as an optional input. It reconciles each household separately, including wages, spending and recycled fees. A separate visitor ledger checks the other side. No resident fields were added. The normal validator still assumes zero external flows.

## Results at day 365

| Treatment | Trials with outside change | Median distinct people ever changing activity | Median in last 30 days | Median different balances | Median outside participants |
|---|---:|---:|---:|---:|---:|
| 8 held | 8/27 | 1 | 1 | 2 | 0 |
| 40 held | 19/27 | 8 | 6 | 21 | 6 |
| 40 paid locally | 18/27 | 9 | 8 | 27 | 6 |
| 40 exported | 19/27 | 8 | 6 | 21 | 6 |

Outside excludes both directly affected homes when applicable. Compare local and held using overall counts as the excluded groups differ. There was no activity difference anywhere in 12 small cases and one large case. The small cases ranged from 0 to 18 people changing activities. The median change in days short of essentials was zero in every arm. Different choices or balances do not establish lasting harm. After a large loss the median furthest affected outside home was 180 m away (straight-line door distance including zero for no spread). Provider selection is not distance-weighted. Differences can persist simply because a repeating activity falls on a different day.

## Social sensitivity

Residents are paired within the three shared destinations using a fixed shuffled priority per day. The model applies household and existing-contact exclusions. A lost directed contact means the original partner was absent or replaced. For 40 held, 88.6% of those losses pooled across trials occurred with both people still attending their original site. Removing someone early in a queue changes many subsequent pairings.

Recognition uses the existing three-point threshold and staggered 60-day fade. Median directed recognition differences at day 365 were 1,398 with rematching versus 74 when keeping only baseline contacts still possible, with no replacements. That second measure deliberately excludes new opportunities. Neither is a friendship count or a credible forecast of social fallout. Neither pairing method feeds back into economic choices here. Economic spread is independent of this artifact.

Next compare local replacement of broken pairs with both controls, holding attendance fixed. Separately test whether changed choices represent persistent deprivation or timing shifts. No quest, suspicion, testimony or automatic player consequences are generated.

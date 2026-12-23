# C6 · Who hears the rumour?

[Interactive household matrices](supper_links.html) · [Paired results](supper_links.json) · [C5 service placement](SUPPER.md)

Run `make supper-links` from the repository root with the original C3 terrain archives and C5 report, then `make test-supper-links`. Generated reports are disposable. The simulator reads the archived maps and keeps all experimental contact changes in memory.

## Two decisions

1. **Where to serve supper.** Repeat C5's size-weighted time savings calculation. Then require the extra point to be strictly closer than the common for at least two homes. The households choosing each point define the groups in every comparison. The requirement affects three of eight layouts. It guarantees potential customers from two homes. Actual attendance still comes from the 60-day activity choices.
2. **Who can meet.** Copy the same starting residents and use the same daily activity trace for all four contact models. In the pooled control all supper attendees can meet. In the split model diners can meet only at the same site. Run both with supper alone, then with separate opportunities at archive study, lectures and expeditions. People at different activities never pair. Gardens are excluded in every layout. This isolates contact opportunities without changing travel, payroll or who attends.

The C1 native venue update pairs within a single 128-person block using the hierarchical shuffle. C4 households replace the original groups of four. The existing E8 four-bit memory retains one strongest eligible routing contact per person, with the most recent meeting breaking ties. A contact can be one-sided. Same-household and existing work or association links are ineligible for learning. A repeat is another eligible directed encounter with someone already met during the trial. The matrix counts the resulting learned links, excluding unlearned fallback contacts.

## How news was measured

After day 60 freeze each contact network. Each resident in turn starts an independent house rumour. Clear payroll reports and start with no other news. Use the native shared news loop for ten days after exposure with interest, relevance and decay enabled and no institutional bulletins. These are separate probes with the same deterministic draws within a population. The original household, workplace and association links and any unchanged fallback contact can still transmit. Only the local routing slot is learned from encounters.

Count each origin–recipient pair once per probe, excluding the origin. Cross-group reach means the recipient belongs to the other supper group from the origin. It does not count individual hops or require transmission during supper. Totals sum over six population seeds and eight layouts, with more origins in larger settlements. The layouts share terrain and seeds. Treat these as matched comparisons, not independent samples of cities.

## Results with the two-home requirement

| Opportunities | Pairing | Repeat encounters | Total reach | Cross-group reach |
|---|---|---:|---:|---:|
| Supper | Pooled | 7,159 | 6,535 | 1,436 |
| Supper | Split | 9,031 | 6,498 | 790 |
| Supper plus three activities | Pooled | 29,879 | 6,558 | 1,480 |
| Supper plus three activities | Split | 28,911 | 6,544 | 1,044 |

With other activities, cross-group reach declined in 43 of 48 comparisons, tied in three and increased in two. Splitting supper shifted who heard the rumour while total reach changed by just 14. Repeat encounters rose only in the supper-only comparison. The site rule and separation are supplied. Learned contacts and rumour recipients follow from those rules. The study does not establish friendship, loyalty or autonomous neighbourhood formation.

### When a second household matters

Mean daily overlap counts days when at least two different homes attended the second site. Walking totals are settlement hours for actual supper trips over 60 days, averaged over six populations.

| Changed layout | Homes before → after | Days with overlap after | Walking before → after |
|---|---|---:|---:|
| Forest 7 reverse | H2 → H1, H5 | 59.8 | 53.97 → 54.54 |
| Forest 9 forward | H5 → H5, H7 | 58.7 | 41.35 → 53.55 |
| Forest 9 reverse | H2 → H1, H2 | 56.2 | 48.59 → 46.76 |

Forest 9 reverse saw fewer supper visits after the change (1,476.3 → 1,456.8). The siting objective assumes fixed household weights. Realized totals include changed participation. On the smaller control's reverse layout, two homes had access but attended together on only 22.8 days. Same-day attendance is a proxy for overlapping time.

### Next experiment

Test a temporary closure and reopening while retaining familiarity. Compare recovery of cross-group reach and learned contacts against uninterrupted access. Keep meal attendance matched for the first comparison to isolate memory from changed activity choices.

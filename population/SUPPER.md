# C5 · Where to meet for supper

[Offline viewer](supper.html) · [Paired results](supper.json) · [C4 assumptions](FOUNDING_DAY.md)

From the repository root run `make supper` to rebuild and `make test-supper` to check the saved report, site selection, baseline, replay and viewer. Requires the archived C3 inputs, C4 report and original terrain databases. Only the C5 outputs are written by the study.

## Experiment

Keep the eight C3 layouts and C4 activity model. Run common-only supper on population seeds 0–5. For each layout, use household supper counts from those runs to choose one additional serving point. Compare against weighting by household size alone. Evaluate both choices on seeds 6–11, alongside common only, bank only and both common and bank. Each comparison uses the same population, payroll event, fee recipients, homes, destinations for other activities and 60-day duration.

Search the union of existing walking paths. Adjacent steps in saved paths make bidirectional edges with the original terrain effort. Verify shortest effort to the three original destinations from every door. Exclude doors, the common, bank and reserved ground as candidates. A serving point occupies a single path node without blocking it. It represents temporary service. No building feasibility is implied.

Maximize the weighted sum of positive reductions in round-trip seconds relative to the common. Lowest cell ID breaks equal scores. When the common stays open, only strictly shorter trips switch. The scoring rule determines which site each household uses. Residents still decide daily whether to attend. Homes cannot split across identical providers in this version.

## Held-out results

| Offering | Combined supper walking time relative to common only | Layouts with visits outside the common |
|---|---:|---:|
| Bank only | 304.0% | 8/8 |
| Common and bank | 97.0% | 3/8 |
| Common and size-weighted site | 70.46% | 8/8 |
| Common and visit-weighted site | 70.45% | 8/8 |

Ratios use sums across 48 matched observations, so larger populations contribute more. In all 48, either optimized extra point reduced total activity walking. Supper attendance increased in 45 of 48 for each rule. The two rules picked identical cells in seven layouts. In control 42 reverse, their cells were neighbours serving the same two homes. Household size is a useful inexpensive baseline here.

In forest 7 forward, H3 and H5 made an average of 462.5 of 1,460 visits at the extra point. In reverse only H2 used it. Forest 8 reverse served four homes. Three of the eight demand picks served one home each. These counts establish who would use a convenient location under equal service. They do not establish shared attendance on a given day, friendships, viable operating costs or autonomous centre formation.

Next compare the time-saving rule with a requirement for multiple households. Count days with actual overlapping household attendance and measure the extra walking that broader access costs.

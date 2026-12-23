# C4 · Sixty days in the settlement

[Household viewer](founding_day.html) · [Matched runs](founding_day.json) · [Source atlas](../landscape/settlement.html)

Run `make founding-day` from the repository root to rebuild from the saved C3 report. Run `make test-founding-day` to check the saved results against fresh simulations and exercise the viewer. No campaign or settlement writes. The C3 content digest identifies each source. Rows within each seed pair follow the forward and reverse order in that source.

## What changed

The E7b economy can bind a complete list of resident and home IDs before day one. Resident IDs still index simulation state. A separate sorted index groups IDs by home and orders them by ID for reproducible rotating aid priority. It also supplies the first contact when a housemate exists. Other contacts are regenerated. The native daily settlement and ledger validation use the same groups. Previous experiments default to four-person groups.

Use the bound Economy step and validation methods for this path. Legacy pilot summaries, pilot saves, C1 village construction and E8 encounter learning have not migrated to C4. Reordering membership input is supported. Physically moving state records requires remapping resident IDs.

## Trial assumptions

Each of 12 population seeds generates matched wages, traits, contacts and fee recipients across the two layouts. The 60 days include the E7b delayed payroll event and pooled essentials. Each activity has a fixed recipient per customer drawn from other residents. Fees circulate without modelling staff schedules. The five existing choices serve as experimental proxies for use of three C3 destinations. Archive study, lectures and supper use the common, expedition departures use the bank and gardening uses the assigned field.

One active day incurs one round trip, even for continuing projects. Twice the archived walking effort divided by 125 cm/s, rounded up to seconds, gives the trip time. One utility point per four minutes follows C1. Expeditions can still displace the next paid shift. No commute, required water collection, crop yield, fatigue from walking, or route congestion is included. Travel influences choice through utility. No elapsed-time budget is enforced.

## Results

Mean daily walking minutes per resident for chosen activities. Last column counts seeds in which the reverse layout cost more time.

| Surface | Residents | Forward | Reverse | More in reverse |
|---|---:|---:|---:|---:|
| Forest 7 | 85 | 5.572 | 5.998 | 12/12 |
| Forest 8 | 85 | 5.778 | 5.792 | 10/12 |
| Forest 9 | 85 | 5.645 | 5.899 | 12/12 |
| Control 42 | 43 | 6.996 | 7.204 | 9/12 |

On 7, H2's one-way walks to the common, bank and field change from 71, 182 and 364 m to 172, 97 and 474 m. Expedition activity rises from 25.8 to 45.0 household visits on average. Each member spends an average of 3.42 extra hours walking over 60 days. H3 and H4 save time in all 12 pairs. Neither forest layout produced any days short of essentials. The experiment gives no evidence of a general prosperity advantage.

All 48 matched pairs changed daily choices. With travel removed from scoring, each pair matched on the full action trace, fees, shifts and shortfalls despite different physical trip times. Tests also exercise interleaved households, malformed membership, a transfer across ID boundaries, a ledger imbalance hidden by a balanced global total, shuffled input, packed and wide layouts, replay and viewer controls.

Next test the placement of services. Hold the population and homes fixed, move one frequent activity away from the common, and measure whether the same households still bear the costs.

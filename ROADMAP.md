# Where DICE is going

Could someone spend a campaign building a trading empire in the same world where another party explores a dungeon? The goal is for both to depend on the same geography, people and economy. These are research directions with observable tests, without fixed release dates.

## Working today

- [Haven](examples/demo.sh) demonstrates how actions survive retries and a fresh process.
- [Scene expansion](tests/expansion.py) adds a neighboring area while preserving the existing scene.
- [Regional maps](docs/regions.md) show how one generator responds to different inputs.
- [Village experiments](population/VILLAGE_AUDIT.md) connect terrain, household activity and selected campaign encounters. [The theft study](population/RIPPLE.md) isolates a payment that changes another resident's decision.

## Questions to tackle next

| Direction | What would demonstrate progress? |
| --- | --- |
| Campaign consequences | A transaction in play changes a household budget. The next visit reflects the change, even when nobody knows who caused it. Retrying the transaction has no additional effect. |
| More varied geography | Survey environments across campaigns. Try a different coast, watershed or mountain system and check whether the same travel and settlement rules still work. |
| Dungeon generation | Compare a cave, a working mine and a flooded ruin on the same hillside. See whether their histories produce different routes, hazards and choices. |
| Persistent exploration | Discover a loop from opposite ends, return after a break and find the same connections, objects and consequences. |
| Portability | Build a small campaign from new setting data. Record every place that still requires editing engine code. |

## Longer term

Explore a visual companion that draws from the same saved state as the game master. Measure storage, runtime and changes in simulation behavior as populations grow. A useful benchmark should reveal what gets lost when a model is simplified.

See [Contributing](CONTRIBUTING.md) for ways to report a problem or propose an experiment.

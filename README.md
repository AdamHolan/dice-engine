# DICE

**Deterministic Interactive Campaign Engine**

What happens to a village after you rob someone and get away with it?

DICE is an experimental tabletop RPG engine written in C17. A human or AI game master interprets what the player wants to do. DICE resolves supported actions, saves the consequences in SQLite and returns a record the game master can narrate.

[Run the offline demo](#try-it) · [Explore the maps](docs/regions.md) · [Read the simulation results](population/RIPPLE.md) · [Roadmap](ROADMAP.md) · [Contribute](CONTRIBUTING.md)

| Treedale | Forest lakes | Southern channel |
| --- | --- | --- |
| ![Treedale, seed 7](docs/regions/profile-0-7.png) | ![Forest lakes, seed 7](docs/regions/profile-4-7.png) | ![Southern channel, seed 7](docs/regions/profile-5-7.png) |

*Same seed, different terrain settings. Each map covers 50 × 50 km. [Compare all six landscapes across three seeds.](docs/regions.md)*

**Building DICE · 01** — [How much memory does a person need?](https://adamholan.github.io/dice/) explores four-bit NPC traits, activity scoring and 80 simulated years of recognition. [Agent view](https://adamholan.github.io/dice/agent.html) · [Python example](https://adamholan.github.io/dice/memory_demo.py)

## A theft nobody hears about

In a simulation of 129 residents, a visitor takes 40 units of money from one person. Nobody spreads the news.

On the first day, the victim skips a lecture. That costs someone in another household a payment of two units. On the second day, that person skips a lecture too.

Was the missing payment enough to explain the second decision? We replayed the experiment and redirected just two units from the visitor to the second resident before day two. **They went to the lecture.**

That chain of events came from one run of a [controlled population experiment](population/RIPPLE.md). In 19 of 27 trials at that theft size, someone outside the affected household changed an activity over the simulated year. The campaign engine and population model are still being connected.

## How a turn works

1. **Interpret.** The player says “I take the north track.” The game master chooses a supported action and gives this decision an ID.
2. **Resolve.** DICE checks the saved state, moves the character and advances the clock. The receipt below comes from the [Haven demo](examples/demo.sh).
3. **Resume.** If the reply gets lost, the game master can retrieve the receipt or retry the same request. The character travels once.

```json
{"id":"depart","action":"move","elapsed":60,"next":"choose an action","day":2,"time":"00:00:30","location":"North Track"}
```

DICE can roll dice. Retrying an accepted action returns its recorded outcome, including any rolls. The game master handles free-form interpretation and narration.

## Try it

Clone with Git 2.30 or newer and a client that supports SHA-256 repositories. Run the commands below from the repository root.

Use Linux with a C17 compiler, GNU Make 4.3 or newer, Python 3.11+, and SQLite 3.38+ with JSON support. On Ubuntu 24.04, the packages are `build-essential python3 libsqlite3-dev pkg-config`. The Makefile can also use the included API header and a system SQLite shared library.

```sh
make -j4
make demo
```

Rowan leaves Haven at 23:59:30. The trip takes a minute. The demo submits the same action twice, fetches its saved receipt and resumes the campaign in a fresh process. The clock should read **00:00:30 on day two**. The temporary save is removed when the demo exits. No account, model, network connection or external game checkout is needed.

### Keep your own save

Choose a fresh path. Each command below is a separate process.

```sh
mkdir -p saves
build/dice init saves/outing.sqlite fixtures/independent.odm.workshop
build/dice actor-add saves/outing.sqlite worker Rowan 1 14 14 12 10 10 12
build/dice dm saves/outing.sqlite act begin worker start
build/dice dm saves/outing.sqlite act depart worker move "North Track"
build/dice dm saves/outing.sqlite receipt depart
build/dice dm saves/outing.sqlite resume
```

Give each new decision a unique action ID. If delivery is uncertain, query its receipt before retrying. Reusing an ID with a different request is rejected. For the command reference run `build/dice --help`.

## Explore the engine

| Capability | Where to start |
| --- | --- |
| Durable actions and recovery | [Command processing](src/game.c), [DM receipts](src/dm_act.c) |
| Who knows what | [Memory](src/dm_memory.c), [audience tests](tests/dm_memory.py), [overheard answers](tests/native/cases/testimony.inc) |
| How residents respond to requests | [Social rules](src/social.c), [two residents on the same errand](population/test_social_residents.py) |
| Initiative, readied reactions and pursuit | [Encounter resolver](src/encounter.c), [area movement examples](tests/combat_areas.py) |
| Adding to an existing location | [Scene expansion tests](tests/expansion.py) |
| Rule definitions and validation | [Rule data](data/rule-pilot.json), [compiler](tools/compile_rules.py) |
| Spell origins, saving throws and replay | [Bless](tests/bless.py), [linked saves and rollback in a test fixture](tests/native/cases/pending_save.inc) |
| External narration | [Optional adapter](narrator.py), [stub model test](tests/narrator.py) |

This version upgrades campaign saves to schema 82 to track which cast created an effect. Keep a copy before opening an older save.

Use trusted local inputs and keep campaign databases private. They may contain material hidden from players.

## Explore Emberford in your terminal

With a C++17 compiler and a UTF-8 terminal, try a scripted walk from the bridge into the inn. The map and character sheet use sample data and never open your saves.

```sh
./view/view sheet
```

Press **G** to walk or pause, **5**, **6** or **7** to compare layouts, **I** to open the full sheet and **Q** to quit. Try `./view/view forest` to compare visible and remembered terrain. Run `./view/view` to pick from 15 examples. The snapshot examples use SQLite. Run `make -C view launcher-check` to compare the launcher with the individual Make targets on Linux.

## World generation and simulation

The long-term goal is a world where you can spend an entire campaign becoming a merchant king. The same travel costs, supply constraints and household decisions that shape a village should also shape your trading empire.

The [landscape](landscape/README.md) and [population](population/README.md) experiments test parts of that idea. In [one generated village](population/VILLAGE_AUDIT.md), closing a single stretch of path made the walk to the water more expensive for 22 of 27 households. Over 60 simulated days, trips to the bank fell from 408 to 400.

Use the standard build directory on little-endian Linux. The offline viewer checks use Node.js (tested with Node 24). Run from the repository root.

| Command | Result |
| --- | --- |
| `make -f landscape/env1/native.mk check` | Generate and verify [104 sites in C17](landscape/env1/README.md#generate-sites-in-c17). This separate tool uses OpenSSL 3 libcrypto. |
| `make env1 env1a` | Compare two entrances to [the Kiln Cut](landscape/env1/README.md) in the [offline atlas](landscape/env1a/README.md). |
| `make region` | Generate the Treedale regional atlas in `landscape/region.html`. |
| `make atlas` | Generate four terrain samples and open `landscape/atlas.html` locally to inspect them. |
| `make test-world` | Exercise population behavior, terrain, social encounters, household spending and the village-to-campaign adapter on disposable saves. |
| `make test-village-candidates` | Generate and replay eight village candidates and check the interactive viewer. |
| `make world-survey` | Rebuild and test the longer regional, founding, subsistence, labor and settlement sequence in order. |

The [dated report](landscape/env19/reports.py) and [return visit](landscape/env20/reuse.py) experiments track what a worker can find after a route changes. To replay both studies from the repository root, run the following in order.

```sh
make env1a
for step in 15/expansion 16/branches 17/last_step 18/visits 19/reports; do
    python3 -B "landscape/env$step.py" || exit 1
done
python3 -B landscape/env19/test_reports.py
mkdir -p build/env20
cc -std=c17 -O2 -fPIC -shared landscape/env20/reuse.c -o build/env20/reuse.so
python3 -B landscape/env20/reuse.py
python3 -B landscape/env20/test_reuse.py
```

Research notes include links to local HTML reports generated by their respective targets. SQLite archives and rendered reports stay local. JSON inputs and reference measurements are included. Run large experiments in a disposable checkout because rerunning a study can refresh tracked measurements. See [an economic ripple experiment](population/RIPPLE.md) for a worked example.

## Verify

```sh
make -j4 test-quick
make test-combat-areas test-ready
make test-grant-reuse
make test
```

The [C17 test runner](tests/native/README.md) checks 101 families on disposable saves. The full suite includes a second build for receipt limits. Allow several minutes. Use `make test-reference` for the earlier Python suite. Python still runs the build generators and some tools under test. Unset any inherited `TREEDALE_TEST_PACK` to use the included test catalog.

## Scope

This is an experimental native engine snapshot. Treedale was the first setting. Willowbank scenarios still exercise embedded setting-specific code. The independent Haven demo shows how to start a different campaign. The internal `td_` API, secondary build name `treedale`, workshop keys and environment variables retain their original spelling for compatibility.

The engine supports a subset of tabletop rules. It has no bundled AI service, live graphical client or complete autonomous world simulation. Private campaign material, module-specific gateways and upstream comparison tests are outside this distribution.

DICE is developed with assistance from OpenAI Codex.

## License

Original DICE code, documentation and bundled original game content are available under the [MIT License](LICENSE). SRD 5.1 material is available under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). See [third-party notices](NOTICES.md) for attribution and other terms.

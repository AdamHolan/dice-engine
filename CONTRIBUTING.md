# Contributing to DICE

DICE is an experimental C17 campaign engine. A good first contribution is a small, reproducible example of an action where the recorded outcome and the expected outcome differ.

## Reproduce a problem

Start with the [offline demo](README.md#try-it). Include the commit, OS, compiler and SQLite versions, the commands to run, the expected result and the actual receipt. For simulation changes, include the seed and the inputs you changed.

Use a disposable save and invented names. A save can contain hidden rolls, private notes and information the player has never learned. Keep campaign databases, adventure books, credentials and unedited transcripts out of issues, logs and pull requests. For sensitive security issues, use private vulnerability reporting if available. Otherwise ask for a private contact channel without disclosing the details.

## Change a rule

Look for an existing operation in [the rule definitions](data/rule-pilot.json) before adding a new one. Keep game decisions in the engine and presentation in the narrator. Show what happens on success and rejection. If state changes, try a retry and a fresh process. A second example using the same rule in a different situation helps establish that the behavior generalizes.

## Check a patch

Use the [build requirements](README.md#try-it). Run a focused test while working, then the applicable suites from the repository root.

```sh
make -j4
make demo
make -j4 test-quick
make test-combat-areas test-ready
make test-grant-reuse
make test
make test-world
```

Write new gameplay assertions in C17. See the [native test guide](tests/native/README.md) for focused checks, replay and process isolation. The combat targets are examples of focused checks from the Python suite. The full native suite and world tests take longer. The [CI workflow](.github/workflows/checks.yml) runs on pushes to main and pull requests. Keep benchmark reruns in a disposable checkout and explain any changes to reference data.

Please describe the behavior change, tests run, known limitations and impact on existing saves. For new game data, document its source, license and transformations in [NOTICES.md](NOTICES.md). Submit only material you have permission to distribute under the applicable terms. Write original examples and descriptions and avoid copying published adventure or rulebook text.

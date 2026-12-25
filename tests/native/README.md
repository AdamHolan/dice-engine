# Native default suite

Run from the repository root on Linux with glibc. The ordinary project build supplies the C17 library, CLI, SQLite and tools. Keep Python available to build generated content and exercise the shipped rule compiler, caster profile compiler and narration adapter.

| Command | Coverage |
|---|---|
| `make -j4 test-quick` | Run the combat fixture plus smoke, DM actions, Poison Spray, Ice Storm and simulation. |
| `make -j4 test` | Run the combat fixture and all registered C families with four test processes. |
| `make -j4 test TEST_JOBS=1` | Run the same full suite sequentially in registry order. |
| `build/native-tests rest ice_storm` | Run selected families after the build. The order is explicit. |
| `build/native-tests --files rest` | Use disposable file saves for all scenarios, including memory-eligible ones. |
| `build/native-tests --process rest` | Launch the real executable per command, including initialization. |
| `make -j4 test-process` | Run the full process comparison including the combat fixture. |
| `make test-reference` | Retained Python suite for independent comparison and diagnosing changes. |

Use a focused family for a small change. Use `test-quick` for a short cross-system check. It exercises the catalog, checks, action receipts, saving throws, spell damage, replay, terrain and simulation. It skips most mechanics and the special low-capacity build. Reserve expensive full checks for release, installation, consequential save changes or an explicit requirement.

Make's `-j` controls compilation. `TEST_JOBS` independently controls full-suite execution. The Linux runner forks before opening SQLite. After setup each worker claims the next whole family in registry order using a shared counter. The test build requires always lock-free C17 unsigned integer atomics. Each worker has its own temporary catalog, template, saves and cleanup. Family assignment and output order can vary. The final totals appear only after all workers succeed.

Use `TEST_JOBS=1` for registry order or to reduce load. For an order-dependent failure, pass the suspected families by name to run them in sequence in one process. The direct driver defaults to serial execution. Its `--jobs N` option accepts a count from one through the number of registered families and runs the full default mode only.

Every invocation creates a private directory under `TMPDIR` or `/tmp`. To exercise a physical filesystem, point `TMPDIR` at a writable disk directory. No campaign or external catalog is required. For test-only data, use generated inputs or the repository fixtures. The existing optional grant reuse and content-edit targets are separate.

## What runs

The cases in [suite.inc](suite.inc) are C data compiled into [the runner](runner.c). The original cases were derived from passing executions of the previous suite, including helpers. The C tests use **fixed expectations**. They do not execute the original test scripts, train on the build under test or generate new answers during a test. The production tools that are themselves under test still run as child processes. The narration model stub is C.

The normal runner links the actual CLI entry point under a test name. It redirects only campaign open and close in that translation unit for explicitly marked memory cases. The production library is unmodified by those redirects. The standard workshop is initialized once. File cases can start from a private byte copy, and eligible cases get independent SQLite memory backups. Keep migrations, reopen checks, concurrent clients, alternate builds, catalog overrides, DM files and sidecar assertions on files. The runner executes pairs of concurrent subprocesses before waiting for either. The pending-save adapter and low-capacity executable are real binaries.

### Repeated custom workshops

Use `WORKSHOP(save, source)` only for repeated successful setup from small, self-contained workshops in a private fixture directory. The first start runs the real turn-mode `init`. One slot per family keeps the last opted-in source bytes and its pristine closed database. A match requires equal length and bytes. Each match writes an exclusive fresh file and counts as a file copy. Changed input runs the initializer again. Existing destinations go through the CLI and never supply a template.

Keep `TURN` for ordinary starts, initialization tests, retries, failure cases, sidecars and races. In `styles`, run `build/native-tests --files styles` to initialize every save independently or `build/native-tests --process styles` to also exercise process boundaries. All three modes check file permissions and the same later commands.

### Checking rule definitions

Use `COMPILE(status, stderr, turn_mode, source[, output])` in the rules family for repeat validations. The [C driver](compiler.h) starts one interpreter per family on demand. A [test adapter](compiler_session.py) calls the real compiler entry point for each invocation, passing paths and the turn mode. Each request reads the current files, including shipped defaults where applicable. The runner checks each status and both streams immediately. Check generated files with separate assertions as usual. Never cache a result by path. Several cases overwrite the same input.

The adapter uses a local Linux socket pair with 64 KiB packets for paths and text responses. Generated content stays in files. Keep `CALL` for command-line and startup coverage, environment or working-directory variations, and any case that terminates the interpreter. A crash, unexpected response or failed shutdown fails the test. This optimization applies only to the test runner. The normal build and compiler CLI are unchanged.

Run `build/native-tests rules` for the shared session. Use `build/native-tests --files rules` to isolate every compiler call with the engine CLI still linked, or `build/native-tests --process rules` for separate engine processes too. Recheck isolated behavior after changing the compiler, defaults or adapter.

### Checking workshop imports

For rejection cases that vary only expedition (including residents), water or pressure policy, use `RETRY_IMPORT(save, invalid, reason, valid)`. It requires the exact rejection reason and successful import of the corrected fixture on the same connection after rollback. Use `REJECT_IMPORT(save, invalid, reason)` for a rejection alone. Supply the raw error text without the CLI prefix or trailing newline.

Each family builds a fresh policy-free world, clones it to memory and checks that all other decoded JSON fields match before each import. The [helper](imports.h) runs the production importers in dependency order and rolls back each attempt. The call count includes these direct attempts. Memory clones include one per family using this helper.

Keep ordinary `CLASSIC` cases for real initialization, failed-file cleanup, retries, schema or index changes, and any save used later. An import check produces no save in default mode. For full file coverage run `build/native-tests --files pressure residents expedition`. For the external CLI path use `--process` instead. Both execute the original commands, with stdout, stderr, status and successful file permissions checked.

The CLI, state and query assertions use several representations.

- Use named checks when the behavior under test concerns specific fields in a shared response. [Minor Illusion](cases/illusion.inc) covers state, private knowledge and replay. See [Poison Spray](cases/poison_spray.inc) for per-target saves and [Ice Storm](cases/ice_storm.inc) for mixed damage and replay. The named checks use SQLite JSON functions in a separate in-memory database.
- Short text is matched exactly. Larger output uses `#length:hex`, a byte count and FNV-1a 64-bit regression fingerprint. This catches formatting and extra information as well as game changes. A fingerprint is a compact snapshot and can collide. It doesn't explain which field changed.
- SQL with an empty expectation is a fixture operation. Other SQL compares typed scalars, empty results or the ordered row stream. Each row starts with a vertical bar. Cells are N for null or a type letter (i, f, s, b), byte length, colon and raw value. Preserve query ordering when relevant.
- SNAPSHOT and UNCHANGED compare live files within a test. The DM read tests also compare modification times. GLOB checks backup counts and private file permissions.
- Expectations starting with a question mark invoke explicit C checks for variable outcomes such as the identity of a race winner, a live die and its replay, or a terminal session. See [contracts.h](contracts.h) and `expectations` in the runner. The otherwise incidental Scout attack in Vision uses a fixed manual face to keep the following visibility checks deterministic.

## Checking a shared response

Write the assertion from the rule or the independent reference. Check the smallest output that could disprove it. For instance, an investigation can fail while another observer has already succeeded.

```c
OBSERVE(Classic, ("look-json", "@tmp@/d0/observers.sqlite"),
        J_INT("$.illusion.dc", 14),
        ACTOR_BOOL("ash", "$.knows_illusion", false),
        ACTOR_BOOL("birch", "$.knows_illusion", true)),
```

- Supply Classic or Turn and a parenthesized list of CLI arguments beginning with the command and save. OBSERVE requires success, empty stderr and all the given checks. HAS_TEXT checks a substring. For a deliberate full output contract, use the existing exact match.
- J_INT takes a decimal integer literal. J_TEXT, J_BOOL, J_NULL and J_ABSENT distinguish JSON types and missing paths. ACTOR_INT and ACTOR_BOOL require exactly one matching actor ID in the actors array, regardless of order. Pair J_ABSENT with a positive check so a blank response cannot pass.
- J_LENGTH requires an array of the stated length. J_INTS compares all of its entries in order against decimal integer literals, for example `J_INTS("$.details.spell_slot_deltas", 0,0,0,0,-1,0,0,0,0)`. Check both the reported cost and the balance in a later view.
- J_CELL takes a path, x, y and a boolean for membership in an array of coordinate pairs. Both presence and absence require an actual array. J_TOKEN checks one whole entry in a comma-and-space separated string such as prepared spells.
- J_MEMBERS checks exact object size. Reserve it for a closed set of explicitly checked fields. J_FORBID rejects the given substring anywhere in decoded keys or string values. Pick markers that cannot be legitimate public content in that scenario. Include a privileged read showing the protected fact actually exists.
- OBSERVE_REPLAY immediately repeats the same command and checks both responses plus byte equality between them. Use only for stable receipts. Check state afterwards for duplicated costs or effects. Keep concurrent cases on the existing race path.
- When the replay flag changes, use `J_REMEMBER("$.details")` on the first receipt and `J_SAME("$.details")` on the retry. Check the replay flag explicitly on both. These checks pair one array or object at a time within the family. They compare JSON types, values and array positions while ignoring object key order and formatting. An unmatched pair fails the family. Avoid capturing a whole response when only one field matters.

## Changing a case

Start with the family and line in the failure. Compare with the same family under `--process` and the independent source test, using its environment and executable from `test-reference` in the Makefile. A difference between the fast and process paths needs investigation before changing expected results. Named checks identify the save and field. Snapshot failures include the observed fingerprint and a preview. Review the full output on disposable inputs when a contract changes. Prefer small named assertions for variable data. Never update every snapshot just to make a new build pass.

Add a case to the appropriate C array, or add a file and register its array in `suite.inc`. CLASSIC and TURN take exit status, stdout, stderr, then the ordinary CLI arguments. CALL adds stdin, working directory, turn mode, pack override and executable before the arguments. Paths are expanded from `@tmp@`, `@repo@`, `@engine@`, `@pack@` and `@runner@`. Use MEMORY only for a fresh standard workshop whose consumers all use the shared campaign API, with no external handles, catalog switch or migration. SPLICE rewrites a long text fixture retaining the specified prefix and suffix byte counts. Run new cases alone and with the suite.

The conversion preserves concrete command inputs, file preparation, query results, expected failures and races. It does not translate every historical Python expression literally. Golden outputs can be stricter than the original predicates, and a captured path alone does not test other possible branches. Keep the independent suite for differential review, especially when changing common output formats.

# Third-party notices and data sources

The [MIT License](LICENSE) covers original DICE contributions, including the engine, world generation, documentation and bundled original game content. Third-party materials retain their respective terms. Campaigns loaded separately are outside the scope of this license.

## Open Game Master

The native port includes code and data adapted from Open Game Master (reference version 0.43.2). Copyright (c) 2026 Kaleb Lutterman. The [MIT notice](OGM-LICENSE) accompanies the code. Examples include ray geometry, equipment, carrying capacity, inventory, ammunition and economic rules. The build runs independently of the upstream checkout.

The native compiler uses these inputs from Open Game Master 0.43.2.

- [Spell slots](data/spell-slots.json) retains the upstream table from `src/lib/srd/spell-slots.json` with an updated attribution pointer. The importer uses the full-caster rows.
- [Mechanics](data/spell-mech.json) and [metadata](data/spells.json) select 31 and 17 entries respectively from the upstream `src/lib/srd/manifest/` files of the same names. Fields were reduced and the Acid Arrow alias was normalized.
- [The SQL test catalog](fixtures/catalog.sql) contains selected Open5e SRD facts in a small local schema. The fixture includes lookup aliases and test metadata.

## Rules attribution

This work includes material taken from the System Reference Document 5.1 (“SRD 5.1”) by Wizards of the Coast LLC and available at https://dnd.wizards.com/resources/systems-reference-document. The SRD 5.1 is licensed under the Creative Commons Attribution 4.0 International License available at https://creativecommons.org/licenses/by/4.0/legalcode.

## SQLite

The build links to the host's SQLite library. The fallback header in `vendor/sqlite3.h` is the SQLite API section extracted from a bundled SQLite3 Multiple Ciphers header, omitting the surrounding wrapper. See [SQLite's public domain statement](https://sqlite.org/copyright.html).

## Optional site generator

The standalone [site generator](landscape/env1/README.md#generate-sites-in-c17) links to the host’s OpenSSL 3 libcrypto to reproduce historical site identifiers and seed expansion. The engine and default tests do not require it.

## Additional character options and examples

The [caster profiles](data/caster-profiles.json), [Warlock build](fixtures/warlock.json) and [vessel scene](fixtures/vessel-interior.json) come from DICE development fixtures. They contain versioned mechanical parameters, character choices and an original example location. The engine and tests refer to options beyond the SRD, including the Genie patron, Custom Lineage and Fey Touched. These names identify the options being modeled. The SRD attribution above applies only to material from the SRD. DICE does not grant rights to third-party names, books, illustrations or other separately owned content.

The [regional gallery](docs/regions.md) uses images generated with the DICE terrain code and the listed inputs. The village and economic reports use simulated populations. External campaigns and user-provided model services have their own terms.

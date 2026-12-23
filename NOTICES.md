# Third-party notices and release status

This is a private release candidate. The [MIT License](LICENSE) covers original DICE contributions, including the engine, world generation, documentation and bundled original game content. Third-party materials retain their respective terms. Campaigns loaded separately are outside the scope of this license.

## Open Game Master

The native port includes code and data adapted from Open Game Master (reference version 0.43.2). Copyright (c) 2026 Kaleb Lutterman. The [MIT notice](OGM-LICENSE) accompanies the code. Examples include ray geometry, equipment, carrying capacity, inventory, ammunition and economic rules. The build runs independently of the upstream checkout.

The spell slot table and reduced mechanics and metadata tables under `data/` derive from the upstream SRD and spell manifests. Rows were selected for the native compiler, metadata was reduced, and lookup names were normalized. The compiled rule programs and game logic contain adaptations. The small SQL catalog fixture uses selected Open5e SRD facts.

## Rules attribution

This work includes material taken from the System Reference Document 5.1 (“SRD 5.1”) by Wizards of the Coast LLC and available at https://dnd.wizards.com/resources/systems-reference-document. The SRD 5.1 is licensed under the Creative Commons Attribution 4.0 International License available at https://creativecommons.org/licenses/by/4.0/legalcode.

## SQLite

The build links to the host's SQLite library. The fallback header in `vendor/sqlite3.h` is the SQLite API section extracted from a bundled SQLite3 Multiple Ciphers header, omitting the surrounding wrapper. See [SQLite's public domain statement](https://sqlite.org/copyright.html).

## Before public release

Review the provenance of gameplay features beyond the SRD, including the alternate character profiles and their fixtures. The upstream MIT notice is not a blanket license for third-party game content. No commercial adventure text, source PDF, live save, campaign journal or model credentials are required to build this snapshot.

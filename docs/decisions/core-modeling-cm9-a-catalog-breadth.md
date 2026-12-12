# CM9-A — hole catalog breadth, catalog versions and the redistribution gate

12 December 2026. Status: implemented on branch `review/cm9-a-catalog-breadth-20261212`;
the redistribution gate (R2) stays **Blocked** for the user's or a lawyer's decision.
Verification: [core-modeling-cm9-a-catalog-breadth.md](../testing/core-modeling-cm9-a-catalog-breadth.md).

## Context

The CM9 Hole Wizard catalog resolved only M5, M6 and M8 (most standards M8 only), 1/4-20 and
1/4-18 NPT, although the CM9 source register
([core-modeling-catalog-sources.md](../research/core-modeling-catalog-sources.md)) describes
M1.6–M64 and #0–1 in ranges for eight families. Its values were hand-written in
`Catalogs.cpp` without a per-table source, and every dataset was marked "Permitted" without
an independent check. The cosmetic thread type (CM-272) was a stored label that selected no
size table. CM-164 (Standard/type/size selection) was Blocked on both points.

## Decisions

1. **One data file, generated tables.** The catalog values live in
   `src/features/hole-catalog-builtin-2.json`, in the units of the published tables (mm or
   in), with a source list and a verification note for every table, the equivalence
   assumptions and the omitted sizes. `tools/hole_catalog.py` validates the file and writes
   `src/features/HoleCatalogData.inc` (SI metres, plain C++ aggregates, so no long string
   literals for MSVC). `ctest cm9.catalog_tables` runs the validator and fails when the
   generated file is stale. The checks: tap drill between the basic minor diameter (ISO 68-1 /
   ASME B1.1 profile) and the major diameter, metric tap drills within 0.06 mm of D − P (ISO
   2306), pipe tap drills below the thread minor at the outside diameter, major < close <
   normal < loose clearance in every row, every clearance and head column strictly ascending
   with size, counterbores that clear the head and the loosest clearance, countersinks wider
   than the loosest clearance, known sources, and fit names matching clearance columns.
2. **Only sourced values, nothing copied from SOLIDWORKS.** No Toolbox or Hole Wizard database
   was used. Values are transcribed dimensional facts from the cited standards and the
   widely reproduced tables named per table. Sizes not held with confidence are left out and
   listed in the data file (`omitted`).
3. **Catalog versions.** `builtin-1` is frozen: the old code path, values and lists are kept
   unchanged so projects that recorded it resolve exactly as before. `builtin-2` is the new
   catalog. A Hole's catalog sizing names its catalog in the existing `version` label (absent
   means builtin-1). A `builtin-N` label newer than the reader is refused
   (`UnsupportedOperation`); other labels stay opaque user-library names resolved against
   builtin-1, as before. Resolution no longer overwrites a stored version with builtin-1.
   `HoleCatalogQuery` gains an optional `catalog` field (omitted for builtin-1, so old maps
   keep their wire form); `HoleCatalogResolved` gains optional `catalog` and `source`.
4. **Store versioning.** A Hole on builtin-2 (or a catalog query naming it) needs the new
   `;hole-catalog-v2=1` manifest, reader rank 25. Older readers refuse such projects with
   `IncompatibleSchema` instead of re-resolving their sizes against builtin-1. Projects
   without builtin-2 holes keep their older manifest and still open. No migration rewrites
   builtin-1 holes; editing one in the Hole Wizard and changing its catalog selection stores
   the new selection on builtin-2 (the stored values are kept when the selection is not
   changed).
5. **Size identity.** Size names are stable across versions: metric fastener and coarse
   tapped sizes keep `M8`, inch fastener sizes keep their UNC designation (`1/4-20`; `#0-80`
   for #0), NPT keeps `1/4-18 NPT`. builtin-1 aliases still resolve: nominal inch sizes (`1/4`)
   and `1/4 NPT`. Fine metric sizes are new names (`M8x1.0`, `M42x3.0`).
6. **Fit names.** ISO-273-based datasets offer Fine/Medium/Coarse; ansi_metric offers
   Close/Normal/Loose (ASME B18.2.8, stated by Machinery's Handbook to agree with ISO 273);
   ansi_inch offers Close/Normal (no Loose series sourced). National fit-class names (Mittel,
   Class 2, Row 2) are not reproduced; builtin-1 accepted and ignored them.
7. **Equivalences.** National socket-head standards (DIN 912, BS 4168, JIS B 1176, GB/T 70.1,
   GOST 11738, ASME B18.3.1M) use the ISO 4762 head table; JIS B 1194 and GB/T 70.3 use ISO
   10642; national clearance standards use ISO 273; metric tapped standards use ISO 261
   (DIN 13-1 coarse only). These are assumptions recorded in the data file, not checked
   against the national texts.
8. **Standards without a sourced table are not offered in builtin-2**: B18.6.7M, BS 4183,
   GOST 17475 and DIN 74 (builtin-1 mapped DIN 74, a countersink standard, to clearance
   holes; builtin-2 offers DIN EN 20273, the adoption of ISO 273). They stay resolvable in
   builtin-1 projects.
9. **Thread size tables (CM-272).** The cosmetic thread standard and type select a table:
   Machine Thread with ANSI Metric or ISO gives ISO 261 coarse and fine (including the course
   size M42x3.0); with ANSI Inch, UNC and UNF; Pipe Thread with ANSI Inch, NPT. Metric pipe
   threads have no sourced table, so that selection offers only Custom. Picking a size fills
   the designation, size, major and basic minor diameters and pitch; the intent schema is
   unchanged.
10. **Native UI.** The Hole Wizard lists builtin-2. Its size search ranks exact matches, then
    prefixes, then other matches (case- and space-insensitive) and shows the matching sizes;
    the size list is not filtered, so a size can still be chosen directly. Editing a hole now
    refills each catalog list level by level, so a stored selection that is not the first
    entry is shown. The UI resolves catalog values only for display and for the draft; the
    worker validates and evaluates the intent (architecture unchanged).

## The redistribution and value-verification gate (R2)

Re-checked on 12 December 2026 (details in section 5 of the source register):

- What was verified: the internal consistency of every bundled table (validator above); the
  NPT tap drills against two public charts (agree, except 1/8-27 where two other charts give
  Q instead of R: recorded); the statement in Machinery's Handbook that its ASME B18.2.8
  metric table agrees with ISO 273; the editions of DIN 974-1 (2008, current) and ISO 273
  (1979, confirmed 2024), as web search results report the publishers' catalogue pages (the
  pages themselves were not fetched).
- What was not verified: every other value against a licensed copy of its standard (the
  standards are paid publications and were not available); the national-standard
  equivalences; any licence claim in the November register. The register's "Permitted"
  entries were asserted, not established. Its `ansi_inch` row cites cq_warehouse
  (Apache-2.0), but no cq_warehouse data was ever bundled; ASME B18.2.8 and the ISO, DIN,
  BSI, JIS, GB and GOST standards are copyrighted publications, not public-domain tables;
  `materials_core` claims CC0 while naming MatWeb as a reference.
- Not decided here: whether dimensional values transcribed from copyrighted standards (no
  text or figures reproduced) may be redistributed in source and binaries in the
  jurisdictions DatumForge ships to, including the EU database right; whether values must be
  checked against licensed copies before a release; and whether the materials dataset's CC0
  claim holds. **These need the user's or a lawyer's decision.** The gate is not closed on
  the implementer's judgement; CM-164 stays Blocked on R2 alone.

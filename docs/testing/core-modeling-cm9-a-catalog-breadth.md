# CM9-A — hole catalog breadth, catalog versions and the gate re-check: verification

12 December 2026. Branch `review/cm9-a-catalog-breadth-20261212`, from `main` at `c7d3f84`
(after pull request #22 merged).
Decision: [core-modeling-cm9-a-catalog-breadth.md](../decisions/core-modeling-cm9-a-catalog-breadth.md).
Sources: [core-modeling-catalog-sources.md](../research/core-modeling-catalog-sources.md), section 5.
Artifacts: [cm9-a-catalog-breadth-20261212](artifacts/core-modeling/cm9-a-catalog-breadth-20261212/)
(local paths replaced by `<repo>` and `<scratch>`).

Everything below ran on the available Mac (Apple silicon, macOS 27.2, Qt 6.10.0, debug build
`build/macos-debug`). Windows, Linux, device and 8 GB resource checks were **not run**. Those
gates stay Blocked, and so do the deferred gates 6.1b/6.4c/7.4c. The redistribution and
value-verification gate (R2) is **not closed**: it needs the user's or a lawyer's decision.

## What changed

| Area | Change |
| --- | --- |
| Data | `src/features/hole-catalog-builtin-2.json`: 5 thread tables (ISO metric coarse 22 rows, fine 20, UNC 19, UNF 20, NPT 9), 2 clearance tables (ISO 273 22 rows, inch 20), 7 head tables, 31 standard entries over the 8 datasets, 4 thread selections, 17 cited sources with a verification note each, equivalences and omitted sizes |
| Validator and generator | `tools/hole_catalog.py` checks the tables (see the decision, item 1) and writes `src/features/HoleCatalogData.inc`; `ctest cm9.catalog_tables` runs it and fails on a stale generated file |
| Engine | `src/features/Catalogs.cpp/.hpp`: builtin-1 frozen on its old code path; builtin-2 resolution from the generated tables with nominal aliases; `catalog` on queries and `catalog`/`source` on resolved maps; `supportedHoleCatalogs`; `matchHoleSizes`; `availableThreadSizes` and `resolveThreadSize` |
| Intent | `src/features/ModelingIntent.cpp`: a Hole's sizing `version` selects the catalog; newer `builtin-N` labels are refused; a stored version is no longer overwritten with builtin-1 |
| Store | `src/persistence/ProjectStore.cpp`: `;hole-catalog-v2=1`, reader rank 25, required by builtin-2 holes and catalog queries |
| Native UI | `apps/desktop/FeaturePanel.cpp/.hpp`: the Hole Wizard lists builtin-2 and stores `version` builtin-2; ranked size search with a match list (`holeCatalogMatches`); level-by-level restore of a stored selection; cosmetic thread size table (`threadCatalogSize`) filling designation, size, diameters and pitch. The UI resolves values only for display and the draft; the worker validates and evaluates |
| Tests | `tests/core_modeling/cm9_catalog_breadth.cpp` (`cm9.catalog_breadth`), `tests/core_modeling/catalog_native.cpp` (`cm9.catalog_native`), `CMakeLists.txt` |

No wire command or worker command changed. The Hole intent and cosmetic thread intent keys
are unchanged; `HoleCatalogQuery` and `HoleCatalogResolved` gain optional keys only.

## Results

| Check | Result |
| --- | --- |
| `cm9.catalog_tables` | Pass: 31 standard entries, thread rows metric coarse 22, fine 20, UNC 19, UNF 20, NPT 9, 17 sources ([checks.txt](artifacts/core-modeling/cm9-a-catalog-breadth-20261212/checks.txt)) |
| `cm9.catalog_breadth` | Pass: builtin-1 unchanged; every offered size and fit of every builtin-2 standard and type resolves (more than 900 combinations) with consistent geometry and a cited source; spot values per table; aliases; versioning and refusal; thread tables including the course size M42x3.0; size search ranking; intent resolution by version; the store contract (manifest rank 25, exact counterbore volume before and after save and reopen, a forged rank 24 manifest refused, a builtin-1 project still opening with its stored values) |
| `cm9_catalog_native`, Cocoa 100, 125, 150, 175 and 200 % | 24 of 24 at every scale ([logs](artifacts/core-modeling/cm9-a-catalog-breadth-20261212/), `cm9_catalog_native-native-*.txt`; [summary](artifacts/core-modeling/cm9-a-catalog-breadth-20261212/native-summary.txt), [script](artifacts/core-modeling/cm9-a-catalog-breadth-20261212/native-run.sh.txt)). Twenty holes across all eight datasets (ISO 4762 M3 and M16, ISO 10642 M6, ISO 273 M42, ISO 965-1 M12 and M42x3.0, DIN 7991 M10, DIN 13-1 M2.5, B18.3.1M M10 Loose, B18.3.4M M4, JIS B 1176 M5, GB/T 5277 M20, GOST 8724 M8x1.0, BS 4168 M6, B18.3 #10-24 and 3/4-10, B18.6.3 1/4-20, B18.2.1 1/2-13, UNF 1/4-28, UNC #4-40), five chosen through the size search, each measured against its analytic cut volume within 1e-11 m³; edit restore; save and reopen; the cosmetic thread size table |
| Full `ctest --preset macos-debug -j2` | 159 of 159 enabled tests pass in 792 s; `harness.deliberate_failure` is disabled by design ([ctest-full.txt](artifacts/core-modeling/cm9-a-catalog-breadth-20261212/ctest-full.txt)). No test timed out (`module11.benchmarks` took 460 s of its 600 s). An earlier full run failed only `module1.ownership` ("Packaged worker differs"): a target-only build had relinked `cad-worker` without the app bundle's copy. After a full build it passed, and the recorded run above is on the final sources after a full build |
| Production falsification | 22 mutations, each restored from git; the production diff after restore is empty ([falsification.txt](artifacts/core-modeling/cm9-a-catalog-breadth-20261212/falsification.txt), [script](artifacts/core-modeling/cm9-a-catalog-breadth-20261212/falsify.py.txt)). Eleven data mutations on a copy of the JSON and a hand-edited generated file all fail `tools/hole_catalog.py`. Eleven production mutations (fit column ignored, counterbore depth from the diameter, any catalog accepted, aliases dropped, contains-order search, version overwritten, builtin-N resolved as builtin-1, no rank 25, edit restore with blocked signals, thread minor not filled, new holes on builtin-1) each fail `cm9.catalog_breadth` or `cm9_catalog_native`. Two survived at first and the tests were strengthened: the contains-order search passed the original `sizeSearch` cases (two ranking cases added; caught in run 2), and the blocked-signal restore passed `editAndReopen` because the edited hole was still selected (the test now moves the lists to another dataset first; caught in a targeted rerun). The native runs above are after that change |
| Clang static analyzer | No findings on the six changed `.cpp` files (`Catalogs.cpp`, `ModelingIntent.cpp`, `ProjectStore.cpp`, `FeaturePanel.cpp`, `cm9_catalog_breadth.cpp`, `catalog_native.cpp`) ([static-analysis.txt](artifacts/core-modeling/cm9-a-catalog-breadth-20261212/static-analysis.txt)) |
| Checks | `format_sources`, `check_source`, `check_isolation`, `check_architecture`, `check_core_modeling` (with and without `--sources`), `hole_catalog.py` and `check_specs` pass ([checks.txt](artifacts/core-modeling/cm9-a-catalog-breadth-20261212/checks.txt)) |
| Hosted CI | Pull request #23, run 48971058289 on `7674bed`: success. Select systems, macOS arm64 (30 min), Linux x86_64 (34 min) and Windows x86_64 (45 min) all pass. The first run (48968171281, on `dcb23c4`) was cancelled by the next push. Hosted runners are not the physical Windows, Linux or 8 GB gates |
| Not run | Windows, Linux, device and 8 GB resource checks. They stay Blocked, as do 6.1b/6.4c/7.4c |

## Gate R2

See the decision and section 5.2 of the source register. Verified: table consistency (the
validator), the NPT tap drills against two public charts (two other charts give Q, not R,
for 1/8-27; recorded), the Machinery's Handbook statement that its ASME B18.2.8 metric table
agrees with ISO 273, and the editions of DIN 974-1 and ISO 273 as web search results report
them. Not verified: the other values against licensed copies of the standards, the
national-standard equivalences, and every licence claim of the November register. The gate
stays **Blocked** for the user's or a lawyer's decision; CM-164 stays Blocked on R2 alone.

## Register and task status

The helper that updated the register is in the artifacts
([register-cm9a.py.txt](artifacts/core-modeling/cm9-a-catalog-breadth-20261212/register-cm9a.py.txt)).
Fifteen rows (CM-156, 157, 158, 160, 161, 164, CM-250 to CM-257 and CM-272) gain the CM9-A
evidence and a `cm9a_catalog` record (catalog, native result, gate, and coverage for the
catalog rows). CM-164 stays Blocked, now on R2 alone; CM-272's implementation status records
the thread size tables. Every row stays In progress or Blocked; full acceptance stays Blocked.

Task status: CM9.a and CM9.e stay **In progress** (gate R2; value verification). A new
`CM9.a-catalog-breadth` record holds this slice as Pass on the available Mac.

## Not done

- Values were not checked against licensed copies of the standards; R2 is open.
- Sizes listed under `omitted` in the data file (inch Loose fit, counterbores outside M3–M24,
  button heads above M10, B18.6.7M, BS 4183, GOST 17475, DIN 74, 1/16-27 NPT, NPTF, BSPP/BSPT,
  metric pipe threads).
- National fit-class names are not reproduced.
- The course cosmetic thread's Up To Next end condition and per-variant acceptance of CM-272.

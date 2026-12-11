# CM0.a — Coverage register reconciliation: verification

Date: 11 December 2026. Branch: `review/cm0-a-register-reconciliation-20261211`, stacked
on `review/cm1-native-spline-operands-20261210` (pull request #13, not merged).
Platform: the available Mac. No product source changed; this is register and checker
work. Windows, Linux, the physical 8 GB baseline and the deferred gates 6.1b, 6.4c and
7.4c remain Blocked and were not run.

The register is [core-modeling-coverage.json](../research/core-modeling-coverage.json).
Artifacts are in
[artifacts/core-modeling/cm0-a-reconciliation-20261211](artifacts/core-modeling/cm0-a-reconciliation-20261211/).
The course material is private; this record and the artifacts paraphrase it and give
page numbers only.

## Status

| Kind | Outcome |
|---|---|
| Experiments | None. |
| Production implementation | Unchanged. |
| Register reconciliation | Done for all 257 original rows: source basis, source-stated restrictions, relation operand matrices and status reasons. Checked by `tools/check_core_modeling.py`. |
| User decision (11 December 2026) | The user decided to add all 15 course options found outside the register. They are rows CM-258 to CM-272 (below). The register now has 272 rows: 246 In progress and 26 Blocked. |
| CM0.a | **Pass** (scope below). |
| Full acceptance | Not affected; every row keeps its own acceptance state. No row is closed for full acceptance. |

What the CM0.a Pass covers: every course option found in T2–T8 has a register row with
its pages, milestone, lettered tasks, fixture and workflow identities, source basis,
source-stated restriction, status reason and, for relations, its operand cases. The
checker enforces all of this. The Pass does not mean any row is implemented or
accepted. Full course, platform, device and installed-release acceptance stays Blocked.
The limits listed under Limits below still apply.

## What "reconciliation" covered

The register said it would stay in review "until all source modes and restrictions have
been reconciled", and that relation operand matrices are closure requirements. For each
row this work recorded:

1. **Source basis** (`reconciliation.source_basis`, with `found_pages`). Every word of
   each variant name was matched against the retained page text of the cited pages.
   That settled 163 rows. The other 94, and matches that turned out to be generic words,
   were reviewed by hand against the page text. Where only a figure could decide, the
   original PDF page was rendered and looked at (T2 pp. 35–36, T3 pp. 10, 14, 25, T5
   pp. 12, 21, T6 pp. 15–16, T7 p. 21, T8 p. 14). The original PDFs were present and
   match their recorded hashes (`check_core_modeling.py --sources`).

   | Basis | Rows |
   |---|---|
   | Course text | 218 |
   | Roadmap extension (the course does not describe the variant; the approved roadmap requires it) | 24 |
   | Course text on pages not previously cited (pages added to the index) | 4 |
   | Course review questions only | 4 |
   | Course figure | 3 |
   | Course text in another tutorial (`other_source_pages`) | 3 |
   | Course mention only | 1 |

   The roadmap rows include Copy, Move, Rotate and Scale entities, arc-length
   dimensions, constraint-preserving drag, composite curves, a thin revolve, two of the
   thin sweep types, and the ANSI Inch, ISO, DIN, BSI, JIS, GB and GOST hole standards
   (T7 names only ANSI Metric).
2. **Restrictions.** `restriction` now holds only what the course states, paraphrased
   with its pages, or "None stated on the cited pages." 40 rows have one. Notes about
   the implementation that had been stored there ("Supported subset only…", R1, R2)
   moved to `implementation_restriction` (100 rows). Corrections:
   - Sketch fillets (CM-048–053) said "nonparallel line pairs only". T3 p. 24 also
     allows two arcs, two splines, and arc, spline and line pairs.
   - True/false review questions on T8 p. 48 ("You cannot…") are not restrictions and
     were not used.
   - New source restrictions include: Up To Next and Through All only after a base
     feature (T5 p. 23); no Direction 2 with Mid Plane (T5 p. 25); an open-sketch cut
     offers only Through All and Through All – Both (T6 p. 28); mirrored faces must
     form a closed body (T7 p. 10); ordinate dimensions skip the Modify dialog (T4 p. 21).
3. **Relation operand matrices**, against T4 pp. 13–17. Every Relations and Spatial
   relations row now lists operand cases:
   - CM-017 gained the sketch origin, an external axis and a point of another sketch.
   - CM-029 gained Line/Circle (Figure 4-14) and ProjectedEdge/Circle.
   - CM-038–040 gained "3D sketch line + plane or planar face".
   - Operand bases are recorded for CM-017, 018, 019 and 029.
4. **Status.** The rule applied is that a row is Blocked only when every remaining item
   needs an outside input: hardware or platforms, R1 (no verified OCCT blend) or R2
   (catalog rights). Each Blocked row has a `blocker`, and each row has a
   `status_basis`.
   - CM-017, 018, 019, 022, 023, 029, 033 and 034 move from Blocked to In progress,
     because viewport picking, operand cases and per-variant acceptance are
     available-Mac work.
   - The 22 CM3 rows stay Blocked: implementation and native checks pass, and only
     outside gates remain.
   - CM-164 stays Blocked by R2 and catalog breadth. Its old note ("no dataset or native
     picker") is superseded: a native catalog search and size picker exist for the
     bundled sizes.
   - CM-183 and 184 stay Blocked by R1.
   - Blocked rows: 33 → 25.
5. **Stale fields.** 20 CM4 rows said native work "remains CM4.d", although CM4.d and
   CM4.e passed; corrected.

## Course options outside the register

These appear in T2–T8 and had no row. The first commit of this branch added nothing,
because adding rows was the user's decision. They are listed with pages and a suggested
milestone in
[proposed-register-additions.json](artifacts/core-modeling/cm0-a-reconciliation-20261211/proposed-register-additions.json):

- **Relations:**
  - line Horizontal and Vertical, Parallel, Perpendicular, and Equal line lengths
    (baseline relations with no CM row)
  - relation management: Existing Relations, Delete All, Display/Delete Relations
  - Make Horizontal and Make Collinear
- **Sketching:**
  - the Perimeter Circle tool
  - grid and snap settings
- **Patterns and features:**
  - Instances to Skip
  - the Simple Hole tool
  - vertex chamfer
  - face fillet with a hold line
  - pattern callouts
  - the Contour Select Tool
  - Machine Threads
- **Display:** Wireframe

### Rows added on the user's decision (11 December 2026)

The user decided to add all 15. Each proposal in the artifact now names its row, and
each row's reconciliation note records the decision. Existing evidence is recorded only
where code and tests already cover part of the option; the rest is marked scheduled and
not implemented.

| Row | Milestone | Option | Status | Existing evidence |
|---|---|---|---|---|
| CM-258 | CM1 | Line Horizontal/Vertical (T4 p. 13) | In progress | Solver on lines (`module3.solver`), native on drawn lines (`cm1.model_edge_native`), automatic inference (`completion.cpp`). Projected edges, planes and axes as lines not exercised. |
| CM-259 | CM1 | Parallel and Perpendicular (T4 p. 14) | In progress | Solver on two lines (`module3.solver`); Perpendicular inference. No native command test. |
| CM-260 | CM1 | Equal line lengths (T4 p. 17) | In progress | Solver on two lines (`module3.solver`). No native command test. |
| CM-261 | CM1 | Existing Relations: delete one, Delete All, Display/Delete Relations (T4 pp. 13, 18, 36) | In progress | "Delete selected constraint" in native tests. Delete All and Display/Delete Relations not implemented. |
| CM-262 | CM1 | Pop-up relation toolbar: Make Horizontal, Make Collinear (T4 pp. 18, 31–32) | In progress | None; scheduled. |
| CM-263 | CM1 | Perimeter circle (T3 p. 6) | In progress | None; scheduled. |
| CM-264 | CM3 | Grid and snap settings (T2 pp. 14–15, 24, 33; T3 pp. 5, 19, 30) | In progress | A fixed 1 mm grid snap behind a hidden check box. Spacing, display and System Snaps settings scheduled. |
| CM-265 | CM6 | Instances to Skip (T7 p. 19; T3 Figure 3-10) | In progress | None; scheduled. Also holds the sketch-pattern case. |
| CM-266 | CM6 | Simple Hole tool (T7 pp. 2, 4, 14–16) | In progress | The Hole feature's Simple family (`cm6.features`, `cm6.contracts`). The separate sketchless command is not implemented. |
| CM-267 | CM6 | Vertex chamfer (T7 p. 2, objectives only) | In progress | None; scheduled. OCCT has no vertex chamfer operation. |
| CM-268 | CM6 | Face fillet with hold line (T7 p. 50, review question) | Blocked | None. R1, as for face fillets (CM-183). |
| CM-269 | CM6 | Pattern direction callouts (T7 pp. 17–18) | In progress | None; scheduled. |
| CM-270 | CM5 | Contour Select Tool (T7 pp. 37, 39) | In progress | Selected contours through the feature panel dialog (`cm5.workflow_contracts`; CM-144). The viewport selection tool is not implemented. |
| CM-271 | CM9 | Wireframe (T7 p. 7) | In progress | Viewport Wireframe mode (`module1.contracts`, `cm9.features`, `parity.workspace`). No pixel check. |
| CM-272 | CM6 | Machine Threads type of cosmetic threads (T7 p. 29) | In progress | The type is stored and used in `cm6.features`, `cm6.contracts` and `cm6.workflow_contracts`. It does not select a size table. |

Source basis of the added rows: Course text 13, Course mention only 1 (CM-267), Course
review questions only 1 (CM-268). Totals for all 272 rows: Course text 231, Roadmap
extension 24, Course review questions only 5, Course text on pages not previously cited
4, Course figure 3, Course text in another tutorial 3, Course mention only 2. Rows with a
source-stated restriction: 41 (CM-262 adds one). Rows with an `implementation_restriction`:
102.

The checker now also requires that the decision record says to add all proposals, that
each proposal maps to its own row, and that each added row matches the record's
milestone and status, carries the decision note and states its implementation.

## Results

| Check | Result |
|---|---|
| `tools/check_core_modeling.py`, and with `--sources` (original PDF hashes) | Pass |
| `ctest -R "^cm0\."` (`ctest.txt`) | 1 of 1 passed (`cm0.coverage`) |
| Format, isolation, source and specification checks (`structural-checks.txt`) | Pass |
| Falsification of the checker (seven register breaks) | Seven caught. See `falsification.txt`. |
| After the 15 additions: checker (272 rows), with `--sources`, format, isolation, source and specification checks (`additions-structural-checks.txt`) | Pass |
| After the 15 additions: `ctest -R "^cm0\."` (`additions-ctest.txt`) | 1 of 1 passed |
| Falsification of the decision checks (six breaks; `additions-falsification.txt`) | Six caught; files restored byte for byte. |

The checker now also requires, for every row:
- a reconciliation record whose found pages lie in the page index;
- a non-empty source restriction, with no implementation notes in it;
- operand cases on every relation row;
- a blocker on every Blocked row;
- a status reason that agrees with the status;
- no stale CM4 native entry.

## Limits

- The automated match shows that the variant's words are on the page. It does not show
  that the page describes that exact variant. The 163 automatic matches were spot-checked
  for generic words, and three were corrected (CM-071 Move, CM-253 DIN and CM-095), but
  they were not each read in full.
- Figures were reviewed for the pages listed above only. An option shown only in a
  figure on other pages may be classified as Roadmap extension.
- Rows are not split or merged. A row whose basis is in another tutorial keeps its
  original source document and records the other pages.

## Not run

- Native or platform checks: no product behaviour changed. The added rows cite
  existing tests; those tests were not rerun for this record.

### Hosted CI

The first commit pair (`78d5bf7`) ran the CI workflow by hand (Actions run
48734932723), headless and without the hardware-only benchmark. All three systems
passed.

| System | Result | Test time |
|---|---|---|
| Linux x86_64 | 144 of 144 | 814 s |
| macOS arm64 | 144 of 144 | 1,299 s |
| Windows x86_64 | 144 of 144 | 1,596 s |

The run on the commit that adds the 15 rows (`d9a0d53`, Actions run 48741266156) was
cancelled before it finished, because the branch was then brought up to date. The final
commit `747217a` merges pull request #13's branch, which carried `main` through pull
request #10, into this one. It ran the CI workflow by hand (Actions run 48741415586,
first attempt), headless as above. All three systems passed. Pull request #14 then
merged into `main` as `bb7d6f3` on 11 December 2026.

| System | Result | Test time |
|---|---|---|
| Linux x86_64 | 145 of 145 | 1,085 s |
| macOS arm64 | 145 of 145 | 1,430 s |
| Windows x86_64 | 145 of 145 | 1,547 s |

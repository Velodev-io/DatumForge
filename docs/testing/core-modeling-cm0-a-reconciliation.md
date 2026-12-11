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
| Register reconciliation | Done for all 257 rows: source basis, source-stated restrictions, relation operand matrices and status reasons. Checked by `tools/check_core_modeling.py`. |
| CM0.a | Stays **In progress**: 15 course options outside the register need a user decision (below). |
| Full acceptance | Not affected; every row keeps its own acceptance state. |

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

These appear in T2–T8 and have no row. Nothing was added; adding rows is the user's
decision. They are listed with pages and a suggested milestone in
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

## Results

| Check | Result |
|---|---|
| `tools/check_core_modeling.py`, and with `--sources` (original PDF hashes) | Pass |
| `ctest -R "^cm0\."` (`ctest.txt`) | 1 of 1 passed (`cm0.coverage`) |
| Format, isolation, source and specification checks (`structural-checks.txt`) | Pass |
| Falsification of the checker (seven register breaks) | Seven caught. See `falsification.txt`. |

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

- Native or platform checks: no product behaviour changed.
- Hosted CI: RESULT_CI

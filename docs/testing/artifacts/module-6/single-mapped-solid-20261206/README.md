# Single-solid mapped-wrapper import — 6 December 2026

Scope: focused follow-up to Module 6 STEP import (see [module-6.md](../../../module-6.md)).
Base commit `07beb7ef3fde7afa27b5775764988ec0563b7a7e` (`main`), branch
`review/exchange-single-mapped-solid-20261206`. Host: macOS 27.2.1 arm64,
8,589,934,592 physical RAM bytes. Build: `macos-debug` preset with
`CMAKE_OSX_SYSROOT` pinned to the MacOSX26.5 SDK (the default 27.2 SDK `.tbd`
files are rejected by the installed linker). Tested sources: [source-sha256.txt](source-sha256.txt).

| Check | Result | Evidence |
|---|---|---|
| Red check | Before the importer change, the new `module6.exchange` case failed with `External references and assembly/mapped occurrences are unsupported by this part importer` on the single-wrapper fixture | recorded here; output not retained as a file |
| Module 6 CTest | `module6.exchange`, `module6.persistence`, `module6.contracts` passed (3/3) | [ctest-module6.txt](ctest-module6.txt) |
| Format | Pinned clang-format 21.1.8 and whitespace/UTF-8 check pass | [format.txt](format.txt) |
| Local zoo.dev files | 5/5 refused with `None` (typed `InvalidGeometry`), 5/5 import with `Fix` as one valid solid | [local-zoo-dev-files.txt](local-zoo-dev-files.txt) |

Healed volumes were cross-checked against OCCT's default-processing STEP reader
(identical) and an independent 0.01 mm mesh volume (within 0.05%). The source
files are local, not committed (`*.step` is ignored).

## Not established

- Full enabled CTest, analyzers, native UI/scale runs and clean reproduction were
  not rerun for this follow-up.
- The `Bnd_Box is void` kernel exception from `BRepBndLib::Add` on an unhealed
  pcurve-less source was reproduced only with one local file; no OCCT-written
  fixture (cylinder, cone, torus, annulus, C-ring, end-face/loop/reference-direction
  mutations) reproduced it, so no committed regression test covers that path.
- Blocked 6.1b/6.4c resource, parser-allocation and platform gates are unchanged.

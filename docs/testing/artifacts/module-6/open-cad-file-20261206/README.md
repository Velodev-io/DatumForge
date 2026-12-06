# Open STEP/IGES from File > Open — 6 December 2026

Scope: desktop Open command accepts `.cadproj`, `.step/.stp` and `.iges/.igs`
(see [module-6.md](../../../module-6.md)). Branch
`review/open-neutral-cad-files-20261206`, stacked on
`review/exchange-single-mapped-solid-20261206` (`a9cc339`). Host: macOS 27.2.1
arm64, 8,589,934,592 physical RAM bytes; `macos-debug` preset with
`CMAKE_OSX_SYSROOT` pinned to the MacOSX26.5 SDK. Tested sources:
[source-sha256.txt](source-sha256.txt).

| Check | Result | Evidence |
|---|---|---|
| Red check | With the UI change stashed, `module6.open_cad_file` failed: the picker went to project inspection with no healing choice | [red-check.txt](red-check.txt) |
| Module 6 CTest (after formatting) | 4/4 passed, including `module6.open_cad_file` | [ctest-module6.txt](ctest-module6.txt) |
| Full enabled CTest | 104/104 passed; `harness.deliberate_failure` stays Disabled. Run before clang-format reflowed whitespace in the changed files; Module 6 was rerun afterwards | [ctest-full.txt](ctest-full.txt) |
| Format | Pinned clang-format 21.1.8 and whitespace/UTF-8 check pass | [format.txt](format.txt) |

## Not established

- Offscreen Qt (non-native) pickers only; the native Cocoa picker, physical input,
  scale matrix, analyzers and clean reproduction were not run for this change.
- Opening the user's local zoo.dev files through the GUI was not automated; the
  importer path for those files is recorded in
  [single-mapped-solid-20261206](../single-mapped-solid-20261206/README.md).
- Blocked 6.1b/6.4c gates are unchanged.

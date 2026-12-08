# Hosted CI: Linux, Windows and macOS

`.github/workflows/ci.yml` builds the dependencies and the application from source and runs
the CTest suite on GitHub-hosted runners for Linux, Windows and macOS. It exists because the
project has only a Mac to hand: before it, nothing had ever been compiled or run on Linux or
Windows.

## What a green run means

A green job means that on that runner image the pinned dependencies built, the application
and every test compiled, and every enabled CTest outside the `hardware` label passed with
Qt's `offscreen` platform.

It does not mean more than that. In particular a green run is **not** evidence for:

- anything drawn through OpenGL. The offscreen platform has no OpenGL context, so viewport
  rendering, picking against rendered pixels and GPU behaviour are not exercised;
- a real desktop session: native windows, file dialogs, input methods, display scaling,
  system fonts, assistive technology;
- performance or memory. Runners are shared virtual machines, so `module11.benchmarks`
  carries the `hardware` label and is left out. Its budgets only mean something on the
  physical 8 GB reference machine;
- Windows 11 or a Linux desktop distribution as a user would run them. The Windows runner is
  Windows Server 2025;
- packaging, signing or installation on Linux or Windows.

The deferred gates 6.1b, 6.4c and 7.4c stay Blocked. They need the physical machines and
sessions this workflow cannot provide.

## Results

| System | Runner image | Compiler | CMake | Result | Commit | Run |
| --- | --- | --- | --- | --- | --- | --- |
| Linux x86_64 | ubuntu-24.04 | GCC 13.3.0 | 3.31.6 | 134 of 134 passed | `3026cd9` | 47995405214 |
| Windows x86_64 | windows-2025-vs2026 | MSVC 19.52 | 4.5.0 | 134 of 134 passed | `a57ebbc` | 48013172036 |
| macOS arm64 | macos-26-arm64 | AppleClang 21.0.0 | 4.5.1 | 134 of 134 passed | `0ab6138` | 47995131137 |

The suite has 136 tests. `harness.deliberate_failure` is disabled by design and
`module11.benchmarks` is excluded by label, which leaves 134.

The Linux and macOS rows predate the Windows fixes below. The table is replaced once all
three systems have run on one commit.

## What the first Windows runs found

The first Windows run compiled and then failed 79 of 135 tests. Two causes were defects in
the product that would have affected any Windows user:

- **Saving did not work.** Save, export, project migration and PDF output wrote to a
  `QTemporaryFile` and renamed it into place. `QTemporaryFile` keeps its handle open after
  `close()`, and Windows will not rename or delete a file in that state. `StagedFile` in
  `src/persistence/Files.hpp` now supplies the unique name without holding a handle.
- **Region profiles were rejected.** `QCborArray{QCborArray{x}}` is a list holding one list
  under GCC and Clang, but MSVC reads a one-element brace list of the same type as a copy, so
  the nesting disappeared. The feature panel now writes the element as an explicit
  `QCborValue(...)`, which every compiler reads the same way. The same change was made at 62
  places in the tests.

When a `QCborArray` must hold exactly one element that is itself a `QCborArray`, write
`QCborArray{QCborValue(inner)}`. The Windows job is the guard against new cases.

The rest were in tests and tools: POSIX-only steps in the three crash-matrix runners
(`select()` on pipes, `chmod` to deny writes, negative exit codes for killed processes, an
8.3 short name for the temporary directory), SQLite connections left open by a test script,
backslash path keys and default text encoding in two check scripts, and binary dependency
inspection that reported Blocked on Windows and now uses `dumpbin`.

One failure was an artefact of the headless setup rather than of the code: Qt's offscreen
platform finds no fonts on Windows and draws each character as a square, which doubles the
width of labelled toolbars. The job passes a few system fonts through `QT_QPA_FONTDIR`. This
says nothing about toolbar layout in a real Windows session.

## Running it

A push to `main` or to a `review/ci-**` branch, or a pull request to `main`, runs all three
systems. To run one, put exactly one of `[ci linux]`, `[ci windows]` or `[ci macos]` in the
first line of the commit message.

Dependencies are cached per system. The cache key covers `cmake/dependencies.lock.json`,
`cmake/patches/**`, `tools/build_dependencies.py` and `tools/fetch_dependencies.py`, so a
change to any of them rebuilds Qt and OCCT from source on every system, which takes hours.
Caches are also scoped to the branch that made them, plus `main`.

Each job uploads the dependency build logs and the CTest log as an artifact.

## The intermittent macOS failure

`parity.workspace` failed on three of five hosted macOS runs and never on the local Mac, even
under heavy CPU load. A diagnostic added to the test showed why: the FeatureManager tree
greys out Sketch while the worker has a request outstanding, and the test right-clicked
straight after the previous feature without waiting. On the slower runner it met the greyed
entry, so the sketch never opened.

The test helper now waits for the worker to be idle and reopens the menu if Sketch was still
disabled. This is a correction to the test; the greyed entry is the intended behaviour. What
the worker was still doing at that moment has not been identified.

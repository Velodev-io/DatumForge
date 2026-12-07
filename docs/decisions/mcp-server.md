# MCP server — AI clients drive the modeling worker

7 December 2026. The user asked whether Claude and GPT could be connected to the
application to do modeling work, and approved a first slice: sketch a rectangle,
extrude it, measure it and save. Branch `review/mcp-server-slice1-20261207`.

This is new scope. [SRS §3.2](../SRS.md) lists scripting/plugins as excluded from R1;
the SRS now names this server as the one authorized exception. It is not an R1
acceptance condition, and R1 workflows do not depend on it.

## Decision

`datumforge-mcp` is a separate executable that speaks the Model Context Protocol
(JSON-RPC 2.0, one message per line) on stdin/stdout. An MCP client such as Claude
Code, Claude Desktop or Codex starts it; nothing starts it otherwise.

```
AI client ──MCP/stdio──▶ datumforge-mcp ──existing worker protocol──▶ cad-worker
```

- It reuses `cad::Client`, so it starts its own private `cad-worker` and sends the
  same commands the desktop sends (`NewProject`, `SetSketches`, `SetFeatures`,
  `MeasurePart`, `SaveProject`, `OpenProject`, `CloseProject`).
- It links the client and the semantic sketch/feature models only. It has no OCCT or
  SQLite dependency; the worker stays the only owner of exact geometry and writes.
- Validation is the worker's. A rejected request is returned to the AI as a tool
  error with the worker's own code and message, and the model is left unchanged.
- Requests are handled one at a time.

## Tools in slice 1

All lengths are millimetres.

| Tool | Does |
|---|---|
| `new_part` | Starts an empty Part, replacing any open one |
| `open_project` | Opens a saved `.cadproj` Part |
| `sketch_rectangle` | Adds a sketch with one rectangle on XY, XZ or YZ |
| `extrude` | Extrudes a sketch as NewBody, Add or Cut and returns the measured result |
| `measure` | Exact volume, surface area, bounding box and solid count |
| `get_model` | Lists sketches and features with their ids and the saved state |
| `save_project` | Saves a `.cadproj`; the server keeps it open and locked |
| `close_project` | Closes the part and releases its edit lock so the desktop can open the file |

## Limits of this slice

- **Background only.** The server works on its own project and saves a file. It does
  not show or change what is open in a running desktop window. A project has one
  writer, so live control has to go through the running application; that is a later
  slice.
- **Saved files stay locked until closed.** The server's worker holds the project's
  edit lock from `new_part` or `open_project` until `close_project`, a replacing
  `new_part`/`open_project`, or the server exiting. Until then the desktop refuses the
  file with `ProjectLocked`. The first real client run on 7 December 2026 hit this:
  slice 1 had no `close_project`, so a saved plate could not be opened in the
  application while the client session was still running. The server's MCP
  `instructions` and the `save_project` description now tell the client to call
  `close_project` once it has finished with a saved file.
- **Small vocabulary.** Rectangles and extrudes only. No circles, dimensions,
  relations, fillets, holes, patterns, face or edge selection, undo, export,
  assemblies or drawings yet.
- **Shared recovery store.** By default the server's worker uses the same recovery
  store as a development desktop build, so a part that the AI built and did not save
  appears in the application's recovery list.
- **Not packaged.** The release package does not include the server.
- **Privacy.** The server sends nothing itself, but whatever a tool returns is read by
  the AI client and so goes to that client's provider. The application remains fully
  usable offline without it.

## Verification

`ctest --preset macos-debug -R '^mcp\.'` runs [tests/mcp/slice1.py](../../tests/mcp/slice1.py),
which starts the real server and worker on marked disposable roots and checks:

- the MCP handshake, tool list, `ping` and JSON-RPC errors;
- an 80 × 50 × 10 mm plate measures 40 000 mm³, and 36 000 mm³ after a 20 × 20 mm cut;
- invalid requests fail with a reason and leave the model identical;
- while one server holds the saved file a second server is refused with
  `ProjectLocked`, and opens it once the first calls `close_project`;
- the saved file reopens in a fresh server and worker and rebuilds the same solid.

Verified on the available Mac only. Windows and Linux are Blocked, not run. The test
speaks the protocol directly. Claude Code was connected once on 7 December 2026 and
built, measured and saved a 100 × 60 × 8 mm plate with a 30 × 20 mm cut (43 200 mm³);
that run predates `close_project`, which no real AI client has exercised yet.

`storage::recoveryRoot` accepts the disposable test-root prefix `cad-mcp-` for this
test, alongside the existing `cad-moduleN-` prefixes.

## Connecting a client

Claude Code, from the workspace root after building:

```sh
claude mcp add datumforge -- "$PWD/build/macos-debug/datumforge-mcp"
```

Any other MCP client that can launch a local stdio server takes the same executable
path as its command. `cad-worker` must sit beside the executable, as it does in the
build directory.

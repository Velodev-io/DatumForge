# SP-I — Suppress and Delete for modeling intents (CM5+ features)

5 December 2026. Requested by the user ("suppress/delete for the newer feature
types") after SP-H. Branch `review/sw-parity-i-20261205`, stacked on SP-H. Preserve
deferred 6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB baseline.
Commit and push verified scope on this review branch; no merge or force-push.

## Problem

The FeatureManager offered Suppress and Delete only for legacy features (through the
history panel). Features created by the current Extrude/Revolve/Hole/Fillet/...
commands are CM5+ modeling intents, and neither the intent format nor the rebuild
had a notion of suppression.

## Chosen storage

- An active intent stays exactly as before (`version: 1`, no new key), so existing
  files, fingerprints and replay are unchanged.
- A suppressed intent is the same definition with `version: 2` and
  `suppressed: true`. `ModelingIntent::parse` accepts version 2 only with
  `suppressed: true` and validates the rest as version 1; version 1 with a
  `suppressed` key is still rejected as an unknown key.
  `ModelingIntent::withSuppression` switches between the two forms.
- The compatibility manifest appends `;intent-suppression=1` to the CM9 manifest
  (reader rank 15). Rank 15 is required whenever current or retained history holds a
  suppressed intent; it is sticky like the earlier ranks. A file with suppressed
  intents but a lower manifest is refused on open (`IncompatibleSchema`), so an
  older reader never silently rebuilds a suppressed feature as active.
- No new command: Suppress, Unsuppress and Delete send the full intent list through
  the existing `SetModelSupports` transaction (undo/redo, recovery and save/reopen
  unchanged). Delete omits the intent; its profile sketch stays.

## Rebuild semantics

- A suppressed intent produces no geometry and records diagnostics status
  `Suppressed`. If it modifies an existing body, that body passes through unchanged
  as the intent's stage, so later features that only target the body still rebuild.
- Provenance for a suppressed intent has an empty kernel history and at most the one
  passed-through body; `validateModelingRecords` enforces that.
- Anything that needs the suppressed feature's own faces or new bodies fails, and the
  worker refuses the whole edit; the accepted revision is unchanged. The UI explains
  this ("Cannot suppress …") and redisplays the accepted part. SolidWorks would offer
  to suppress or delete the children as well; here the user does that explicitly
  (suppressing a parent together with its dependents is accepted).

## UI

FeatureManager rows for modeling intents get Suppress/Unsuppress (immediate) and
Delete… (with a SolidWorks-style confirmation). Suppressed rows are greyed. Edit
Feature is disabled for a suppressed intent, because accepting the editor would
rebuild it as active. Unsuppress it first. A change requested while the worker is
still busy, for example with background work started by selecting the row, is
applied once the worker settles instead of being dropped.

## Not done

No "suppress/delete with children" option, no rollback bar, and no Suppress for
derived curves, datums or sketches. (Suppress for those was added by SP-Q,
[sw-parity-support-suppression.md](sw-parity-support-suppression.md).)

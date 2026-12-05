# SP-K — Rollback bar

5 December 2026. This is the first item of stage 1 of the user's completion request ("close
everything … do everything one by one"): finish the open SolidWorks-parity items. Branch
`review/sw-parity-k-20261205` is stacked on SP-J. Preserve deferred 6.1b/6.4c/7.4c,
native worker ownership and the physical 8 GB baseline. Commit and push the verified scope;
no force-push.

## Behaviour

- A bar in the FeatureManager sits above the first rolled-back modeling feature, or at the
  end. Features below it are greyed and are not rebuilt. The graphics area, the accepted
  topology and selections all show the rolled-back part.
- **Rollback** on a feature row moves the bar above that feature.
- The bar's own menu has **Roll Forward** (one feature), **Roll to Previous** (the last
  position in this session) and **Roll to End**.
- Dragging the bar drops it between the rows under the pointer. Dropping below the last
  row rolls to the end.
- A new feature goes in just above the bar, and the bar stays below it.
  - Later features that built on the same body stage move onto the new feature's stage,
    so they rebuild on top of it when rolled forward. This is
    `features::insertIntent`.
  - Edit Feature is disabled for rolled-back features.
- A roll forward that would make a feature fail is refused by the worker. The "Rebuild
  error" message explains it and the bar stays where it was.

## Storage

- A rolled-back intent is intent version 2 with `rolled_back: true`. This extends SP-I's
  version 2, where each state flag must be `true` and at least one is present. Suppressed
  and rolled back can be combined.
- Rolled-back intents must form the end of the list. `validateModelingRecords` enforces
  this, and their provenance has no outputs and no history. The rebuild records
  diagnostics status `RolledBack`.
- The bar position is saved with the part, as in SolidWorks. A file holding a rolled-back
  intent requires reader rank 16 (`;rollback=1` after the SP-I manifest), and a lower
  manifest is refused on open.
- Moving the bar is an ordinary `SetModelSupports` transaction, so it supports undo/redo,
  recovery and save.

## Not done

- Sketches, datums and curves below the bar are not rolled back; only modeling intents are.
  (Closed by SP-R, [sw-parity-support-rollback.md](sw-parity-support-rollback.md).)
- Feature names are not stored. They are numbered in tree order, so a feature inserted
  above the bar takes the number for its position, and an unnamed feature below the bar
  is renumbered. SolidWorks keeps names in creation order. Storing names, which would also
  enable Rename for modeling features, is recorded as an open parity item. (Closed by
  SP-L, [sw-parity-feature-names.md](sw-parity-feature-names.md): names are now kept.)
- Roll to Previous remembers positions for the session only.
- There is no keyboard control of the bar.

# SP-L — Stored feature names and Rename

5 December 2026. Second item of stage 1 of the user's completion request ("close everything
… do everything one by one"). It closes SP-K's open item "Feature names are not stored".
Branch `review/sw-parity-l-20261205` is stacked on SP-K. Preserve deferred 6.1b/6.4c/7.4c,
native worker ownership and the physical 8 GB baseline. Commit and push the verified scope;
no force-push.

## Problem

Before this change, modeling features (CM5+ intents) had no stored name. The
FeatureManager numbered them in tree order, which caused two mismatches with SolidWorks:

- After an insert above the rollback bar, or a delete, an existing feature could be
  renumbered. SolidWorks names a feature once, when it is created.
- Modeling features and sketches had no Rename.

## Behaviour

- **Rename** is on the right-click menu of modeling features and sketches, and **F2**
  starts it on the selected row. The name is edited in place in the FeatureManager.
  - Enter accepts the new name and Esc cancels.
  - An empty name is refused. So is a name already used by another item in the part
    (case is ignored).
  - Legacy features keep their existing Rename in the history panel, and F2 opens it.
- Names stay fixed when other features change:
  - After an insert above the rollback bar, the new feature takes the next number (for
    example Cut-Extrude2). The rolled-back features keep their names.
  - After a delete, the remaining features keep their names (Cut-Extrude2 stays
    Cut-Extrude2).
- The PropertyManager's Feature name field is used for new and edited modeling features.
  When editing, the field shows the feature's current name.
- Undo and redo restore names, like any other `SetModelSupports` change.

## Storage

- A name is stored only when it differs from the tree-order name. A part whose features
  were all added at the end therefore stores nothing and keeps its earlier reader rank.
  `model::keepFeatureNames` applies this rule on every insert, delete, rename and
  PropertyManager commit. It never changes the name a feature shows.
- A named intent is intent version 2 with `name`, extending SP-I/SP-K's version 2. Its
  state may now be flags, a name, or both.
  - The name is 1–128 UTF-8 bytes, with no leading or trailing spaces.
  - A version 1 intent cannot carry `name`.
  - A stored intent name is always shown, even one equal to the feature's kind.
- A file holding a named intent requires reader rank 17 (`;feature-names=1` after SP-K's
  manifest), and a lower manifest is refused on open.
- Sketch names were already stored. Rename changes the sketch record's `name` through
  `SetModelSupports`, and modeling intents are not resent.

## Not done

- Slow double-click to rename. Rename uses F2 or the menu.
- Rename for datum planes and axes, derived curves and 3D sketches.
- Uniqueness is checked by the UI only. The worker accepts duplicate stored names.
- A feature made at the end takes the next free number among the current names
  (`nextFeatureName`). After the highest-numbered feature is deleted, its number is
  reused. SolidWorks keeps a per-part counter instead.

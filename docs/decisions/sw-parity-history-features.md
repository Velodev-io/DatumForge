# SP-P — Parent/child for history features

5 December 2026. Sixth item of stage 1 of the user's completion request ("close
everything … do everything one by one"). It closes SP-J's open item "parent/child for
legacy features". Branch `review/sw-parity-p-20261205` is stacked on SP-O. Preserve
deferred 6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB baseline.
Commit and push the verified scope; no force-push.

## Problem

History features (the Module 5 `features` list, still created for some commands) did
not behave like SolidWorks features in the FeatureManager. Suppress, Rename and Delete
on their rows opened the history panel, and a choice there had to be previewed and
accepted.

Suppressing a feature that others depend on gave a stale part. Unsuppress did not bring
back the parents a feature needs. Modeling features have done both since SP-J.

## Behaviour

The right-click menu of a history feature now matches a modeling feature's (SP-J):

- **Suppress** acts at once and suppresses every feature that depends on it.
- **Unsuppress** acts at once and also unsuppresses the suppressed features it depends
  on.
- **Unsuppress with Dependents** also unsuppresses its dependents.
- **Delete...** opens Confirm Delete, which lists the dependent features and offers
  "Delete child features" (checked when there are any).
  - With that option, the feature and its dependents are deleted.
  - Without it, the delete is refused before anything is sent, and a "Rebuild error"
    message says the part is unchanged.
- **Rename...** still opens the history panel. The history panel itself is unchanged:
  Reorder, Expression and its preview-and-acknowledge flow for stale results stay as
  they were.

Each change is one `CommitHistory` command, so Undo and Redo restore it.

## What a parent is

`evaluation::suppressFeatures` uses the history engine's own dependency graph
(`evaluation::Plan`). It is the same graph that Delete with cascade has always used.
A feature depends on:

- its `source` feature (for example, the seed of a pattern);
- the feature that created its target body;
- the previous feature that changed the same body.

Because of the last rule, the parents differ from SolidWorks in one way. In SolidWorks a
pattern's parents are its seed and the faces it uses. Here every change to a body
follows the previous change to it, as the history engine rebuilds them in a chain.
Unsuppressing a feature can therefore bring back an earlier feature on the same body
that it does not reference. Without that, the rebuild would fail.

## Not done

- `CommitHistory` accepts a stale result. A Suppress or Unsuppress that leaves a
  feature failing is applied with the part shown as needing a rebuild, and can be
  undone. Modeling features are refused instead. Following the graph above avoids this
  for Suppress, Unsuppress and Delete with children.
- The `evaluation::change` Suppress used by the history panel still changes only the
  selected feature; Module 5's contract depends on that.

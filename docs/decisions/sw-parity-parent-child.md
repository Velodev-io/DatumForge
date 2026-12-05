# SP-J — Parent/child handling for Suppress, Unsuppress and Delete

5 December 2026. Continues SP-I after the user's "continue"; it closes SP-I's first open
item, "suppress/delete with children". Branch `review/sw-parity-j-20261205` is stacked on SP-I.
Preserve deferred 6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB baseline.
Commit and push the verified scope on this review branch; no merge or force-push.

## Problem

After SP-I, suppressing or deleting a feature that a later feature needed was refused
outright. SolidWorks does three things instead:

- Suppress also suppresses the feature's children.
- Unsuppress also brings back the parents that the feature needs.
- Delete shows the dependent and absorbed items and offers "Delete child features" and
  "Delete absorbed features".

## What a child is

A later intent is a child of an earlier one when it uses either of these:

- faces, edges or vertices that the earlier intent generated or modified;
- the body the earlier intent created, if that intent created a new body.

The rules come from three facts about the current data:

- References record the stage they were picked on. A fillet's edges always name the target
  stage (the body's latest stage), even when the edge came from an older feature, so "names
  feature X" alone would make every fillet a child of the feature just before it.
- The accepted kernel provenance (`modeling.provenance[].history`) lists the tokens that
  each intent generated or modified. A reference to X whose token X did not produce
  resolves in the stage before X, because topology tokens are geometric signatures.
- A suppressed modifying intent passes its target body through (SP-I), so whole-body use
  of it still rebuilds.

A suppressed intent has no kernel history, so any use of its topology counts as a
dependency. As a result, Unsuppress may also restore a parent that was not strictly
needed. Needs that already exist in the accepted part, which did rebuild, are ignored,
so an intent that already works next to a suppressed parent is never swept up later.

## Edits

`src/features/IntentEdits` (UI-safe, no OCCT) holds the operations; the worker still
rebuilds every result and refuses any failure.

- **Suppress:** suppresses the intent and its children, transitively.
- **Unsuppress:** brings back the intent and the suppressed parents it needs.
- **Unsuppress with Dependents:** also restores the suppressed intents that use it.
- **Delete:** removes the intent.
  - Uses that do not need the deleted intent's own result move to the stage it modified:
    whole-body uses go to its target body, and unchanged topology goes to its target stage.
  - Chains of deleted stages are followed until a remaining stage is reached.
  - An intent is only moved when all of its uses can move. Otherwise it is a child.
  - With "Delete child features", children are removed too. Without it, the worker
    refuses the delete, and the message points to that option.
- **Delete absorbed features:** removes the profile sketches that no remaining intent uses,
  from the model's sketches, history and attachments. The support model then validates the
  result.

There is no new command or format. Everything goes through `SetModelSupports`, using SP-I's
suppression encoding, with unchanged undo/redo and persistence.

## Not done

- A rollback bar.
- Suppress for derived curves, datums and sketches. (Closed by SP-Q,
  [sw-parity-support-suppression.md](sw-parity-support-suppression.md).)
- Parent/child for legacy features, which are still handled by the history panel. (Closed by
  SP-P, [sw-parity-history-features.md](sw-parity-history-features.md).)
- A Parent/Child dialog that lists relations without editing.
- Keeping a child with dangling references, which SolidWorks allows with rebuild errors.
  Here the worker refuses instead.

# SP-M — Parent/Child Relationships dialog

5 December 2026. Third item of stage 1 of the user's completion request ("close
everything … do everything one by one"). It closes SP-J's open item "a Parent/Child dialog
that lists relations without editing". Branch `review/sw-parity-m-20261205` is stacked on
SP-L. Preserve deferred 6.1b/6.4c/7.4c, native worker ownership and the physical 8 GB
baseline. Commit and push the verified scope; no force-push.

## Behaviour

**Parent/Child...** is on the right-click menu of every FeatureManager row that is part of
the model's history:
- modeling and legacy features;
- sketches and 3D sketches;
- derived curves;
- datum planes and axes;
- the three principal planes.

It opens the read-only "Parent/Child Relationships" dialog. The dialog names the selected
item and lists its **Parents** and **Children** in FeatureManager order, with tree icons,
or "None" for an empty list.

## What a parent is

`model::parentChild` (UI-safe, `cad_support_model`) reads the stored definitions and the
accepted modeling provenance. It uses the same rules as SP-J's Suppress and Delete:

- Faces, edges and vertices: the parent is the feature that generated or last modified
  the referenced topology, found by walking back from the stage the reference names.
  Without provenance (for example, for a suppressed feature) the named stage is the parent.
- A whole body (the target of a modifying feature): the parent is the feature that
  created the body. A modifying feature passes the body through, so it is not a parent.
- Sketches, datums, curves and legacy features that are referenced directly are parents.
  Convert Entities sources belong to their sketch.
- A sketch with no support definition has the principal plane it lies on as its parent.
  Principal datum planes and axes are shown as that principal plane or axis.

Children are the nodes that have the selected item as a parent.

## Not done

- Rows are listed by name only. Selecting a row in the dialog does not select the feature.
- There is no relation to equations, mates or drawing views.

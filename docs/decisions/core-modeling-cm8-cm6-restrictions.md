# CM8-6-A — loft and sweep restrictions, exact full round and face fillet, Instances to Skip

12 December 2026. Status: implemented on branch `review/cm8-cm6-restrictions-20261212`.
Verification: [core-modeling-cm8-cm6-restrictions.md](../testing/core-modeling-cm8-cm6-restrictions.md).

## Context

The CM8 review left five documented restrictions: a sweep took at most one guide curve; a
loft took at most one guide curve; loft start/end constraints were limited to None and
Normal to profile, without a tangent length or direction vector; a loft took at most one
connector; and loft sections had to be single closed loops (no holes). In CM6, face fillets
and full-round fillets (CM-183, CM-184, CM-268) were Blocked under R1 (no verified exact
OCCT face-set blend), and feature patterns had no Instances to Skip (CM-265; sketch patterns
got it in CM2-B).

## Decisions

1. **Loft skinning with OCCT pieces, not ThruSections alone.** `BRepOffsetAPI_ThruSections`
   has no end tangents, guides or several correspondence points. A new skinner
   (`src/geometry/occt/LoftSkin.cpp`) makes the section curves compatible with
   `GeomFill_Profiler` (as ThruSections does), interpolates each pole row across the sections
   with `GeomAPI_Interpolate` over chord-length parameters, and loads the end tangents into the
   same interpolation. Guide curves replace the corner pole rows; each guide's difference from
   the interpolated row (zero on every section) is spread over the edge by its Greville
   fraction. Connectors split every section at the connector fractions and subdivide the
   longest edges so every span has the same edge count. The faces are sewn, capped and made
   a solid. ThruSections is still used when no end condition, guide or several connectors
   are asked for, so existing lofts keep their results.
2. **End constraints.** `NormalToSection` and `DirectionVector` (an edge, axis, sketch curve,
   face or plane, with Reverse) are supported, each with an optional tangent length
   (0.01–100, default 1). `TangentToFace` stays `UnsupportedOperation`: it needs the
   adjacent-face tangent field along a whole section, which the interpolation cannot take.
   A direction in the section plane is refused (`InvalidGeometry`). Centerline lofts keep
   `BRepOffsetAPI_MakePipeShell` and refuse end conditions, several guides and connectors.
3. **Sections with holes.** Each section's regions are lofted outer to outer and hole to
   hole (paired by offset from the section centre), the outer lofts fused and the hole lofts
   cut. Unequal hole counts, guides or connectors with several regions, and surface output
   with holes are refused.
4. **Sweeps with two or more guides.** Each station section is the profile mapped in its plane
   onto the guide pierce points: a similarity for two guides, an affine map for three, a
   least-squares affine map with a residual check for more (refused as
   `UnsupportedOperation` when the guides do not move the profile affinely). Stations are
   refined from 16 to 128 until every guide lies on the result within 1e-3 mm; otherwise the
   sweep is refused with the measured deviation. The profile must be normal to the path at
   its start. The contract already admitted up to 16 guides, so no format change.
5. **Exact full round instead of OCCT's edge fillet.** The Module-0 experiment
   (`cm6.blend_experiment`) showed that `BRepFilletAPI_MakeFillet` refuses the exact half-width
   radius (not done at R and at R(1 − 1e-12); it builds only at R(1 − 1e-9), leaving a
   sliver face). The production full round solves the circle tangent to the three planes in
   one cross-section and removes the two corner regions with one `BRepAlgoAPI_Cut`, keeping
   history. It is promoted for planar faces, one face per set, a center face whose edges with
   the sides are parallel straight lines, and planar end faces square to those edges. A
   curved center face, a width that changes along the rib, chains of faces and drafted end
   faces are refused (`UnsupportedOperation`) and stay R1.
6. **Face fillet of adjacent face sets.** A face fillet is the constant edge fillet of the
   common edges of the two face sets. Sets that share no edge (the general rolling-ball face
   blend) and hold lines (CM-268) stay R1; a face in both sets is `InvalidInput`.
7. **Instances to Skip for feature patterns.** Linear and circular feature patterns take an
   optional `skip` list of instance indices `"i/j"` (circular `"i/0"`), matching the instance
   identities the worker already derives (`instance/i/j/solid/n`), so kept instances keep
   their identities when others are skipped. The seed, duplicates, out-of-range indices and
   skipping every copy are refused.
8. **One new manifest, rank 26.** `;cm8-cm6-options=1` (reader rank 26, after CM9-A's rank 25)
   is required by a loft with `start_length`, `end_length`, `start_direction` or
   `end_direction`, or a pattern with `skip`. Projects without these keys keep their earlier
   manifest. Several guides, connectors and loft holes use keys and values the earlier
   contract already admitted, so they need no new rank.
9. **PropertyManager and graphics-area selection.** The Fillet PropertyManager enables Face
   fillet and Full round with face-set lists; a face clicked in the graphics area toggles the
   set last clicked, or else the first empty set, and leaves the other sets. The loft
   Start/End Constraints offer Direction vector with a reference, Reverse and a tangent
   length; a clicked edge, axis, curve or face names the direction. Linear and circular
   patterns list their instances to skip; a click on a face of a copied instance skips it.
   For that, the worker's topology names the pattern and instance of every copied face (the
   pattern records the instance on its history and the projection follows it through later
   modifications); the stored provenance drops this annotation, so the record contract is
   unchanged. A skipped instance has no geometry to click: it is resumed from the list.

## Rejected

- Promoting OCCT's edge fillet at R(1 − 1e-9) for full rounds: not exact, and it leaves a
  sliver face.
- Approximating guide-driven sweeps with a fixed station count: the deviation is measured
  and the sweep refused rather than silently approximated.
- A separate pick-to-instance table in the UI from face centres: the worker owns exact
  geometry and already knows each copied face's instance.

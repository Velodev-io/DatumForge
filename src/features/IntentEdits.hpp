#pragma once
#include <QCborArray>
#include <QStringList>
namespace cad::features {
// SolidWorks parent/child edits on the ordered CM5+ modeling intents of an accepted part.
// Semantic only: the worker still rebuilds the result and refuses the edit if anything fails.
//
// A later intent is a child of an earlier one when it uses faces, edges or vertices that the
// earlier intent generated or modified (from the accepted kernel `provenance`), or the body
// it created. Using a body or topology that the earlier intent left unchanged is not a
// dependency: Suppress passes the body through, and Delete moves those references to the
// deleted intent's own target stage. Without provenance for an intent (it is suppressed),
// any use of its topology counts as a dependency.
struct IntentEdit {
    QCborArray intents;
    QStringList added; // Children or parents changed along with the requested intents.
};
// Suppress `ids` and every intent that depends on them, transitively.
IntentEdit suppressIntents(const QCborArray &intents, const QCborArray &provenance,
                           const QStringList &ids);
// Unsuppress `ids` and the suppressed intents they need; with `dependents`, also the
// suppressed intents that depend on them (SolidWorks "Unsuppress with Dependents").
IntentEdit unsuppressIntents(const QCborArray &intents, const QCborArray &provenance,
                             const QStringList &ids, bool dependents = false);
// Remove `ids`. With `children`, also remove the intents that depend on them; otherwise
// `added` lists those children and the worker refuses the edit.
IntentEdit deleteIntents(const QCborArray &intents, const QCborArray &provenance,
                         const QStringList &ids, bool children);
// SolidWorks rollback bar: roll back `first` and every intent after it; empty rolls to the
// end. Returns the intents with only their rollback state changed.
QCborArray rollIntents(const QCborArray &intents, const QString &first);
// Adds a new intent just above the rollback bar (at the end when there is none). Later
// intents that used the new intent's target stage for the same body move onto the new
// intent's stage, so they rebuild on top of it when rolled forward.
QCborArray insertIntent(const QCborArray &intents, const QCborMap &intent);
// The first rolled-back intent id, or empty when the bar is at the end.
QString rollbackPosition(const QCborArray &intents);
// Sketch ids (from `sketchIds`) used by intents in `before` and by none in `after`: the
// SolidWorks "absorbed features" of a delete.
QStringList absorbedSketches(const QCborArray &before, const QCborArray &after,
                             const QStringList &sketchIds);
} // namespace cad::features

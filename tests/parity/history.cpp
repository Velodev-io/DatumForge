// SolidWorks-parity Phase A: one FeatureManager history across every Part node list.
#include "model/History.hpp"
#include "../core_modeling/ModelingFixture.hpp"
#include "../module4/Fixture.hpp"
#include "evaluation/Plan.hpp"
#include "support/check.hpp"
#include <QCoreApplication>
using namespace cad;
using sketch::fields;
namespace {
QStringList names(const std::vector<model::HistoryItem> &items) {
    QStringList result;
    for (auto &item : items)
        result.append(item.name);
    return result;
}
void legacyOrder() {
    fixture4::B1 b;
    sketch::Sketch unused;
    unused.name = "Sketch9";
    unused.rectangle({0, 0}, {.01, .01});
    // Storage keeps every sketch before every feature; the tree must not.
    auto record = fields({{"type", "Part"},
                          {"sketches", sketch::encode({b.outer, b.cut, unused})},
                          {"features", b.features()}});
    auto history = model::partHistory(record);
    CHECK(names(history) ==
          QStringList({"Base", "Cut", "Hole1", "Hole X", "Hole Y", "Hole XY", "Sketch9"}));
    // A stored name equal to its kind is an old placeholder, numbered like SolidWorks.
    CHECK(history[0].role == "Feature" && history[0].type == "Extrude");
    CHECK(history[0].children.size() == 1 && history[0].children[0].id == b.outer.id);
    CHECK(history[0].children[0].role == "Sketch");
    CHECK(history[1].children.size() == 1 && history[1].children[0].id == b.cut.id);
    CHECK(history[2].children.empty());
    CHECK(history.back().id == unused.id && history.back().children.empty());
}
void solidWorksNames() {
    fixture4::B1 b;
    auto parsed = features::parse(b.features());
    parsed[0].name = "Feature"; // Placeholder name from the generic constructor
    parsed[1].name = "Extrude"; // Bare kind stored by earlier editors
    parsed[3].name = "LinearPattern";
    parsed[3].suppressed = true;
    auto outer = b.outer, cut = b.cut;
    outer.name = "Sketch"; // sketch::Sketch default
    cut.name = "Sketch";
    auto history = model::partHistory(fields({{"type", "Part"},
                                              {"sketches", sketch::encode({outer, cut})},
                                              {"features", features::encode(parsed)}}));
    CHECK(history[0].name == "Boss-Extrude1");
    CHECK(history[0].children[0].name == "Sketch1");
    CHECK(history[1].name == "Cut-Extrude1");
    CHECK(history[1].children[0].name == "Sketch2");
    CHECK(history[3].name == "LPattern1" && history[3].suppressed);
    CHECK(model::defaultFeatureLabel("Revolve", "Cut") == "Cut-Revolve");
    CHECK(model::defaultFeatureLabel("CircularPattern", "Add") == "CirPattern");
}
void intentsShareHistory() {
    using namespace modeling_fixture;
    sketch::Sketch first, second, spare;
    first.name = "Sketch1";
    first.rectangle({0, 0}, {.05, .03});
    second.name = "Sketch2";
    second.rectangle({.01, .01}, {.02, .02});
    spare.name = "Sketch3";
    spare.rectangle({.03, .01}, {.04, .02});
    auto support = base({first, second, spare});
    auto boss = extrude(first.id);
    auto cut = extrude(second.id, "Cut", body(boss.value("id").toString()));
    auto record = fields({{"type", "Part"},
                          {"sketches", support.sketches},
                          {"features", QCborArray{}},
                          {"model_supports", support.map()},
                          {"modeling", fields({{"version", 1},
                                               {"intents", QCborArray{boss, cut}},
                                               {"provenance", QCborArray{}}})}});
    auto history = model::partHistory(record);
    CHECK(names(history) == QStringList({"Boss-Extrude1", "Cut-Extrude1", "Sketch3"}));
    CHECK(history[0].role == "Intent" && history[0].id == boss.value("id").toString());
    CHECK(history[1].operation == "Cut");
    CHECK(history[0].children.size() == 1 && history[0].children[0].id == first.id);
    CHECK(history[1].children.size() == 1 && history[1].children[0].id == second.id);
    CHECK(history[2].role == "Sketch");
}
void degradesSafely() {
    CHECK(model::partHistory(fields({{"type", "Assembly"}})).empty());
    auto broken =
        fields({{"type", "Part"},
                {"sketches", QCborArray{fields({{"id", "not-a-uuid"}, {"name", "Loose"}})}},
                {"features", QCborArray{}}});
    auto history = model::partHistory(broken);
    CHECK(history.size() == 1 && history[0].name == "Loose");
}
// SP-P: SolidWorks Suppress/Unsuppress for history features follows the history graph:
// sources, the body's owner and the previous change of the same body.
void historySuppression() {
    fixture4::B1 b;
    auto sketches = b.sketches();
    auto suppressedNames = [](const QCborArray &features) {
        QStringList out;
        for (auto &f : features::parse(features))
            if (f.suppressed)
                out.append(f.name);
        return out;
    };
    auto name = [&](const QStringList &ids) {
        QStringList out;
        for (auto &f : features::parse(b.features()))
            if (ids.contains(f.id))
                out.append(f.name);
        return out;
    };
    QStringList changed;
    auto off =
        evaluation::suppressFeatures(sketches, b.features(), b.hole.id, true, false, &changed);
    CHECK(suppressedNames(off) == QStringList({"Hole", "Hole X", "Hole Y", "Hole XY"}));
    CHECK(name(changed) == QStringList({"Hole", "Hole X", "Hole Y", "Hole XY"}));
    // Unsuppress restores the parents a feature needs, not its dependents.
    changed.clear();
    auto x = evaluation::suppressFeatures(sketches, off, b.x.id, false, false, &changed);
    CHECK(suppressedNames(x) == QStringList({"Hole Y", "Hole XY"}));
    CHECK(name(changed) == QStringList({"Hole", "Hole X"}));
    // With dependents, Hole XY (which follows Hole Y on the body) comes back too.
    auto y = evaluation::suppressFeatures(sketches, x, b.y.id, false, true);
    CHECK(suppressedNames(y).isEmpty());
    // Unsuppressing Hole XY alone needs Hole Y, the previous change of its body.
    auto xy = evaluation::suppressFeatures(sketches, off, b.xy.id, false);
    CHECK(suppressedNames(xy).isEmpty());
    // Nothing to change returns the same definitions; a missing feature is refused.
    CHECK(evaluation::suppressFeatures(sketches, b.features(), b.hole.id, false) == b.features());
    bool refused = false;
    try {
        evaluation::suppressFeatures(sketches, b.features(), newId(), true);
    } catch (const domain::Error &e) {
        refused = e.code == "ReferenceMissing";
    }
    CHECK(refused);
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        legacyOrder();
        solidWorksNames();
        intentsShareHistory();
        degradesSafely();
        historySuppression();
    });
}

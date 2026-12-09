// CM5.e.3: upstream and failure mutations on the actual course models, through the project
// store. Every accepted mutation is checked against a closed form or the kernel-free oracle
// of CourseT5.hpp; every refused one must leave the accepted state and revision unchanged.
// The course sketches are seeded (see CM5.e.2); a dimension edit rebuilds the course sketch
// with the changed dimension and keeps every identity.
#include "CourseT5.hpp"
#include "CourseT6.hpp"
#include "ModelingFixture.hpp"
#include "geometry/occt/ModelingFeatures.hpp"
#include "geometry/occt/SupportReferences.hpp"
#include "persistence/ProjectStore.hpp"
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepGProp.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <algorithm>
#include <functional>
#include <gp_Pln.hxx>
#include <iomanip>
using namespace cad;
using namespace modeling_fixture;
using support_fixture::error;
using support_fixture::ref;
namespace {
constexpr double pi = course_t5::pi, mm = 1e-3;
using course_t5::rad;

void mark(QTemporaryDir &root) {
    CHECK(root.isValid());
    QFile f(root.filePath(".cad-test-root"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("disposable\n");
}
// One disposable project holding one Part document.
struct Project {
    QTemporaryDir root{QDir::tempPath() + "/cad-module5-cm5-mutations-XXXXXX"},
        files{QDir::tempPath() + "/cad-module5-cm5-mutations-saved-XXXXXX"};
    std::unique_ptr<storage::ProjectStore> store;
    QString project = newId(), document = newId();
    int saves = 0;
    explicit Project(QString name) {
        mark(root);
        mark(files);
        store = std::make_unique<storage::ProjectStore>(root.path());
        store->create(project);
        store->execute(command("CreateDocument", fields({{"id", document},
                                                         {"properties_entity", newId()},
                                                         {"type", "Part"},
                                                         {"name", name},
                                                         {"units", "mm"}})));
    }
    wire::Envelope command(QString name, QCborMap payload = QCborMap{}) {
        wire::Envelope e;
        e.command = name;
        e.payload = payload;
        e.context.project = project;
        e.context.document = document;
        e.revision = store->revision();
        return e;
    }
    QCborMap payload(model::SupportDefinition d, const QCborArray &intents) {
        d.document = document;
        return fields({{"model", d.map()}, {"intents", intents}});
    }
    // Accepts the model, then requires what Accept promises: one new revision, the saved
    // intents, and stored provenance equal to a fresh exact replay.
    void accept(model::SupportDefinition d, const QCborArray &intents) {
        d.document = document;
        auto revision = store->revision();
        store->execute(command("SetModelSupports", payload(d, intents)));
        CHECK(store->revision() == revision + 1);
        auto modeling = store->featureState(document).value("modeling").toMap();
        CHECK(modeling.value("intents").toArray() == intents);
        auto replay = geometry::evaluateModeling(d, intents);
        CHECK(QCborValue(modeling.value("provenance").toArray()).toCbor() ==
              QCborValue(replay.modelingProvenance).toCbor());
    }
    // Accepts an edit whose references follow an upstream change: what is stored is the
    // model with the followed tokens, so the replay uses the stored model and intents.
    void acceptFollowing(model::SupportDefinition d, const QCborArray &intents) {
        d.document = document;
        auto revision = store->revision();
        store->execute(command("SetModelSupports", payload(d, intents)));
        CHECK(store->revision() == revision + 1);
        auto state = store->featureState(document);
        auto modeling = state.value("modeling").toMap();
        auto stored = model::SupportDefinition::parse(state.value("supports").toMap());
        auto replay = geometry::evaluateModeling(stored, modeling.value("intents").toArray());
        CHECK(QCborValue(modeling.value("provenance").toArray()).toCbor() ==
              QCborValue(replay.modelingProvenance).toCbor());
        for (auto value : state.value("support_evolution").toArray())
            CHECK(value.toMap().value("state") != "Followed");
    }
    // A refused edit: the expected error, and the accepted state and revision untouched.
    void refused(QString code, model::SupportDefinition d, const QCborArray &intents) {
        auto state = store->featureState(document);
        auto revision = store->revision();
        auto before = volume();
        QString actual, message;
        try {
            // Building the payload validates the support graph, as the editor does.
            store->execute(command("SetModelSupports", payload(d, intents)));
        } catch (const domain::Error &e) {
            actual = e.code;
            message = QString::fromUtf8(e.what());
        }
        std::cout << "    refused: " << actual.toStdString() << " (" << message.toStdString()
                  << ")\n";
        if (actual != code)
            throw std::runtime_error("Expected " + code.toStdString() + ", got " +
                                     actual.toStdString() + ": " + message.toStdString());
        CHECK(store->featureState(document) == state && store->revision() == revision);
        near(volume(), before, before * 1e-12);
    }
    kernel::Part part() {
        return store->evaluatePart(document);
    }
    QCborMap measure() {
        auto p = part();
        CHECK(p.bodies.size() == 1);
        return p.measure(0);
    }
    double volume() { // mm^3
        return measure().value("volume_m3").toDouble() * 1e9;
    }
    // Undo returns the state before the last accepted edit, redo the state after it.
    void undoRedo(const QCborMap &before, double volumeBefore) {
        auto after = store->featureState(document);
        auto volumeAfter = volume();
        store->execute(command("Undo"));
        CHECK(store->featureState(document) == before);
        // `volumeBefore` is the oracle's value, which the engine met to 1e-7 or better.
        near(volume(), volumeBefore, volumeBefore * 1e-7);
        store->execute(command("Redo"));
        CHECK(store->featureState(document) == after);
        near(volume(), volumeAfter, volumeAfter * 1e-12);
    }
    // The accepted model comes back unchanged from the recovery copy (what a restarted
    // worker reads) and from a saved file.
    void restored() {
        auto state = store->featureState(document);
        auto expected = volume();
        store->close();
        store->recover(project);
        CHECK(store->featureState(document) == state);
        near(volume(), expected, expected * 1e-12);
        auto path = files.filePath(QString("saved-%1.cadproj").arg(++saves));
        store->save(command("SaveProject"), path);
        store->close();
        store->open(path, "Saved");
        CHECK(store->featureState(document) == state);
        near(volume(), expected, expected * 1e-12);
    }
};
void bounds(const QCborMap &m, sketch::Vec3 low, sketch::Vec3 high, double tolerance = 1e-9) {
    for (int i = 0; i < 3; ++i) {
        near(m.value("minimum_m").toArray()[i].toDouble(), low[i] * mm, tolerance);
        near(m.value("maximum_m").toArray()[i].toDouble(), high[i] * mm, tolerance);
    }
}
// A dimension edit: the course sketch rebuilt with the changed dimension takes every
// identity of the original, so features keep naming the same sketch and curves.
sketch::Sketch redimension(const sketch::Sketch &original, sketch::Sketch rebuilt) {
    CHECK(original.entities.size() == rebuilt.entities.size());
    CHECK(rebuilt.constraints.empty() && rebuilt.groups.empty());
    QMap<QString, QString> ids;
    for (size_t i = 0; i < rebuilt.entities.size(); ++i) {
        CHECK(original.entities[i].kind == rebuilt.entities[i].kind);
        ids.insert(rebuilt.entities[i].id, original.entities[i].id);
    }
    for (auto &e : rebuilt.entities) {
        e.id = ids.value(e.id);
        if (!e.a.isEmpty())
            e.a = ids.value(e.a);
        if (!e.b.isEmpty())
            e.b = ids.value(e.b);
    }
    rebuilt.id = original.id;
    rebuilt.name = original.name;
    return rebuilt;
}
QCborMap use(QString entity, double from = 0, double to = 1, bool reverse = false) {
    return fields({{"entity", entity}, {"from", from}, {"to", to}, {"reverse", reverse}});
}
QCborMap regions(QString sketch, QCborArray loops) {
    return fields({{"sketch", sketch},
                   {"mode", "SelectedRegions"},
                   {"regions", QCborArray{QCborValue(loops)}}});
}
QCborMap midplane(double depth) {
    auto d = blind(depth);
    d.insert(QStringLiteral("mode"), "Midplane");
    return d;
}
QCborMap upTo(const domain::GeometryReference &reference, double draft = 0) {
    return fields({{"mode", "UpToSurface"},
                   {"reference", reference.map()},
                   {"draft", blind(.01, draft).value("draft")}});
}
model::Datum principalPlane(QString plane) {
    model::Datum d;
    d.mode = "Principal";
    d.parameters = fields({{"plane", plane}});
    return d;
}
model::Datum offsetPlane(const domain::GeometryReference &from, double distance) {
    model::Datum d;
    d.mode = "Offset";
    d.references = {from};
    d.parameters = fields({{"distance", distance}, {"count", 1}});
    return d;
}
// The planar face of `shape` that `accept` picks, as a typed reference to `stage`.
domain::GeometryReference planarFace(const TopoDS_Shape &shape, QString stage,
                                     std::function<bool(gp_Pnt centre, gp_Dir normal)> accept) {
    auto r = ref(stage, "Face");
    int found = 0;
    for (TopExp_Explorer f(shape, TopAbs_FACE); f.More(); f.Next()) {
        BRepAdaptor_Surface surface(TopoDS::Face(f.Current()));
        if (surface.GetType() != GeomAbs_Plane)
            continue;
        GProp_GProps g;
        BRepGProp::SurfaceProperties(f.Current(), g);
        if (accept(g.CentreOfMass(), surface.Plane().Axis().Direction())) {
            r.topology = geometry::supportToken(f.Current());
            ++found;
        }
    }
    CHECK(found == 1);
    return r;
}
// First moment of a polygonal course section about the x axis (mm^3) and its area (mm^2).
struct Section {
    double area = 0, momentX = 0, momentY = 0;
};
Section section(const course_t5::Profile &p) {
    Section s;
    for (auto &e : p.outer) {
        CHECK(!e.arc);
        double c = e.a.x * e.b.y - e.b.x * e.a.y;
        s.area += c / 2;
        s.momentX += (e.a.y + e.b.y) * c / 6;
        s.momentY += (e.a.x + e.b.x) * c / 6;
    }
    return s;
}

// Area (mm^2) and first moment about the y axis (mm^3) of a course profile with arcs, by
// Green's theorem in closed form over each element; holes run clockwise and subtract.
struct Moments {
    double area = 0, aboutY = 0;
};
Moments moments(const course_t5::Profile &p) {
    Moments m;
    auto add = [&](const course_t5::Element &e) {
        if (!e.arc) {
            m.area += (e.a.x + e.b.x) / 2 * (e.b.y - e.a.y);
            m.aboutY += (e.a.x * e.a.x + e.a.x * e.b.x + e.b.x * e.b.x) / 6 * (e.b.y - e.a.y);
            return;
        }
        // x = cx + r cos t and dy = r cos t dt along the arc.
        auto area = [&](double t) {
            return e.r * (e.c.x * std::sin(t) + e.r * (t / 2 + std::sin(2 * t) / 4));
        };
        auto moment = [&](double t) {
            double sine = std::sin(t);
            return e.r / 2 *
                   (e.c.x * e.c.x * sine + e.c.x * e.r * (t + sine * std::cos(t)) +
                    e.r * e.r * (sine - sine * sine * sine / 3));
        };
        m.area += area(e.t0 + e.sweep) - area(e.t0);
        m.aboutY += moment(e.t0 + e.sweep) - moment(e.t0);
    };
    for (auto &e : p.outer)
        add(e);
    for (auto &hole : p.holes)
        for (auto &e : hole)
            add(e);
    return m;
}
// Distance (mm) from a point to the nearest boundary element of a loop.
double clearance(const course_t5::Loop &loop, double x, double y) {
    double best = 1e9;
    for (auto &e : loop) {
        if (!e.arc) {
            double vx = e.b.x - e.a.x, vy = e.b.y - e.a.y;
            double f =
                std::clamp(((x - e.a.x) * vx + (y - e.a.y) * vy) / (vx * vx + vy * vy), 0., 1.);
            best = std::min(best, std::hypot(x - e.a.x - f * vx, y - e.a.y - f * vy));
        } else if (course_t5::along(e, std::atan2(y - e.c.y, x - e.c.x)) >= 0)
            best = std::min(best, std::abs(std::hypot(x - e.c.x, y - e.c.y) - e.r));
        else
            for (auto end : {e.start(), e.end()})
                best = std::min(best, std::hypot(x - end.x, y - end.y));
    }
    return best;
}
// T5 Tutorial 3 with a 5 mm inward wall. The hook rings (9 wide) fill solid; what stays
// open is a core in the 15 thick bridge. Its boundary, from the course dimensions, with
// `half` the half distance between the hook centres:
//  - the bottom line and the bridge's top line moved in 5: y = -13 and y = -8, the latter
//    as far as the R6 fillets' tangent points at x = +-fx;
//  - each R6 fillet moved in 5: R11 about (+-fx, 3);
//  - each R9 bore moved in 5: R14 about (+-half, 0), which meets y = -13 at half - sqrt(27).
// The R11 and R14 arcs cross at (xs, ys). Area in mm^2.
double bridgeCore(double half) {
    const double fx = half - std::sqrt(24. * 24 - 3 * 3);
    const double dx = half - fx, dy = -3, d = std::hypot(dx, dy);
    const double a = (11. * 11 - 14 * 14 + d * d) / (2 * d), h = std::sqrt(11. * 11 - a * a);
    // The lower of the two crossings: from the point `a` along the line of centres, `h`
    // to the side where y falls.
    const double xs = fx + a * dx / d + h * dy / d;
    const double xe = half - std::sqrt(14. * 14 - 13 * 13);
    auto segment = [](double r, double from, double to) { // integral of sqrt(r^2 - u^2)
        auto f = [r](double u) {
            return u / 2 * std::sqrt(r * r - u * u) + r * r / 2 * std::asin(u / r);
        };
        return f(to) - f(from);
    };
    return 2 * (5 * fx + (16 * (xs - fx) - segment(11, 0, xs - fx)) +
                (13 * (xe - xs) - segment(14, xs - half, xe - half)));
}

// T6 Tutorial 1, features 1-4: one sketch feeds two features.
void sharedSketchAndBodyStages() {
    std::cout << "T6 Tutorial 1: shared sketch dimensions and body stages\n";
    Project p("T6 Tutorial 1");
    auto t = course_t6::tutorial1();
    auto contour = regions(
        t.s3.id, QCborArray{QCborValue(QCborArray{use(t.bottom), use(t.rightSide),
                                                  use(t.outer, .5, 1, true), use(t.leftSide)})});
    auto ring = regions(t.s3.id,
                        QCborArray{QCborArray{use(t.outer)}, QCborArray{use(t.inner, 0, 1, true)}});
    auto f1 = extrude(t.s1.id);
    f1.insert(QStringLiteral("direction1"), midplane(70 * mm));
    auto f1id = f1.value("id").toString();
    auto f2 = extrude(t.s2.id, "Add", body(f1id));
    f2.insert(QStringLiteral("direction1"), midplane(62 * mm));
    auto f2id = f2.value("id").toString();
    auto f3 = extrude(t.s3.id, "Add", body(f2id, f1id));
    f3.insert(QStringLiteral("profile"), contour);
    f3.insert(QStringLiteral("direction1"), midplane(18 * mm));
    auto f3id = f3.value("id").toString();
    auto f4 = extrude(t.s3.id, "Add", body(f3id, f1id));
    f4.insert(QStringLiteral("profile"), ring);
    f4.insert(QStringLiteral("direction1"), blind(12 * mm));
    f4.insert(QStringLiteral("direction2"), blind(34 * mm));
    QCborArray course{f1, f2, f3, f4};
    p.accept(base({t.s1, t.s2, t.s3}), course);
    near(p.volume(), t.volume(4), t.volume(4) * 1e-9);
    bounds(p.measure(), {-35, -28, -28}, {35, 135, 28});
    auto accepted = p.store->featureState(p.document);

    // Sketch dimensions. Sketch 3's 110 becomes 125 and its diameter 25 becomes 30: the
    // bottom contour (feature 3) and the ring (feature 4) both follow the one edit, and the
    // depths 18, 12 and 34 stay as accepted.
    auto edited = course_t6::tutorial1(125, 15);
    auto s3 = redimension(t.s3, edited.s3);
    p.accept(base({t.s1, t.s2, s3}), course);
    std::cout << std::setprecision(12) << "  110 -> 125 and diameter 25 -> 30: closed form "
              << edited.volume(4) << " mm^3, engine " << p.volume() << " mm^3\n";
    near(p.volume(), edited.volume(4), edited.volume(4) * 1e-9);
    bounds(p.measure(), {-35, -28, -28}, {35, 150, 28});
    CHECK(std::abs(edited.volume(4) - t.volume(4)) > 1000);
    p.undoRedo(accepted, t.volume(4));
    p.restored();
    auto afterEdit = p.store->featureState(p.document);

    // Body stage. The ring's two directions become two features: the second one adds to
    // the stage the first produced, and the solid is the same.
    auto towards = f4, away = extrude(t.s3.id, "Add", body(f4.value("id").toString(), f1id));
    towards.insert(QStringLiteral("direction2"), QCborValue(nullptr));
    away.insert(QStringLiteral("profile"), ring);
    away.insert(QStringLiteral("direction1"), blind(34 * mm));
    away.insert(QStringLiteral("reverse"), true);
    auto model = base({t.s1, t.s2, s3});
    p.accept(model, QCborArray{f1, f2, f3, towards, away});
    near(p.volume(), edited.volume(4), edited.volume(4) * 1e-9);
    p.undoRedo(afterEdit, edited.volume(4));
    auto split = p.store->featureState(p.document);
    // With the 12 mm feature deleted, the 34 mm feature still names its stage: refused.
    // Retargeted to the stage of feature 3 it is accepted, and the 12 mm of ring is gone.
    p.refused("ReferenceMissing", model, QCborArray{f1, f2, f3, away});
    auto retargeted = away;
    retargeted.insert(QStringLiteral("target"), body(f3id, f1id));
    p.accept(model, QCborArray{f1, f2, f3, retargeted});
    const double without = edited.volume(3) + 34 * edited.a4;
    std::cout << "  ring 34 mm on the stage of feature 3: closed form " << without
              << " mm^3, engine " << p.volume() << " mm^3\n";
    near(p.volume(), without, without * 1e-9);
    p.undoRedo(split, edited.volume(4));
    p.restored();

    // Wrong target. A feature must name the stage that currently holds its body. The stage
    // of feature 2 is stale once feature 3 has modified the body.
    std::cout << "  wrong targets\n";
    auto stale = away;
    stale.insert(QStringLiteral("target"), body(f2id, f1id));
    p.refused("ReferenceMissing", model, QCborArray{f1, f2, f3, stale});
    // A body the stage never held.
    auto unknown = away;
    unknown.insert(QStringLiteral("target"), body(f3id, newId()));
    p.refused("ReferenceMissing", model, QCborArray{f1, f2, f3, unknown});
    // A stage that comes later: feature 3 naming the ring's stage.
    auto later = f3;
    later.insert(QStringLiteral("target"), body(retargeted.value("id").toString(), f1id));
    p.refused("DependencyCycle", model, QCborArray{f1, f2, later, retargeted});

    // Invalid solids. Feature 3 moved before feature 2 does not touch the base (feature 2
    // joins them), so the part would be two bodies.
    std::cout << "  invalid solids\n";
    auto early = f3, web = f2, last = retargeted;
    early.insert(QStringLiteral("target"), body(f1id));
    web.insert(QStringLiteral("target"), body(f3id, f1id));
    last.insert(QStringLiteral("target"), body(f2id, f1id));
    p.refused("InvalidGeometry", model, QCborArray{f1, early, web, last});
    // The diameter 25 circle grown to the diameter 50 circle leaves no ring to extrude.
    auto none = redimension(t.s3, course_t6::tutorial1(125, 25).s3);
    p.refused("InvalidGeometry", base({t.s1, t.s2, none}), QCborArray{f1, f2, f3, retargeted});
    // The 110 lowered to 50 drops the R25 circle through the bottom line, 40 above the
    // origin: the bottom contour's loop crosses itself.
    auto low = redimension(t.s3, course_t6::tutorial1(50, 15).s3);
    p.refused("InvalidGeometry", base({t.s1, t.s2, low}), QCborArray{f1, f2, f3, retargeted});
    p.restored();
}

// T6 Tutorial 2: the open-line cut is sketched on the base's right planar face. The sketch
// is attached to that face of the modeling feature, so the face is its support.
void faceSupportedCut() {
    std::cout << "T6 Tutorial 2: the cut sketch on the base's right face\n";
    Project p("T6 Tutorial 2");
    auto t = course_t6::tutorial2();
    auto f1 = extrude(t.base.id);
    f1.insert(QStringLiteral("direction1"), midplane(100 * mm));
    auto f1id = f1.value("id").toString();
    auto rightFace = [&](const kernel::Part &part, QString stage, double x) {
        return planarFace(part.stages.value(stage), stage, [x](gp_Pnt c, gp_Dir n) {
            return std::abs(c.X() - x) < 1e-6 && std::abs(n.X()) > 1 - 1e-9 && c.Z() > -1;
        });
    };
    auto built = geometry::evaluateModeling(base({t.base}), QCborArray{f1});
    auto face = rightFace(built.part, f1id, 20);
    // The face's own frame: its origin is the lower end of the face at z = -50, u runs up
    // the face and v along the part. The course line keeps its place on the face: from 30
    // below the top at the face's z = +50 end to 30 along the top edge.
    geometry::SupportReferences scene;
    scene.stages = built.part.stages;
    scene.history = built.part.history;
    auto frame = scene.plane(face);
    support_fixture::vector(frame.origin, {20 * mm, 10 * mm, -50 * mm});
    auto line = t.cut;
    for (auto &e : line.entities)
        if (e.kind == "Point")
            e.point = frame.local(t.cut.frame.world(e.point));
    line.frame = {};
    model::Attachment attachment;
    attachment.sketch = line.id;
    attachment.reference = face;
    // `earlier` are sketches of features that come before the cut sketch in the history.
    auto model = [&](const sketch::Sketch &section, const domain::GeometryReference &support,
                     std::vector<sketch::Sketch> earlier = {}) {
        std::vector<sketch::Sketch> sketches{section};
        for (auto &s : earlier)
            sketches.push_back(s);
        sketches.push_back(line);
        auto d = base(sketches);
        auto a = attachment;
        a.reference = support;
        d.attachments = {a};
        return d;
    };
    auto cut = extrude(line.id, "Cut", body(f1id));
    QCborArray uses;
    for (auto &e : line.entities)
        if (e.kind == "Line")
            uses.append(use(e.id));
    CHECK(uses.size() == 1);
    cut.insert(QStringLiteral("profile"),
               fields({{"sketch", line.id},
                       {"mode", "OpenChains"},
                       {"regions", QCborArray{QCborValue(QCborArray{QCborValue(uses)})}}}));
    auto through = fields({{"mode", "ThroughAll"}, {"draft", blind().value("draft")}});
    cut.insert(QStringLiteral("direction1"), through);
    // The attached frame's normal points out of the part, as the literal one did.
    cut.insert(QStringLiteral("reverse"), true);
    cut.insert(QStringLiteral("flip_side"), false);
    QCborArray course{f1, cut};
    p.accept(model(t.base, face), course);
    near(p.volume(), t.whole - t.corner, t.whole * 1e-9);
    auto accepted = p.store->featureState(p.document);

    // Invalid solid. The flipped side with Through All one way would leave two bodies.
    auto flipped = cut;
    flipped.insert(QStringLiteral("flip_side"), true);
    p.refused("InvalidGeometry", model(t.base, face), QCborArray{f1, flipped});
    // Wrong target. The line shortened to end inside the face no longer crosses the part.
    auto shortLine = line;
    for (auto &e : shortLine.entities)
        if (e.kind == "Point" && e.point.x > 40 * mm)
            e.point = {35 * mm, 85 * mm};
    {
        std::vector<sketch::Sketch> sketches{t.base, shortLine};
        auto d = base(sketches);
        d.attachments = {attachment};
        p.refused("ReferenceMissing", d, course);
    }
    // A feature edit that moves the face under the attached sketch (the base 100 -> 120
    // long). The support follows the face, but the line keeps its place on the face's own
    // frame, whose origin moved to z = -60: its upper end no longer reaches the part's end,
    // so the open cut is refused and the accepted model stays.
    auto longer = f1;
    longer.insert(QStringLiteral("direction1"), midplane(120 * mm));
    std::cout << "  base 100 -> 120 under the attached sketch\n";
    p.refused("ReferenceMissing", model(t.base, face), QCborArray{longer, cut});
    {
        // The same edit with the cut sketch on its own frame, as cm5.course_t6 builds it.
        // The line has no relation to the face's edges, so its lower end now lies inside
        // the longer face and the open cut no longer crosses the part.
        Project q("T6 Tutorial 2, unattached cut");
        auto unattached = extrude(t.cut.id, "Cut", body(f1id));
        QCborArray own;
        for (auto &e : t.cut.entities)
            if (e.kind == "Line")
                own.append(use(e.id));
        unattached.insert(
            QStringLiteral("profile"),
            fields({{"sketch", t.cut.id},
                    {"mode", "OpenChains"},
                    {"regions", QCborArray{QCborValue(QCborArray{QCborValue(own)})}}}));
        unattached.insert(QStringLiteral("direction1"), through);
        unattached.insert(QStringLiteral("reverse"), true);
        unattached.insert(QStringLiteral("flip_side"), false);
        q.accept(base({t.base, t.cut}), QCborArray{f1, unattached});
        near(q.volume(), t.whole - t.corner, t.whole * 1e-9);
        std::cout << "  base 100 -> 120 with the line left in place\n";
        q.refused("ReferenceMissing", base({t.base, t.cut}), QCborArray{longer, unattached});
    }

    // Sketch dimension and support. The 40 wide upright becomes 50 wide: the right face
    // moves from x = 20 to x = 25, so its token changes. The base keeps its topology, so
    // the support follows the moved face. Inspecting it is not an edit: it reports the
    // face it follows to and still offers every face for an explicit choice.
    auto wide = course_t6::tutorial2(50);
    auto section = redimension(t.base, wide.base);
    std::cout << "  upright 40 -> 50: the supporting face moves and the support follows it\n";
    auto pending = model(section, face);
    pending.document = p.document;
    auto inspection = p.store->supportReferenceCandidates(p.document, pending.map(), line.id, 0);
    CHECK(inspection.value("state") == "Followed");
    CHECK(inspection.value("candidates").toArray().size() == 1);
    CHECK(inspection.value("replacements").toArray().size() > 1);
    CHECK(p.store->featureState(p.document) == accepted);
    QCborMap chosen;
    for (auto value : inspection.value("descriptions").toArray()) {
        auto m = value.toMap();
        auto c = m.value("center_si").toArray();
        if (m.value("geometry_type") == "Plane" && std::abs(c[0].toDouble() - 25 * mm) < 1e-9 &&
            std::abs(c[1].toDouble() - 35 * mm) < 1e-9)
            chosen = m.value("reference").toMap();
    }
    CHECK(!chosen.empty());
    CHECK(inspection.value("candidates").toArray()[0] == chosen.value("topology"));
    auto repair = fields({{"model", pending.map()},
                          {"owner", line.id},
                          {"slot", 0},
                          {"replacement", chosen},
                          {"fingerprint", inspection.value("fingerprint")}});
    auto revision = p.store->revision();
    auto staleRepair = repair;
    staleRepair.insert(QStringLiteral("fingerprint"), QByteArray("stale"));
    error("StaleRevision",
          [&] { p.store->execute(p.command("ResolveSupportReference", staleRepair)); });
    auto forged = repair;
    forged.insert(QStringLiteral("replacement"), face.map());
    error("InvalidInput", [&] { p.store->execute(p.command("ResolveSupportReference", forged)); });
    CHECK(p.store->revision() == revision && p.store->featureState(p.document) == accepted);
    // The explicit repair names the moved face. The sketch follows it and the cut now
    // crosses the 50 wide upright; Through All and the side stay as accepted.
    p.store->execute(p.command("ResolveSupportReference", repair));
    CHECK(p.store->revision() == revision + 1);
    std::cout << "  repaired: closed form " << wide.whole - wide.corner << " mm^3, engine "
              << p.volume() << " mm^3\n";
    near(p.volume(), wide.whole - wide.corner, wide.whole * 1e-9);
    CHECK(p.store->featureState(p.document).value("modeling").toMap().value("intents").toArray() ==
          course);
    bounds(p.measure(), {-35, 0, -50}, {35, 60, 50});
    p.undoRedo(accepted, t.whole - t.corner);
    p.restored();
    auto repaired = p.store->featureState(p.document);
    auto movedFace = domain::GeometryReference::parse(chosen);
    // The same edit by following: back to the 40 wide upright, then the 50 wide section
    // with the support still naming the face of the 40 wide base. Accept stores the face
    // it followed to, which is the face chosen explicitly above.
    p.accept(model(t.base, face), course);
    near(p.volume(), t.whole - t.corner, t.whole * 1e-9);
    auto narrow = p.store->featureState(p.document);
    p.acceptFollowing(model(section, face), course);
    std::cout << "  followed: closed form " << wide.whole - wide.corner << " mm^3, engine "
              << p.volume() << " mm^3\n";
    near(p.volume(), wide.whole - wide.corner, wide.whole * 1e-9);
    auto followedModel = model::SupportDefinition::parse(
        p.store->featureState(p.document).value("supports").toMap());
    CHECK(followedModel.attachments.size() == 1 &&
          followedModel.attachments[0].reference.map() == movedFace.map());
    CHECK(p.store->featureState(p.document).value("supports") == repaired.value("supports"));
    bounds(p.measure(), {-35, 0, -50}, {35, 60, 50});
    p.undoRedo(narrow, t.whole - t.corner);
    p.restored();

    // Split topology. A 10 wide groove through the right face comes before the cut, and
    // the sketch is supported by the face as the groove left it: two faces. The choice is
    // not made for the user.
    sketch::Sketch notch;
    notch.name = "Groove";
    notch.frame = {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}};
    notch.rectangle({20 * mm, -5 * mm}, {30 * mm, 5 * mm});
    auto groove = extrude(notch.id, "Cut", body(f1id));
    groove.insert(QStringLiteral("direction1"), through);
    groove.insert(QStringLiteral("direction2"), through);
    auto grooveId = groove.value("id").toString();
    auto after = cut;
    after.insert(QStringLiteral("target"), body(grooveId, f1id));
    QCborArray grooved{f1, groove, after};
    auto onGroove = movedFace;
    onGroove.object = grooveId;
    std::cout << "  a groove splits the supporting face\n";
    p.refused("ReferenceAmbiguous", model(section, onGroove, {notch}), grooved);
    // The groove is accepted while the sketch stays on the face of feature 1.
    p.accept(model(section, movedFace, {notch}), grooved);
    // The groove is 10 long (z) and takes x from 20: 5 of the upright over its 50 height,
    // and of the flange below it 10 up to y = 5, then out to the 45-degree edge x = 35 - y,
    // which is the 10 x 10 square less a 5 x 5 half square.
    const double grooveVolume = 10 * (5 * 50 + (10 * 10 - 5 * 5 / 2.));
    std::cout << "  with the groove: closed form " << wide.whole - wide.corner - grooveVolume
              << " mm^3, engine " << p.volume() << " mm^3\n";
    near(p.volume(), wide.whole - wide.corner - grooveVolume, wide.whole * 1e-9);
    auto withGroove = p.store->featureState(p.document);
    auto splitModel = model(section, onGroove, {notch});
    splitModel.document = p.document;
    auto split = p.store->supportReferenceCandidates(p.document, splitModel.map(), line.id, 0);
    CHECK(split.value("state") == "Split");
    CHECK(split.value("candidates").toArray().size() == 2);
    chosen = {};
    for (auto value : split.value("descriptions").toArray()) {
        auto m = value.toMap();
        auto c = m.value("center_si").toArray();
        if (m.value("geometry_type") == "Plane" && std::abs(c[0].toDouble() - 25 * mm) < 1e-9 &&
            c[2].toDouble() > 5 * mm)
            chosen = m.value("reference").toMap();
    }
    CHECK(!chosen.empty());
    p.store->execute(p.command("ResolveSupportReference",
                               fields({{"model", splitModel.map()},
                                       {"owner", line.id},
                                       {"slot", 0},
                                       {"replacement", chosen},
                                       {"fingerprint", split.value("fingerprint")}})));
    // Both pieces lie in the plane x = 25 with the same frame, so the cut is unchanged.
    near(p.volume(), wide.whole - wide.corner - grooveVolume, wide.whole * 1e-9);
    CHECK(!p.store->featureState(p.document).value("support_evolution").toArray().empty());
    p.undoRedo(withGroove, wide.whole - wide.corner - grooveVolume);
    p.restored();
    (void)repaired;
}

// T6 Tutorial 2's base with a pocket ended on its front end face: a feature reference that
// an upstream feature edit moves. The pocket is generated, not a course step.
void faceEndedPocket() {
    std::cout << "T6 Tutorial 2 base: a pocket ended on the front end face\n";
    Project p("T6 Tutorial 2 pocket");
    auto t = course_t6::tutorial2();
    sketch::Sketch square;
    square.name = "Pocket";
    square.rectangle({-5 * mm, 30 * mm}, {5 * mm, 40 * mm});
    auto d = base({t.base, square});
    auto f1 = extrude(t.base.id);
    f1.insert(QStringLiteral("direction1"), midplane(100 * mm));
    auto f1id = f1.value("id").toString();
    auto endFace = [&](const QCborMap &feature, double z) {
        auto built = geometry::evaluateModeling(d, QCborArray{feature});
        return planarFace(built.part.stages.value(f1id), f1id, [z](gp_Pnt c, gp_Dir n) {
            return std::abs(c.Z() - z) < 1e-6 && std::abs(n.Z()) > 1 - 1e-9;
        });
    };
    auto front = endFace(f1, 50);
    auto pocket = extrude(square.id, "Cut", body(f1id));
    pocket.insert(QStringLiteral("direction1"), upTo(front));
    auto pocketId = pocket.value("id").toString();
    p.accept(d, QCborArray{f1, pocket});
    near(p.volume(), t.whole - 10 * 10 * 50, t.whole * 1e-9);
    auto accepted = p.store->featureState(p.document);
    auto revision = p.store->revision();

    // Upstream feature edit: Mid Plane 100 becomes 120, so the end face moves from z = 50
    // to z = 60 and its token changes. The base keeps its topology, so the pocket's end
    // follows the moved face; the explicit choice is still offered.
    auto longer = f1;
    longer.insert(QStringLiteral("direction1"), midplane(120 * mm));
    QCborArray pending{longer, pocket};
    std::cout << "  Mid Plane 100 -> 120: the end face moves and the end follows it\n";
    auto model = d;
    model.document = p.document;
    auto inspection = p.store->modelingReferenceCandidates(p.document, model.map(), pending,
                                                           pocketId, "direction1/reference");
    CHECK(inspection.value("state") == "Followed");
    // Cancel: inspecting is not an edit.
    CHECK(p.store->featureState(p.document) == accepted && p.store->revision() == revision);
    auto moved = endFace(longer, 60);
    CHECK(inspection.value("candidates").toArray() == QCborArray{moved.topology});
    CHECK(inspection.value("replacements").toArray().contains(moved.map()));
    auto repair = fields({{"model", model.map()},
                          {"intents", pending},
                          {"owner", pocketId},
                          {"path", "direction1/reference"},
                          {"replacement", moved.map()},
                          {"fingerprint", inspection.value("fingerprint")}});
    // Wrong target: the face of the accepted model is no candidate for the pending one.
    auto forged = repair;
    forged.insert(QStringLiteral("replacement"), front.map());
    error("InvalidInput", [&] { p.store->execute(p.command("ResolveModelingReference", forged)); });
    CHECK(p.store->featureState(p.document) == accepted && p.store->revision() == revision);
    // The explicit repair accepts the longer base and the pocket ended on the moved face
    // in one revision.
    p.store->execute(p.command("ResolveModelingReference", repair));
    CHECK(p.store->revision() == revision + 1);
    auto extended = course_t6::tutorial2(40, 120);
    std::cout << "  repaired: closed form " << extended.whole - 10 * 10 * 60 << " mm^3, engine "
              << p.volume() << " mm^3\n";
    near(p.volume(), extended.whole - 10 * 10 * 60, extended.whole * 1e-9);
    bounds(p.measure(), {-30, 0, -60}, {30, 60, 60});
    p.undoRedo(accepted, t.whole - 10 * 10 * 50);
    p.restored();
    auto repaired = p.store->featureState(p.document);
    // The same edit by following: back to the 100 long base, then Mid Plane 120 with the
    // pocket still naming the face at z = 50. Accept stores the face it followed to, the
    // one chosen explicitly above.
    p.accept(d, QCborArray{f1, pocket});
    auto shorter = p.store->featureState(p.document);
    p.acceptFollowing(d, pending);
    std::cout << "  followed: closed form " << extended.whole - 10 * 10 * 60 << " mm^3, engine "
              << p.volume() << " mm^3\n";
    near(p.volume(), extended.whole - 10 * 10 * 60, extended.whole * 1e-9);
    CHECK(p.store->featureState(p.document).value("modeling").toMap().value("intents") ==
          repaired.value("modeling").toMap().value("intents"));
    p.undoRedo(shorter, t.whole - 10 * 10 * 50);
    p.restored();
    // The pocket moved outside the section finds no end face over it.
    auto outside = square;
    for (auto &e : outside.entities)
        if (e.kind == "Point")
            e.point.x += 30 * mm;
    auto intents = repaired.value("modeling").toMap().value("intents").toArray();
    p.refused("ReferenceMissing", base({t.base, outside}), intents);

    // The same upstream edit under the two other reference ends. Up To Vertex names the
    // top corner (20, 60, 50) of the upright's right side; Offset From Surface ends 10
    // short of the front face. Both follow the base 100 -> 120: the pocket deepens by 10.
    auto built = geometry::evaluateModeling(d, QCborArray{f1});
    auto corner = ref(f1id, "Vertex");
    for (TopExp_Explorer v(built.part.stages.value(f1id), TopAbs_VERTEX); v.More(); v.Next())
        if (BRep_Tool::Pnt(TopoDS::Vertex(v.Current())).Distance(gp_Pnt(20, 60, 50)) < 1e-7)
            corner.topology = geometry::supportToken(v.Current());
    CHECK(!corner.topology.isEmpty());
    auto toVertex = fields(
        {{"mode", "UpToVertex"}, {"reference", corner.map()}, {"draft", blind().value("draft")}});
    auto offset = fields({{"mode", "OffsetFromSurface"},
                          {"reference", front.map()},
                          {"offset", 10 * mm},
                          {"offset_reverse", true},
                          {"draft", blind().value("draft")}});
    for (auto [name, end, depth] : {std::tuple{"Up To Vertex", toVertex, 50.},
                                    std::tuple{"Offset From Surface", offset, 40.}}) {
        Project q(name);
        auto ended = pocket;
        ended.insert(QStringLiteral("direction1"), end);
        q.accept(d, QCborArray{f1, ended});
        near(q.volume(), t.whole - 10 * 10 * depth, t.whole * 1e-9);
        auto before = q.store->featureState(q.document);
        q.acceptFollowing(d, QCborArray{longer, ended});
        auto stored = q.store->featureState(q.document).value("modeling").toMap();
        auto followedEnd = stored.value("intents").toArray()[1].toMap().value("direction1").toMap();
        CHECK(followedEnd.value("reference") != end.value("reference"));
        std::cout << "  " << name << " followed: closed form "
                  << extended.whole - 10 * 10 * (depth + 10) << " mm^3, engine " << q.volume()
                  << " mm^3\n";
        near(q.volume(), extended.whole - 10 * 10 * (depth + 10), extended.whole * 1e-9);
        q.undoRedo(before, t.whole - 10 * 10 * depth);
        q.restored();
    }
}

// T5 Tutorial 2: the stepped section revolved 270 degrees about the centreline.
void revolveAxis() {
    std::cout << "T5 Tutorial 2: the revolve axis\n";
    Project p("T5 Tutorial 2");
    auto steps = course_t5::tutorial2();
    // The course centreline, and a second construction line 60 to the right of the origin
    // (15 clear of the section) for the axis reference change.
    QString centreline, upright;
    auto drawn = [&](const course_t5::Profile &profile, double axisY) {
        auto s = course_t5::sketch(profile);
        centreline =
            s.line(s.point({-.13, axisY * mm}, true), s.point({.06, axisY * mm}, true), true);
        upright = s.line(s.point({.06, -.1}, true), s.point({.06, .1}, true), true);
        return s;
    };
    auto s = drawn(steps, 0);
    const QString axisLine = centreline, uprightLine = upright;
    auto revolve = extrude(s.id);
    revolve.insert(QStringLiteral("kind"), "Revolve");
    revolve.insert(QStringLiteral("axis"), ref(s.id, "Curve", axisLine).map());
    revolve.insert(QStringLiteral("direction1"), fields({{"mode", "Blind"}, {"value", 1.5 * pi}}));
    auto about = [&](const domain::GeometryReference &axis) {
        auto f = revolve;
        f.insert(QStringLiteral("axis"), axis.map());
        return f;
    };
    auto sec = section(steps);
    near(sec.area, 3100, 1e-9);
    const double course = 1.5 * pi * sec.momentX;
    p.accept(base({s}), QCborArray{revolve});
    near(p.volume(), course, course * 1e-9);
    bounds(p.measure(), {-120, -85, -85}, {45, 85, 85});
    auto accepted = p.store->featureState(p.document);

    // Sketch dimension: the centreline drawn 10 lower. Every radius grows by 10, so Pappus
    // adds 270 degrees times 10 times the area. The 270 degrees stay.
    auto lowered = redimension(s, drawn(steps, -10));
    const double lower = 1.5 * pi * (sec.momentX + 10 * sec.area);
    p.accept(base({lowered}), QCborArray{revolve});
    std::cout << "  centreline 10 lower: Pappus " << lower << " mm^3, engine " << p.volume()
              << " mm^3\n";
    near(p.volume(), lower, lower * 1e-9);
    // The axis is at y = -10 and the largest radius 95: y from -105 to 85, z +-95.
    bounds(p.measure(), {-120, -105, -95}, {45, 85, 95});
    p.undoRedo(accepted, course);
    // Sketch dimension: the diameter 170 becomes 180 (the outer step 5 higher).
    auto taller = steps;
    for (auto &e : taller.outer)
        for (auto *v : {&e.a, &e.b})
            if (v->y == 85)
                v->y = 90;
    auto tallerSection = section(taller);
    const double tall = 1.5 * pi * tallerSection.momentX;
    auto grown = redimension(s, drawn(taller, 0));
    p.accept(base({grown}), QCborArray{revolve});
    std::cout << "  diameter 170 -> 180: Pappus " << tall << " mm^3, engine " << p.volume()
              << " mm^3\n";
    near(p.volume(), tall, tall * 1e-9);
    bounds(p.measure(), {-120, -90, -90}, {45, 90, 90});
    // Axis reference: the vertical construction line 60 right of the origin. The section's
    // centroid is 60 - x from it.
    const double vertical = 1.5 * pi * (60 * sec.area - sec.momentY);
    p.accept(base({s}), QCborArray{about(ref(s.id, "Curve", uprightLine))});
    std::cout << "  axis on the vertical line: Pappus " << vertical << " mm^3, engine "
              << p.volume() << " mm^3\n";
    near(p.volume(), vertical, vertical * 1e-9);
    // Axis reference: a datum axis along X coincides with the centreline.
    model::Datum x;
    x.kind = "DatumAxis";
    x.mode = "Principal";
    x.parameters = fields({{"axis", "X"}});
    auto withAxis = base({s});
    withAxis.datums = {x};
    withAxis.history.append(x.id);
    p.accept(withAxis, QCborArray{about(ref(x.id, "Axis"))});
    near(p.volume(), course, course * 1e-9);
    auto onDatum = p.store->featureState(p.document);
    p.restored();

    // Failures. The centreline through the section (the section spans 15 to 85 above it).
    std::cout << "  refused axes\n";
    p.refused("InvalidGeometry", base({redimension(s, drawn(steps, 20))}), QCborArray{revolve});
    // An axis that leaves the sketch plane.
    model::Datum z;
    z.kind = "DatumAxis";
    z.mode = "Principal";
    z.parameters = fields({{"axis", "Z"}});
    auto withZ = base({s});
    withZ.datums = {z};
    withZ.history.append(z.id);
    p.refused("InvalidInput", withZ, QCborArray{about(ref(z.id, "Axis"))});
    // The axis datum deleted while the feature still names it.
    p.refused("ReferenceMissing", base({s}), QCborArray{about(ref(x.id, "Axis"))});
    // A curve that is not in the sketch.
    p.refused("ReferenceMissing", base({s}), QCborArray{about(ref(s.id, "Curve", newId()))});
    CHECK(p.store->featureState(p.document) == onDatum);
}

// T5 Tutorial 3: the hook outline, Mid Plane 20, thin One-Direction 3 inward.
void thinWall() {
    std::cout << "T5 Tutorial 3: the 3 mm wall\n";
    Project p("T5 Tutorial 3");
    auto hooks = course_t5::tutorial3();
    auto s = course_t5::sketch(hooks);
    auto thin = extrude(s.id);
    thin.insert(QStringLiteral("direction1"), midplane(20 * mm));
    auto wall = [&](double thickness, bool reverse) {
        auto f = thin;
        f.insert(QStringLiteral("thin"), fields({{"mode", "OneDirection"},
                                                 {"thickness", thickness * mm},
                                                 {"reverse", reverse}}));
        return f;
    };
    auto band = [](const course_t5::Profile &profile, double inward) {
        auto inner = course_t5::offset(profile, inward);
        CHECK(inner.valid);
        return course_t5::area(profile) - course_t5::area(inner.profile);
    };
    const double course = band(hooks, 3) * 20;
    p.accept(base({s}), QCborArray{wall(3, false)});
    near(p.volume(), course, course * 1e-9);
    bounds(p.measure(), {-48, -18, -10}, {48, std::sqrt(18. * 18 - 16), 10});
    auto accepted = p.store->featureState(p.document);

    // Sketch dimension: the hook centres 60 apart become 80 apart. The wall keeps its 3 mm
    // and the feature its 20 mm.
    auto apart = course_t5::tutorial3(80);
    const double longer = band(apart, 3) * 20;
    auto stretched = redimension(s, course_t5::sketch(apart));
    p.accept(base({stretched}), QCborArray{wall(3, false)});
    std::cout << "  centres 60 -> 80: oracle " << longer << " mm^3, engine " << p.volume()
              << " mm^3\n";
    near(p.volume(), longer, longer * 1e-9);
    bounds(p.measure(), {-58, -18, -10}, {58, std::sqrt(18. * 18 - 16), 10});
    CHECK(longer - course > 20 * 3 * 20 * 2 - 1);
    p.undoRedo(accepted, course);
    // Thickness alone: 3 becomes 2 on the stretched outline; the depth stays 20.
    const double thinner = band(apart, 2) * 20;
    p.accept(base({stretched}), QCborArray{wall(2, false)});
    near(p.volume(), thinner, thinner * 1e-9);
    bounds(p.measure(), {-58, -18, -10}, {58, std::sqrt(18. * 18 - 16), 10});
    auto atTwo = p.store->featureState(p.document);
    p.restored();

    // Offset collapse, part of the outline. The hook wall between R18 and R9 is 9 wide, so
    // an inward wall of 5 fills both hooks solid and leaves a core in the 15 thick bridge
    // (bridgeCore above). The plain offset is no longer valid there, and the CourseT5
    // section oracle is not used: it was written for the drafted Tutorial 1 sections and
    // over-counts this folded offset by about 3 mm^2. The closed form is instead confirmed
    // by counting the points at least 5 from the outline on a 0.02 mm grid.
    CHECK(!course_t5::offset(apart, 5).valid);
    const double core = bridgeCore(40);
    double counted = 0;
    const double step = .02;
    for (double y = -13 + step / 2; y < 0; y += step)
        for (double x = -36 + step / 2; x < 36; x += step)
            if (clearance(apart.outer, x, y) >= 5)
                counted += step * step;
    std::cout << "  wall 5: core closed form " << core << " mm^2, counted " << counted << " mm^2\n";
    near(counted, core, .1);
    const double filled = (course_t5::area(apart) - core) * 20;
    p.accept(base({stretched}), QCborArray{wall(5, false)});
    std::cout << "  wall 5 (hooks fill solid): closed form " << filled << " mm^3, engine "
              << p.volume() << " mm^3\n";
    near(p.volume(), filled, filled * 1e-9);
    p.undoRedo(atTwo, thinner);
    auto atFive = p.store->featureState(p.document);
    // Reversed to outward at 3, the wall is the outward offset less the outline.
    auto grownOut = course_t5::offset(apart, -3);
    CHECK(grownOut.valid);
    const double outside = (course_t5::area(grownOut.profile) - course_t5::area(apart)) * 20;
    p.accept(base({stretched}), QCborArray{wall(3, true)});
    std::cout << "  wall 3 outward: oracle " << outside << " mm^3, engine " << p.volume()
              << " mm^3\n";
    near(p.volume(), outside, outside * 1e-9);
    bounds(p.measure(), {-61, -21, -10}, {61, 21, 10}, 1);
    p.undoRedo(atFive, filled);
    auto outward = p.store->featureState(p.document);
    p.restored();

    // Offset collapse, all of it. The bridge is 15 thick: an inward wall of 8 leaves no
    // core, so the feature would not be thin at all.
    std::cout << "  collapsing walls\n";
    p.refused("InvalidGeometry", base({stretched}), QCborArray{wall(8, false)});
    // The slot is 8 wide: an outward wall of 4.5 from each side closes it.
    p.refused("InvalidGeometry", base({stretched}), QCborArray{wall(4.5, true)});
    CHECK(p.store->featureState(p.document) == outward);
}

// T5 Tutorial 1: Direction 1 Blind 10 at 35 degrees inward, Direction 2 Blind 15.
void draftedBoss() {
    std::cout << "T5 Tutorial 1: the drafted boss\n";
    Project p("T5 Tutorial 1");
    auto profile = course_t5::tutorial1();
    auto s = course_t5::sketch(profile);
    const double slope = std::tan(rad(35));
    const double area = course_t5::area(profile);
    const double drafted = course_t5::sweptVolume(profile, 10, rad(35), false);
    auto whole = moments(profile);
    near(whole.area, area, area * 1e-12);
    auto boss = extrude(s.id);
    boss.insert(QStringLiteral("direction1"), blind(10 * mm, rad(35), false));
    boss.insert(QStringLiteral("direction2"), blind(15 * mm));
    p.accept(base({s}), QCborArray{boss});
    const double course = drafted + 15 * area;
    near(p.volume(), course, course * 1e-7);
    auto accepted = p.store->featureState(p.document);
    // The drafted Direction 1 section 9.5 above the start plane at z = `start`.
    auto draftedSection = [&](double start, const course_t5::Profile &outline) {
        auto part = p.part();
        gp_Pln plane(gp_Pnt(0, 0, start + 9.5), gp_Dir(0, 0, 1));
        BRepAlgoAPI_Common common(part.bodies[0].shape,
                                  BRepBuilderAPI_MakeFace(plane, -500, 500, -500, 500).Face());
        CHECK(common.IsDone() && !common.HasErrors());
        GProp_GProps g;
        BRepGProp::SurfaceProperties(common.Shape(), g);
        near(g.Mass(), course_t5::sectionArea(outline, 9.5 * slope), area * 1e-7);
    };
    draftedSection(0, profile);

    // Direction 2 alone: Blind 15 becomes Blind 22. The 10 mm and the 35 degrees of
    // Direction 1 are untouched, and its drafted sections are the same.
    auto longer = boss;
    longer.insert(QStringLiteral("direction2"), blind(22 * mm));
    const double deeper = drafted + 22 * area;
    p.accept(base({s}), QCborArray{longer});
    std::cout << "  Direction 2 15 -> 22: oracle " << deeper << " mm^3, engine " << p.volume()
              << " mm^3\n";
    near(p.volume(), deeper, deeper * 1e-7);
    bounds(p.measure(), {-90, -47.5, -22}, {82, 47.5, 10}, 1e-7);
    draftedSection(0, profile);
    p.undoRedo(accepted, course);
    auto atTwentyTwo = p.store->featureState(p.document);

    // Sketch dimension: the hub hole, diameter 13, becomes diameter 11. Both directions
    // follow; the depths and the draft stay.
    auto edited = profile;
    CHECK(edited.holes[0][0].c.x == 0 && edited.holes[0][0].r == 6.5);
    edited.holes[0][0].r = 5.5;
    auto smaller = redimension(s, course_t5::sketch(edited));
    const double bored =
        course_t5::sweptVolume(edited, 10, rad(35), false) + 22 * course_t5::area(edited);
    p.accept(base({smaller}), QCborArray{longer});
    std::cout << "  hub hole diameter 13 -> 11: oracle " << bored << " mm^3, engine " << p.volume()
              << " mm^3\n";
    near(p.volume(), bored, bored * 1e-7);
    draftedSection(0, edited);
    CHECK(bored - deeper > 22 * pi * (6.5 * 6.5 - 5.5 * 5.5));
    p.undoRedo(atTwentyTwo, deeper);
    auto atEleven = p.store->featureState(p.document);

    // Start support: the feature starts 5 in front of the sketch plane. Both directions
    // keep their depths and Direction 1 its draft, measured from the new start, so the
    // solid is the same one moved 5 along the normal.
    auto raised = longer;
    raised.insert(QStringLiteral("start"), fields({{"mode", "Offset"}, {"distance", 5 * mm}}));
    p.accept(base({smaller}), QCborArray{raised});
    std::cout << "  start 5 in front: oracle " << bored << " mm^3, engine " << p.volume()
              << " mm^3\n";
    near(p.volume(), bored, bored * 1e-7);
    bounds(p.measure(), {-90, -47.5, -17}, {82, 47.5, 15}, 1e-7);
    draftedSection(5, edited);
    p.undoRedo(atEleven, bored);
    p.restored();
    auto offsetAccepted = p.store->featureState(p.document);

    // Failures: the accepted model stays.
    std::cout << "  refused\n";
    // 35 degrees over 30 mm closes the profile before the depth.
    auto deep = raised;
    deep.insert(QStringLiteral("direction1"), blind(30 * mm, rad(35), false));
    p.refused("InvalidGeometry", base({smaller}), QCborArray{deep});
    // The start named on a plane that is not in the model.
    auto lost = raised;
    lost.insert(QStringLiteral("start"),
                fields({{"mode", "Surface"}, {"reference", ref(newId(), "Plane").map()}}));
    p.refused("ReferenceMissing", base({smaller}), QCborArray{lost});
    // Open limit, recorded in the CM5.e.3 evidence: on this profile a direction ended on a
    // reference plane is refused before it is built. The checks of a reference-ended
    // direction write their Booleans into the feature's topology history, which grows with
    // the square of the side-face count and passes the 256 KiB admission here (30 side
    // faces). Reference ends are verified on the T6 base below, which fits.
    auto front = principalPlane("XY");
    auto stop = offsetPlane(ref(front.id, "Plane"), -22 * mm);
    auto ended = raised;
    ended.insert(QStringLiteral("direction2"), upTo(ref(stop.id, "Plane")));
    auto supported = base({smaller});
    supported.datums = {front, stop};
    supported.history.append(front.id);
    supported.history.append(stop.id);
    p.refused("ResourceLimit", supported, QCborArray{ended});
    CHECK(p.store->featureState(p.document) == offsetAccepted);
}

// The T6 Tutorial 2 section as an oracle profile (mm), for drafted sections and moments.
course_t5::Profile baseOutline(double right = 0) {
    course_t5::Profile outline;
    std::vector<course_t5::Vec2> corners{{-30, 0},         {30 + right, 0}, {20 + right, 10},
                                         {20 + right, 60}, {-20, 60},       {-20, 10}};
    for (size_t i = 0; i < corners.size(); ++i)
        outline.outer.push_back(course_t5::line(corners[i], corners[(i + 1) % corners.size()]));
    return outline;
}
// The datum offset. Direction 1 ends on a plane 50 in front of the Front Plane and is
// drafted 5 degrees inward; Direction 2 is Blind 50. The plane and the draft are generated
// (the course feature is Mid Plane 100 without draft).
void offsetEnd(Project &p, const course_t6::Tutorial2 &t, const QCborMap &feature) {
    auto front = principalPlane("XY");
    auto ahead = [&](double distance) {
        return offsetPlane(ref(front.id, "Plane"), distance * mm);
    };
    auto stop = ahead(50);
    auto model = [&](model::Datum plane) {
        plane.id = stop.id;
        auto d = base({t.base});
        d.datums = {front, plane};
        d.history.append(front.id);
        d.history.append(stop.id);
        return d;
    };
    auto outline = baseOutline();
    const double area = course_t5::area(outline);
    near(area * 100, t.whole, 1e-9);
    auto f = feature;
    f.insert(QStringLiteral("id"), newId());
    auto drafted = [&](double depth) {
        bool valid = false;
        double v = course_t5::draftedVolume(outline, depth, rad(5), false, &valid);
        CHECK(valid);
        return v + 50 * area;
    };
    // Undrafted, the plane-ended feature is the course solid.
    f.insert(QStringLiteral("direction1"), upTo(ref(stop.id, "Plane")));
    p.accept(model(stop), QCborArray{f});
    near(p.volume(), t.whole, t.whole * 1e-9);
    f.insert(QStringLiteral("direction1"), upTo(ref(stop.id, "Plane"), rad(5)));
    p.accept(model(stop), QCborArray{f});
    std::cout << "  plane 50 in front, 5 degrees: oracle " << drafted(50) << " mm^3, engine "
              << p.volume() << " mm^3\n";
    near(p.volume(), drafted(50), drafted(50) * 1e-9);
    auto atFifty = p.store->featureState(p.document);
    // The plane moves to 70 in front. Direction 1 follows it with the same 5 degrees;
    // Direction 2 keeps its 50.
    p.accept(model(ahead(70)), QCborArray{f});
    std::cout << "  plane 50 -> 70 in front: oracle " << drafted(70) << " mm^3, engine "
              << p.volume() << " mm^3\n";
    near(p.volume(), drafted(70), drafted(70) * 1e-9);
    bounds(p.measure(), {-30, 0, -50}, {30, 60, 70});
    p.undoRedo(atFifty, drafted(50));
    p.restored();
    // The plane moved behind the sketch plane: Direction 1 runs away from it.
    std::cout << "  refused\n";
    p.refused("ReferenceMissing", model(ahead(-10)), QCborArray{f});
    // Start again for the hinged plane.
    p.accept(base({t.base}), QCborArray{});
}

// T6 Tutorial 2's base with Direction 1 ended on a reference plane: datum offset and angle.
void planeEndedBase() {
    std::cout << "T6 Tutorial 2 base: Direction 1 ended on a reference plane\n";
    Project p("T6 Tutorial 2 base");
    auto t = course_t6::tutorial2();
    // The course extrudes the section Mid Plane 100. Here Direction 2 is Blind 50 and
    // Direction 1 ends on a plane hinged about a vertical line 50 in front of the Front
    // Plane (generated supports, not course steps). At 0 degrees this is the course solid.
    auto front = principalPlane("XY");
    auto ahead = offsetPlane(ref(front.id, "Plane"), 50 * mm);
    sketch::Sketch hinge;
    hinge.name = "Hinge";
    auto hingeLine = hinge.line(hinge.point({0, -.1}, true), hinge.point({0, .1}, true), true);
    model::Attachment onPlane;
    onPlane.sketch = hinge.id;
    onPlane.reference = ref(ahead.id, "Plane");
    model::Datum tilted;
    tilted.mode = "Angle";
    tilted.references = {ref(ahead.id, "Plane"), ref(hinge.id, "Curve", hingeLine)};
    auto model = [&](const sketch::Sketch &section, double degrees) {
        auto d = base({section, hinge});
        auto plane = tilted;
        plane.parameters = fields({{"angle", rad(degrees)}});
        d.datums = {front, ahead, plane};
        d.attachments = {onPlane};
        d.sequence();
        return d;
    };
    auto f = extrude(t.base.id);
    f.insert(QStringLiteral("direction1"), upTo(ref(tilted.id, "Plane")));
    f.insert(QStringLiteral("direction2"), blind(50 * mm));
    offsetEnd(p, t, f);
    // The section is symmetric about x = 0, so its first moment about the hinge is zero
    // and a tilt keeps the volume; the far corners move by 30 tan(angle) each way.
    auto outline = baseOutline();
    auto whole = section(outline);
    near(whole.area * 100, t.whole, 1e-9);
    near(whole.momentY, 0, 1e-9);
    p.accept(model(t.base, 0), QCborArray{f});
    near(p.volume(), t.whole, t.whole * 1e-9);
    bounds(p.measure(), {-30, 0, -50}, {30, 60, 50});
    for (double degrees : {10., 20.}) {
        auto before = p.store->featureState(p.document);
        auto volumeBefore = p.volume();
        p.accept(model(t.base, degrees), QCborArray{f});
        auto m = p.measure();
        double reach = 30 * std::tan(rad(degrees));
        std::cout << "  hinge " << degrees << " degrees: closed form " << t.whole
                  << " mm^3, engine " << p.volume() << " mm^3, z to "
                  << m.value("maximum_m").toArray()[2].toDouble() * 1000 << " mm\n";
        near(p.volume(), t.whole, t.whole * 1e-9);
        bounds(m, {-30, 0, -50}, {30, 60, 50 + reach});
        p.undoRedo(before, volumeBefore);
    }
    // Sketch dimension under the tilted end: the right half of the section 5 wider. The
    // added strip's first moment about the hinge tilts the end over it.
    auto wider = t.base;
    for (auto &e : wider.entities)
        if (e.kind == "Point" && e.point.x > 0)
            e.point.x += 5 * mm;
    auto lopsided = section(baseOutline(5));
    // Depth at x is 50 -+ x tan(angle); the sign is the hinge's turning sense, read from
    // the accepted solid's own bounds rather than assumed.
    auto before = p.store->featureState(p.document);
    auto volumeBefore = p.volume();
    p.accept(model(wider, 20), QCborArray{f});
    auto m = p.measure();
    double high = m.value("maximum_m").toArray()[2].toDouble() * 1000;
    double sense = std::abs(high - (50 + 30 * std::tan(rad(20)))) < 1e-6 ? -1 : 1;
    near(high, 50 + (sense < 0 ? 30 : 35) * std::tan(rad(20)), 1e-6);
    const double expected = lopsided.area * 100 + sense * std::tan(rad(20)) * lopsided.momentY;
    std::cout << "  right half 5 wider: closed form " << expected << " mm^3, engine " << p.volume()
              << " mm^3\n";
    near(p.volume(), expected, expected * 1e-9);
    p.undoRedo(before, volumeBefore);
    p.restored();
    auto accepted = p.store->featureState(p.document);
    // Failures. At 60 degrees the plane crosses the sketch plane inside the section
    // (50 / tan 60 = 28.9 from the hinge, the section reaches 35).
    std::cout << "  refused\n";
    p.refused("ReferenceMissing", model(wider, 60), QCborArray{f});
    // The hinge sketch and its plane deleted while Direction 1 names the plane.
    {
        auto d = base({wider});
        d.datums = {front, ahead};
        d.sequence();
        p.refused("ReferenceMissing", d, QCborArray{f});
    }
    CHECK(p.store->featureState(p.document) == accepted);
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        sharedSketchAndBodyStages();
        faceSupportedCut();
        faceEndedPocket();
        planeEndedBase();
        revolveAxis();
        thinWall();
        draftedBoss();
    });
}

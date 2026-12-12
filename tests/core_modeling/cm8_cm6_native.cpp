// CM8/CM6 restriction controls, natively. In native sessions every selection below is a click
// in the graphics area on the displayed model (the face or edge under the click is checked with
// the viewport's own pick first; offscreen, without graphics, the same workspace selection is
// set directly), and every value is set through the PropertyManager:
//  - fullRound: a drafted rib on a plate; the side face, the center face and the other side
//    face are clicked into the full round's face sets. The exact volume is the rib minus the
//    two corner regions the round removes.
//  - faceFillet: the rib's side face and the plate's top face are clicked into face sets 1 and
//    2; the face fillet adds the concave corner area along the 80 mm rib.
//  - loftDirection: a loft between two circles with a Direction vector start constraint along
//    a block edge clicked in the graphics area, tangent length 2; the result is the worker's
//    exact result for the stored intent and differs from the ruled frustum.
//  - patternSkip: a 3 x 2 boss pattern; a click on the top face of instance (2, 2) skips it,
//    the stored skip list survives edit and save/reopen, and one boss less is measured.
#include "NativeCM5.hpp"
#include "geometry/occt/ModelingFeatures.hpp"
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>

using namespace cad;
using namespace cm5_native;
using modeling_fixture::blind;
using modeling_fixture::body;
using modeling_fixture::extrude;

namespace {
constexpr double pi = std::numbers::pi;
// Area between two faces meeting at interior angle phi and a tangent circle of radius r.
double cornerArea(double phi, double r) {
    return r * r * (1 / std::tan(phi / 2) - (pi - phi) / 2);
}
// The drafted rib of cm8.cm6_restrictions: 13.5 mm at the foot, 10 mm at the top, 20 mm above
// an 80 x 60 x 10 mm plate, 80 mm long.
constexpr double footWidth = 0.0135, topWidth = 0.010, ribHeight = 0.020, ribLength = 0.080;
const double draftAngle = std::atan((footWidth - topWidth) / 2 / (ribHeight + 0.001));
} // namespace

class RestrictionsNative : public QObject {
    Q_OBJECT
    SessionCM5 s;
    Viewport *v = nullptr;
    bool graphics = false;
    model::SupportDefinition seeded;

    FeaturePanel *panel() {
        return s.window->findChild<FeaturePanel *>();
    }
    bool seed(const std::vector<sketch::Sketch> &sketches, const QCborArray &intents) {
        seeded = model::editSupportedSketches(s.document(), sketch::encode(sketches));
        s.client->projectCommand("SetModelSupports",
                                 sketch::fields({{"model", seeded.map()}, {"intents", intents}}));
        return s.idle() && !panel()->latestResult().value("topology").toArray().empty();
    }
    // The token and centre (mm) of the one displayed face or edge whose centre (metres)
    // satisfies `where`.
    std::pair<QString, QVector3D> entity(const QString &prefix,
                                         const std::function<bool(double, double, double)> &where,
                                         const QString &instance = {}) {
        std::pair<QString, QVector3D> found;
        int matches = 0;
        for (auto value : panel()->latestResult().value("topology").toArray()) {
            auto m = value.toMap();
            auto c = m.value("center_si").toArray();
            if (!m.value("token").toString().startsWith(prefix) ||
                (!instance.isEmpty() && m.value("instance").toString() != instance) ||
                !where(c[0].toDouble(), c[1].toDouble(), c[2].toDouble()))
                continue;
            ++matches;
            found = {m.value("token").toString(),
                     QVector3D(float(c[0].toDouble() * 1e3), float(c[1].toDouble() * 1e3),
                               float(c[2].toDouble() * 1e3))};
        }
        if (matches != 1)
            qWarning() << prefix << "matches" << matches;
        return matches == 1 ? found : std::pair<QString, QVector3D>{};
    }
    // Clicks the face or edge at `at` (mm) in the first standard view that shows it there.
    bool click(const QString &token, QVector3D at) {
        if (token.isEmpty())
            return false;
        if (!graphics) {
            // Offscreen the 3D view has no graphics to pick from: the workspace selection
            // the click would make is set directly (native sessions click).
            auto mesh = s.client->mesh();
            if (!mesh || mesh->instances.empty())
                return false;
            bool edge = token.startsWith("edge/");
            QString id;
            for (const auto &candidate : edge ? mesh->edgeIds : mesh->faceIds)
                if (candidate.contains(token))
                    id = candidate;
            s.client->select({edge ? "Edge" : "Face", id, mesh->instances[0].id});
            return s.idle() && s.client->state().selection.entity.contains(token);
        }
        for (auto view : {"view.Top", "view.Isometric", "view.Front", "view.Right"}) {
            s.window->command(view)->trigger();
            QTest::qWait(60);
            auto point = v->project(at);
            if (!v->pick(point).entity.contains(token))
                continue;
            QTest::mouseClick(v, Qt::LeftButton, Qt::NoModifier, point.toPoint());
            return s.idle() && s.client->state().selection.entity.contains(token);
        }
        qWarning() << "No standard view shows" << token << "at" << at;
        return false;
    }
    static QStringList checked(QListWidget *list) {
        QStringList tokens;
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->checkState() == Qt::Checked)
                tokens.append(list->item(i)
                                  ->data(Qt::UserRole)
                                  .value<QCborMap>()
                                  .value("topology")
                                  .toString());
        return tokens;
    }
    void clearSelection() {
        s.client->select({});
        QVERIFY(s.idle());
    }
    bool seedRib() {
        sketch::Sketch plate;
        plate.name = "Plate";
        plate.frame.origin = {0, 0, -0.010};
        plate.rectangle({0, -0.030}, {ribLength, 0.030});
        sketch::Sketch section;
        section.name = "RibSection";
        section.frame.u = {0, 1, 0};
        section.frame.v = {0, 0, 1};
        section.polyline({{-footWidth / 2, -0.001},
                          {footWidth / 2, -0.001},
                          {topWidth / 2, ribHeight},
                          {-topWidth / 2, ribHeight}},
                         true);
        auto first = extrude(plate.id);
        first.insert(QStringLiteral("direction1"), blind(0.010));
        auto second = extrude(section.id, "Add", body(first.value("id").toString()));
        second.insert(QStringLiteral("direction1"), blind(ribLength));
        return seed({plate, section}, {first, second});
    }
    bool openFillet(const QString &method) {
        panel()->begin("Fillet");
        if (!s.idle() || !panel()->active()) {
            qWarning() << "Fillet did not open:" << s.client->state().message << "/"
                       << widget<QLabel>(s, "featureDiagnostic")->text();
            return false;
        }
        widget<QComboBox>(s, "filletMethod")->setCurrentText(method);
        return s.idle();
    }

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QCOMPARE(QGuiApplication::platformName(), QString("cocoa"));
        QVERIFY(s.start());
        v = s.window->sceneView();
        graphics = wait([&] { return v->isValid(); }, 5000);
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(graphics);
    }

    void fullRound() {
        QVERIFY(seedRib());
        const double before = measuredVolume(s);
        auto side = [](double sign) {
            return [sign](double x, double y, double z) {
                return std::abs(x - ribLength / 2) < 1e-6 && sign * y > topWidth / 2 - 1e-6 &&
                       sign * y < footWidth / 2 && z > 0 && z < ribHeight;
            };
        };
        auto side1 = entity("face/", side(-1));
        auto center = entity("face/", [](double x, double, double z) {
            return std::abs(x - ribLength / 2) < 1e-6 && std::abs(z - ribHeight) < 1e-9;
        });
        auto side2 = entity("face/", side(1));
        clearSelection();
        QVERIFY(openFillet("FullRound"));
        widget<QComboBox>(s, "selectionFilter")->setCurrentText("Face");
        // Each click fills the first empty set: side 1, center, side 2.
        QVERIFY(click(side1.first, side1.second));
        QVERIFY(click(center.first, center.second));
        QVERIFY(click(side2.first, side2.second));
        QCOMPARE(checked(widget<QListWidget>(s, "filletFaceSet1")), QStringList{side1.first});
        QCOMPARE(checked(widget<QListWidget>(s, "filletCenterFaces")), QStringList{center.first});
        QCOMPARE(checked(widget<QListWidget>(s, "filletFaceSet2")), QStringList{side2.first});
        QVERIFY(previewAndAccept(s));
        auto stored = intents(s).last().toMap();
        QCOMPARE(stored.value("method").toString(), QString("FullRound"));
        QCOMPARE(stored.value("center_faces").toArray()[0].toMap().value("topology").toString(),
                 center.first);
        const double phi = pi / 2 + draftAngle, radius = topWidth / 2 * std::tan(phi / 2);
        checkNear(measuredVolume(s), before - 2 * ribLength * cornerArea(phi, radius), 1e-12);
        s.window->command("undo")->trigger();
        QVERIFY(s.idle());
        checkNear(measuredVolume(s), before, 1e-12);
    }

    void faceFillet() {
        QVERIFY(seedRib());
        const double before = measuredVolume(s);
        auto rib = entity("face/", [](double x, double y, double z) {
            return std::abs(x - ribLength / 2) < 1e-6 && y < -topWidth / 2 + 1e-6 &&
                   y > -footWidth / 2 && z > 0 && z < ribHeight;
        });
        auto plateTop = entity("face/", [](double x, double y, double z) {
            return std::abs(x - ribLength / 2) < 1e-6 && y < -footWidth / 2 && std::abs(z) < 1e-9;
        });
        clearSelection();
        QVERIFY(openFillet("Face"));
        widget<QDoubleSpinBox>(s, "filletRadius")->setValue(2);
        widget<QComboBox>(s, "selectionFilter")->setCurrentText("Face");
        QVERIFY(click(rib.first, rib.second));
        QVERIFY(click(plateTop.first, plateTop.second));
        QCOMPARE(checked(widget<QListWidget>(s, "filletFaceSet1")), QStringList{rib.first});
        QCOMPARE(checked(widget<QListWidget>(s, "filletFaceSet2")), QStringList{plateTop.first});
        QVERIFY(previewAndAccept(s));
        auto stored = intents(s).last().toMap();
        QCOMPARE(stored.value("method").toString(), QString("Face"));
        checkNear(stored.value("radius").toDouble(), 0.002, 1e-15);
        // The concave corner between the plate top and the rib side opens at 90 degrees plus
        // the draft; the rib ends are flush with the plate ends.
        checkNear(measuredVolume(s), before + ribLength * cornerArea(pi / 2 + draftAngle, 0.002),
                  1e-12);
        s.window->command("undo")->trigger();
        QVERIFY(s.idle());
    }

    void loftDirection() {
        sketch::Sketch block;
        block.name = "Block";
        block.rectangle({0, 0}, {0.040, 0.040});
        sketch::Sketch lower;
        lower.name = "LowerCircle";
        lower.frame.origin = {0.100, 0, 0};
        lower.circle(lower.point({0, 0}), 0.010);
        sketch::Sketch upper;
        upper.name = "UpperCircle";
        upper.frame.origin = {0.100, 0, 0.050};
        upper.circle(upper.point({0.005, 0}), 0.005);
        auto box = extrude(block.id);
        box.insert(QStringLiteral("direction1"), blind(0.010));
        QVERIFY(seed({block, lower, upper}, {box}));
        const double blockVolume = 0.040 * 0.040 * 0.010;
        auto edge = entity("edge/", [](double x, double y, double z) {
            return std::abs(x - 0.040) < 1e-9 && std::abs(y - 0.040) < 1e-9 &&
                   std::abs(z - 0.005) < 1e-9;
        });
        clearSelection();
        panel()->begin("Loft");
        QVERIFY(s.idle() && panel()->active());
        widget<QComboBox>(s, "loftOutput")->setCurrentText("Solid");
        widget<QComboBox>(s, "featureOperation")->setCurrentText("NewBody");
        auto *profile = widget<QComboBox>(s, "featureProfile");
        for (auto name : {"LowerCircle", "UpperCircle"}) {
            profile->setCurrentIndex(profile->findText(name, Qt::MatchContains));
            widget<QPushButton>(s, "addLoftSection")->click();
        }
        QCOMPARE(widget<QListWidget>(s, "loftSections")->count(), 2);
        widget<QComboBox>(s, "loftStartCondition")->setCurrentText("DirectionVector");
        widget<QComboBox>(s, "loftEndCondition")->setCurrentText("NormalToSection");
        QVERIFY(!widget<QComboBox>(s, "loftStartDirection")->isHidden());
        QVERIFY(widget<QComboBox>(s, "loftEndDirection")->isHidden());
        widget<QDoubleSpinBox>(s, "loftStartLength")->setValue(2);
        widget<QComboBox>(s, "selectionFilter")->setCurrentText("Edge");
        QVERIFY(click(edge.first, edge.second));
        QCOMPARE(widget<QComboBox>(s, "loftStartDirection")
                     ->currentData()
                     .value<QCborMap>()
                     .value("topology")
                     .toString(),
                 edge.first);
        QVERIFY(previewAndAccept(s));
        auto stored = intents(s).last().toMap();
        QCOMPARE(stored.value("start_condition").toString(), QString("DirectionVector"));
        QCOMPARE(stored.value("start_direction")
                     .toMap()
                     .value("reference")
                     .toMap()
                     .value("topology")
                     .toString(),
                 edge.first);
        checkNear(stored.value("start_length").toDouble(), 2, 1e-15);
        QVERIFY(!stored.contains(QStringLiteral("end_length")));
        // The worker's exact loft for the stored intent, evaluated here from the same inputs.
        auto exact = geometry::evaluateModeling(seeded, intents(s));
        double loft = 0;
        for (auto &b : exact.part.bodies) {
            GProp_GProps g;
            BRepGProp::VolumeProperties(b.shape, g);
            loft += g.Mass() * 1e-9;
        }
        loft -= blockVolume;
        const double frustum = pi * 0.050 / 3 * (1e-4 + 0.5e-4 + 0.25e-4);
        QVERIFY2(std::abs(loft - frustum) > 1e-8, qPrintable(QString::number(loft)));
        checkNear(measuredVolume(s), blockVolume + loft, 1e-12);
        s.window->command("undo")->trigger();
        QVERIFY(s.idle());
    }

    void patternSkip() {
        sketch::Sketch plate;
        plate.name = "PatternPlate";
        auto lines = plate.rectangle({0, 0}, {0.120, 0.080});
        sketch::Sketch boss;
        boss.name = "Boss";
        boss.frame.origin = {0, 0, 0.010};
        boss.circle(boss.point({0.015, 0.015}), 0.005);
        auto base = extrude(plate.id);
        base.insert(QStringLiteral("direction1"), blind(0.010));
        auto plateId = base.value("id").toString();
        auto seedFeature = extrude(boss.id, "Add", body(plateId));
        seedFeature.insert(QStringLiteral("direction1"), blind(0.010));
        auto seedId = seedFeature.value("id").toString();
        auto direction = [&](int line, int count) {
            return sketch::fields(
                {{"reference", support_fixture::ref(plate.id, "Curve", lines[line]).map()},
                 {"spacing", 0.040},
                 {"count", count},
                 {"reverse", false}});
        };
        auto pattern = sketch::fields({{"version", 1},
                                       {"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                                       {"kind", "LinearPattern"},
                                       {"operation", "Add"},
                                       {"target", body(seedId, plateId)},
                                       {"seed_kind", "Feature"},
                                       {"seed", seedId},
                                       {"direction1", direction(0, 3)},
                                       {"direction2", direction(1, 2)}});
        QVERIFY(seed({plate, boss}, {base, seedFeature, pattern}));
        const double bossVolume = pi * 0.005 * 0.005 * 0.010;
        const double full = 0.120 * 0.080 * 0.010 + 6 * bossVolume;
        checkNear(measuredVolume(s), full, 1e-12);
        auto top = entity(
            "face/",
            [](double x, double y, double z) {
                return std::abs(x - 0.055) < 1e-9 && std::abs(y - 0.055) < 1e-9 &&
                       std::abs(z - 0.020) < 1e-9;
            },
            "1/1");
        clearSelection();
        auto id = pattern.value("id").toString();
        panel()->begin({}, id);
        QVERIFY(s.idle() && panel()->active());
        auto *skip = widget<QListWidget>(s, "patSkip");
        QVERIFY(!skip->isHidden());
        QCOMPARE(skip->count(), 5);
        widget<QComboBox>(s, "selectionFilter")->setCurrentText("Face");
        QVERIFY(click(top.first, top.second));
        QStringList skipped;
        for (int i = 0; i < skip->count(); ++i)
            if (skip->item(i)->checkState() == Qt::Checked)
                skipped.append(skip->item(i)->data(Qt::UserRole).toString());
        QCOMPARE(skipped, QStringList{"1/1"});
        QVERIFY(previewAndAccept(s));
        QCOMPARE(intents(s).last().toMap().value("skip").toArray(), QCborArray{"1/1"});
        checkNear(measuredVolume(s), full - bossVolume, 1e-12);
        // Edit shows the stored skip list; changing the count keeps it.
        clearSelection();
        panel()->begin({}, id);
        QVERIFY(s.idle() && panel()->active());
        QCOMPARE(skip->count(), 5);
        for (int i = 0; i < skip->count(); ++i)
            QCOMPARE(skip->item(i)->checkState() == Qt::Checked,
                     skip->item(i)->data(Qt::UserRole).toString() == "1/1");
        widget<QSpinBox>(s, "linearCount1")->setValue(4);
        QCOMPARE(skip->count(), 7);
        int stillChecked = 0;
        for (int i = 0; i < skip->count(); ++i)
            stillChecked += skip->item(i)->checkState() == Qt::Checked;
        QCOMPARE(stillChecked, 1);
        panel()->discard();
        QVERIFY(s.idle());
        saveReopen(s, "cm8-cm6-pattern-skip", full - bossVolume, 1e-12);
    }
};

int main(int argc, char **argv) {
    return run<RestrictionsNative>(argc, argv);
}

#include "cm8_cm6_native.moc"

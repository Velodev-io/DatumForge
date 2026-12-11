// CM1 conic conversions, natively. Nothing is seeded:
//  1. A 40 × 30 mm rectangle with an elliptical hole (three Ellipse tool clicks) is drawn on
//     the Front Plane and extruded 10 mm.
//  2. Reference Geometry > Edit supports converts the hole's top edge into a new sketch;
//     the source is added, inspected and chosen exactly. The conversion is version 4 and
//     the edge becomes an Ellipse with a Fixed centre and focus and a MinorRadius dimension.
//  3. Edit Sketch on that sketch. A line is drawn with pointer clicks and made Tangent to the
//     converted ellipse and Horizontal through the PropertyManager.
//  4. The generated MinorRadius dimension is drawn on the canvas; a double-click on it is
//     refused as read-only and opens no Modify dialog. The result is saved and reopened.
#include "NativeCM5.hpp"
#include <QUuid>

using namespace cad;
using namespace cm5_native;

namespace {
int rowOf(Drawing &d, const QString &id) {
    for (int i = 0; i < d.list->count(); ++i)
        if (d.id(i) == id)
            return i;
    return -1;
}
// Chooses the one curved candidate of the selected conversion source at height `z`
// (metres) after an inspection. The hole has one curved edge at each end; an ellipse's
// centre of mass is integrated only roughly, so it is not used to tell them apart.
bool chooseCurve(SessionCM5 &s, QDialog *d, int row, double z) {
    auto *sources = d->findChild<QListWidget *>("supportSources");
    sources->setCurrentRow(row);
    auto *inspect = d->findChild<QPushButton *>("supportInspect0");
    wait([&] { return inspect->isEnabled(); });
    QSignalSpy spy(s.client, &Client::supportReferenceResolution);
    inspect->click();
    if (!wait([&] { return !spy.empty() && !s.client->outstanding(); }))
        return false;
    QCborMap chosen;
    for (auto value : spy[0][0].value<QCborMap>().value("descriptions").toArray()) {
        auto m = value.toMap();
        if (m.value("geometry_type") != QStringLiteral("Curve") ||
            std::abs(m.value("center_si").toArray()[2].toDouble() - z) > 1e-9)
            continue;
        if (!chosen.empty())
            return false;
        chosen = m.value("reference").toMap();
    }
    auto *choices = d->findChild<QComboBox *>("supportReplacements");
    int index = choices->findData(QVariant::fromValue(chosen));
    if (chosen.empty() || index < 0) {
        qWarning() << "No curved candidate at" << z
                   << d->findChild<QLabel *>("supportStatus")->text();
        return false;
    }
    choices->setCurrentIndex(index);
    return true;
}
sketch::Sketch sketchOf(SessionCM5 &s, const QString &id) {
    for (auto &sk : sketch::parse(s.document().value("sketches").toArray()))
        if (sk.id == id)
            return sk;
    return {};
}
} // namespace

class ConicNative : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
    }

    void convertedHoleStaysElliptical() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        // 1. The plate with its hole.
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        int origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-10, -10}, {50, 40}));
        auto sides = d.lines({{2, 1}, {38, -1}, {41, 28}, {-1, 31}, {2, 1}});
        QCOMPARE(sides.size(), size_t(4));
        QVERIFY(d.relate("Horizontal", {sides[0]}));
        QVERIFY(d.relate("Horizontal", {sides[2]}));
        QVERIFY(d.relate("Vertical", {sides[1]}));
        QVERIFY(d.relate("Vertical", {sides[3]}));
        QVERIFY(d.relate("Coincident", {origin, sides[0]}));
        QVERIFY(d.relate("Coincident", {origin, sides[3]}));
        QVERIFY(d.relate("Length", {sides[0]}, "40 mm"));
        QVERIFY(d.relate("Length", {sides[1]}, "30 mm"));
        int from = d.list->count();
        d.pick("Ellipse");
        QVERIFY(d.click({20, 15}) && d.click({28, 15}) && d.click({20, 19}));
        auto holes = d.rows(from, "Ellipse");
        QCOMPARE(holes.size(), size_t(1));
        auto holeId = d.id(holes[0]);
        QVERIFY(d.solve(false));
        auto base = d.finish();
        QVERIFY(base);
        auto &holeEntity = base->entity(holeId);
        auto centre = base->entity(holeEntity.a).point;
        double minor = holeEntity.radius,
               major = std::hypot(sketch::length(centre, base->entity(holeEntity.b).point), minor);
        QVERIFY(major > minor + 1e-4 && minor > 1e-3);
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, base->id);
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
        QVERIFY(previewAndAccept(s));
        const double volume = (40 * 30 * 1e-6 - std::numbers::pi * major * minor) * .01;
        checkNear(measuredVolume(s), volume, volume * 1e-9);
        auto plate = intents(s)[0].toMap().value("id").toString();

        // 2. Convert the hole's top edge into a new sketch.
        bool entered = false, applied = false;
        auto modal = test::whenModal(
            s.window.get(),
            [&](QDialog *dialog) {
                entered = true;
                dialog->findChild<QComboBox *>("supportKind")->setCurrentText("Convert Entities");
                auto *target = dialog->findChild<QComboBox *>("supportTarget");
                target->setCurrentIndex(target->findData(QString()));
                auto *box0 = dialog->findChild<QComboBox *>("supportReference0");
                int row = -1;
                for (int i = 0; i < box0->count(); ++i) {
                    auto m = box0->itemData(i).value<QCborMap>();
                    if (m.value("object") == plate && m.value("role") == "Edge")
                        row = i;
                }
                auto *status = dialog->findChild<QLabel *>("supportStatus");
                auto *addSource = dialog->findChild<QPushButton *>("supportAddSource");
                auto added = [&] {
                    if (row < 0)
                        return false;
                    box0->setCurrentIndex(row);
                    if (!wait([&] { return addSource->isEnabled(); }))
                        return false;
                    addSource->click();
                    return dialog->findChild<QListWidget *>("supportSources")->count() == 1;
                };
                if (!added() || !chooseCurve(s, dialog, 0, .01)) {
                    qWarning() << "Conversion source not chosen:" << status->text();
                    dialog->reject();
                    return;
                }
                QTest::mouseClick(dialog->findChild<QPushButton *>("supportPreview"),
                                  Qt::LeftButton);
                auto *apply = dialog->findChild<QPushButton *>("supportApply");
                if (!wait([&] { return apply->isEnabled(); })) {
                    qWarning() << "Conversion preview refused:" << status->text();
                    dialog->reject();
                    return;
                }
                QTest::mouseClick(apply, Qt::LeftButton);
                applied = wait([&] { return !dialog->isVisible(); });
                if (!applied)
                    dialog->reject();
            },
            "supportEditor");
        s.window->command("supports.edit")->trigger();
        QVERIFY(entered && s.idle());
        QVERIFY2(applied, qPrintable(s.client->state().message));
        auto supports = model::editableSupports(s.document());
        QCOMPARE(supports.conversions.size(), size_t(1));
        QVERIFY(supports.conversions[0].slotIdentity && supports.conversions[0].conics);
        auto targetId = supports.conversions[0].sketch;
        auto converted = sketchOf(s, targetId);
        QString ellipse, minorRadius;
        for (auto &e : converted.entities)
            if (e.kind == "Ellipse")
                ellipse = e.id;
        QVERIFY(!ellipse.isEmpty());
        for (auto &c : converted.constraints)
            if (c.kind == "MinorRadius" && c.a == ellipse)
                minorRadius = c.id;
        QVERIFY(!minorRadius.isEmpty());
        auto &projected = converted.entity(ellipse);
        QVERIFY(std::abs(projected.radius - minor) < 1e-12);
        auto convertedCentre = converted.entity(projected.a).point;
        QVERIFY(std::abs(convertedCentre.x - centre.x) < 1e-12 &&
                std::abs(convertedCentre.y - centre.y) < 1e-12);
        QVERIFY(std::abs(
                    std::hypot(sketch::length(convertedCentre, converted.entity(projected.b).point),
                               projected.radius) -
                    major) < 1e-12);

        // 3. A drawn line, tangent to the converted ellipse and horizontal.
        QVERIFY(d.edit(targetId));
        QVERIFY(d.show({-10, -10}, {50, 40}));
        double top = centre.y * 1e3 + minor * 1e3;
        auto drawn = d.lines({{centre.x * 1e3 - 12, top + 1.5}, {centre.x * 1e3 + 12, top + 2.5}});
        QCOMPARE(drawn.size(), size_t(1));
        auto capId = d.id(drawn[0]);
        int ellipseRow = rowOf(d, ellipse);
        QVERIFY(ellipseRow >= 0);
        QVERIFY(d.relate("Tangent", {drawn[0], ellipseRow}));
        QVERIFY(d.relate("Horizontal", {drawn[0]}));
        QVERIFY(d.solve(false));
        QVERIFY(d.finish());
        auto solved = sketchOf(s, targetId);
        // In the ellipse's frame scaled to a unit circle, the line is at distance one.
        auto &e = solved.entity(ellipse);
        auto c = solved.entity(e.a).point, f = solved.entity(e.b).point;
        double focal = sketch::length(c, f), ax = (f.x - c.x) / focal, ay = (f.y - c.y) / focal;
        auto local = [&](sketch::Vec2 p) {
            double x = (p.x - c.x) * ax + (p.y - c.y) * ay,
                   y = -(p.x - c.x) * ay + (p.y - c.y) * ax;
            return sketch::Vec2{x / major, y / e.radius};
        };
        auto p = local(solved.entity(solved.entity(capId).a).point),
             q = local(solved.entity(solved.entity(capId).b).point);
        QVERIFY(std::abs(std::abs(p.x * q.y - p.y * q.x) / sketch::length(p, q) - 1) < 1e-9);
        QVERIFY(std::abs(solved.entity(solved.entity(capId).a).point.y -
                         solved.entity(solved.entity(capId).b).point.y) < 1e-12);
        QVERIFY(model::editableSupports(s.document()).conversions[0].copies);

        // 4. The generated MinorRadius is shown and is read-only.
        QVERIFY(d.edit(targetId));
        d.pick("Select / drag");
        d.canvas->repaint();
        auto label = d.canvas->dimensionLabelRect(minorRadius);
        QVERIFY2(!label.isEmpty(), "The converted ellipse's MinorRadius is not drawn");
        bool opened = false;
        auto editor = test::whenModal(s.window.get(), [&](QDialog *dialog) {
            opened = true;
            dialog->reject();
        });
        QTest::mouseDClick(d.canvas, Qt::LeftButton, Qt::NoModifier, label.center().toPoint());
        QVERIFY2(widget<QLabel>(s, "sketchContext")
                     ->text()
                     .endsWith(QString(SketchPanel::convertedReadOnly)),
                 qPrintable(widget<QLabel>(s, "sketchContext")->text()));
        QVERIFY(s.idle());
        QTest::qWait(50);
        QVERIFY(!opened);
        QCOMPARE(sketchOf(s, targetId).map(), solved.map());
        s.window->command("sketch.cancel")->trigger();
        QVERIFY(wait([&] { return !d.panel->active() && !s.client->outstanding(); }));
        auto sketches = s.document().value("sketches").toArray();
        saveReopen(s, "conic-conversion", volume, volume * 1e-9);
        QCOMPARE(s.document().value("sketches").toArray(), sketches);
    }
};

int main(int argc, char **argv) {
    return cm5_native::run<ConicNative>(argc, argv);
}
#include "conic_native.moc"

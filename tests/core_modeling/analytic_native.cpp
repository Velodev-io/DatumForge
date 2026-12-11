// CM1 analytic conversions, natively. Nothing is seeded:
//  1. A 40 × 30 mm rectangle with a 10 mm hole is drawn on the Front Plane and extruded
//     10 mm.
//  2. Reference Geometry > Edit supports converts the hole's top edge into a new sketch;
//     the source is added, inspected and chosen exactly. The conversion is version 3 and
//     the edge becomes a Circle with a Fixed centre and a 10 mm Diameter dimension.
//  3. Edit Sketch on that sketch. A circle is drawn with pointer clicks and made
//     Concentric with the converted circle through the PropertyManager.
//  4. The generated Diameter dimension is drawn on the canvas; a double-click on it is
//     refused as read-only and opens no Modify dialog.
//  5. Upstream, the hole's radius becomes 6 mm through Edit Sketch and Modify on the base
//     sketch. The converted circle and its Diameter follow, the drawn circle stays
//     concentric with it, and the result is saved and reopened.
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
// Chooses the exact candidate of the selected conversion source whose centre is `centre`
// (metres) after an inspection.
bool chooseExact(SessionCM5 &s, QDialog *d, int row, sketch::Vec3 centre) {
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
        auto c = m.value("center_si").toArray();
        if (std::abs(c[0].toDouble() - centre[0]) < 1e-9 &&
            std::abs(c[1].toDouble() - centre[1]) < 1e-9 &&
            std::abs(c[2].toDouble() - centre[2]) < 1e-9)
            chosen = m.value("reference").toMap();
    }
    auto *choices = d->findChild<QComboBox *>("supportReplacements");
    int index = choices->findData(QVariant::fromValue(chosen));
    if (chosen.empty() || index < 0) {
        qWarning() << "No exact candidate at" << centre[0] << centre[1] << centre[2]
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

class AnalyticNative : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
    }

    void convertedHoleStaysCircular() {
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
        int hole = d.circle({20, 15}, {25, 15});
        QVERIFY(hole >= 0);
        QVERIFY(d.relate("Radius", {hole}, "5 mm"));
        auto holeId = d.id(hole);
        QVERIFY(d.solve(false));
        auto base = d.finish();
        QVERIFY(base);
        auto centre = base->entity(base->entity(holeId).a).point;
        QVERIFY(std::abs(base->entity(holeId).radius - .005) < 1e-12);
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, base->id);
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
        QVERIFY(previewAndAccept(s));
        const double volume = (40 * 30 - std::numbers::pi * 25) * 10 * 1e-9;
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
                if (!added() || !chooseExact(s, dialog, 0, {centre.x, centre.y, .01})) {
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
        QVERIFY(supports.conversions[0].slotIdentity && supports.conversions[0].analytic);
        auto targetId = supports.conversions[0].sketch;
        auto converted = sketchOf(s, targetId);
        QString circle, diameter;
        for (auto &e : converted.entities)
            if (e.kind == "Circle")
                circle = e.id;
        QVERIFY(!circle.isEmpty());
        for (auto &c : converted.constraints)
            if (c.kind == "Diameter" && c.a == circle)
                diameter = c.id;
        QVERIFY(!diameter.isEmpty());
        QVERIFY(std::abs(converted.entity(circle).radius - .005) < 1e-12);
        auto convertedCentre = converted.entity(converted.entity(circle).a).point;
        QVERIFY(std::abs(convertedCentre.x - centre.x) < 1e-12 &&
                std::abs(convertedCentre.y - centre.y) < 1e-12);

        // 3. A drawn circle, concentric with the converted one.
        QVERIFY(d.edit(targetId));
        QVERIFY(d.show({-10, -10}, {50, 40}));
        int ring = d.circle({centre.x * 1e3 + 3, centre.y * 1e3 + 2},
                            {centre.x * 1e3 + 11, centre.y * 1e3 + 2});
        QVERIFY(ring >= 0);
        auto ringId = d.id(ring);
        int circleRow = rowOf(d, circle);
        QVERIFY(circleRow >= 0);
        QVERIFY(d.relate("Concentric", {ring, circleRow}));
        QVERIFY(d.relate("Radius", {ring}, "8 mm"));
        QVERIFY(d.solve(false));
        QVERIFY(d.finish());
        auto solved = sketchOf(s, targetId);
        auto ringCentre = solved.entity(solved.entity(ringId).a).point;
        QVERIFY(std::abs(ringCentre.x - centre.x) < 1e-9 &&
                std::abs(ringCentre.y - centre.y) < 1e-9);
        QVERIFY(std::abs(solved.entity(ringId).radius - .008) < 1e-12);
        QVERIFY(fullyDefined(s, solved));
        QVERIFY(model::editableSupports(s.document()).conversions[0].copies);

        // 4. The generated Diameter is shown and is read-only.
        QVERIFY(d.edit(targetId));
        d.pick("Select / drag");
        d.canvas->repaint();
        auto label = d.canvas->dimensionLabelRect(diameter);
        QVERIFY2(!label.isEmpty(), "The converted circle's Diameter is not drawn");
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
        editor.reset();
        QCOMPARE(sketchOf(s, targetId).map(), solved.map());
        s.window->command("sketch.cancel")->trigger();
        QVERIFY(wait([&] { return !d.panel->active() && !s.client->outstanding(); }));
        // 5. Upstream: the hole's radius becomes 6 mm through Edit Sketch and Modify on the
        //    base sketch. The converted circle and its generated Diameter follow, and the
        //    drawn circle stays concentric with it.
        QString holeRadius;
        for (auto &c : base->constraints)
            if (c.kind == "Radius" && c.a == holeId)
                holeRadius = c.id;
        QVERIFY(!holeRadius.isEmpty());
        QVERIFY(changeDimension(s, d, base->id, holeRadius, "6 mm"));
        const double wider = (40 * 30 - std::numbers::pi * 36) * 10 * 1e-9;
        checkNear(measuredVolume(s), wider, wider * 1e-9);
        auto followed = sketchOf(s, targetId);
        auto widened = sketchOf(s, base->id);
        auto holeCentre = widened.entity(widened.entity(holeId).a).point;
        QCOMPARE(followed.entities.size(), solved.entities.size());
        QVERIFY(std::abs(followed.entity(circle).radius - .006) < 1e-12);
        auto generated = std::find_if(followed.constraints.begin(), followed.constraints.end(),
                                      [&](auto &c) { return c.id == diameter; });
        QVERIFY(generated != followed.constraints.end());
        QVERIFY(std::abs(generated->value - .012) < 1e-12);
        auto followedCentre = followed.entity(followed.entity(circle).a).point;
        QVERIFY(sketch::length(followedCentre, holeCentre) < 1e-12);
        QVERIFY(sketch::length(followed.entity(followed.entity(ringId).a).point, followedCentre) <
                1e-9);
        QVERIFY(std::abs(followed.entity(ringId).radius - .008) < 1e-12);
        QVERIFY(fullyDefined(s, followed));
        auto sketches = s.document().value("sketches").toArray();
        saveReopen(s, "analytic-conversion", wider, wider * 1e-9);
        QCOMPARE(s.document().value("sketches").toArray(), sketches);
    }
};

int main(int argc, char **argv) {
    return cm5_native::run<AnalyticNative>(argc, argv);
}
#include "analytic_native.moc"

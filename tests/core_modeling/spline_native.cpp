// CM1 spline operands of projected edges, natively. Nothing is seeded:
//  1. A plate bounded by a cubic spline (four Spline tool clicks and Complete spline) and a
//     straight edge clicked onto the spline's ends is drawn on the Front Plane and
//     extruded 10 mm.
//  2. Reference Geometry > Edit supports converts the plate's top spline edge and top
//     straight edge into a new sketch; each source is added, inspected and chosen exactly.
//     The spline becomes a Spline whose control points are Fixed.
//  3. Edit Sketch on that sketch. Through pointer clicks and the PropertyManager: a drawn
//     spline is Curve tangent to the projected straight edge, a drawn line is Curve
//     tangent to the projected spline, and two points are Horizontal and Vertical with
//     two of its control points.
//     A drawn ellipse is Tangent to the projected straight edge.
//  4. Dragging a projected control point on the canvas is refused as read-only and leaves
//     the sketch unchanged.
//  5. Upstream, the plate's 20 mm Distance between its inner control points becomes 24 mm
//     through Edit Sketch and Modify. The converted spline follows the edit and every
//     drawn relation holds again. The result is saved and reopened.
#include "NativeCM5.hpp"

using namespace cad;
using namespace cm5_native;

namespace {
int rowOf(Drawing &d, const QString &id) {
    for (int i = 0; i < d.list->count(); ++i)
        if (d.id(i) == id)
            return i;
    return -1;
}
sketch::Sketch sketchOf(SessionCM5 &s, const QString &id) {
    for (auto &sk : sketch::parse(s.document().value("sketches").toArray()))
        if (sk.id == id)
            return sk;
    return {};
}
// Chooses the one candidate of the selected conversion source of `type` ("Line" or
// "Curve") whose centre is at height `z` (metres), after an inspection.
bool chooseAtTop(SessionCM5 &s, QDialog *d, int row, const QString &type, double z) {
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
        if (m.value("geometry_type") != type ||
            std::abs(m.value("center_si").toArray()[2].toDouble() - z) > 1e-9)
            continue;
        if (!chosen.empty())
            return false;
        chosen = m.value("reference").toMap();
    }
    auto *choices = d->findChild<QComboBox *>("supportReplacements");
    int index = choices->findData(QVariant::fromValue(chosen));
    if (chosen.empty() || index < 0) {
        qWarning() << "No" << type << "candidate at" << z
                   << d->findChild<QLabel *>("supportStatus")->text();
        return false;
    }
    choices->setCurrentIndex(index);
    return true;
}
// The area enclosed by a spline and the straight edge from its end back to its start, by
// Green's theorem: the line integral of x dy, Simpson's rule on the spline.
double enclosedArea(const sketch::Sketch &s, const sketch::Entity &curve) {
    auto range = sketch::curveRange(curve);
    const int n = 4000;
    double h = (range.second - range.first) / n, sum = 0;
    for (int i = 0; i <= n; ++i) {
        double t = range.first + h * i;
        double f = sketch::curveValue(s, curve, t).x * sketch::curveDerivative(s, curve, t).y;
        sum += f * (i == 0 || i == n ? 1 : i % 2 ? 4 : 2);
    }
    auto p0 = s.entity(curve.poles.front()).point, p3 = s.entity(curve.poles.back()).point;
    return std::abs(sum * h / 3 + (p3.x + p0.x) / 2 * (p0.y - p3.y));
}
// The solved CurveTangent: the same point on both curves and parallel derivatives.
bool touching(const sketch::Sketch &s, const sketch::Constraint &c) {
    auto &a = s.entity(c.a), &b = s.entity(c.b);
    auto p = sketch::curveValue(s, a, c.value), q = sketch::curveValue(s, b, c.second);
    auto u = sketch::curveDerivative(s, a, c.value), v = sketch::curveDerivative(s, b, c.second);
    double gap = sketch::length(p, q),
           sine = (u.x * v.y - u.y * v.x) / (std::hypot(u.x, u.y) * std::hypot(v.x, v.y));
    if (gap > 1e-9 || std::abs(sine) > 1e-8) {
        qWarning() << "CurveTangent" << c.a << c.b << "gap" << gap << "sine" << sine;
        return false;
    }
    return true;
}
const sketch::Constraint *curveTangent(const sketch::Sketch &s, const QString &a,
                                       const QString &b) {
    for (auto &c : s.constraints)
        if (c.kind == "CurveTangent" && c.a == a && c.b == b)
            return &c;
    return nullptr;
}
// A line touches an ellipse when, in the ellipse's frame scaled to a unit circle, it is at
// distance one from the centre.
bool lineTouches(const sketch::Sketch &s, const QString &lineId, const QString &ellipseId) {
    auto &e = s.entity(ellipseId), &line = s.entity(lineId);
    auto c = s.entity(e.a).point, f = s.entity(e.b).point;
    double focal = sketch::length(c, f), ax = (f.x - c.x) / focal, ay = (f.y - c.y) / focal,
           major = std::hypot(focal, e.radius);
    auto local = [&](sketch::Vec2 p) {
        double x = (p.x - c.x) * ax + (p.y - c.y) * ay, y = -(p.x - c.x) * ay + (p.y - c.y) * ax;
        return sketch::Vec2{x / major, y / e.radius};
    };
    auto p = local(s.entity(line.a).point), q = local(s.entity(line.b).point);
    double distance = std::abs(p.x * q.y - p.y * q.x) / sketch::length(p, q);
    if (std::abs(distance - 1) > 1e-9) {
        qWarning() << "Line" << lineId << "is" << distance << "from ellipse" << ellipseId;
        return false;
    }
    return true;
}
QString number(double v) {
    return QString::number(v, 'g', 17);
}
} // namespace

class SplineNative : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
    }

    void splineOperandsOfProjectedEdges() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        // 1. The plate: a cubic spline over a straight edge.
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        QVERIFY(d.show({50, -10}, {110, 40}));
        int from = d.list->count();
        d.pick("Spline");
        for (sketch::Vec2 p : {sketch::Vec2{60, 0}, {70, 30}, {90, 30}, {100, 0}})
            QVERIFY(d.click(p));
        widget<QPushButton>(s, "completeSketchSpline")->click();
        QVERIFY(s.idle());
        auto curves = d.rows(from, "Spline");
        QCOMPARE(curves.size(), size_t(1));
        auto humpId = d.id(curves[0]);
        // A Distance between the two inner control points, edited upstream in step 5.
        auto poleRows = d.rows(from, "Point");
        QCOMPARE(poleRows.size(), size_t(4));
        QVERIFY(d.relate("Distance", {poleRows[1], poleRows[2]}, "20 mm"));
        auto chord = d.lines({{100, 0}, {60, 0}});
        QCOMPARE(chord.size(), size_t(1));
        auto chordId = d.id(chord[0]);
        QVERIFY(d.solve(false));
        auto base = d.finish();
        QVERIFY(base);
        auto &hump = base->entity(humpId);
        QCOMPARE(hump.poles.size(), size_t(4));
        // The straight edge was clicked onto the spline's ends and shares their points.
        auto &line = base->entity(chordId);
        QCOMPARE(line.a, hump.poles.back());
        QCOMPARE(line.b, hump.poles.front());
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, base->id);
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
        QVERIFY(previewAndAccept(s));
        const double volume = enclosedArea(*base, hump) * .01;
        QVERIFY(volume > 600 * 10 * 1e-9);
        checkNear(measuredVolume(s), volume, volume * 1e-8);
        auto plate = intents(s)[0].toMap().value("id").toString();

        // 2. Convert the top spline edge and the top straight edge into a new sketch.
        bool entered = false, applied = false;
        auto modal = test::whenModal(
            s.window.get(),
            [&](QDialog *dialog) {
                entered = true;
                dialog->findChild<QComboBox *>("supportKind")->setCurrentText("Convert Entities");
                auto *target = dialog->findChild<QComboBox *>("supportTarget");
                target->setCurrentIndex(target->findData(QString()));
                auto *box0 = dialog->findChild<QComboBox *>("supportReference0");
                auto add = [&] {
                    int row = -1;
                    for (int i = 0; i < box0->count(); ++i) {
                        auto m = box0->itemData(i).value<QCborMap>();
                        if (m.value("object") == plate && m.value("role") == "Edge")
                            row = i;
                    }
                    if (row < 0)
                        return false;
                    box0->setCurrentIndex(row);
                    auto *addSource = dialog->findChild<QPushButton *>("supportAddSource");
                    if (!wait([&] { return addSource->isEnabled(); }))
                        return false;
                    int before = dialog->findChild<QListWidget *>("supportSources")->count();
                    addSource->click();
                    return dialog->findChild<QListWidget *>("supportSources")->count() ==
                           before + 1;
                };
                auto *status = dialog->findChild<QLabel *>("supportStatus");
                if (!add() || !add() || !chooseAtTop(s, dialog, 0, "Curve", .01) ||
                    !chooseAtTop(s, dialog, 1, "Line", .01)) {
                    qWarning() << "Conversion sources not chosen:" << status->text();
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
        QString spline, edge;
        for (auto &e : converted.entities) {
            if (e.kind == "Spline") {
                QVERIFY(spline.isEmpty());
                spline = e.id;
            }
            if (e.kind == "Line") {
                QVERIFY(edge.isEmpty());
                edge = e.id;
            }
        }
        QVERIFY(!spline.isEmpty() && !edge.isEmpty());
        auto projected = converted.entity(spline);
        QCOMPARE(projected.poles.size(), size_t(4));
        // The projection keeps the drawn control points; it may run either way. The inner
        // two, near (70, 30) and (90, 30) mm, are named left and right.
        QString left, right;
        for (auto &pole : projected.poles) {
            auto q = converted.entity(pole).point;
            for (auto &drawn : hump.poles)
                if (sketch::length(q, base->entity(drawn).point) < 1e-12) {
                    if (drawn == hump.poles[1])
                        left = pole;
                    if (drawn == hump.poles[2])
                        right = pole;
                }
        }
        QVERIFY(!left.isEmpty() && !right.isEmpty());
        auto leftAt = converted.entity(left).point, rightAt = converted.entity(right).point;

        // 3. Draw in the converted sketch and relate the drawing to the projections.
        QVERIFY(d.edit(targetId));
        QVERIFY(d.show({50, -10}, {125, 45}));
        // A spline under the straight edge.
        from = d.list->count();
        d.pick("Spline");
        for (sketch::Vec2 p : {sketch::Vec2{62, -4}, {65, -1.5}, {69, -1.5}, {72, -4}})
            QVERIFY(d.click(p));
        widget<QPushButton>(s, "completeSketchSpline")->click();
        QVERIFY(s.idle());
        auto waves = d.rows(from, "Spline");
        QCOMPARE(waves.size(), size_t(1));
        auto waveId = d.id(waves[0]);
        // A line from beside the projected spline near (97, 8) mm, along its tangent there.
        auto &edgeEntity = converted.entity(edge);
        auto edgeA = converted.entity(edgeEntity.a).point,
             edgeB = converted.entity(edgeEntity.b).point;
        auto range = sketch::curveRange(projected);
        double rayAt = range.first;
        for (int i = 0; i <= 400; ++i) {
            double u = range.first + (range.second - range.first) * i / 400;
            if (sketch::length(sketch::curveValue(converted, projected, u), {.097, .008}) <
                sketch::length(sketch::curveValue(converted, projected, rayAt), {.097, .008}))
                rayAt = u;
        }
        auto contact = sketch::curveValue(converted, projected, rayAt),
             along = sketch::curveDerivative(converted, projected, rayAt);
        double speed = std::hypot(along.x, along.y);
        QVERIFY(speed > 0);
        // Away from the plate's end, so the line's far end is outside it.
        if (along.x < 0)
            along = {-along.x, -along.y};
        auto rays = d.lines(
            {{contact.x * 1e3 + .5, contact.y * 1e3 + .5},
             {contact.x * 1e3 + 15 * along.x / speed + 1, contact.y * 1e3 + 15 * along.y / speed}});
        QCOMPARE(rays.size(), size_t(1));
        auto rayId = d.id(rays[0]);
        // Two construction points, level with and under the inner control points.
        int level = d.guidePoint({120, 29}), under = d.guidePoint({91, 40});
        QVERIFY(level >= 0 && under >= 0);
        auto levelId = d.id(level), underId = d.id(under);
        // An ellipse under the straight edge, right of the drawn spline.
        from = d.list->count();
        d.pick("Ellipse");
        QVERIFY(d.click({85, -6}) && d.click({91, -6}) && d.click({85, -2}));
        auto pebbles = d.rows(from, "Ellipse");
        QCOMPARE(pebbles.size(), size_t(1));
        auto pebbleId = d.id(pebbles[0]);

        int edgeRow = rowOf(d, edge), splineRow = rowOf(d, spline), leftRow = rowOf(d, left),
            rightRow = rowOf(d, right), waveRow = rowOf(d, waveId), rayRow = rowOf(d, rayId);
        QVERIFY(edgeRow >= 0 && splineRow >= 0 && leftRow >= 0 && rightRow >= 0 && waveRow >= 0 &&
                rayRow >= 0);
        // The edge's parameter runs 0 to 1 from its first point to its second.
        double onEdge = (.067 - edgeA.x) / (edgeB.x - edgeA.x);
        // The drawn spline is still only in the draft. Its parameters run as the drawn
        // plate's do: four control points, degree three, open.
        auto waveRange = sketch::curveRange(hump);
        widget<QLineEdit>(s, "tangentContactA")->setText(number(onEdge));
        widget<QLineEdit>(s, "tangentContactB")
            ->setText(number((waveRange.first + waveRange.second) / 2));
        QVERIFY(d.relate("Curve tangent", {edgeRow, waveRow}));
        widget<QLineEdit>(s, "tangentContactA")->setText("0");
        widget<QLineEdit>(s, "tangentContactB")->setText(number(rayAt));
        QVERIFY(d.relate("Curve tangent", {rayRow, splineRow}));
        QVERIFY(d.relate("Horizontal", {level, leftRow}));
        QVERIFY(d.relate("Vertical", {under, rightRow}));
        QVERIFY(d.relate("Tangent", {edgeRow, rowOf(d, pebbleId)}));
        QVERIFY(d.solve(false));
        QVERIFY(d.finish());

        auto solved = sketchOf(s, targetId);
        auto *waveTangent = curveTangent(solved, edge, waveId),
             *rayTangent = curveTangent(solved, rayId, spline);
        QVERIFY(waveTangent && rayTangent);
        QVERIFY(touching(solved, *waveTangent));
        QVERIFY(touching(solved, *rayTangent));
        // The drawn spline touches the edge from below, inside the edge.
        QVERIFY(waveTangent->value > 0 && waveTangent->value < 1);
        checkNear(solved.entity(levelId).point.y, leftAt.y, 1e-9);
        checkNear(solved.entity(underId).point.x, rightAt.x, 1e-9);
        QVERIFY(lineTouches(solved, edge, pebbleId));
        // The projections did not move.
        for (auto &pole : projected.poles)
            QVERIFY(sketch::length(solved.entity(pole).point, converted.entity(pole).point) <
                    1e-15);
        QVERIFY(sketch::length(solved.entity(edgeEntity.a).point, edgeA) < 1e-15 &&
                sketch::length(solved.entity(edgeEntity.b).point, edgeB) < 1e-15);
        QVERIFY(model::editableSupports(s.document()).conversions[0].copies);

        // 4. A projected control point cannot be dragged; then save and reopen.
        QVERIFY(d.edit(targetId));
        d.pick("Select / drag");
        d.canvas->repaint();
        QPointF grab = d.canvas->screen(leftAt),
                drop = d.canvas->screen({leftAt.x + .004, leftAt.y + .004});
        QTest::mousePress(d.canvas, Qt::LeftButton, Qt::NoModifier, grab.toPoint());
        for (int i = 1; i <= 4; ++i) {
            QPointF at = grab + (drop - grab) * i / 4;
            QMouseEvent move(QEvent::MouseMove, at, d.canvas->mapToGlobal(at), Qt::NoButton,
                             Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(d.canvas, &move);
        }
        // The press picks the control point, and the drag is refused while it lasts. The
        // release returns the context line to the sketch's state.
        auto *picked = d.list->selectedItems().isEmpty() ? nullptr : d.list->selectedItems()[0];
        QVERIFY(picked && picked->data(Qt::UserRole).toString() == left);
        QVERIFY2(widget<QLabel>(s, "sketchContext")
                     ->text()
                     .endsWith(QString(SketchPanel::convertedReadOnly)),
                 qPrintable(widget<QLabel>(s, "sketchContext")->text()));
        QTest::mouseRelease(d.canvas, Qt::LeftButton, Qt::NoModifier, drop.toPoint());
        QVERIFY(s.idle());
        QCOMPARE(sketchOf(s, targetId).map(), solved.map());
        s.window->command("sketch.cancel")->trigger();
        QVERIFY(wait([&] { return !d.panel->active() && !s.client->outstanding(); }));
        // 5. Upstream: the inner control points move 24 mm apart. The converted spline
        //    follows, and the drawn geometry is solved again against it.
        QString spread;
        for (auto &c : base->constraints)
            if (c.kind == "Distance")
                spread = c.id;
        QVERIFY(!spread.isEmpty());
        auto innerLeft = hump.poles[1], innerRight = hump.poles[2];
        QVERIFY(changeDimension(s, d, base->id, spread, "24 mm"));
        auto reshaped = sketchOf(s, base->id);
        checkNear(
            sketch::length(reshaped.entity(innerLeft).point, reshaped.entity(innerRight).point),
            .024, 1e-12);
        const double reshapedVolume = enclosedArea(reshaped, reshaped.entity(humpId)) * .01;
        checkNear(measuredVolume(s), reshapedVolume, reshapedVolume * 1e-8);
        auto followed = sketchOf(s, targetId);
        QCOMPARE(followed.entities.size(), solved.entities.size());
        auto movedLeft = followed.entity(left).point, movedRight = followed.entity(right).point;
        QVERIFY(sketch::length(movedLeft, reshaped.entity(innerLeft).point) < 1e-12);
        QVERIFY(sketch::length(movedRight, reshaped.entity(innerRight).point) < 1e-12);
        QVERIFY(sketch::length(movedLeft, leftAt) > 1e-4 ||
                sketch::length(movedRight, rightAt) > 1e-4);
        checkNear(followed.entity(levelId).point.y, movedLeft.y, 1e-9);
        checkNear(followed.entity(underId).point.x, movedRight.x, 1e-9);
        auto *waveAfter = curveTangent(followed, edge, waveId),
             *rayAfter = curveTangent(followed, rayId, spline);
        QVERIFY(waveAfter && rayAfter);
        QVERIFY(touching(followed, *waveAfter));
        QVERIFY(touching(followed, *rayAfter));
        QVERIFY(lineTouches(followed, edge, pebbleId));
        auto sketches = s.document().value("sketches").toArray();
        saveReopen(s, "spline-operands", reshapedVolume, reshapedVolume * 1e-8);
        QCOMPARE(s.document().value("sketches").toArray(), sketches);
    }
};

int main(int argc, char **argv) {
    return cm5_native::run<SplineNative>(argc, argv);
}
#include "spline_native.moc"

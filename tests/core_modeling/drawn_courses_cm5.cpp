// CM5.e: the five course models built natively with nothing seeded. Every sketch is drawn
// with pointer clicks on the sketch canvas, off its dimensions, and driven to the course
// values with the PropertyManager's relations, Smart Dimensions and the worker's solve. The
// features are then built through the FeaturePanel, as in workflow_contracts_cm5.cpp.
#include "NativeCM5.hpp"

using namespace cad;
using namespace cm5_native;

class DrawnCoursesCM5 : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
    }

    // CM5.e, native course sketches. T6 Tutorial 2 (pages 26-28) with nothing seeded.
    //  1. The base section is drawn on the Front Plane with the Line tool, related and
    //     dimensioned, then extruded Mid Plane 100.
    //  2. A new sketch is put on the base's right face through the support editor. The cut
    //     line is drawn and dimensioned in it, then cut Through All into the part.
    void drawnCourseT6Tutorial2() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto t = course_t6::tutorial2();
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        int origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-40, -10}, {40, 70}));
        // Drawn roughly: every vertex is 1 to 3 mm off its place.
        auto line =
            d.lines({{-33, 2}, {28, -1}, {21, 12}, {18, 57}, {-22, 63}, {-19, 9}, {-33, 2}});
        QCOMPARE(line.size(), size_t(6));
        int bottom = line[0], rightSlope = line[1], rightSide = line[2], top = line[3],
            leftSide = line[4], leftSlope = line[5];
        QVERIFY(d.relate("Horizontal", {bottom}));
        QVERIFY(d.relate("Horizontal", {top}));
        QVERIFY(d.relate("Vertical", {rightSide}));
        QVERIFY(d.relate("Vertical", {leftSide}));
        QVERIFY(d.relate("Midpoint", {origin, bottom}));
        QVERIFY(d.relate("Length", {bottom}, "60 mm"));
        QVERIFY(d.relate("Length", {top}, "40 mm"));
        QVERIFY(d.relate("Length", {rightSide}, "50 mm"));
        QVERIFY(d.relate("Equal", {rightSide, leftSide}));
        // The 45 degree line, measured from the bottom line's direction to its own.
        QVERIFY(d.relate("Angle", {bottom, rightSlope}, "135 deg"));
        QVERIFY(d.relate("Equal", {rightSlope, leftSlope}));
        QVERIFY(d.solve());
        auto base = d.finish();
        QVERIFY(base);
        QVERIFY(samePoints(*base, t.base, 1e-12));
        QCOMPARE(base->constraints.size(), size_t(12));

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, base->id);
        widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(100);
        QVERIFY(previewAndAccept(s));
        const double tolerance = t.whole * 1e-9 * 1e-9;
        checkNear(measuredVolume(s), t.whole * 1e-9, tolerance);

        // The cut sketch goes on the base's right face. Reference Geometry > Edit supports:
        // a new supported sketch, the base feature's face, inspected and chosen exactly.
        auto baseFeature = intents(s)[0].toMap().value("id").toString();
        bool entered = false, attached = false;
        auto modal = test::whenModal(
            s.window.get(),
            [&](QDialog *d) {
                entered = true;
                d->findChild<QComboBox *>("supportKind")->setCurrentText("Sketch support");
                auto *target = d->findChild<QComboBox *>("supportTarget");
                target->setCurrentIndex(target->findData(QString()));
                auto *box = d->findChild<QComboBox *>("supportReference0");
                int row = -1;
                for (int i = 0; i < box->count(); ++i) {
                    auto m = box->itemData(i).value<QCborMap>();
                    if (m.value("object") == baseFeature && m.value("role") == "Face")
                        row = i;
                }
                if (row < 0) {
                    qWarning() << "The support editor does not offer the feature's faces";
                    d->reject();
                    return;
                }
                box->setCurrentIndex(row);
                d->findChild<QDoubleSpinBox *>("supportDistance")->setValue(0);
                d->findChild<QDoubleSpinBox *>("supportAngle")->setValue(0);
                auto *inspect = d->findChild<QPushButton *>("supportInspect0");
                wait([&] { return inspect->isEnabled(); });
                QSignalSpy spy(s.client, &Client::supportReferenceResolution);
                inspect->click();
                wait([&] { return !spy.empty() && !s.client->outstanding(); });
                // The planar face at x = +20 mm.
                QCborMap right;
                if (!spy.empty())
                    for (auto value : spy[0][0].value<QCborMap>().value("descriptions").toArray()) {
                        auto m = value.toMap();
                        auto c = m.value("center_si").toArray();
                        if (m.value("geometry_type") == "Plane" &&
                            std::abs(c[0].toDouble() - .02) < 1e-9)
                            right = m.value("reference").toMap();
                    }
                auto *choices = d->findChild<QComboBox *>("supportReplacements");
                int index = choices->findData(QVariant::fromValue(right));
                auto *status = d->findChild<QLabel *>("supportStatus");
                if (index < 0) {
                    qWarning() << "The right face is not among the exact choices:"
                               << status->text();
                    d->reject();
                    return;
                }
                choices->setCurrentIndex(index);
                QTest::mouseClick(d->findChild<QPushButton *>("supportPreview"), Qt::LeftButton);
                if (!wait(
                        [&] { return d->findChild<QPushButton *>("supportApply")->isEnabled(); })) {
                    qWarning() << "Support preview refused:" << status->text();
                    d->reject();
                    return;
                }
                QTest::mouseClick(d->findChild<QPushButton *>("supportApply"), Qt::LeftButton);
                attached = wait([&] { return !d->isVisible(); });
                if (!attached)
                    d->reject();
            },
            "supportEditor");
        s.window->command("supports.edit")->trigger();
        QVERIFY(entered && s.idle());
        QVERIFY2(attached, qPrintable(s.client->state().message));
        auto supports = model::editableSupports(s.document());
        QCOMPARE(supports.attachments.size(), size_t(1));
        // The face's own frame: its origin is the lower corner at z = -50, x runs up the face
        // (world +Y) and y along the part (world +Z); the normal points out of the part.
        auto supported = sketch::parse(s.document().value("sketches").toArray()).back();
        QCOMPARE(supported.id, supports.attachments[0].sketch);
        const sketch::Vec3 corner{.02, .01, -.05}, up{0, 1, 0}, along{0, 0, 1};
        for (int i = 0; i < 3; ++i) {
            checkNear(supported.frame.origin[i], corner[i], 1e-12);
            checkNear(supported.frame.u[i], up[i], 1e-12);
            checkNear(supported.frame.v[i], along[i], 1e-12);
        }

        // The course line runs from 30 below the top at the face's end to 30 along the top
        // edge. The face's edges cannot be referenced from a sketch yet, so three
        // construction lines from the origin stand for them: the end edge (100), across the
        // end to the top (50) and back along the top edge (30).
        QVERIFY(d.edit(supported.id));
        QVERIFY(d.show({-10, -10}, {60, 110}));
        int corner0 = d.origin();
        QVERIFY(corner0 >= 0);
        auto guide = d.lines({{0, 0}, {2, 97}, {47, 103}, {52, 68}}, true);
        QCOMPARE(guide.size(), size_t(3));
        QVERIFY(d.relate("Vertical", {guide[0]}));
        QVERIFY(d.relate("Length", {guide[0]}, "100 mm"));
        QVERIFY(d.relate("Horizontal", {guide[1]}));
        QVERIFY(d.relate("Length", {guide[1]}, "50 mm"));
        QVERIFY(d.relate("Vertical", {guide[2]}));
        QVERIFY(d.relate("Length", {guide[2]}, "30 mm"));
        // The cut line ends on the last guide point (the click snaps to it).
        int before = d.list->count();
        auto cutLine = d.lines({{18, 96}, {52, 68}});
        QCOMPARE(cutLine.size(), size_t(1));
        auto ends = d.rows(before, "Point");
        QCOMPARE(ends.size(), size_t(1)); // only the start is new
        auto guidePoints = d.rows(corner0 + 1, "Point");
        QVERIFY(guidePoints.size() >= 3);
        QVERIFY(d.relate("Coincident", {ends[0], guide[1]}));
        QVERIFY(d.relate("Distance", {guidePoints[0], ends[0]}, "20 mm"));
        QVERIFY(d.solve(false));
        auto cutSketch = d.finish();
        QVERIFY(cutSketch);
        QCOMPARE(cutSketch->constraints.size(), size_t(9)); // the fixed corner and 8 more
        QVERIFY(fullyDefined(s, *cutSketch));
        // In the world the line is the course line: (20, 30, 50) to (20, 60, 20) mm.
        std::vector<sketch::Vec3> drawnEnds;
        for (auto &e : cutSketch->entities)
            if (e.kind == "Line" && !e.construction)
                for (auto &end : {e.a, e.b})
                    drawnEnds.push_back(cutSketch->frame.world(cutSketch->entity(end).point));
        QCOMPARE(drawnEnds.size(), size_t(2));
        if (drawnEnds[0][1] > drawnEnds[1][1])
            std::swap(drawnEnds[0], drawnEnds[1]);
        const sketch::Vec3 low{.02, .03, .05}, high{.02, .06, .02};
        for (int i = 0; i < 3; ++i) {
            checkNear(drawnEnds[0][i], low[i], 1e-12);
            checkNear(drawnEnds[1][i], high[i], 1e-12);
        }

        // Extruded Cut, Through All into the part, default side.
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, cutSketch->id);
        widget<QComboBox>(s, "featureOperation")->setCurrentText("Cut");
        widget<QComboBox>(s, "featureProfileMode")->setCurrentText("OpenChains");
        widget<QComboBox>(s, "featureExtent")->setCurrentText("ThroughAll");
        widget<QCheckBox>(s, "featureReverse")->setChecked(true); // into the part
        widget<QCheckBox>(s, "featureFlipSide")->setChecked(false);
        QVERIFY(previewAndAccept(s));
        const double kept = (t.whole - t.corner) * 1e-9;
        checkNear(measuredVolume(s), kept, tolerance);
        QCOMPARE(intents(s).size(), qsizetype(2));
        undoRedo(s, t.whole * 1e-9, kept, tolerance);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t6_tutorial2_drawn", kept, tolerance);
        // The attachment and both drawn sketches come back with the project.
        QCOMPARE(model::editableSupports(s.document()).attachments.size(), size_t(1));
        QCOMPARE(sketch::parse(s.document().value("sketches").toArray()).size(), size_t(2));
    }

    // T5 Tutorial 1 (pages 4-15) with nothing seeded: the slotted, filleted profile and its
    // three holes are drawn on the Front Plane as thirteen lines, eleven arcs and three
    // circles, then extruded with the course's draft.
    //
    // Sketch Fillet is not offered by the desktop, so each R5 fillet is drawn: a Tangent Arc
    // from the curve it leaves, ended on the bar line's end, with its centre held square to
    // the bar. The slot's arcs are Tangent Arcs chained from the R82 arc, so the solve keeps
    // every one of them tangent.
    void drawnCourseT5Tutorial1() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto profile = course_t5::tutorial1();
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        int origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-97, -47}, {89, 47}));
        struct Segment {
            int line = -1, a = -1, b = -1;
        };
        auto segment = [&](sketch::Vec2 a, sketch::Vec2 b, bool construction = false) {
            int first = d.list->count();
            auto line = d.lines({a, b}, construction);
            auto ends = d.rows(first, "Point");
            // A line from the origin has one new end.
            if (line.size() != 1 || ends.empty() || ends.size() > 2)
                return Segment{};
            return Segment{line[0], ends.size() == 2 ? ends[0] : -1, ends.back()};
        };
        auto centreOf = [&](int arc) {
            return arc > 0 && d.list->item(arc - 1)->text().startsWith("Point ") ? arc - 1 : -1;
        };

        // Everything that starts on the origin first: the hub hole, the slot's centreline
        // and the two R69 radii to the slot ends, each with its diameter 15 hole.
        int hubHole = d.circle({.3, -.2}, {5, 4});
        auto centreline = segment({0, 0}, {84, 1}, true);
        auto radiusUp = segment({0, 0}, {60.5, 33.5}, true);
        auto radiusDown = segment({0, 0}, {59, -35.5}, true);
        int holeUp = d.circle({60.5, 33.5}, {67, 36}), holeDown = d.circle({59, -35.5}, {65, -31});
        QVERIFY(hubHole >= 0 && holeUp >= 0 && holeDown >= 0);
        for (auto &line : {centreline, radiusUp, radiusDown})
            QVERIFY(line.line >= 0 && line.a < 0);      // each starts on the origin point
        QCOMPARE(d.rows(0, "Point").size(), size_t(4)); // the holes took the radii's ends

        // The bars, from the hub outwards, and the left block as two chains that meet at
        // the bottom of the notch.
        auto barUp = segment({17.5, 11.5}, {47.5, 9}), barDown = segment({15, -8.5}, {50, -11});
        auto leftBarUp = segment({-17.5, 11}, {-44, 9}),
             leftBarDown = segment({-15, -11.5}, {-44, -9.5});
        for (auto &line : {barUp, barDown, leftBarUp, leftBarDown})
            QVERIFY(line.line >= 0 && line.a >= 0);
        int first = d.list->count();
        auto upper = d.lines(
            {{-51.5, 14.5}, {-54.5, 27}, {-92, 23.5}, {-88.5, 16.5}, {-62.5, 9}, {-59.5, -6.5}});
        auto upperEnd = d.rows(first, "Point");
        first = d.list->count();
        auto lower =
            d.lines({{-48.5, -12.5}, {-51.5, -23.5}, {-88.5, -27}, {-91.5, -13.5}, {-59.5, -6.5}});
        auto lowerEnd = d.rows(first, "Point");
        QCOMPARE(upper.size(), size_t(5));
        QCOMPARE(upperEnd.size(), size_t(6));
        QCOMPARE(lower.size(), size_t(4));
        QCOMPARE(lowerEnd.size(), size_t(4)); // the last click closed on the notch
        int inclinedUp = upper[0], shoulderUp = upper[1], edgeUp = upper[2], notchUp = upper[3],
            notchEnd = upper[4];
        int inclinedDown = lower[0], shoulderDown = lower[1], edgeDown = lower[2],
            notchDown = lower[3];

        // The slot: the R82 arc, then each end cap, inner arc and fillet leaving the one
        // before it tangent. Each fillet ends on its bar's end.
        int rim = d.arc({71.01, -41}, {71.01, 41}, {82, 0});
        int capUp = d.tangentArc({71.01, 41}, {69.5, 43.6}, {48.5, 28});
        int capDown = d.tangentArc({71.01, -41}, {69.5, -43.6}, {48.5, -28});
        int innerUp = d.tangentArc({48.5, 28}, {50, 25.4}, {53.52, 16.47});
        int innerDown = d.tangentArc({48.5, -28}, {50, -25.4}, {53.52, -16.47});
        int filletUp = d.tangentArc({53.52, 16.47}, {54.4, 13.6}, {47.5, 9});
        int filletDown = d.tangentArc({53.52, -16.47}, {54.4, -13.6}, {50, -11});
        // The bar fillets leave the inclined lines tangent and end on the left bars.
        int barFilletUp = d.tangentArc({-51.5, 14.5}, {-50.8, 11.6}, {-44, 9});
        int barFilletDown = d.tangentArc({-48.5, -12.5}, {-47.7, -9.6}, {-44, -9.5});
        // The hub, between the bars.
        int hubUp = d.arc({17.5, 11.5}, {-17.5, 11}, {0, 19});
        int hubDown = d.arc({-15, -11.5}, {15, -8.5}, {0, -19});
        for (int arc : {rim, capUp, capDown, innerUp, innerDown, filletUp, filletDown, barFilletUp,
                        barFilletDown, hubUp, hubDown})
            QVERIFY(arc >= 0 && centreOf(arc) >= 0);
        // Where each inclined line would meet its bar: the course's virtual sharp.
        int sharpUp = d.guidePoint({-47.5, 6}), sharpDown = d.guidePoint({-47.5, -6});
        QVERIFY(sharpUp >= 0 && sharpDown >= 0);
        auto *relations = widget<QListWidget>(s, "sketchConstraints");
        QCOMPARE(relations->findItems("Tangent at endpoints", Qt::MatchExactly).size(), 8);
        QCOMPARE(relations->findItems("Normal at endpoints", Qt::MatchExactly).size(), 0);
        QCOMPARE(relations->findItems("Coincident endpoint", Qt::MatchExactly).size(), 8);

        // The slot: R69 centre arc over 60 degrees, 26 wide.
        QVERIFY(d.relate("Concentric", {rim, origin}));
        QVERIFY(d.relate("Concentric", {innerUp, origin}));
        QVERIFY(d.relate("Concentric", {innerDown, origin}));
        QVERIFY(d.relate("Concentric", {capUp, radiusUp.b}));
        QVERIFY(d.relate("Concentric", {capDown, radiusDown.b}));
        QVERIFY(d.relate("Length", {radiusUp.line}, "69 mm"));
        QVERIFY(d.relate("Equal", {radiusDown.line, radiusUp.line}));
        QVERIFY(d.relate("Horizontal", {centreline.line}));
        QVERIFY(d.relate("Coincident", {centreline.b, rim}));
        QVERIFY(d.relate("Angle", {centreline.line, radiusUp.line}, "30 deg"));
        QVERIFY(d.relate("Angle", {radiusDown.line, centreline.line}, "30 deg"));
        QVERIFY(d.relate("Radius", {capUp}, "13 mm"));
        // The four R5 fillets, each with its centre square to the bar it ends on.
        QVERIFY(d.relate("Radius", {filletUp}, "5 mm"));
        QVERIFY(d.relate("Equal", {filletDown, filletUp}));
        QVERIFY(d.relate("Equal", {barFilletUp, filletUp}));
        QVERIFY(d.relate("Equal", {barFilletDown, filletUp}));
        QVERIFY(d.relate("Vertical", {barUp.b, centreOf(filletUp)}));
        QVERIFY(d.relate("Vertical", {barDown.b, centreOf(filletDown)}));
        QVERIFY(d.relate("Vertical", {leftBarUp.b, centreOf(barFilletUp)}));
        QVERIFY(d.relate("Vertical", {leftBarDown.b, centreOf(barFilletDown)}));
        // The bar, 20 wide about the origin.
        for (auto &bar : {barUp, barDown, leftBarUp, leftBarDown})
            QVERIFY(d.relate("Horizontal", {bar.line}));
        QVERIFY(d.dimension("VerticalDistance", {origin, barUp.a}, "10 mm"));
        QVERIFY(d.dimension("VerticalDistance", {barDown.a, origin}, "10 mm"));
        QVERIFY(d.relate("Horizontal", {leftBarUp.a, barUp.a}));
        QVERIFY(d.relate("Horizontal", {leftBarDown.a, barDown.a}));
        // The R19 hub and the holes.
        QVERIFY(d.relate("Concentric", {hubUp, origin}));
        QVERIFY(d.relate("Radius", {hubUp}, "19 mm"));
        QVERIFY(d.relate("Coradial", {hubDown, hubUp}));
        QVERIFY(d.dimension("Diameter", {hubHole}, "13 mm"));
        QVERIFY(d.dimension("Diameter", {holeUp}, "15 mm"));
        QVERIFY(d.relate("Equal", {holeDown, holeUp}));
        // The left block: 49 to the virtual sharp, 75 degrees, 90 to the left edge, 50 high,
        // the notch 30 wide, 28 degrees and 61 from the origin.
        QVERIFY(d.relate("Intersection", {sharpUp, inclinedUp, leftBarUp.line}));
        QVERIFY(d.relate("Intersection", {sharpDown, inclinedDown, leftBarDown.line}));
        QVERIFY(d.dimension("HorizontalDistance", {sharpUp, origin}, "49 mm"));
        QVERIFY(d.relate("Vertical", {sharpUp, sharpDown}));
        QVERIFY(d.relate("Angle", {inclinedUp, shoulderUp}, "75 deg"));
        QVERIFY(d.relate("Angle", {shoulderDown, inclinedDown}, "75 deg"));
        QVERIFY(d.relate("Horizontal", {shoulderUp}));
        QVERIFY(d.relate("Horizontal", {shoulderDown}));
        QVERIFY(d.relate("Vertical", {edgeUp}));
        QVERIFY(d.relate("Vertical", {edgeDown}));
        QVERIFY(d.relate("Vertical", {notchEnd}));
        QVERIFY(d.dimension("HorizontalDistance", {upperEnd[2], origin}, "90 mm"));
        QVERIFY(d.relate("Vertical", {upperEnd[3], lowerEnd[3]}));
        QVERIFY(d.dimension("HorizontalDistance", {upperEnd[4], origin}, "61 mm"));
        QVERIFY(d.dimension("VerticalDistance", {lowerEnd[2], upperEnd[2]}, "50 mm"));
        QVERIFY(d.dimension("VerticalDistance", {origin, upperEnd[2]}, "25 mm"));
        QVERIFY(d.dimension("VerticalDistance", {lowerEnd[3], upperEnd[3]}, "30 mm"));
        QVERIFY(d.dimension("VerticalDistance", {origin, upperEnd[3]}, "15 mm"));
        QVERIFY(d.relate("Angle", {notchUp, notchDown}, "28 deg"));
        QVERIFY(d.relate("Equal", {notchUp, notchDown}));
        QVERIFY(d.solve());
        auto drawn = d.finish();
        QVERIFY(drawn);
        // The fixed origin, 16 joins made by the arc tools, and 54 relations and dimensions.
        QCOMPARE(drawn->constraints.size(), size_t(71));

        // The course outline: its line ends once each, and one centre per drawn arc. The
        // course builder splits the R82 arc on the centreline; it is one arc here.
        std::vector<sketch::Vec2> course;
        bool rimSeen = false;
        for (auto &e : profile.outer)
            if (e.arc) {
                if (e.r == 82 && std::exchange(rimSeen, true))
                    continue;
                course.push_back(e.c);
            } else
                for (auto end : {e.a, e.b})
                    if (std::none_of(course.begin(), course.end(),
                                     [&](auto &q) { return sketch::length(end, q) < 1e-9; }))
                        course.push_back(end);
        QCOMPARE(course.size(), size_t(29));
        QVERIFY(hasPoints(*drawn, course, 1e-9));
        int circles = 0;
        for (auto &e : drawn->entities)
            circles += e.kind == "Circle";
        QCOMPARE(circles, 3);

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, drawn->id);
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
        widget<QCheckBox>(s, "featureDraftEnable")->setChecked(true);
        widget<QDoubleSpinBox>(s, "featureDraftAngle")->setValue(35);
        widget<QCheckBox>(s, "featureDraftOutward")->setChecked(false); // course default: inward
        widget<QCheckBox>(s, "featureDirection2Enable")->setChecked(true);
        widget<QDoubleSpinBox>(s, "featureDepth2")->setValue(15);
        QVERIFY(previewAndAccept(s));
        // The kernel-free oracle of cm5.course_t5.
        const double angle = 35 * std::numbers::pi / 180;
        const double expected =
            (course_t5::sweptVolume(profile, 10, angle, false) + course_t5::area(profile) * 15) *
            1e-9;
        checkNear(measuredVolume(s), expected, expected * 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t5_tutorial1_drawn", expected, expected * 1e-9);
    }

    // T5 Tutorial 3 (pages 38-41) with nothing seeded: the two hooks, their slots and the
    // filleted bridge are drawn as six lines and eight arcs. The arcs that leave a line or
    // another arc smoothly are drawn with the Tangent Arc tool, so they stay tangent; the
    // two bores are 3 Point Arcs between the slot walls.
    void drawnCourseT5Tutorial3() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto hooks = course_t5::tutorial3();
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        int origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-55, -25}, {55, 25}));
        // One line, drawn roughly. Returns its row and the rows of its two ends.
        struct Segment {
            int line = -1, a = -1, b = -1;
        };
        auto segment = [&](sketch::Vec2 a, sketch::Vec2 b) {
            int first = d.list->count();
            auto line = d.lines({a, b});
            auto ends = d.rows(first, "Point");
            return line.size() == 1 && ends.size() == 2 ? Segment{line[0], ends[0], ends[1]}
                                                        : Segment{};
        };
        // The row of the centre point an arc tool made with the arc.
        auto centreOf = [&](int arc) {
            return arc > 0 && d.list->item(arc - 1)->text().startsWith("Point ") ? arc - 1 : -1;
        };
        const sketch::Vec2 bottomLeft{-29, -17}, bottomRight{31, -19}, bridgeRight{7, -2},
            bridgeLeft{-7, -4}, touchRight{13, 3}, touchLeft{-13, 3};
        auto bottom = segment(bottomLeft, bottomRight);
        auto outerRight = segment({35, 18.5}, {33, 9}), innerRight = segment({27, 7}, {25, 17});
        auto bridge = segment(bridgeRight, bridgeLeft);
        auto innerLeft = segment({-25, 18.5}, {-27, 8}), outerLeft = segment({-33, 9}, {-35, 17});
        for (auto &line : {bottom, outerRight, innerRight, bridge, innerLeft, outerLeft})
            QVERIFY(line.line >= 0);

        // Each fillet leaves the bridge tangent, and each hook leaves its fillet tangent and
        // ends on the top of the slot's inner wall.
        int filletRight = d.tangentArc(bridgeRight, {11, -1.4}, touchRight);
        int hookRight = d.tangentArc(touchRight, {14.2, 6.8}, {25, 17});
        int filletLeft = d.tangentArc(bridgeLeft, {-11, -4.6}, touchLeft);
        int hookLeft = d.tangentArc(touchLeft, {-11.8, 6.8}, {-25, 18.5});
        // The outside of each hook leaves the bottom line tangent and ends on the top of the
        // slot's outer wall.
        int backRight = d.tangentArc(bottomRight, {35, -19.1}, {35, 18.5});
        int backLeft = d.tangentArc(bottomLeft, {-33, -16.9}, {-35, 17});
        // The bores, between the bottoms of the slot walls.
        int boreRight = d.arc({33, 9}, {27, 7}, {30, -9});
        int boreLeft = d.arc({-27, 8}, {-33, 9}, {-30, -9});
        for (int arc : {filletRight, hookRight, filletLeft, hookLeft, backRight, backLeft,
                        boreRight, boreLeft})
            QVERIFY(arc >= 0 && centreOf(arc) >= 0);
        QCOMPARE(d.rows(0, "Line").size(), size_t(6));
        QCOMPARE(d.rows(0, "Arc").size(), size_t(8));
        // Six tangent joins, and eight arc ends joined to the line ends they were clicked on.
        auto *relations = widget<QListWidget>(s, "sketchConstraints");
        QCOMPARE(relations->findItems("Tangent at endpoints", Qt::MatchExactly).size(), 6);
        QCOMPARE(relations->findItems("Normal at endpoints", Qt::MatchExactly).size(), 0);
        QCOMPARE(relations->findItems("Coincident endpoint", Qt::MatchExactly).size(), 8);

        // Each hook is one R18 circle about one centre, with its R9 bore; the left hook
        // equals the right one.
        QVERIFY(d.relate("Coradial", {backRight, hookRight}));
        QVERIFY(d.relate("Coradial", {backLeft, hookLeft}));
        QVERIFY(d.relate("Concentric", {boreRight, backRight}));
        QVERIFY(d.relate("Concentric", {boreLeft, backLeft}));
        QVERIFY(d.relate("Radius", {backRight}, "18 mm"));
        QVERIFY(d.relate("Equal", {backLeft, backRight}));
        QVERIFY(d.relate("Radius", {boreRight}, "9 mm"));
        QVERIFY(d.relate("Equal", {boreLeft, boreRight}));
        QVERIFY(d.relate("Radius", {filletRight}, "6 mm"));
        QVERIFY(d.relate("Equal", {filletLeft, filletRight}));
        // The centres are level with the origin, 60 apart, the origin midway.
        int right = centreOf(backRight), left = centreOf(backLeft);
        QVERIFY(d.relate("Horizontal", {origin, right}));
        QVERIFY(d.relate("Horizontal", {origin, left}));
        QVERIFY(d.dimension("HorizontalDistance", {origin, right}, "30 mm"));
        QVERIFY(d.relate("Distance", {left, right}, "60 mm"));
        // The 8 wide slots, centred on the hooks.
        for (auto &wall : {outerRight, innerRight, innerLeft, outerLeft})
            QVERIFY(d.relate("Vertical", {wall.line}));
        QVERIFY(d.dimension("HorizontalDistance", {right, outerRight.a}, "4 mm"));
        QVERIFY(d.dimension("HorizontalDistance", {innerRight.b, outerRight.a}, "8 mm"));
        QVERIFY(d.dimension("HorizontalDistance", {outerLeft.b, left}, "4 mm"));
        QVERIFY(d.dimension("HorizontalDistance", {outerLeft.b, innerLeft.a}, "8 mm"));
        // The bridge, 15 above the bottom line.
        QVERIFY(d.relate("Horizontal", {bridge.line}));
        QVERIFY(d.dimension("VerticalDistance", {bottom.b, bridge.a}, "15 mm"));
        QVERIFY(d.solve());
        auto drawn = d.finish();
        QVERIFY(drawn);
        // The fixed origin, 14 joins made by the arc tools, and 24 relations and dimensions.
        QCOMPARE(drawn->constraints.size(), size_t(39));

        // The course loop: its line ends, and the centres of its arcs.
        std::vector<sketch::Vec2> course;
        for (auto &e : hooks.outer)
            if (e.arc)
                course.push_back(e.c);
            else {
                course.push_back(e.a);
                course.push_back(e.b);
            }
        QCOMPARE(course.size(), size_t(20));
        QVERIFY(hasPoints(*drawn, course, 1e-9));

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, drawn->id);
        widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(20);
        widget<QComboBox>(s, "featureThinMode")->setCurrentText("OneDirection");
        widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(3);
        widget<QCheckBox>(s, "featureThinReverse")->setChecked(false); // inward
        QVERIFY(previewAndAccept(s));
        // The wall: the loop minus its inward 3 mm offset, 20 mm long.
        auto cavity = course_t5::offset(hooks, 3);
        QVERIFY(cavity.valid);
        const double expected =
            (course_t5::area(hooks) - course_t5::area(cavity.profile)) * 20 * 1e-9;
        checkNear(measuredVolume(s), expected, expected * 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t5_tutorial3_drawn", expected, expected * 1e-9);
    }

    // T6 Tutorial 1 (pages 5-12) with nothing seeded: three sketches drawn on the Right
    // Plane, the last one read by two features through the contour dialog.
    //
    // The desktop's Right Plane sketch has its horizontal along world +Y and its vertical
    // along +Z; the course's has -Z and +Y. The sketches are drawn as the course shows them
    // on screen, so the part is the course part turned a quarter turn about X.
    //
    // The course converts the first feature's R28 edge into sketch 2. Convert Entities
    // makes a read-only sketch of its own here, which cannot hold the three lines, so the
    // edge is drawn: a 3 Point Arc between the line ends, concentric with the origin, R28.
    void drawnCourseT6Tutorial1() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto t = course_t6::tutorial1();
        Drawing d(s);
        auto *panel = s.window->findChild<FeaturePanel *>();
        auto feature = [&](const QString &sketch, QString operation, auto configure) {
            panel->begin("Extrude");
            QVERIFY(s.idle());
            chooseProfile(s, sketch);
            if (!operation.isEmpty())
                widget<QComboBox>(s, "featureOperation")->setCurrentText(operation);
            configure();
            QVERIFY(previewAndAccept(s));
        };
        auto midplane = [&](double depth) {
            widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
            widget<QDoubleSpinBox>(s, "featureDepth")->setValue(depth);
        };
        const double tolerance = t.volume(4) * 1e-9 * 1e-9;

        // Sketch 1: diameter 56 and 32 circles at the origin.
        QVERIFY(d.begin("YZ"));
        int origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-40, -40}, {40, 40}));
        int big = d.circle({.4, -.3}, {24, 11}), bore = d.circle({-.3, .2}, {-9, 10});
        QVERIFY(big >= 0 && bore >= 0);
        QVERIFY(d.dimension("Diameter", {big}, "56 mm"));
        QVERIFY(d.dimension("Diameter", {bore}, "32 mm"));
        QVERIFY(d.solve());
        auto s1 = d.finish();
        QVERIFY(s1);
        QCOMPARE(s1->constraints.size(), size_t(3)); // the fixed origin and two diameters
        // Both circles took the origin point as their centre.
        QVERIFY(hasPoints(*s1, {}, 0));
        feature(s1->id, {}, [&] { midplane(70); });
        checkNear(measuredVolume(s), t.volume(1) * 1e-9, tolerance);

        // Sketch 2: lines 50 apart up to a line 40 above the origin, closed by the R28 arc.
        const double meet = std::sqrt(28. * 28 - 25 * 25);
        QVERIFY(d.begin("YZ"));
        origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-40, -40}, {40, 50}));
        int first = d.list->count();
        auto wall = d.lines({{27, 9}, {28, 43}, {-22, 37}, {-27, 15}});
        QCOMPARE(wall.size(), size_t(3));
        auto corner = d.rows(first, "Point");
        QCOMPARE(corner.size(), size_t(4));
        int edge = d.arc({27, 9}, {-27, 15}, {2, 31});
        QVERIFY(edge >= 0);
        // Both arc ends were clicked on line ends and are joined to them.
        QCOMPARE(widget<QListWidget>(s, "sketchConstraints")
                     ->findItems("Coincident endpoint", Qt::MatchExactly)
                     .size(),
                 2);
        QVERIFY(d.relate("Vertical", {wall[0]}));
        QVERIFY(d.relate("Horizontal", {wall[1]}));
        QVERIFY(d.relate("Vertical", {wall[2]}));
        QVERIFY(d.relate("Length", {wall[1]}, "50 mm"));
        QVERIFY(d.dimension("HorizontalDistance", {origin, corner[1]}, "25 mm"));
        QVERIFY(d.dimension("VerticalDistance", {origin, corner[1]}, "40 mm"));
        QVERIFY(d.relate("Concentric", {edge, origin}));
        QVERIFY(d.relate("Radius", {edge}, "28 mm"));
        QVERIFY(d.solve(false));
        auto s2 = d.finish();
        QVERIFY(s2);
        // The fixed origin, the two joined arc ends, and 8 relations and dimensions.
        QCOMPARE(s2->constraints.size(), size_t(11));
        QVERIFY(fullyDefined(s, *s2));
        // The four line ends, and the arc's own centre on the origin.
        QVERIFY(hasPoints(*s2, {{25, meet}, {25, 40}, {-25, 40}, {-25, meet}, {0, 0}}, 1e-9));
        feature(s2->id, "Add", [&] { midplane(62); });
        checkNear(measuredVolume(s), t.volume(2) * 1e-9, tolerance);

        // Sketch 3: diameter 50 and 25 circles 110 above the origin, lines tangent to the 50
        // circle down to a line 40 above the origin.
        QVERIFY(d.begin("YZ"));
        origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-40, -10}, {40, 145}));
        first = d.list->count();
        int outer = d.circle({3, 106}, {26, 114}), inner = d.circle({3, 106}, {12, 112});
        QVERIFY(outer >= 0 && inner >= 0);
        auto centre = d.rows(first, "Point");
        QCOMPARE(centre.size(), size_t(1)); // the second circle took the first one's centre
        first = d.list->count();
        auto side = d.lines({{-29, 104}, {-22, 43}, {28, 37}, {23, 113}});
        QCOMPARE(side.size(), size_t(3));
        int leftSide = side[0], bottom = side[1], rightSide = side[2];
        auto end = d.rows(first, "Point");
        QCOMPARE(end.size(), size_t(4));
        QVERIFY(d.relate("Vertical", {origin, centre[0]}));
        QVERIFY(d.relate("Distance", {origin, centre[0]}, "110 mm"));
        QVERIFY(d.dimension("Diameter", {outer}, "50 mm"));
        QVERIFY(d.dimension("Diameter", {inner}, "25 mm"));
        QVERIFY(d.relate("Horizontal", {bottom}));
        QVERIFY(d.relate("Vertical", {leftSide}));
        QVERIFY(d.relate("Vertical", {rightSide}));
        QVERIFY(d.relate("Tangent", {leftSide, outer}));
        QVERIFY(d.relate("Tangent", {rightSide, outer}));
        // Each tangent line ends level with the centre, at its point of tangency.
        QVERIFY(d.relate("Horizontal", {end[0], centre[0]}));
        QVERIFY(d.relate("Horizontal", {end[3], centre[0]}));
        QVERIFY(d.dimension("VerticalDistance", {origin, end[1]}, "40 mm"));
        const QString outerId = d.id(outer), innerId = d.id(inner), bottomId = d.id(bottom),
                      rightId = d.id(rightSide), leftId = d.id(leftSide);
        QVERIFY(d.solve(false));
        auto s3 = d.finish();
        QVERIFY(s3);
        QCOMPARE(s3->constraints.size(), size_t(13)); // the fixed origin and 12 more
        QVERIFY(fullyDefined(s, *s3));
        QVERIFY(hasPoints(*s3, {{0, 110}, {-25, 110}, {-25, 40}, {25, 40}, {25, 110}}, 1e-9));
        checkNear(s3->entity(outerId).radius, .025, 1e-12);
        checkNear(s3->entity(innerId).radius, .0125, 1e-12);

        // The bottom contour, under the lower half of the 50 circle.
        feature(s3->id, "Add", [&] {
            midplane(18);
            QVERIFY(
                chooseContours(s, {{{{bottomId}, {rightId}, {outerId, .5, 1, true}, {leftId}}}}));
        });
        checkNear(measuredVolume(s), t.volume(3) * 1e-9, tolerance);
        // The ring between the circles, from the same sketch.
        feature(s3->id, "Add", [&] {
            widget<QDoubleSpinBox>(s, "featureDepth")->setValue(12);
            widget<QCheckBox>(s, "featureDirection2Enable")->setChecked(true);
            widget<QDoubleSpinBox>(s, "featureDepth2")->setValue(34);
            QVERIFY(chooseContours(s, {{{{outerId}}, {{innerId, 0, 1, true}}}}));
        });
        if (QTest::currentTestFailed())
            return;
        auto expected = t.volume(4) * 1e-9;
        checkNear(measuredVolume(s), expected, tolerance);

        auto saved = intents(s);
        QCOMPARE(saved.size(), 4);
        // Both read sketch 3; it is not consumed.
        QCOMPARE(saved[2].toMap().value("profile").toMap().value("sketch").toString(), s3->id);
        QCOMPARE(saved[3].toMap().value("profile").toMap().value("sketch").toString(), s3->id);
        QCOMPARE(s.document().value("sketches").toArray().size(), 3);
        // The course part, turned a quarter turn about X: 70 long, 163 from the bottom of the
        // 56 cylinder to the top of the 50 circle.
        auto m = measurement(s);
        for (int i = 0; i < 3; ++i) {
            double low[] = {-35, -28, -28}, high[] = {35, 28, 135};
            checkNear(m.value("minimum_m").toArray()[i].toDouble(), low[i] * 1e-3, 1e-9);
            checkNear(m.value("maximum_m").toArray()[i].toDouble(), high[i] * 1e-3, 1e-9);
        }
        undoRedo(s, t.volume(3) * 1e-9, expected, tolerance);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t6_tutorial1_drawn", expected, tolerance);
    }

    // T5 Tutorial 2 (pages 32-37) with nothing seeded: the stepped section and its
    // centreline are drawn on the Front Plane, dimensioned with centreline diameters as the
    // course does, and revolved 270 degrees about the centreline.
    void drawnCourseT5Tutorial2() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto steps = course_t5::tutorial2();
        std::vector<sketch::Vec2> corners;
        for (auto &e : steps.outer)
            corners.push_back(e.a);
        Drawing d(s);
        QVERIFY(d.begin("XY"));
        int origin = d.origin();
        QVERIFY(origin >= 0);
        QVERIFY(d.show({-135, -15}, {60, 100}));
        // The centreline, from the origin to the left end of the section.
        auto axis = d.lines({{0, 0}, {-118, 3}}, true);
        QCOMPARE(axis.size(), size_t(1));
        QVERIFY(d.relate("Horizontal", {axis[0]}));
        QVERIFY(d.relate("Length", {axis[0]}, "120 mm"));
        // The 18 lines, every corner off by 1 to 1.5 mm. (Two rough corners closer than the
        // canvas snap distance would merge into one point.)
        std::vector<sketch::Vec2> rough;
        for (size_t i = 0; i < corners.size(); ++i)
            rough.push_back({corners[i].x + (i % 2 ? 1.5 : -1.5), corners[i].y + (i % 3 ? -1 : 1)});
        rough.push_back(rough.front());
        int first = d.list->count();
        auto line = d.lines(rough);
        QCOMPARE(line.size(), size_t(18));
        QCOMPARE(d.rows(first, "Point").size(), size_t(18));
        // A centreline diameter on a line keeps both its ends at that radius, so the five
        // dimensioned lines take no Horizontal relation (the solve would report it
        // redundant); the other four do.
        std::vector<int> vertical;
        for (size_t i = 1; i < line.size(); i += 2)
            vertical.push_back(line[i]);
        QVERIFY(d.relate("Horizontal", {line[4], line[6], line[12], line[14]}));
        QVERIFY(d.relate("Vertical", vertical));
        // Diameters 30, 60, 80, 160 and 170 about the centreline.
        QVERIFY(d.dimension("CenterlineDiameter", {line[0], axis[0]}, "30 mm"));
        QVERIFY(d.dimension("CenterlineDiameter", {line[2], axis[0]}, "60 mm"));
        QVERIFY(d.dimension("CenterlineDiameter", {line[16], axis[0]}, "80 mm"));
        QVERIFY(d.dimension("CenterlineDiameter", {line[8], axis[0]}, "160 mm"));
        QVERIFY(d.dimension("CenterlineDiameter", {line[10], axis[0]}, "170 mm"));
        // Equal risers and equal treads.
        for (int riser : {7, 11, 13, 15})
            QVERIFY(d.relate("Equal", {line[5], line[riser]}));
        for (int tread : {6, 10, 12, 14})
            QVERIFY(d.relate("Equal", {line[4], line[tread]}));
        QVERIFY(d.relate("Length", {line[4]}, "40 mm"));
        // Along the axis: the origin on the right end of the hub, which is 120 long with a
        // 70 shoulder, and the 35 flange.
        QVERIFY(d.relate("Coincident", {origin, line[1]}));
        QVERIFY(d.relate("Length", {line[0]}, "120 mm"));
        QVERIFY(d.relate("Length", {line[2]}, "70 mm"));
        QVERIFY(d.relate("Length", {line[8]}, "35 mm"));
        QVERIFY(d.solve());
        auto section = d.finish();
        QVERIFY(section);
        // The fixed origin, and 33 relations and dimensions.
        QCOMPARE(section->constraints.size(), size_t(34));
        QVERIFY(hasPoints(*section, corners, 1e-9));
        QString centreline;
        for (auto &e : section->entities)
            if (e.kind == "Line" && e.construction)
                centreline = e.id;
        QVERIFY(!centreline.isEmpty());

        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Revolve");
        QVERIFY(s.idle());
        chooseProfile(s, section->id);
        auto *axisChoice = widget<QComboBox>(s, "featureRevolveAxis");
        for (int i = 0; i < axisChoice->count(); ++i)
            if (axisChoice->itemData(i).value<QCborMap>().value("entity").toString() == centreline)
                axisChoice->setCurrentIndex(i);
        QCOMPARE(axisChoice->currentData().value<QCborMap>().value("entity").toString(),
                 centreline);
        widget<QDoubleSpinBox>(s, "featureAngle")->setValue(270);
        QVERIFY(previewAndAccept(s));
        // Pappus on the course section: 270 degrees times the first moment about the axis.
        double moment = 0;
        for (auto &e : steps.outer) {
            double c = e.a.x * e.b.y - e.b.x * e.a.y;
            moment += (e.a.y + e.b.y) * c / 6;
        }
        const double expected = 1.5 * std::numbers::pi * moment * 1e-9;
        checkNear(measuredVolume(s), expected, expected * 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "course_t5_tutorial2_drawn", expected, expected * 1e-9);
    }
};

int main(int argc, char **argv) {
    return cm5_native::run<DrawnCoursesCM5>(argc, argv);
}
#include "drawn_courses_cm5.moc"

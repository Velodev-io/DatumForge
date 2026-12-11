// CM5.e: coverage rows that had no accepted native build on a course model. Each slot
// builds one variant through the FeaturePanel on a course model and accepts it, then checks
// the saved intent and a fresh exact measurement against a closed form, undoes and redoes,
// applies one upstream change or one refused setting, then saves, closes and reopens.
//
// The course sketches are seeded here; drawn_courses_cm5.cpp draws them. Where the course
// has no step with the variant, the slot says what was changed from the course.
#include "NativeCM5.hpp"

using namespace cad;
using namespace cm5_native;

class CourseRowsCM5 : public QObject {
    Q_OBJECT

    // T5 Tutorial 3's hook outline, seeded, with the course's Mid Plane 20 extrude begun.
    struct Hooks {
        course_t5::Profile profile = course_t5::tutorial3();
        sketch::Sketch sketch = course_t5::sketch(profile);
        // The wall between the outline moved `inward` into the material and `outward` away
        // from it, 20 long (m^3).
        double wall(double inward, double outward) const {
            auto inner = course_t5::offset(profile, inward),
                 outer = course_t5::offset(profile, -outward);
            if (!inner.valid || !outer.valid)
                return -1;
            return (course_t5::area(outer.profile) - course_t5::area(inner.profile)) * 20 * 1e-9;
        }
    };
    static bool beginHooks(SessionCM5 &s, const Hooks &hooks) {
        seed(s, {hooks.sketch});
        s.window->findChild<FeaturePanel *>()->begin("Extrude");
        if (!s.idle())
            return false;
        chooseProfile(s, hooks.sketch.id);
        widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(20);
        return true;
    }

    // The worker's exact plane or point for every reference the panel offers. A slot picks
    // a face or a vertex of the body by where it is, as a pointer pick in the viewport does.
    struct References {
        QCborMap inputs;
        QMetaObject::Connection link;
        explicit References(SessionCM5 &s) {
            link = QObject::connect(s.client, &Client::modelingInputs,
                                    [this](QCborMap received) { inputs = received; });
        }
        ~References() {
            QObject::disconnect(link);
        }
        References(const References &) = delete;
        References &operator=(const References &) = delete;
        struct V {
            double x, y, z;
        };
        static V vector(const QCborMap &entry, const char *key) {
            auto a = entry.value(QLatin1String(key)).toArray();
            return {a[0].toDouble(), a[1].toDouble(), a[2].toDouble()};
        }
        // The one reference with this role whose geometry passes; empty if none or several.
        template <class Matches> QCborMap one(const char *role, Matches matches) const {
            QCborMap found;
            int count = 0;
            for (auto value : inputs.value("geometry").toArray()) {
                auto entry = value.toMap();
                auto reference = entry.value("reference").toMap();
                if (reference.value("role").toString() == QLatin1String(role) && matches(entry)) {
                    found = reference;
                    ++count;
                }
            }
            return count == 1 ? found : QCborMap{};
        }
        // The planar body face lying in the plane normal . p = station (mm).
        QCborMap face(V normal, double station) const {
            return one("Face", [&](const QCborMap &entry) {
                auto o = vector(entry, "origin"), n = vector(entry, "direction");
                return std::abs(std::abs(n.x * normal.x + n.y * normal.y + n.z * normal.z) - 1) <
                           1e-9 &&
                       std::abs(o.x * normal.x + o.y * normal.y + o.z * normal.z - station * 1e-3) <
                           1e-9;
            });
        }
        // The body vertex at this position (mm).
        QCborMap vertex(V at) const {
            return one("Vertex", [&](const QCborMap &entry) {
                auto o = vector(entry, "origin");
                return std::hypot(o.x - at.x * 1e-3, o.y - at.y * 1e-3, o.z - at.z * 1e-3) < 1e-9;
            });
        }
    };
    static bool choose(QComboBox *box, const QCborMap &reference) {
        if (!box || reference.isEmpty())
            return false;
        for (int i = 0; i < box->count(); ++i)
            if (box->itemData(i).value<QCborMap>() == reference) {
                box->setCurrentIndex(i);
                return true;
            }
        return false;
    }

    // A rectangle seen from +X on the plane x = `x`: 20 wide about z = 0, from y = `low` to
    // y = `high` (mm). Its sketch normal is +X, as on the course's Right Plane.
    static sketch::Sketch pad(double x, double low = 25, double high = 45) {
        sketch::Sketch p;
        p.name = "Pad";
        p.frame = {{x * 1e-3, 0, 0}, {0, 0, -1}, {0, 1, 0}};
        p.rectangle({-.01, low * 1e-3}, {.01, high * 1e-3});
        return p;
    }
    // T6 Tutorial 2's base, built through the panel as the course does (Front Plane, Mid
    // Plane 100), with `profile` seeded beside its sketch. The body spans x = +-30 at the
    // bottom and +-20 over the upright, y = 0..60, z = +-50.
    static bool beginOnBase(SessionCM5 &s, const course_t6::Tutorial2 &t,
                            const sketch::Sketch &profile) {
        seed(s, {t.base, profile});
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        if (!s.idle())
            return false;
        chooseProfile(s, t.base.id);
        widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(100);
        if (!previewAndAccept(s))
            return false;
        panel->begin("Extrude");
        if (!s.idle())
            return false;
        chooseProfile(s, profile.id);
        return true;
    }
    // One feature on the T6 Tutorial 2 base: `configure` fills the panel, the feature is
    // accepted, and the exact volume must change by `change` (mm^3) and the body must reach
    // x = `reach` (mm). Then undo and redo; `scenario` applies the row's upstream change or
    // refused setting and returns the exact volume (m^3) the model must then have; save,
    // close and reopen. Returns the saved intent.
    template <class Configure, class Scenario>
    QCborMap onBase(const char *file, const sketch::Sketch &profile, const char *operation,
                    double change, double reach, Configure configure, Scenario scenario) {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QTest::qFail("Disposable worker session failed to start", __FILE__, __LINE__);
            return {};
        }
        References references(s);
        auto t = course_t6::tutorial2();
        if (!beginOnBase(s, t, profile)) {
            QTest::qFail("The course base was not built", __FILE__, __LINE__);
            return {};
        }
        widget<QComboBox>(s, "featureOperation")->setCurrentText(operation);
        if (!configure(s, references)) {
            QTest::qFail("A reference or control was not available", __FILE__, __LINE__);
            return {};
        }
        if (!previewAndAccept(s)) {
            QTest::qFail("The feature was not accepted", __FILE__, __LINE__);
            return {};
        }
        const double before = t.whole * 1e-9, after = (t.whole + change) * 1e-9,
                     tolerance = before * 1e-9;
        auto m = measurement(s);
        checkNear(m.value("volume_m3").toDouble(), after, tolerance);
        checkNear(m.value("maximum_m").toArray()[0].toDouble(), reach * 1e-3, 1e-9);
        checkNear(m.value("minimum_m").toArray()[0].toDouble(), -.03, 1e-9);
        if (QTest::currentTestFailed())
            return {};
        auto saved = intents(s);
        if (saved.size() != 2) {
            QTest::qFail("Two saved features expected", __FILE__, __LINE__);
            return {};
        }
        undoRedo(s, before, after, tolerance);
        if (QTest::currentTestFailed())
            return {};
        const double finally = scenario(s, after, tolerance);
        if (QTest::currentTestFailed())
            return {};
        // A scenario may change the tokens of references that followed an upstream edit,
        // and nothing else of the feature under test.
        if (withoutTokens(intents(s)[1]) != withoutTokens(saved[1])) {
            QTest::qFail("The scenario changed the feature under test", __FILE__, __LINE__);
            return {};
        }
        saveReopen(s, file, finally, tolerance);
        return saved[1].toMap();
    }
    // Opens accepted feature `index` for editing and applies `edit` to the panel.
    template <class Edit> static bool beginEdit(SessionCM5 &s, int index, Edit edit) {
        auto saved = intents(s);
        if (index >= saved.size())
            return false;
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin({}, saved[index].toMap().value("id").toString());
        if (!s.idle() || !panel->active())
            return false;
        edit();
        return true;
    }
    // An edit of accepted feature `index` that is previewed and accepted.
    template <class Edit> static bool acceptedEdit(SessionCM5 &s, int index, Edit edit) {
        return beginEdit(s, index, edit) && previewAndAccept(s);
    }
    // An edit of accepted feature `index` that must be refused: Accept stays disabled and
    // the diagnostic starts with `code`. After Cancel the revision, the saved intents and
    // the exact volume are as they were.
    template <class Edit>
    static void refusedEdit(SessionCM5 &s, int index, const char *code, double volume,
                            double tolerance, Edit edit) {
        auto saved = intents(s);
        auto revision = s.client->state().revision;
        auto *panel = s.window->findChild<FeaturePanel *>();
        QVERIFY(beginEdit(s, index, edit));
        panel->preview();
        QVERIFY(s.idle());
        QTest::qWait(200);
        QVERIFY(!widget<QPushButton>(s, "acceptFeatureButton")->isEnabled());
        auto diagnostic = widget<QLabel>(s, "featureDiagnostic")->text();
        QVERIFY2(diagnostic.startsWith(QLatin1String(code)), qPrintable(diagnostic));
        panel->discard();
        QVERIFY(s.idle());
        QVERIFY(!panel->active());
        QCOMPARE(s.client->state().revision, revision);
        QCOMPARE(intents(s), saved);
        checkNear(measuredVolume(s), volume, tolerance);
    }
    // A value with the topology tokens of its geometry references removed.
    static QCborValue withoutTokens(const QCborValue &value) {
        if (value.isArray()) {
            QCborArray out;
            for (auto v : value.toArray())
                out.append(withoutTokens(v));
            return out;
        }
        if (!value.isMap())
            return value;
        QCborMap out;
        auto map = value.toMap();
        for (auto it = map.cbegin(); it != map.cend(); ++it)
            if (it.key().toString() != QLatin1String("topology"))
                out.insert(it.key(), withoutTokens(it.value()));
        return out;
    }
    // Scenario for a feature that references a face or a vertex of the base: the base's Mid
    // Plane 100 is edited to 120, which changes the token of every face and vertex of the
    // base. The base keeps its topology, so the reference follows the moved face or vertex:
    // the edit is accepted in one revision, the base grows by a fifth and the feature's
    // own change is unchanged. Its stored reference now names the moved face or vertex.
    static double upstreamFollowed(SessionCM5 &s, double volume, double tolerance) {
        const double grown =
            (course_t6::tutorial2(40, 120).whole - course_t6::tutorial2().whole) * 1e-9;
        auto before = intents(s);
        auto revision = s.client->state().revision;
        if (!acceptedEdit(s, 0,
                          [&] { widget<QDoubleSpinBox>(s, "featureDepth")->setValue(120); })) {
            QTest::qFail("The upstream edit was not accepted", __FILE__, __LINE__);
            return volume;
        }
        if (s.client->state().revision != revision + 1)
            QTest::qFail("The upstream edit took more than one revision", __FILE__, __LINE__);
        auto after = intents(s);
        if (after.size() != 2 || after[1].toMap() == before[1].toMap())
            QTest::qFail("The feature's reference did not follow", __FILE__, __LINE__);
        checkNear(measuredVolume(s), volume + grown, tolerance);
        return volume + grown;
    }
    // Scenario for a feature with a reference or body end: turned away from its end,
    // nothing ends it, and it is refused.
    static double turnedRefused(SessionCM5 &s, double volume, double tolerance) {
        refusedEdit(s, 1, "ReferenceMissing", volume, tolerance, [&] {
            auto *reverse = widget<QCheckBox>(s, "featureReverse");
            reverse->setChecked(!reverse->isChecked());
        });
        return volume;
    }
    // The first moment of a loop of lines about the x axis (mm^3): Pappus's theorem turns
    // it into a volume of revolution.
    static double moment(const course_t5::Loop &loop) {
        double sum = 0;
        for (auto &e : loop)
            sum += (e.a.y + e.b.y) * (e.a.x * e.b.y - e.b.x * e.a.y) / 6;
        return sum;
    }

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
    }

    // CM-123, Offset start. The course's thin hooks (T5 Tutorial 3) started 5 mm off the
    // sketch plane. The course starts on the plane; the offset is the change.
    void offsetStartOnT5Tutorial3() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Hooks hooks;
        QVERIFY(beginHooks(s, hooks));
        widget<QComboBox>(s, "featureThinMode")->setCurrentText("OneDirection");
        widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(3);
        widget<QCheckBox>(s, "featureThinReverse")->setChecked(false);
        widget<QComboBox>(s, "featureStartMode")->setCurrentText("Offset");
        widget<QDoubleSpinBox>(s, "featureStartOffset")->setValue(5);
        QVERIFY(previewAndAccept(s));

        auto f = intents(s)[0].toMap();
        auto start = f.value("start").toMap();
        QCOMPARE(start.value("mode").toString(), QString("Offset"));
        checkNear(start.value("distance").toDouble(), .005, 1e-12);
        // The same wall as the course, moved 5 mm along the sketch normal.
        const double expected = hooks.wall(3, 0);
        QVERIFY(expected > 0);
        auto m = measurement(s);
        checkNear(m.value("volume_m3").toDouble(), expected, expected * 1e-9);
        checkNear(m.value("minimum_m").toArray()[2].toDouble(), -.005, 1e-9);
        checkNear(m.value("maximum_m").toArray()[2].toDouble(), .015, 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        // The offset turned to the other side: the same wall, 5 mm the other way.
        QVERIFY(acceptedEdit(
            s, 0, [&] { widget<QDoubleSpinBox>(s, "featureStartOffset")->setValue(-5); }));
        checkNear(intents(s)[0].toMap().value("start").toMap().value("distance").toDouble(), -.005,
                  1e-12);
        m = measurement(s);
        checkNear(m.value("volume_m3").toDouble(), expected, expected * 1e-9);
        checkNear(m.value("minimum_m").toArray()[2].toDouble(), -.015, 1e-9);
        checkNear(m.value("maximum_m").toArray()[2].toDouble(), .005, 1e-9);
        saveReopen(s, "row_cm123_offset_start", expected, expected * 1e-9);
    }

    // CM-139, Midplane thin thickness. The course's hooks with the 3 mm wall split about
    // the outline. The course puts the wall inward; the Mid Plane wall is the change.
    void midplaneThinOnT5Tutorial3() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Hooks hooks;
        QVERIFY(beginHooks(s, hooks));
        widget<QComboBox>(s, "featureThinMode")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(3);
        QVERIFY(previewAndAccept(s));

        auto thin = intents(s)[0].toMap().value("thin").toMap();
        QCOMPARE(thin.value("mode").toString(), QString("Midplane"));
        checkNear(thin.value("thickness").toDouble(), .003, 1e-12);
        const double expected = hooks.wall(1.5, 1.5);
        QVERIFY(expected > 0);
        checkNear(measuredVolume(s), expected, expected * 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        // A 30 mm wall is thicker than the hooks themselves, and its inward side breaks
        // up: refused, model kept.
        refusedEdit(s, 0, "InvalidGeometry", expected, expected * 1e-9,
                    [&] { widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(30); });
        if (QTest::currentTestFailed())
            return;
        // The Mid Plane wall is independent of the depth's own Mid Plane: with a Blind 20
        // depth the same wall stands on one side of the sketch plane.
        QVERIFY(acceptedEdit(s, 0, [&] {
            widget<QComboBox>(s, "featureExtent")->setCurrentText("Blind");
            widget<QDoubleSpinBox>(s, "featureDepth")->setValue(20);
        }));
        auto f = intents(s)[0].toMap();
        QCOMPARE(f.value("direction1").toMap().value("mode").toString(), QString("Blind"));
        QCOMPARE(f.value("thin").toMap(), thin);
        auto m = measurement(s);
        checkNear(m.value("volume_m3").toDouble(), expected, expected * 1e-9);
        checkNear(m.value("minimum_m").toArray()[2].toDouble(), 0, 1e-9);
        checkNear(m.value("maximum_m").toArray()[2].toDouble(), .02, 1e-9);
        saveReopen(s, "row_cm139_midplane_thin", expected, expected * 1e-9);
    }

    // CM-140, independent two-direction thickness. The course's hooks with 3 mm inward and
    // 1 mm outward. The course has the inward wall only; the outward 1 mm is the change.
    void twoDirectionThinOnT5Tutorial3() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Hooks hooks;
        QVERIFY(beginHooks(s, hooks));
        widget<QComboBox>(s, "featureThinMode")->setCurrentText("TwoDirection");
        widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(3);
        widget<QDoubleSpinBox>(s, "featureThickness2")->setValue(1);
        QVERIFY(previewAndAccept(s));

        auto thin = intents(s)[0].toMap().value("thin").toMap();
        QCOMPARE(thin.value("mode").toString(), QString("TwoDirection"));
        checkNear(thin.value("thickness1").toDouble(), .003, 1e-12);
        checkNear(thin.value("thickness2").toDouble(), .001, 1e-12);
        const double expected = hooks.wall(3, 1);
        QVERIFY(expected > 0);
        checkNear(measuredVolume(s), expected, expected * 1e-9);
        // Each thickness is its own: 1 mm inward and 3 mm outward is a different wall.
        QVERIFY(std::abs(hooks.wall(1, 3) - expected) > expected * 1e-3);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        // The inward thickness edited alone: 2 mm in, and still 1 mm out.
        QVERIFY(acceptedEdit(s, 0,
                             [&] { widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(2); }));
        thin = intents(s)[0].toMap().value("thin").toMap();
        checkNear(thin.value("thickness1").toDouble(), .002, 1e-12);
        checkNear(thin.value("thickness2").toDouble(), .001, 1e-12);
        const double edited = hooks.wall(2, 1);
        QVERIFY(edited > 0 && edited < expected);
        checkNear(measuredVolume(s), edited, edited * 1e-9);
        saveReopen(s, "row_cm140_two_direction_thin", edited, edited * 1e-9);
    }

    // CM-121, Surface start. On the T6 Tutorial 2 base, a pad sketched on the Right Plane
    // starts on the upright's right face (x = 20) and runs 15 mm. Not a course step.
    void surfaceStartOnT6Tutorial2() {
        QCborMap face;
        auto f = onBase(
            "row_cm121_surface_start", pad(0), "Add", 400 * 15, 35,
            [&](SessionCM5 &s, References &r) {
                face = r.face({1, 0, 0}, 20);
                widget<QComboBox>(s, "featureStartMode")->setCurrentText("Surface");
                widget<QDoubleSpinBox>(s, "featureDepth")->setValue(15);
                return choose(widget<QComboBox>(s, "featureStartReference"), face);
            },
            upstreamFollowed);
        if (QTest::currentTestFailed())
            return;
        auto start = f.value("start").toMap();
        QCOMPARE(start.value("mode").toString(), QString("Surface"));
        QCOMPARE(start.value("reference").toMap(), face);
        QCOMPARE(face.value("role").toString(), QString("Face"));
    }

    // CM-122, Vertex start. The same pad starts at the station of the upright's top corner
    // (20, 60, 50) and runs 12 mm. Not a course step.
    void vertexStartOnT6Tutorial2() {
        QCborMap vertex;
        auto f = onBase(
            "row_cm122_vertex_start", pad(0), "Add", 400 * 12, 32,
            [&](SessionCM5 &s, References &r) {
                vertex = r.vertex({20, 60, 50});
                widget<QComboBox>(s, "featureStartMode")->setCurrentText("Vertex");
                widget<QDoubleSpinBox>(s, "featureDepth")->setValue(12);
                return choose(widget<QComboBox>(s, "featureStartReference"), vertex);
            },
            upstreamFollowed);
        if (QTest::currentTestFailed())
            return;
        auto start = f.value("start").toMap();
        QCOMPARE(start.value("mode").toString(), QString("Vertex"));
        QCOMPARE(start.value("reference").toMap(), vertex);
        QCOMPARE(vertex.value("role").toString(), QString("Vertex"));
    }

    // CM-126, Up To Vertex. The pad runs from the Right Plane to the station of the base's
    // bottom corner (30, 0, 50): 10 mm of it stands out of the upright. Not a course step.
    void upToVertexOnT6Tutorial2() {
        QCborMap vertex;
        auto f = onBase(
            "row_cm126_up_to_vertex", pad(0), "Add", 400 * 10, 30,
            [&](SessionCM5 &s, References &r) {
                vertex = r.vertex({30, 0, 50});
                widget<QComboBox>(s, "featureExtent")->setCurrentText("UpToVertex");
                return choose(widget<QComboBox>(s, "featureDir1Reference"), vertex);
            },
            turnedRefused);
        if (QTest::currentTestFailed())
            return;
        auto end = f.value("direction1").toMap();
        QCOMPARE(end.value("mode").toString(), QString("UpToVertex"));
        QCOMPARE(end.value("reference").toMap(), vertex);
        // No depth is saved: the vertex alone ends the feature.
        QVERIFY(!end.contains(QStringLiteral("value")));
    }

    // CM-127, Up To Surface. A pad sketched 40 mm off the upright (x = 60) runs back to the
    // upright's right face and ends on it. Not a course step.
    void upToSurfaceOnT6Tutorial2() {
        QCborMap face;
        auto f = onBase(
            "row_cm127_up_to_surface", pad(60), "Add", 400 * 40, 60,
            [&](SessionCM5 &s, References &r) {
                face = r.face({1, 0, 0}, 20);
                widget<QCheckBox>(s, "featureReverse")->setChecked(true);
                widget<QComboBox>(s, "featureExtent")->setCurrentText("UpToSurface");
                return choose(widget<QComboBox>(s, "featureDir1Reference"), face);
            },
            turnedRefused);
        if (QTest::currentTestFailed())
            return;
        auto end = f.value("direction1").toMap();
        QCOMPARE(end.value("mode").toString(), QString("UpToSurface"));
        QCOMPARE(end.value("reference").toMap(), face);
        QVERIFY(f.value("reverse").toBool());
    }

    // CM-129, Up To Body. A taller pad (y = 5..45) runs from x = 60 back to the base body:
    // it ends on the upright's face above y = 10 and on the 45-degree face below it, where
    // the body is at x = 30 - y. Not a course step.
    void upToBodyOnT6Tutorial2() {
        // 20 wide: the integral of 30 + y over y = 5..10, plus 40 over y = 10..45.
        const double added = 20 * ((30 * 5 + (100 - 25) / 2.) + 40 * 35);
        auto f = onBase(
            "row_cm129_up_to_body", pad(60, 5, 45), "Add", added, 60,
            [&](SessionCM5 &s, References &) {
                widget<QCheckBox>(s, "featureReverse")->setChecked(true);
                widget<QComboBox>(s, "featureExtent")->setCurrentText("UpToBody");
                auto *end = widget<QComboBox>(s, "featureDir1Reference");
                for (int i = 0; i < end->count(); ++i)
                    if (end->itemData(i).value<QCborMap>().value("role") == "Object") {
                        end->setCurrentIndex(i);
                        return true;
                    }
                return false;
            },
            [&](SessionCM5 &s, double, double tolerance) {
                // The base grows to Mid Plane 120; the pad still ends on it.
                if (!acceptedEdit(
                        s, 0, [&] { widget<QDoubleSpinBox>(s, "featureDepth")->setValue(120); })) {
                    QTest::qFail("The longer base was not accepted", __FILE__, __LINE__);
                    return 0.;
                }
                const double longer = (course_t6::tutorial2(40, 120).whole + added) * 1e-9;
                checkNear(measuredVolume(s), longer, tolerance);
                return longer;
            });
        if (QTest::currentTestFailed())
            return;
        auto end = f.value("direction1").toMap();
        QCOMPARE(end.value("mode").toString(), QString("UpToBody"));
        QCOMPARE(end.value("reference").toMap().value("role").toString(), QString("Object"));
        QVERIFY(!end.value("body").toString().isEmpty());
    }

    // CM-130, Up To Next. A pad over y = 2..30 runs from x = 60 back to the first of the
    // target body it meets: the 45-degree face below y = 10 and the upright above it. Not a
    // course step.
    void upToNextOnT6Tutorial2() {
        // 20 wide: the integral of 30 + y over y = 2..10, plus 40 over y = 10..30.
        const double added = 20 * ((30 * 8 + (100 - 4) / 2.) + 40 * 20);
        auto f = onBase(
            "row_cm130_up_to_next", pad(60, 2, 30), "Add", added, 60,
            [&](SessionCM5 &s, References &) {
                widget<QCheckBox>(s, "featureReverse")->setChecked(true);
                widget<QComboBox>(s, "featureExtent")->setCurrentText("UpToNext");
                return true;
            },
            turnedRefused);
        if (QTest::currentTestFailed())
            return;
        auto end = f.value("direction1").toMap();
        QCOMPARE(end.value("mode").toString(), QString("UpToNext"));
        QVERIFY(!end.contains(QStringLiteral("reference")));
        QVERIFY(!end.contains(QStringLiteral("value")));
    }

    // CM-128, Offset From Surface. On the T6 Tutorial 2 base a 20 x 20 pocket is cut from
    // the upright's right face (the plane of the course's cut sketch, x = 20) towards its
    // left face (x = -20). The offset is measured along the left face's outward normal:
    // reversed it ends 10 mm inside the body and leaves a 10 mm wall; unreversed it ends 10
    // mm beyond the face and the pocket is through. Not a course step.
    void offsetFromSurfaceOnT6Tutorial2() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        References references(s);
        auto t = course_t6::tutorial2();
        QVERIFY(beginOnBase(s, t, pad(20)));
        widget<QComboBox>(s, "featureOperation")->setCurrentText("Cut");
        widget<QCheckBox>(s, "featureReverse")->setChecked(true); // into the part
        widget<QComboBox>(s, "featureExtent")->setCurrentText("OffsetFromSurface");
        auto face = references.face({1, 0, 0}, -20);
        QVERIFY(choose(widget<QComboBox>(s, "featureDir1Reference"), face));
        widget<QDoubleSpinBox>(s, "featureSurfaceOffset")->setValue(10);
        widget<QCheckBox>(s, "featureOffsetReverse")->setChecked(true);
        QVERIFY(previewAndAccept(s));

        const double whole = t.whole * 1e-9, tolerance = whole * 1e-9;
        const double walled = (t.whole - 400 * 30) * 1e-9, through = (t.whole - 400 * 40) * 1e-9;
        checkNear(measuredVolume(s), walled, tolerance);
        auto pocket = intents(s)[1].toMap();
        auto end = pocket.value("direction1").toMap();
        QCOMPARE(end.value("mode").toString(), QString("OffsetFromSurface"));
        QCOMPARE(end.value("reference").toMap(), face);
        checkNear(end.value("offset").toDouble(), .010, 1e-12);
        QVERIFY(end.value("offset_reverse").toBool());
        undoRedo(s, whole, walled, tolerance);
        if (QTest::currentTestFailed())
            return;

        // The other side of the same face, by editing the accepted feature.
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin({}, pocket.value("id").toString());
        QVERIFY(s.idle());
        QCOMPARE(widget<QDoubleSpinBox>(s, "featureSurfaceOffset")->value(), 10.0);
        QCOMPARE(widget<QComboBox>(s, "featureDir1Reference")->currentData().value<QCborMap>(),
                 face);
        widget<QCheckBox>(s, "featureOffsetReverse")->setChecked(false);
        QVERIFY(previewAndAccept(s));
        QCOMPARE(intents(s).size(), 2);
        QVERIFY(
            !intents(s)[1].toMap().value("direction1").toMap().value("offset_reverse").toBool());
        checkNear(measuredVolume(s), through, tolerance);
        // An offset of 50 into the body would put the end in front of the start: refused.
        refusedEdit(s, 1, "ReferenceMissing", through, tolerance, [&] {
            widget<QCheckBox>(s, "featureOffsetReverse")->setChecked(true);
            widget<QDoubleSpinBox>(s, "featureSurfaceOffset")->setValue(50);
        });
        if (QTest::currentTestFailed())
            return;
        saveReopen(s, "row_cm128_offset_from_surface", through, tolerance);
    }

    // CM-137, Revolve cut. T5 Tutorial 2 revolved 270 degrees as the course does, then a
    // groove 10 wide and 5 deep cut into its diameter 80 step by revolving a rectangle about
    // the same centreline. The groove is not a course step.
    void revolveCutOnT5Tutorial2() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto steps = course_t5::tutorial2();
        auto section = course_t5::sketch(steps);
        auto centreline =
            section.line(section.point({-.13, 0}, true), section.point({.06, 0}, true), true);
        // x = -110..-100 over the step that ends at radius 40; the rectangle stands 5 proud.
        sketch::Sketch groove;
        groove.name = "Groove";
        groove.rectangle({-.110, .035}, {-.100, .045});
        auto grooveAxis =
            groove.line(groove.point({-.13, 0}, true), groove.point({.06, 0}, true), true);
        seed(s, {section, groove});
        auto *panel = s.window->findChild<FeaturePanel *>();
        auto revolve = [&](const sketch::Sketch &profile, const QString &axisLine, double angle,
                           const char *operation) {
            panel->begin("Revolve");
            if (!s.idle())
                return false;
            chooseProfile(s, profile.id);
            if (operation)
                widget<QComboBox>(s, "featureOperation")->setCurrentText(operation);
            auto *axis = widget<QComboBox>(s, "featureRevolveAxis");
            for (int i = 0; i < axis->count(); ++i)
                if (axis->itemData(i).value<QCborMap>().value("entity").toString() == axisLine)
                    axis->setCurrentIndex(i);
            if (axis->currentData().value<QCborMap>().value("entity").toString() != axisLine)
                return false;
            widget<QDoubleSpinBox>(s, "featureAngle")->setValue(angle);
            return previewAndAccept(s);
        };
        QVERIFY(revolve(section, centreline, 270, nullptr));
        const double turn = 1.5 * std::numbers::pi;
        const double solid = turn * moment(steps.outer) * 1e-9, tolerance = solid * 1e-9;
        checkNear(measuredVolume(s), solid, tolerance);

        QVERIFY(revolve(groove, grooveAxis, 360, "Cut"));
        // Pappus on the part of the rectangle inside the step: 10 x (radius 35 to 40).
        const double removed = turn * 10 * (40. * 40 - 35. * 35) / 2 * 1e-9;
        const double grooved = solid - removed;
        checkNear(measuredVolume(s), grooved, tolerance);
        auto cut = intents(s)[1].toMap();
        QCOMPARE(cut.value("kind").toString(), QString("Revolve"));
        QCOMPARE(cut.value("operation").toString(), QString("Cut"));
        QCOMPARE(cut.value("axis").toMap().value("entity").toString(), grooveAxis);
        checkNear(cut.value("direction1").toMap().value("value").toDouble(), 2 * std::numbers::pi,
                  1e-12);
        undoRedo(s, solid, grooved, tolerance);
        if (QTest::currentTestFailed())
            return;
        // Upstream: the course revolve edited from 270 to 180 degrees. The groove is cut
        // again in the smaller body.
        QVERIFY(
            acceptedEdit(s, 0, [&] { widget<QDoubleSpinBox>(s, "featureAngle")->setValue(180); }));
        QCOMPARE(intents(s)[1].toMap(), cut);
        const double half =
            std::numbers::pi * (moment(steps.outer) - 10 * (40. * 40 - 35. * 35) / 2) * 1e-9;
        checkNear(measuredVolume(s), half, tolerance);
        saveReopen(s, "row_cm137_revolve_cut", half, tolerance);
    }

    // CM-142, Open thin profile. The course describes it in text only, so this is a
    // generated example: the T6 Tutorial 2 outline without its bottom line, as an open
    // chain, Mid Plane 100 with a 2 mm wall split about the chain.
    void openThinOnT6Tutorial2Outline() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        sketch::Sketch outline;
        outline.name = "Open outline";
        auto lines = outline.polyline(
            {{-.03, 0}, {-.02, .01}, {-.02, .06}, {.02, .06}, {.02, .01}, {.03, 0}}, false);
        QCOMPARE(lines.size(), 5);
        seed(s, {outline});
        s.window->findChild<FeaturePanel *>()->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, outline.id);
        widget<QComboBox>(s, "featureProfileMode")->setCurrentText("OpenChains");
        widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(100);
        widget<QComboBox>(s, "featureThinMode")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(2);
        QVERIFY(previewAndAccept(s));

        auto f = intents(s)[0].toMap();
        QCOMPARE(f.value("profile").toMap().value("mode").toString(), QString("OpenChains"));
        QCOMPARE(f.value("thin").toMap().value("mode").toString(), QString("Midplane"));
        // A wall split about a mitred chain has the chain's length times its thickness as
        // section, whatever the corners: 2 x sqrt(200) + 50 + 40 + 50 long, 2 thick, 100 deep.
        const double length = 2 * std::sqrt(200.) + 140, expected = length * 2 * 100 * 1e-9;
        auto m = measurement(s);
        checkNear(m.value("volume_m3").toDouble(), expected, expected * 1e-9);
        checkNear(m.value("maximum_m").toArray()[1].toDouble(), .061, 1e-9);
        checkNear(m.value("minimum_m").toArray()[2].toDouble(), -.05, 1e-9);
        checkNear(m.value("maximum_m").toArray()[2].toDouble(), .05, 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        // A 50 mm wall: its inner sides, 25 from uprights only 40 apart, run into each
        // other. The wall is not built self-intersecting: the inner side is trimmed to
        // where the two feet's offsets cross on x = 0, and the section is this polygon.
        QVERIFY(acceptedEdit(
            s, 0, [&] { widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(50); }));
        const double d = 25, r = std::sqrt(.5), k = d / (1 + r);
        const std::vector<std::pair<double, double>> section{
            {-30 - d * r, d * r}, {-20 - k * (1 + r), 10 + k * r}, {-20 - d, 60 + d},
            {20 + d, 60 + d},     {20 + k * (1 + r), 10 + k * r},  {30 + d * r, d * r},
            {30 - d * r, -d * r}, {0, -d * r + (30 - d * r)},      {-30 + d * r, -d * r},
        };
        double twice = 0;
        for (size_t i = 0; i < section.size(); ++i) {
            auto &a = section[i];
            auto &b = section[(i + 1) % section.size()];
            twice += a.first * b.second - b.first * a.second;
        }
        const double thick = std::abs(twice) / 2 * 100 * 1e-9;
        QVERIFY(thick < length * 50 * 100 * 1e-9);
        m = measurement(s);
        checkNear(m.value("volume_m3").toDouble(), thick, thick * 1e-9);
        checkNear(m.value("maximum_m").toArray()[1].toDouble(), .085, 1e-9);
        checkNear(m.value("minimum_m").toArray()[1].toDouble(), -d * r * 1e-3, 1e-9);
        saveReopen(s, "row_cm142_open_thin", thick, thick * 1e-9);
    }

    // CM-143, Thin revolve. T5 Tutorial 2's section about its centreline, 270 degrees as in
    // the course, as a 1 mm wall inside the outline. The course revolves it solid; the thin
    // wall is the change.
    void thinRevolveOnT5Tutorial2() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        auto steps = course_t5::tutorial2();
        auto section = course_t5::sketch(steps);
        auto centreline =
            section.line(section.point({-.13, 0}, true), section.point({.06, 0}, true), true);
        seed(s, {section});
        s.window->findChild<FeaturePanel *>()->begin("Revolve");
        QVERIFY(s.idle());
        chooseProfile(s, section.id);
        auto *axis = widget<QComboBox>(s, "featureRevolveAxis");
        for (int i = 0; i < axis->count(); ++i)
            if (axis->itemData(i).value<QCborMap>().value("entity").toString() == centreline)
                axis->setCurrentIndex(i);
        QCOMPARE(axis->currentData().value<QCborMap>().value("entity").toString(), centreline);
        widget<QDoubleSpinBox>(s, "featureAngle")->setValue(270);
        widget<QComboBox>(s, "featureThinMode")->setCurrentText("OneDirection");
        widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(1);
        widget<QCheckBox>(s, "featureThinReverse")->setChecked(false); // inward
        QVERIFY(previewAndAccept(s));

        auto f = intents(s)[0].toMap();
        QCOMPARE(f.value("kind").toString(), QString("Revolve"));
        auto thin = f.value("thin").toMap();
        QCOMPARE(thin.value("mode").toString(), QString("OneDirection"));
        checkNear(thin.value("thickness").toDouble(), .001, 1e-12);
        // Pappus on the wall: the section less the section moved 1 mm inward.
        auto cavity = course_t5::offset(steps, 1);
        QVERIFY(cavity.valid);
        for (auto &e : cavity.profile.outer)
            QVERIFY(!e.arc);
        const double turn = 1.5 * std::numbers::pi;
        const double solid = turn * moment(steps.outer) * 1e-9;
        const double expected = solid - turn * moment(cavity.profile.outer) * 1e-9;
        QVERIFY(expected > 0 && expected < solid);
        checkNear(measuredVolume(s), expected, expected * 1e-9);
        undoRedo(s, -1, expected, expected * 1e-9);
        if (QTest::currentTestFailed())
            return;
        // A 2.5 mm wall is half the 5 mm steps: their two sides meet and the wall has no
        // cavity left there. Refused, model kept.
        refusedEdit(s, 0, "InvalidGeometry", expected, expected * 1e-9,
                    [&] { widget<QDoubleSpinBox>(s, "featureThickness1")->setValue(2.5); });
        if (QTest::currentTestFailed())
            return;
        // The angle edited from 270 to 180 degrees: two thirds of the wall.
        QVERIFY(
            acceptedEdit(s, 0, [&] { widget<QDoubleSpinBox>(s, "featureAngle")->setValue(180); }));
        QCOMPARE(intents(s)[0].toMap().value("thin").toMap(), thin);
        const double half = expected * 2 / 3;
        checkNear(measuredVolume(s), half, half * 1e-9);
        saveReopen(s, "row_cm143_thin_revolve", half, half * 1e-9);
    }

    // CM-148, Standalone draft. T8 names the feature without a dimensioned example, so the
    // body is a course one: the T6 Tutorial 2 base. Both end faces (z = +-50) are drafted 5
    // degrees about the bottom face, pulled along the upright's edge line (+Y); then the
    // accepted draft is edited to lean outward.
    void standaloneDraftOnT6Tutorial2() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        References references(s);
        auto t = course_t6::tutorial2();
        // The base sketch's line from (20, 10) up to (20, 60) gives the pull direction.
        QString upright;
        for (auto &e : t.base.entities)
            if (e.kind == "Line") {
                auto a = t.base.entity(e.a).point, b = t.base.entity(e.b).point;
                if (std::hypot(a.x - .02, a.y - .01) < 1e-12 &&
                    std::hypot(b.x - .02, b.y - .06) < 1e-12)
                    upright = e.id;
            }
        QVERIFY(!upright.isEmpty());
        seed(s, {t.base});
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Extrude");
        QVERIFY(s.idle());
        chooseProfile(s, t.base.id);
        widget<QComboBox>(s, "featureExtent")->setCurrentText("Midplane");
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(100);
        QVERIFY(previewAndAccept(s));

        panel->begin("Draft");
        QVERIFY(s.idle());
        QVERIFY(panel->active());
        widget<QDoubleSpinBox>(s, "draftStandaloneAngle")->setValue(5);
        widget<QCheckBox>(s, "draftStandaloneOutward")->setChecked(false);
        auto bottom = references.face({0, 1, 0}, 0);
        QVERIFY(choose(widget<QComboBox>(s, "draftNeutral"), bottom));
        auto *pull = widget<QComboBox>(s, "draftPull");
        for (int i = 0; i < pull->count(); ++i)
            if (pull->itemData(i).value<QCborMap>().value("entity").toString() == upright)
                pull->setCurrentIndex(i);
        QCOMPARE(pull->currentData().value<QCborMap>().value("entity").toString(), upright);
        auto front = references.face({0, 0, 1}, 50), back = references.face({0, 0, 1}, -50);
        QVERIFY(!front.isEmpty() && !back.isEmpty());
        int ticked = 0;
        QTimer::singleShot(0, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog || dialog->objectName() != "featureDraftFacesDialog")
                return;
            auto *list = dialog->findChild<QListWidget *>("featureDraftFaceList");
            for (int i = 0; list && i < list->count(); ++i) {
                auto reference = list->item(i)->data(Qt::UserRole).value<QCborMap>();
                bool wanted = reference == front || reference == back;
                list->item(i)->setCheckState(wanted ? Qt::Checked : Qt::Unchecked);
                ticked += wanted;
            }
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        });
        widget<QPushButton>(s, "featureSelectDraftFaces")->click();
        QCOMPARE(ticked, 2);
        QVERIFY(previewAndAccept(s));

        // At height y the section is 60 - 2y wide below 10 and 40 above, and each drafted
        // end moves y tan(5 deg): the volume changes by
        // k (int_0^10 (60 - 2y) 2y dy + int_10^60 40 * 2y dy) = k (14000 / 3 + 140000).
        const double k = std::tan(5 * std::numbers::pi / 180);
        const double whole = t.whole * 1e-9, change = k * (14000. / 3 + 140000) * 1e-9,
                     tolerance = whole * 1e-9;
        auto draft = intents(s)[1].toMap();
        QCOMPARE(draft.value("kind").toString(), QString("Draft"));
        QCOMPARE(draft.value("neutral").toMap(), bottom);
        QCOMPARE(draft.value("pull").toMap().value("entity").toString(), upright);
        QCOMPARE(draft.value("faces").toArray().size(), 2);
        checkNear(draft.value("angle").toDouble(), 5 * std::numbers::pi / 180, 1e-12);
        QVERIFY(!draft.value("outward").toBool());
        auto m = measurement(s);
        checkNear(m.value("volume_m3").toDouble(), whole - change, tolerance);
        // The faces hinge on the bottom face: the ends stay at z = +-50 there.
        checkNear(m.value("maximum_m").toArray()[2].toDouble(), .05, 1e-9);
        checkNear(m.value("minimum_m").toArray()[2].toDouble(), -.05, 1e-9);
        undoRedo(s, whole, whole - change, tolerance);
        if (QTest::currentTestFailed())
            return;

        panel->begin({}, draft.value("id").toString());
        QVERIFY(s.idle());
        QCOMPARE(widget<QDoubleSpinBox>(s, "draftStandaloneAngle")->value(), 5.0);
        widget<QCheckBox>(s, "draftStandaloneOutward")->setChecked(true);
        QVERIFY(previewAndAccept(s));
        QCOMPARE(intents(s).size(), 2);
        QVERIFY(intents(s)[1].toMap().value("outward").toBool());
        QCOMPARE(intents(s)[1].toMap().value("faces").toArray(), draft.value("faces").toArray());
        m = measurement(s);
        checkNear(m.value("volume_m3").toDouble(), whole + change, tolerance);
        // Leaning outward, the top of each end is 60 tan(5 deg) further out.
        checkNear(m.value("maximum_m").toArray()[2].toDouble(), (50 + 60 * k) * 1e-3, 1e-9);
        checkNear(m.value("minimum_m").toArray()[2].toDouble(), -(50 + 60 * k) * 1e-3, 1e-9);
        // 45 degrees inward would bring the two ends together below the top (60 tan 45 >
        // 50): refused, model kept.
        refusedEdit(s, 1, "InvalidGeometry", whole + change, tolerance, [&] {
            widget<QCheckBox>(s, "draftStandaloneOutward")->setChecked(false);
            widget<QDoubleSpinBox>(s, "draftStandaloneAngle")->setValue(45);
        });
        if (QTest::currentTestFailed())
            return;
        // Upstream: the base's Mid Plane 100 edited to 120 moves both drafted faces to
        // z = +-60. The draft follows them: the same 5 degrees outward on the longer base.
        // The ends now hinge at z = +-60 on the bottom face, so the drafted change is the
        // same and the top of each end reaches 60 tan(5 deg) further out.
        const auto drafted = intents(s)[1].toMap();
        const double longer = upstreamFollowed(s, whole + change, tolerance);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(withoutTokens(intents(s)[1]), withoutTokens(drafted));
        QVERIFY(intents(s)[1].toMap().value("faces") != drafted.value("faces"));
        m = measurement(s);
        checkNear(m.value("maximum_m").toArray()[2].toDouble(), (60 + 60 * k) * 1e-3, 1e-9);
        saveReopen(s, "row_cm148_standalone_draft", longer, tolerance);
    }
};

int main(int argc, char **argv) {
    return cm5_native::run<CourseRowsCM5>(argc, argv);
}
#include "course_rows_cm5.moc"

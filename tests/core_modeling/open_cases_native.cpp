// CM2-D: the two app bugs CM2-C recorded, natively, and the CM2 acceptance cases CM2-C left
// open. Nothing is seeded: geometry is drawn with canvas clicks with Grid snap on, picked on
// the canvas and edited through the Sketch PropertyManager.
//  1. A refused Dynamic extend with the Trim tool still active does not block Finish Sketch.
//  2. A Radius dimension's label shows its value as soon as it is added, before any solve.
#include "NativeCM5.hpp"
#include <QGroupBox>

using namespace cad;
using namespace cm5_native;

namespace {
QPoint at(Drawing &d, sketch::Vec2 mm) {
    return d.canvas->screen({mm.x * 1e-3, mm.y * 1e-3}).toPoint();
}
bool select(Drawing &d, const std::vector<sketch::Vec2> &picks, sketch::Vec2 empty, int count) {
    d.pick("Select / drag");
    QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, empty));
    for (auto p : picks)
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::ControlModifier, at(d, p));
    if (int(d.list->selectedItems().size()) != count) {
        QStringList chosen;
        for (auto *item : d.list->selectedItems())
            chosen.append(item->text());
        qWarning() << "Canvas picks selected" << chosen << "expected" << count;
        return false;
    }
    return true;
}
QString picked(Drawing &d, sketch::Vec2 on, sketch::Vec2 empty) {
    if (!select(d, {on}, empty, 1))
        return {};
    return d.list->selectedItems().front()->data(Qt::UserRole).toString();
}
bool begin(SessionCM5 &s, Drawing &d, sketch::Vec2 low, sketch::Vec2 high) {
    if (!d.begin())
        return false;
    auto *grid = s.window->command("sketch.grid");
    if (!grid->isChecked())
        grid->trigger();
    return grid->isChecked() && d.show(low, high);
}
QStringList rowsText(Drawing &d) {
    QStringList out;
    for (int i = 0; i < d.list->count(); ++i)
        out.append(d.list->item(i)->text());
    return out;
}
sketch::Vec2 mm(const sketch::Sketch &s, const QString &point) {
    auto p = s.entity(point).point;
    return {p.x * 1e3, p.y * 1e3};
}
bool near(sketch::Vec2 a, sketch::Vec2 b, double tol) {
    return std::hypot(a.x - b.x, a.y - b.y) <= tol;
}
bool hasLine(const sketch::Sketch &s, sketch::Vec2 p, sketch::Vec2 q, double tol) {
    for (auto &e : s.entities)
        if (e.kind == "Line" && !e.construction) {
            auto a = mm(s, e.a), b = mm(s, e.b);
            if ((near(a, p, tol) && near(b, q, tol)) || (near(a, q, tol) && near(b, p, tol)))
                return true;
        }
    qWarning() << "No line" << p.x << p.y << "-" << q.x << q.y;
    return false;
}
} // namespace

class OpenCasesNative : public QObject {
    Q_OBJECT
    SessionCM5 s;
    const double exact = 1e-9;
    void artifact(const QString &name) {
        if (!qEnvironmentVariableIsSet("CAD_ARTIFACT_DIR"))
            return;
        auto out = qEnvironmentVariable("CAD_ARTIFACT_DIR");
        QDir().mkpath(out);
        s.window->grab().save(out + "/" + name + ".png");
    }

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
        QVERIFY(s.start());
    }
    void cleanup() {
        auto *panel = s.window->findChild<SketchPanel *>();
        if (panel->active()) {
            panel->discard();
            s.idle();
        }
    }

    // Bug 1: Dynamic extend with nothing beyond the clicked end is refused by the worker.
    // With the Trim tool still active and nothing dismissed, Finish Sketch finishes.
    void refusedExtendThenFinish() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-10, -10}, {40, 20}));
        const sketch::Vec2 empty{35, 15};
        QCOMPARE(int(d.lines({{0, 0}, {20, 0}}).size()), 1);
        QCOMPARE(int(d.lines({{-5, -4}, {-5, 4}}).size()), 1);
        auto line = picked(d, {10, 0}, empty);
        QVERIFY(!line.isEmpty());
        d.pick("Trim / extend");
        widget<QComboBox>(s, "lineEditMode")->setCurrentText("Dynamic extend");
        auto *sources = widget<QComboBox>(s, "lineEditSource");
        sources->setCurrentIndex(sources->findData(line));
        widget<QListWidget>(s, "lineEditBoundaries")->clearSelection();
        auto before = rowsText(d);
        QTest::mouseClick(d.canvas, Qt::LeftButton, Qt::NoModifier, at(d, {17, 0}));
        auto *context = widget<QLabel>(s, "sketchContext");
        QVERIFY(wait(
            [&] {
                return !s.client->outstanding() &&
                       (s.client->state().message.startsWith("ReferenceMissing") ||
                        context->text().contains("ReferenceMissing"));
            },
            5000));
        QVERIFY(!widget<QPushButton>(s, "applyLineEdit")->isEnabled());
        QCOMPARE(rowsText(d), before);
        QVERIFY(s.window->command("sketch.tool.Trim / extend")->isChecked());
        auto done = d.finish();
        QVERIFY2(done, qPrintable(context->text()));
        QVERIFY(hasLine(*done, {0, 0}, {20, 0}, exact));
        QVERIFY(hasLine(*done, {-5, -4}, {-5, 4}, exact));
    }

    // Bug 2: a Radius relation of 25 mm added in the PropertyManager is labelled 25 mm at
    // once, before the worker has solved the draft.
    void radiusLabelBeforeSolve() {
        Drawing d(s);
        QVERIFY(begin(s, d, {-30, -30}, {30, 30}));
        int bore = d.circle({0, 0}, {20, 0});
        QVERIFY(bore >= 0);
        QVERIFY(d.relate("Radius", {bore}, "25 mm"));
        d.canvas->repaint();
        auto labels = d.canvas->dimensionLabels();
        artifact("cm2d-radius-label");
        QVERIFY2(labels.contains("Radius 25 mm"), qPrintable(labels.join(" | ")));
        auto done = d.finish();
        QVERIFY(done);
        bool radius = false;
        for (auto &e : done->entities)
            radius = radius || (e.kind == "Circle" && std::abs(e.radius - 0.025) <= 1e-12);
        QVERIFY(radius);
    }
};

int main(int argc, char **argv) {
    return run<OpenCasesNative>(argc, argv);
}

#include "open_cases_native.moc"

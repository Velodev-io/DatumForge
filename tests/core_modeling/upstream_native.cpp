// CM1 upstream edits on a converted sketch, natively. Each case starts from a drawn 60 x 30 mm
// plate with two 5 mm holes, A at (15, 15) and B at (45, 15), extruded 10 mm. Hole A's top
// edge is converted (Convert Entities through the Support editor) into a new sketch, and a
// drawn ring there is Concentric with the converted circle.
//
// topologyRepair: Edit Sketch on the plate's sketch deletes hole A. Finish Sketch is refused:
// the conversion's source edge is gone. "Repair supports in this sketch draft" opens the
// Support editor on that draft; the conversion's source inspects as Missing, hole B's top edge
// is chosen as its explicit replacement, previewed and applied. The ring then follows hole B.
// Saved, closed and reopened.
//
// Before that, Edit Feature makes the extrude 14 mm deep: hole B's top edge matches hole A's by
// structure, so the reference cannot follow and the preview is refused (nothing is guessed).
//
// featureEdits: the plate has hole A only. From the FeatureManager,
//  - Edit Feature changes the extrude's depth to 14 mm: the reference follows (same topology,
//    one matching edge);
//  - Suppress on the extrude suppresses the converted sketch with it (SP-Q); Unsuppress with
//    Dependents brings both back;
//  - Delete on the extrude is refused: the converted sketch still needs its edge, and the part
//    is unchanged (SP-J keeps no dangling references).
#include "NativeCM5.hpp"
#include <QMenu>
#include <QMessageBox>

using namespace cad;
using namespace cm5_native;

namespace {
sketch::Sketch sketchOf(SessionCM5 &s, const QString &id) {
    for (auto &sk : sketch::parse(s.document().value("sketches").toArray()))
        if (sk.id == id)
            return sk;
    return {};
}
int rowOf(Drawing &d, const QString &id) {
    for (int i = 0; i < d.list->count(); ++i)
        if (d.id(i) == id)
            return i;
    return -1;
}
bool previewApply(QDialog *dialog) {
    QTest::mouseClick(dialog->findChild<QPushButton *>("supportPreview"), Qt::LeftButton);
    auto *apply = dialog->findChild<QPushButton *>("supportApply");
    if (!wait([&] { return apply->isEnabled(); })) {
        qWarning() << "Support preview refused:"
                   << dialog->findChild<QLabel *>("supportStatus")->text();
        return false;
    }
    QTest::mouseClick(apply, Qt::LeftButton);
    return wait([&] { return !dialog->isVisible(); });
}
// Inspects source `row` and chooses its candidate of `type` nearest `centre` (metres, within
// 1 mm). `state` receives the inspection's reference state.
bool chooseNear(SessionCM5 &s, QDialog *d, int row, const QString &type, sketch::Vec3 centre,
                QString *state = nullptr) {
    d->findChild<QListWidget *>("supportSources")->setCurrentRow(row);
    auto *inspect = d->findChild<QPushButton *>("supportInspect0");
    wait([&] { return inspect->isEnabled(); });
    QSignalSpy spy(s.client, &Client::supportReferenceResolution);
    inspect->click();
    if (!wait([&] { return !spy.empty() && !s.client->outstanding(); }))
        return false;
    auto inspection = spy[0][0].value<QCborMap>();
    if (state)
        *state = inspection.value("state").toString();
    QCborMap chosen;
    double nearest = 1e-3;
    for (auto value : inspection.value("descriptions").toArray()) {
        auto m = value.toMap();
        auto c = m.value("center_si").toArray();
        double off = std::hypot(c[0].toDouble() - centre[0], c[1].toDouble() - centre[1],
                                c[2].toDouble() - centre[2]);
        if (m.value("geometry_type") != type || off >= nearest)
            continue;
        nearest = off;
        chosen = m.value("reference").toMap();
    }
    auto *choices = d->findChild<QComboBox *>("supportReplacements");
    int index = choices->findData(QVariant::fromValue(chosen));
    if (chosen.empty() || index < 0) {
        qWarning() << "No" << type << "candidate near" << centre[0] << centre[1] << centre[2];
        return false;
    }
    choices->setCurrentIndex(index);
    return true;
}
QTreeWidgetItem *treeRow(SessionCM5 &s, const QString &text) {
    auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if ((*it)->text(0) == text)
            return *it;
    return nullptr;
}
// Right-click a FeatureManager row and choose `entry` from its menu.
bool treeMenu(SessionCM5 &s, const QString &row, const QString &entry) {
    auto *tree = s.window->findChild<QTreeWidget *>("modelTree");
    auto *item = treeRow(s, row);
    if (!item) {
        qWarning() << "No FeatureManager row" << row;
        return false;
    }
    bool chosen = false;
    QTimer poll;
    poll.setInterval(20);
    int tries = 0;
    QObject::connect(&poll, &QTimer::timeout, [&] {
        if (++tries > 150)
            poll.stop();
        if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
            poll.stop();
            for (auto *action : menu->actions())
                if (action->text() == entry && action->isEnabled()) {
                    chosen = true;
                    action->trigger();
                }
            menu->close();
        }
    });
    poll.start();
    tree->scrollToItem(item);
    emit tree->customContextMenuRequested(tree->visualItemRect(item).center());
    wait([&] { return !poll.isActive(); }, 4000);
    if (!chosen)
        qWarning() << "Menu entry not offered:" << row << entry;
    return chosen;
}
struct Plate {
    sketch::Sketch base;
    QString holeA, plate, converted, ring, circle;
    // The drawn hole centres (metres): clicks land on screen pixels, not exact millimetres.
    sketch::Vec2 centreA, centreB;
    double volume = 0;
};
// The plate with hole A (and hole B when `twoHoles`), hole A converted, and a ring Concentric
// with the converted circle.
std::optional<Plate> build(SessionCM5 &s, Drawing &d, bool twoHoles) {
    Plate p;
    if (!d.begin("XY") || !d.show({-5, -35}, {65, 35}))
        return {};
    if (d.lines({{0, 0}, {60, 0}, {60, 30}, {0, 30}, {0, 0}}).size() != 4)
        return {};
    int a = d.circle({15, 15}, {20, 15}), b = twoHoles ? d.circle({45, 15}, {50, 15}) : a;
    if (a < 0 || b < 0)
        return {};
    p.holeA = d.id(a);
    if (!d.solve(false))
        return {};
    auto base = d.finish();
    if (!base)
        return {};
    p.base = *base;
    p.centreA = base->entity(base->entity(d.id(a)).a).point;
    p.centreB = base->entity(base->entity(d.id(b)).a).point;
    auto *panel = s.window->findChild<FeaturePanel *>();
    panel->begin("Extrude");
    if (!s.idle())
        return {};
    chooseProfile(s, base->id);
    widget<QDoubleSpinBox>(s, "featureDepth")->setValue(10);
    if (!previewAndAccept(s))
        return {};
    p.plate = intents(s)[0].toMap().value("id").toString();
    p.volume = measuredVolume(s);

    bool applied = false;
    auto modal = test::whenModal(
        s.window.get(),
        [&](QDialog *dialog) {
            dialog->findChild<QComboBox *>("supportKind")->setCurrentText("Convert Entities");
            auto *target = dialog->findChild<QComboBox *>("supportTarget");
            target->setCurrentIndex(target->findData(QString()));
            auto *box0 = dialog->findChild<QComboBox *>("supportReference0");
            int row = -1;
            for (int i = 0; i < box0->count(); ++i) {
                auto m = box0->itemData(i).value<QCborMap>();
                if (m.value("object") == p.plate && m.value("role") == "Edge")
                    row = i;
            }
            auto *addSource = dialog->findChild<QPushButton *>("supportAddSource");
            if (row >= 0) {
                box0->setCurrentIndex(row);
                if (wait([&] { return addSource->isEnabled(); }))
                    addSource->click();
            }
            if (row < 0 || !chooseNear(s, dialog, 0, "Curve", {p.centreA.x, p.centreA.y, .01})) {
                dialog->reject();
                return;
            }
            applied = previewApply(dialog);
            if (!applied)
                dialog->reject();
        },
        "supportEditor");
    s.window->command("supports.edit")->trigger();
    if (!s.idle() || !applied)
        return {};
    auto supports = model::editableSupports(s.document());
    if (supports.conversions.size() != 1)
        return {};
    p.converted = supports.conversions[0].sketch;
    for (auto &e : sketchOf(s, p.converted).entities)
        if (e.kind == "Circle")
            p.circle = e.id;
    if (p.circle.isEmpty() || !d.edit(p.converted) || !d.show({-5, -35}, {65, 35}))
        return {};
    int ring = d.circle({15, -12}, {21, -12});
    if (ring < 0)
        return {};
    p.ring = d.id(ring);
    if (!d.relate("Concentric", {ring, rowOf(d, p.circle)}) || !d.solve(false) || !d.finish())
        return {};
    return p;
}
sketch::Vec2 centreOf(const sketch::Sketch &sk, const QString &circle) {
    return sk.entity(sk.entity(circle).a).point;
}
} // namespace

class UpstreamNative : public QObject {
    Q_OBJECT

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QVERIFY(QGuiApplication::platformName() == "cocoa");
    }
    void topologyRepair() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Drawing d(s);
        auto p = build(s, d, true);
        QVERIFY(p);
        auto converted = sketchOf(s, p->converted);
        QVERIFY(sketch::length(centreOf(converted, p->circle), p->centreA) < 1e-9);
        QVERIFY(sketch::length(centreOf(converted, p->ring), p->centreA) < 1e-9);

        // With two alike holes, a depth edit cannot follow hole A's edge: hole B's top edge
        // matches it by structure, so nothing is guessed and the edit is refused.
        auto *features = s.window->findChild<FeaturePanel *>();
        QVERIFY(treeMenu(s, "Boss-Extrude1", "Edit Feature"));
        QVERIFY(s.idle() && features->active());
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(14);
        features->preview();
        QVERIFY(s.idle());
        QVERIFY2(s.client->state().message.contains("ReferenceMissing"),
                 qPrintable(s.client->state().message));
        QVERIFY(!widget<QPushButton>(s, "acceptFeatureButton")->isEnabled());
        QTest::mouseClick(widget<QPushButton>(s, "cancelFeatureButton"), Qt::LeftButton);
        QVERIFY(s.idle() && !features->active());
        checkNear(measuredVolume(s), p->volume, 1e-12);

        // Upstream: hole A is deleted from the plate's sketch. Its converted edge is gone, so
        // Finish Sketch is refused and the part is unchanged.
        auto revision = s.client->state().revision;
        QVERIFY(d.edit(p->base.id));
        d.pick("Select / drag");
        d.list->clearSelection();
        d.list->item(rowOf(d, p->holeA))->setSelected(true);
        QTest::mouseClick(widget<QPushButton>(s, "deleteSelectedEntity"), Qt::LeftButton);
        QVERIFY(s.idle());
        QCOMPARE(rowOf(d, p->holeA), -1);
        s.window->command("sketch.finish")->trigger();
        QVERIFY(s.idle());
        auto refusal = s.client->state().message;
        QVERIFY2(refusal.contains("ReferenceMissing"), qPrintable(refusal));
        QCOMPARE(s.client->state().revision, revision);
        QVERIFY(d.panel->active());

        // Explicit repair from the draft: the source is Missing; hole B's edge replaces it.
        auto *repair = widget<QPushButton>(s, "sketchRepairSupports");
        QVERIFY(wait([&] { return repair->isVisible() && repair->isEnabled(); }));
        bool entered = false, applied = false;
        QString state;
        auto modal = test::whenModal(
            s.window.get(),
            [&](QDialog *dialog) {
                entered = true;
                dialog->findChild<QComboBox *>("supportKind")->setCurrentText("Convert Entities");
                auto *item = dialog->findChild<QComboBox *>("supportItem");
                auto conversion = model::editableSupports(s.document()).conversions[0].id;
                item->setCurrentIndex(item->findData(conversion));
                if (item->currentData().toString() != conversion ||
                    !chooseNear(s, dialog, 0, "Curve", {p->centreB.x, p->centreB.y, .01}, &state)) {
                    dialog->reject();
                    return;
                }
                applied = previewApply(dialog);
                if (!applied)
                    dialog->reject();
            },
            "supportEditor");
        QTest::mouseClick(repair, Qt::LeftButton);
        QVERIFY(entered && s.idle());
        QCOMPARE(state, QString("Missing"));
        QVERIFY2(applied, qPrintable(s.client->state().message));
        QCOMPARE(s.client->state().revision, revision + 1);

        // The plate has one hole; the conversion follows hole B and the ring with it.
        auto base = sketchOf(s, p->base.id);
        int circles = 0;
        for (auto &e : base.entities)
            circles += e.kind == "Circle";
        QCOMPARE(circles, 1);
        converted = sketchOf(s, p->converted);
        QVERIFY(sketch::length(centreOf(converted, p->circle), p->centreB) < 1e-9);
        QVERIFY(sketch::length(centreOf(converted, p->ring), p->centreB) < 1e-9);
        double radius = p->base.entity(p->holeA).radius,
               hole = std::numbers::pi * radius * radius * .01;
        checkNear(measuredVolume(s), p->volume + hole, 1e-12);
        if (d.panel->active())
            s.window->command("sketch.cancel")->trigger();
        auto sketches = s.document().value("sketches").toArray();
        saveReopen(s, "upstream-repair", p->volume + hole, 1e-12);
        QCOMPARE(s.document().value("sketches").toArray(), sketches);
    }
    void featureEdits() {
        SessionCM5 s;
        if (!s.start("mm") || !s.client) {
            QFAIL("Disposable worker session failed to start");
            return;
        }
        Drawing d(s);
        auto p = build(s, d, false);
        QVERIFY(p);
        auto name = treeRow(s, "Boss-Extrude1") ? QString("Boss-Extrude1") : QString();
        QVERIFY2(!name.isEmpty(), "No Boss-Extrude1 row");

        // Edit Feature: 14 mm deep. Topology is kept, so the converted edge follows.
        auto revision = s.client->state().revision;
        QVERIFY(treeMenu(s, name, "Edit Feature"));
        QVERIFY(s.idle());
        widget<QDoubleSpinBox>(s, "featureDepth")->setValue(14);
        QVERIFY(previewAndAccept(s));
        QCOMPARE(s.client->state().revision, revision + 1);
        checkNear(measuredVolume(s), p->volume * 1.4, 1e-12);
        auto converted = sketchOf(s, p->converted);
        QVERIFY(sketch::length(centreOf(converted, p->circle), p->centreA) < 1e-9);
        QVERIFY(sketch::length(centreOf(converted, p->ring), p->centreA) < 1e-9);

        // Suppress the extrude: the converted sketch is suppressed with it.
        QVERIFY(treeMenu(s, name, "Suppress"));
        QVERIFY(s.idle());
        auto supports = model::editableSupports(s.document());
        QVERIFY2(supports.suppressed.contains(p->converted),
                 qPrintable(supports.suppressed.join(", ") + " / " + s.client->state().message));
        QCOMPARE(s.client->state().revision, revision + 2);
        QVERIFY(treeMenu(s, name, "Unsuppress with Dependents"));
        QVERIFY(s.idle());
        supports = model::editableSupports(s.document());
        QVERIFY2(supports.suppressed.isEmpty(), qPrintable(supports.suppressed.join(", ")));
        checkNear(measuredVolume(s), p->volume * 1.4, 1e-12);

        // Delete the extrude: refused, the converted sketch still needs its edge.
        revision = s.client->state().revision;
        bool confirmed = false;
        auto modal = test::whenModal(
            s.window.get(),
            [&](QDialog *box) {
                confirmed = true;
                box->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Yes)->click();
            },
            "confirmDeleteFeature");
        QVERIFY(treeMenu(s, name, "Delete..."));
        QVERIFY(confirmed && s.idle());
        // The Rebuild error box explains the refusal; the part is unchanged.
        QMessageBox *box = nullptr;
        QVERIFY(wait([&] {
            box = s.window->findChild<QMessageBox *>("intentChangeFailed");
            return box && box->isVisible();
        }));
        QVERIFY2(box->text().contains("ReferenceMissing"), qPrintable(box->text()));
        box->close();
        QCOMPARE(s.client->state().revision, revision);
        QCOMPARE(intents(s).size(), qsizetype(1));
        QCOMPARE(model::editableSupports(s.document()).conversions.size(), size_t(1));
        auto sketches = s.document().value("sketches").toArray();
        saveReopen(s, "upstream-edits", p->volume * 1.4, 1e-12);
        QCOMPARE(s.document().value("sketches").toArray(), sketches);
    }
};

int main(int argc, char **argv) {
    return cm5_native::run<UpstreamNative>(argc, argv);
}
#include "upstream_native.moc"

// CM9-A Hole Wizard on the builtin-2 catalog, natively. A 60 x 60 x 20 mm block and a hole
// point sketch are seeded; every hole is then chosen through the Hole Wizard's catalog
// controls (dataset, standard, type, size, fit; some sizes through the catalog search), previewed
// and accepted. The exact volume of each cut is compared with the analytic volume of the
// catalog sizes, the stored sizing names builtin-2, and the hole is undone for the next case.
// One hole is reopened for editing to check the stored selection is shown, and one is saved and
// reopened.
#include "NativeCM5.hpp"
#include "features/Catalogs.hpp"
#include "geometry/occt/ModelingFeatures.hpp"
#include "geometry/occt/SupportReferences.hpp"
#include <BRepAdaptor_Surface.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>

using namespace cad;
using namespace cm5_native;

namespace {
constexpr double mm = 1e-3, in = 0.0254, side = 60 * mm, height = 20 * mm;
const double block = side * side * height;

struct Case {
    const char *dataset, *standard, *type, *size, *fit, *search;
};

// Volume the hole removes from the block, from the builtin-2 values.
double removed(const features::HoleCatalogResolved &r) {
    const double pi = std::numbers::pi;
    const double d = r.diameter;
    if (r.family == "Counterbore")
        return pi / 4 *
               (*r.counterbore_diameter * *r.counterbore_diameter * *r.counterbore_depth +
                d * d * (height - *r.counterbore_depth));
    if (r.family == "Countersink") {
        const double D = *r.countersink_diameter;
        const double h = (D - d) / 2 / std::tan(*r.countersink_angle / 2);
        return pi * h / 12 * (D * D + D * d + d * d) + pi / 4 * d * d * (height - h);
    }
    return pi / 4 * d * d * height;
}

domain::GeometryReference topFace(const TopoDS_Shape &shape, QString object) {
    auto r = support_fixture::ref(object, "Face");
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        BRepAdaptor_Surface surf(TopoDS::Face(ex.Current()));
        if (surf.GetType() == GeomAbs_Plane &&
            std::abs(surf.Plane().Location().Z() - height / mm) < 1e-6) {
            r.topology = geometry::supportToken(ex.Current());
            return r;
        }
    }
    return r;
}

bool choose(QComboBox *box, const QString &text) {
    const int index = box->findText(text);
    if (index < 0) {
        qWarning() << box->objectName() << "has no" << text;
        return false;
    }
    box->setCurrentIndex(index);
    return true;
}
} // namespace

class CatalogNative : public QObject {
    Q_OBJECT
    SessionCM5 s;
    QString sketchId, baseId;
    domain::GeometryReference face;

    bool selectReference(const char *id, const QCborMap &ref) {
        auto *box = widget<QComboBox>(s, id);
        for (int i = 0; box && i < box->count(); ++i)
            if (box->itemData(i).value<QCborMap>() == ref) {
                box->setCurrentIndex(i);
                return true;
            }
        return false;
    }

    // Opens the Hole Wizard on the seeded block and chooses the case through its controls.
    bool openHole(const Case &c) {
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("Hole");
        if (!s.idle() || !panel->active())
            return false;
        chooseProfile(s, sketchId);
        if (!s.idle() || !selectReference("holePlacementFace", face.map()))
            return false;
        widget<QCheckBox>(s, "holeCustomSizing")->setChecked(false);
        if (!choose(widget<QComboBox>(s, "holeDataset"), c.dataset) ||
            !choose(widget<QComboBox>(s, "holeStandard"), c.standard) ||
            !choose(widget<QComboBox>(s, "holeType"), c.type))
            return false;
        auto *size = widget<QComboBox>(s, "holeSize");
        if (c.search) {
            // The catalog search ranks exact matches first in the long size lists.
            widget<QLineEdit>(s, "holeCatalogSearch")->setText(QString::fromLatin1(c.search));
            if (size->currentText() != QLatin1String(c.size) ||
                !widget<QLabel>(s, "holeCatalogMatches")->text().contains(c.size)) {
                qWarning() << "Search" << c.search << "chose" << size->currentText();
                return false;
            }
            widget<QLineEdit>(s, "holeCatalogSearch")->clear();
        } else if (!choose(size, c.size)) {
            return false;
        }
        if (!choose(widget<QComboBox>(s, "holeFit"), c.fit))
            return false;
        return choose(widget<QComboBox>(s, "holeTermination"), "ThroughAll");
    }

  private slots:
    void initTestCase() {
        if (qEnvironmentVariableIsSet("CAD_NATIVE_TEST"))
            QCOMPARE(QGuiApplication::platformName(), QString("cocoa"));
        QVERIFY(s.start());
        sketch::Sketch rect;
        rect.name = "Block";
        rect.rectangle({0, 0}, {side, side});
        sketch::Sketch points;
        points.name = "HolePoints";
        points.frame.origin = {0, 0, height};
        points.point({side / 2, side / 2});
        sketchId = points.id;
        auto ext = modeling_fixture::extrude(rect.id);
        ext.insert(QStringLiteral("direction1"), modeling_fixture::blind(height));
        baseId = ext.value("id").toString();
        auto model = model::editSupportedSketches(
            s.document(), sketch::encode(std::vector<sketch::Sketch>{rect, points}));
        s.client->projectCommand(
            "SetModelSupports",
            sketch::fields({{"model", model.map()}, {"intents", QCborArray{ext}}}));
        QVERIFY(s.idle());
        auto evaluated = geometry::evaluateModeling(model, QCborArray{ext});
        face = topFace(evaluated.part.bodies[0].shape, baseId);
        QVERIFY(!face.topology.isEmpty());
        checkNear(measuredVolume(s), block, 1e-12);
    }

    void holes_data() {
        QTest::addColumn<int>("index");
        static const Case cases[] = {
            {"iso", "ISO 4762", "SocketHeadCapScrew", "M3", "Fine", nullptr},
            {"iso", "ISO 4762", "SocketHeadCapScrew", "M16", "Medium", "m16"},
            {"iso", "ISO 10642", "CountersunkHeadScrew", "M6", "Medium", nullptr},
            {"iso", "ISO 273", "ClearanceHole", "M42", "Coarse", nullptr},
            {"iso", "ISO 965-1", "TappedHole", "M12", "Normal", "M12"},
            {"iso", "ISO 965-1", "TappedHole", "M42x3.0", "Normal", "m42x3"},
            {"din", "DIN 7991", "CountersunkHeadScrew", "M10", "Fine", nullptr},
            {"din", "DIN 13-1", "TappedHole", "M2.5", "Normal", nullptr},
            {"ansi_metric", "B18.3.1M", "SocketHeadCapScrew", "M10", "Loose", nullptr},
            {"ansi_metric", "B18.3.4M", "SocketButtonHeadCapScrew", "M4", "Close", nullptr},
            {"jis", "JIS B 1176", "SocketHeadCapScrew", "M5", "Medium", nullptr},
            {"gb", "GB/T 5277", "Simple", "M20", "Fine", nullptr},
            {"gost", "GOST 8724", "TappedHole", "M8x1.0", "Normal", nullptr},
            {"bsi", "BS 4168", "SocketHeadCapScrew", "M6", "Coarse", nullptr},
            {"ansi_inch", "B18.3", "SocketHeadCapScrew", "#10-24", "Close", "#10-2"},
            {"ansi_inch", "B18.3", "SocketHeadCapScrew", "3/4-10", "Normal", nullptr},
            {"ansi_inch", "B18.6.3", "CountersunkFlatHead", "1/4-20", "Normal", nullptr},
            {"ansi_inch", "B18.2.1", "HexBolt", "1/2-13", "Close", nullptr},
            {"ansi_inch", "InchTapped", "TappedHole", "1/4-28", "Normal", "1/4-28"},
            {"ansi_inch", "InchTapped", "TappedHole", "#4-40", "Normal", nullptr},
        };
        for (int i = 0; i < int(std::size(cases)); ++i)
            QTest::newRow(QString("%1 %2 %3 %4")
                              .arg(cases[i].standard, cases[i].size, cases[i].fit, cases[i].type)
                              .toUtf8()
                              .constData())
                << i;
        allCases = cases;
    }

    void holes() {
        QFETCH(int, index);
        const Case &c = allCases[index];
        auto expected = features::resolveHoleCatalog([&] {
            features::HoleCatalogQuery q;
            q.catalog = features::currentHoleCatalog();
            q.dataset = c.dataset;
            q.standard = c.standard;
            q.type = c.type;
            q.size = c.size;
            q.fit = c.fit;
            return q;
        }());
        QVERIFY(openHole(c));
        QVERIFY(widget<QLabel>(s, "holeProvenance")->text().contains(c.size));
        QVERIFY(previewAndAccept(s));
        auto hole = intents(s).last().toMap();
        auto sizing = hole.value("sizing").toMap();
        QCOMPARE(sizing.value("version").toString(), QString("builtin-2"));
        QCOMPARE(sizing.value("size").toString(), QString::fromLatin1(c.size));
        QCOMPARE(hole.value("family").toString(), expected.family);
        checkNear(sizing.value("diameter").toDouble(), expected.diameter, 1e-9);
        checkNear(measuredVolume(s), block - removed(expected), 1e-11);
        s.window->command("undo")->trigger();
        QVERIFY(s.idle());
        QCOMPARE(intents(s).size(), 1);
    }

    // Edit restores the stored selection level by level, then save and reopen.
    void editAndReopen() {
        const Case c{"din", "DIN 7991", "CountersunkHeadScrew", "M8", "Coarse", nullptr};
        QVERIFY(openHole(c));
        QVERIFY(previewAndAccept(s));
        auto id = intents(s).last().toMap().value("id").toString();
        auto volume = measuredVolume(s);
        auto *panel = s.window->findChild<FeaturePanel *>();
        // Move every catalog list to another dataset first, so the restore must refill each
        // level before it can show the stored selection.
        panel->begin("Hole");
        QVERIFY(s.idle() && panel->active());
        QVERIFY(choose(widget<QComboBox>(s, "holeDataset"), "ansi_inch"));
        QCOMPARE(widget<QComboBox>(s, "holeStandard")->findText("DIN 7991"), -1);
        panel->discard();
        QVERIFY(s.idle());
        panel->begin("Hole", id);
        QVERIFY(s.idle() && panel->active());
        QCOMPARE(widget<QComboBox>(s, "holeDataset")->currentText(), QString("din"));
        QCOMPARE(widget<QComboBox>(s, "holeStandard")->currentText(), QString("DIN 7991"));
        QCOMPARE(widget<QComboBox>(s, "holeType")->currentText(), QString("CountersunkHeadScrew"));
        QCOMPARE(widget<QComboBox>(s, "holeSize")->currentText(), QString("M8"));
        QCOMPARE(widget<QComboBox>(s, "holeFit")->currentText(), QString("Coarse"));
        panel->discard();
        QVERIFY(s.idle());
        saveReopen(s, "catalog-builtin-2", volume, 1e-11);
        auto sizing = intents(s).last().toMap().value("sizing").toMap();
        QCOMPARE(sizing.value("version").toString(), QString("builtin-2"));
    }

    // CM-272: the cosmetic thread type selects the size table.
    void threadTable() {
        auto *panel = s.window->findChild<FeaturePanel *>();
        panel->begin("CosmeticThread");
        QVERIFY(s.idle() && panel->active());
        auto *standard = widget<QComboBox>(s, "threadStandard");
        auto *type = widget<QComboBox>(s, "threadType");
        auto *table = widget<QComboBox>(s, "threadCatalogSize");
        QVERIFY(choose(standard, "ANSI Metric") && choose(type, "Machine Thread"));
        QVERIFY(table->findText("M42x3.0") > 0 && table->findText("1/4-20 UNC") < 0);
        table->setCurrentIndex(table->findText("M42x3.0"));
        emit table->activated(table->currentIndex());
        QCOMPARE(widget<QLineEdit>(s, "threadDesignation")->text(), QString("M42x3.0"));
        checkNear(widget<QDoubleSpinBox>(s, "threadMajorDia")->value(), 42, 1e-9);
        checkNear(widget<QDoubleSpinBox>(s, "threadPitch")->value(), 3, 1e-9);
        checkNear(widget<QDoubleSpinBox>(s, "threadMinorDia")->value(), 42 - 1.082532 * 3, 1e-4);
        QVERIFY(choose(standard, "ANSI Inch"));
        QVERIFY(table->findText("1/4-20 UNC") > 0 && table->findText("M42x3.0") < 0);
        QVERIFY(choose(type, "Pipe Thread"));
        QVERIFY(table->findText("1/2-14 NPT") > 0 && table->findText("1/4-20 UNC") < 0);
        QVERIFY(choose(standard, "ANSI Metric"));
        QCOMPARE(table->count(), 1); // Custom only: no sourced metric pipe thread table
        panel->discard();
        QVERIFY(s.idle());
    }

  private:
    const Case *allCases = nullptr;
};

int main(int argc, char **argv) {
    return run<CatalogNative>(argc, argv);
}

#include "catalog_native.moc"

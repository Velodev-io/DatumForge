// CM9-A: builtin-2 hole catalog breadth, catalog versioning, thread size tables (CM-272) and
// the hole-catalog-v2 store contract.
#include "ModelingFixture.hpp"
#include "features/Catalogs.hpp"
#include "geometry/occt/ModelingFeatures.hpp"
#include "persistence/ProjectStore.hpp"
#include <BRepAdaptor_Surface.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <cmath>
#include <numbers>

using namespace cad;
using namespace modeling_fixture;
using features::HoleCatalogQuery;
using features::resolveHoleCatalog;
using support_fixture::error;

namespace {
const QString v2 = QStringLiteral("builtin-2");
constexpr double mm = 1e-3, in = 0.0254;

void close(double actual, double expected, double tolerance = 1e-9) {
    if (std::abs(actual - expected) > tolerance)
        throw std::runtime_error("Expected " + std::to_string(expected) + ", got " +
                                 std::to_string(actual));
}

HoleCatalogQuery query(QString dataset, QString standard, QString type, QString size, QString fit,
                       QString catalog = v2) {
    HoleCatalogQuery q;
    q.catalog = catalog;
    q.dataset = dataset;
    q.standard = standard;
    q.type = type;
    q.size = size;
    q.fit = fit;
    return q;
}

// builtin-1 stays frozen: same lists and values as before CM9-A.
void legacyCatalogUnchanged() {
    CHECK(features::legacyHoleCatalog() == "builtin-1");
    CHECK(features::currentHoleCatalog() == v2);
    CHECK(features::availableHoleSizes("iso", "ISO 4762", "SocketHeadCapScrew") ==
          QStringList{"M8"});
    CHECK(features::availableHoleSizes("ansi_metric", "B18.3.4M", "SocketButtonHeadCapScrew") ==
          (QStringList{"M8", "M6", "M5"}));
    auto m8 = resolveHoleCatalog(query("iso", "ISO 4762", "SocketHeadCapScrew", "M8", "Medium",
                                       features::legacyHoleCatalog()));
    close(m8.diameter, 9 * mm);
    close(*m8.counterbore_depth, 8.5 * mm);
    CHECK(m8.catalog.isEmpty() && m8.source.isEmpty());
    // builtin-1 queries keep their wire form (no catalog field).
    CHECK(!m8.map().contains(QStringLiteral("catalog")));
    CHECK(!query("iso", "ISO 4762", "SocketHeadCapScrew", "M8", "Medium",
                 features::legacyHoleCatalog())
               .map()
               .contains(QStringLiteral("catalog")));
}

// Every offered size and fit resolves, and the resolved geometry is self-consistent.
void everyEntryResolves() {
    int resolved = 0;
    for (const auto &ds : features::availableHoleDatasets()) {
        for (const auto &standard : features::availableHoleStandards(ds, v2)) {
            for (const auto &type : features::availableHoleTypes(ds, standard, v2)) {
                const auto sizes = features::availableHoleSizes(ds, standard, type, v2);
                CHECK(!sizes.isEmpty());
                QList<double> previous;
                for (const auto &size : sizes) {
                    const auto fits = features::availableHoleFits(ds, standard, type, size, v2);
                    CHECK(!fits.isEmpty());
                    QList<double> diameters;
                    for (const auto &fit : fits) {
                        auto r = resolveHoleCatalog(query(ds, standard, type, size, fit));
                        ++resolved;
                        CHECK(r.valid && r.catalog == v2);
                        CHECK(ds == "custom" || !r.source.isEmpty());
                        CHECK(r.diameter > 0);
                        if (r.family == "Counterbore") {
                            CHECK(*r.counterbore_diameter > r.diameter);
                            CHECK(*r.counterbore_depth > 0);
                        }
                        if (r.family == "Countersink") {
                            CHECK(*r.countersink_diameter > r.diameter);
                            CHECK(*r.countersink_angle > 1.4 && *r.countersink_angle < 1.6);
                        }
                        if (r.family == "Tapped" || r.family == "PipeTap") {
                            CHECK(r.cosmetic_thread && r.pitch && *r.pitch > 0);
                            CHECK(!r.thread_designation.isEmpty());
                            close(*r.tap_drill_diameter, r.diameter);
                        }
                        // A resolved map survives its own wire form.
                        CHECK(features::HoleCatalogResolved::parse(r.map()).map() == r.map());
                        diameters.append(r.diameter);
                    }
                    // Close < normal < loose within a size.
                    for (int i = 1; i < diameters.size(); ++i)
                        CHECK(diameters[i - 1] < diameters[i]);
                    // Clearance holes grow with the size (not tapped lists, which mix pitches).
                    auto family =
                        resolveHoleCatalog(query(ds, standard, type, size, fits.first())).family;
                    if (family != "Tapped" && family != "PipeTap" && !previous.isEmpty())
                        CHECK(previous.first() < diameters.first());
                    previous = diameters;
                }
            }
        }
    }
    CHECK(resolved > 900);
}

void sizesPerStandard() {
    auto iso = features::availableHoleSizes("iso", "ISO 273", "ClearanceHole", v2);
    CHECK(iso.first() == "M1.6" && iso.last() == "M42" && iso.size() == 22);
    auto shcs = features::availableHoleSizes("iso", "ISO 4762", "SocketHeadCapScrew", v2);
    CHECK(shcs.first() == "M3" && shcs.last() == "M24" && shcs.size() == 11);
    auto tapped = features::availableHoleSizes("iso", "ISO 965-1", "TappedHole", v2);
    CHECK(tapped.contains("M8") && tapped.contains("M8x1.0") && tapped.contains("M42x3.0"));
    CHECK(features::availableHoleSizes("din", "DIN 13-1", "TappedHole", v2).size() == 22);
    auto unc = features::availableHoleSizes("ansi_inch", "InchTapped", "TappedHole", v2);
    CHECK(unc.contains("#4-40") && unc.contains("#10-32") && unc.contains("1-8") &&
          unc.contains("#0-80"));
    auto cbore = features::availableHoleSizes("ansi_inch", "B18.3", "SocketHeadCapScrew", v2);
    CHECK(cbore.first() == "#0-80" && cbore.last() == "1-8" && cbore.size() == 18);
    CHECK(!cbore.contains("#12-24")); // no #12 in the ASME B18.3 head table
    auto npt = features::availableHoleSizes("ansi_inch", "ASME_B1.20.1", "PipeTap", v2);
    CHECK(npt.first() == "1/8-27 NPT" && npt.last() == "2-11.5 NPT" && npt.size() == 9);
    // Standards without a sourced head table are not offered in builtin-2.
    CHECK(!features::availableHoleStandards("ansi_metric", v2).contains("B18.6.7M"));
    CHECK(!features::availableHoleStandards("gost", v2).contains("GOST 17475"));
    CHECK(features::availableHoleFits("ansi_inch", "B18.3", "SocketHeadCapScrew", "1/4-20", v2) ==
          (QStringList{"Close", "Normal"}));
    CHECK(
        features::availableHoleFits("iso", "ISO 4762", "SocketHeadCapScrew", "M99", v2).isEmpty());
}

// Spot values from the cited tables (unit conversion and column mapping).
void spotValues() {
    auto m12 = resolveHoleCatalog(query("iso", "ISO 4762", "SocketHeadCapScrew", "M12", "Medium"));
    CHECK(m12.family == "Counterbore");
    close(m12.diameter, 13.5 * mm);
    close(*m12.counterbore_diameter, 20 * mm);
    close(*m12.counterbore_depth, 12 * mm);
    CHECK(m12.source.contains("ISO 273") && m12.source.contains("DIN 974-1"));
    auto loose =
        resolveHoleCatalog(query("ansi_metric", "B18.3.1M", "SocketHeadCapScrew", "M20", "Loose"));
    close(loose.diameter, 24 * mm);
    auto button = resolveHoleCatalog(
        query("ansi_metric", "B18.3.4M", "SocketButtonHeadCapScrew", "M8", "Normal"));
    close(button.diameter, 9 * mm);
    close(*button.counterbore_diameter, 15 * mm);
    close(*button.counterbore_depth, 4.4 * mm);
    auto csink =
        resolveHoleCatalog(query("iso", "ISO 10642", "CountersunkHeadScrew", "M6", "Fine"));
    close(csink.diameter, 6.4 * mm);
    close(*csink.countersink_diameter, 13.44 * mm);
    close(*csink.countersink_angle, std::numbers::pi / 2);
    auto din = resolveHoleCatalog(query("din", "DIN 7991", "CountersunkHeadScrew", "M8", "Coarse"));
    close(*din.countersink_diameter, 16 * mm);
    close(din.diameter, 10 * mm);
    auto tap = resolveHoleCatalog(query("iso", "ISO 965-1", "TappedHole", "M12", "Normal"));
    close(*tap.tap_drill_diameter, 10.2 * mm);
    close(*tap.pitch, 1.75 * mm);
    CHECK(tap.thread_designation == "M12x1.75");
    auto fine = resolveHoleCatalog(query("gb", "GB/T 193", "TappedHole", "M42x3.0", "Normal"));
    close(*fine.tap_drill_diameter, 39 * mm);
    auto shcs =
        resolveHoleCatalog(query("ansi_inch", "B18.3", "SocketHeadCapScrew", "#10-24", "Close"));
    close(shcs.diameter, .196 * in);
    close(*shcs.counterbore_diameter, .375 * in);
    close(*shcs.counterbore_depth, .19 * in);
    auto flat = resolveHoleCatalog(
        query("ansi_inch", "B18.6.3", "CountersunkFlatHead", "1/4-20", "Normal"));
    close(*flat.countersink_diameter, .507 * in);
    close(*flat.countersink_angle, 82 * std::numbers::pi / 180);
    auto unf =
        resolveHoleCatalog(query("ansi_inch", "InchTapped", "TappedHole", "1/4-28", "Normal"));
    close(*unf.tap_drill_diameter, .213 * in);
    close(*unf.pitch, in / 28);
    CHECK(unf.thread_designation == "1/4-28 UNF");
    auto pipe =
        resolveHoleCatalog(query("ansi_inch", "ASME_B1.20.1", "PipeTap", "1/2-14 NPT", "Normal"));
    close(*pipe.tap_drill_diameter, .7188 * in);
    CHECK(pipe.family == "PipeTap" && pipe.thread_designation == "1/2-14 NPT");
    // Size identity: builtin-1 names still resolve in builtin-2, including nominal aliases.
    auto alias =
        resolveHoleCatalog(query("ansi_inch", "B18.3", "SocketHeadCapScrew", "1/4", "Normal"));
    close(alias.diameter, .266 * in);
    auto npt =
        resolveHoleCatalog(query("ansi_inch", "ASME_B1.20.1", "PipeTap", "1/4 NPT", "Normal"));
    CHECK(npt.thread_designation == "1/4-18 NPT");
    for (const auto &[ds, standard, type, size] :
         {std::tuple{"ansi_metric", "B18.3.4M", "SocketButtonHeadCapScrew", "M5"},
          std::tuple{"ansi_metric", "MetricTapped", "TappedHole", "M6"},
          std::tuple{"iso", "ISO 4762", "SocketHeadCapScrew", "M8"},
          std::tuple{"ansi_inch", "InchTapped", "TappedHole", "1/4-20"}})
        CHECK(features::availableHoleSizes(ds, standard, type, v2).contains(size));
    // Overrides still apply on top of builtin-2.
    auto over = query("iso", "ISO 4762", "SocketHeadCapScrew", "M8", "Medium");
    over.custom_overrides.insert(QStringLiteral("counterbore_depth"), 0.0042);
    close(*resolveHoleCatalog(over).counterbore_depth, 0.0042);
}

void versioning() {
    auto q = query("iso", "ISO 4762", "SocketHeadCapScrew", "M10", "Fine");
    auto wire = q.map();
    CHECK(wire.value("catalog") == v2);
    CHECK(HoleCatalogQuery::parse(wire).catalog == v2);
    CHECK(HoleCatalogQuery::parse(wire).map() == wire);
    // A newer catalog than this reader knows is refused, never resolved as another version.
    auto newer = wire;
    newer.insert(QStringLiteral("catalog"), "builtin-3");
    error("UnsupportedOperation", [&] { HoleCatalogQuery::parse(newer); });
    error("UnsupportedOperation", [&] {
        resolveHoleCatalog(query("iso", "ISO 4762", "SocketHeadCapScrew", "M8", "Fine", "x"));
    });
    error("UnsupportedOperation",
          [&] { features::availableHoleSizes("iso", "ISO 273", "Simple", "builtin-3"); });
    auto implied = wire;
    implied.insert(QStringLiteral("catalog"), "builtin-1");
    error("InvalidInput", [&] { HoleCatalogQuery::parse(implied); });
    // Unknown sizes, fits and standards are refused.
    error("UnsupportedOperation", [&] {
        resolveHoleCatalog(query("iso", "ISO 4762", "SocketHeadCapScrew", "M30", "Fine"));
    });
    error("UnsupportedOperation", [&] {
        resolveHoleCatalog(query("iso", "ISO 4762", "SocketHeadCapScrew", "M8", "Loose"));
    });
    error("UnsupportedOperation", [&] {
        resolveHoleCatalog(query("gost", "GOST 17475", "CountersunkHeadScrew", "M8", "Fine"));
    });
}

void threadTables() {
    auto metric = features::availableThreadSizes("ANSI Metric", "Machine Thread");
    CHECK(metric.size() == 42 && metric.contains("M42x3.0") && metric.contains("M10x1.5"));
    CHECK(features::availableThreadSizes("ISO", "Machine Thread") == metric);
    auto inch = features::availableThreadSizes("ANSI Inch", "Machine Thread");
    CHECK(inch.size() == 39 && inch.contains("1/4-20 UNC") && inch.contains("#0-80 UNF"));
    auto pipe = features::availableThreadSizes("ANSI Inch", "Pipe Thread");
    CHECK(pipe.size() == 9 && pipe.first() == "1/8-27 NPT");
    // No sourced metric pipe thread table: the type selects no sizes.
    CHECK(features::availableThreadSizes("ANSI Metric", "Pipe Thread").isEmpty());
    // The course size (T7 p. 29): ANSI Metric M42x3.0 machine thread.
    auto course = features::resolveThreadSize("ANSI Metric", "Machine Thread", "M42x3.0");
    CHECK(course.has_value());
    close(course->major_diameter, 42 * mm);
    close(course->pitch, 3 * mm);
    close(course->minor_diameter, (42 - 1.082532 * 3) * mm, 1e-9);
    CHECK(course->table == "metric_fine" && course->source.contains("ISO 261"));
    auto unc = features::resolveThreadSize("ANSI Inch", "Machine Thread", "1/2-13 UNC");
    close(unc->minor_diameter, (.5 - 1.082532 / 13) * in, 1e-9);
    auto npt = features::resolveThreadSize("ANSI Inch", "Pipe Thread", "1/2-14 NPT");
    close(npt->major_diameter, .84 * in);
    close(npt->minor_diameter, (.84 - 1.6 / 14) * in, 1e-9);
    CHECK(!features::resolveThreadSize("ANSI Inch", "Machine Thread", "M42x3.0"));
    CHECK(!features::resolveThreadSize("ANSI Metric", "Pipe Thread", "1/2-14 NPT"));
}

void sizeSearch() {
    QStringList sizes{"M1.6", "M10", "M12", "M16", "M2", "M20", "M3"};
    CHECK(features::matchHoleSizes(sizes, "m1") == (QStringList{"M1.6", "M10", "M12", "M16"}));
    CHECK(features::matchHoleSizes(sizes, "M2").first() == "M2");
    CHECK(features::matchHoleSizes(sizes, " m 20 ") == QStringList{"M20"});
    CHECK(features::matchHoleSizes(sizes, "0") == (QStringList{"M10", "M20"}));
    CHECK(features::matchHoleSizes(sizes, "").size() == sizes.size());
    CHECK(features::matchHoleSizes({"1/4-20", "#10-24", "1/2-13"}, "1/4") == QStringList{"1/4-20"});
    // Exact before prefix before other matches, whatever the list order.
    CHECK(features::matchHoleSizes({"M20", "M12", "M2"}, "m2") == (QStringList{"M2", "M20"}));
    CHECK(features::matchHoleSizes({"#10-24", "1/4-20", "1/2-13"}, "1") ==
          (QStringList{"1/4-20", "1/2-13", "#10-24"}));
}

QCborMap catalogHole(QCborMap target, QCborMap face, QString sketch, QString point,
                     QCborMap sizing) {
    return fields(
        {{"version", 1},
         {"id", newId()},
         {"kind", "Hole"},
         {"operation", "Cut"},
         {"target", target},
         {"family", "Counterbore"},
         {"placement", fields({{"face", face}, {"sketch", sketch}, {"points", QCborArray{point}}})},
         {"sizing", sizing},
         {"termination", fields({{"mode", "ThroughAll"}, {"depth_reference", "Shoulder"}})}});
}

// Hole intents resolve against the catalog they name and keep that name.
void intentResolution() {
    auto src = newId(), sk = newId(), pt = newId();
    domain::GeometryReference face;
    face.object = src;
    face.role = "Face";
    face.topology = "face/" + QString(64, 'a');
    auto target =
        fields({{"source", support_fixture::ref(src, "Object").map()}, {"body", newId()}});
    auto sizing = fields({{"mode", "Catalog"},
                          {"version", v2},
                          {"dataset", "iso"},
                          {"standard", "ISO 4762"},
                          {"type", "SocketHeadCapScrew"},
                          {"size", "M12"},
                          {"fit", "Medium"},
                          {"depth", 0.030}});
    auto parsed = features::ModelingIntent::parse(catalogHole(target, face.map(), sk, pt, sizing))
                      .map()
                      .value("sizing")
                      .toMap();
    close(parsed.value("diameter").toDouble(), 13.5 * mm);
    close(parsed.value("counterbore_diameter").toDouble(), 20 * mm);
    close(parsed.value("counterbore_depth").toDouble(), 12 * mm);
    CHECK(parsed.value("version") == v2); // not overwritten with builtin-1
    // No version: builtin-1, which has no M12, so the size is refused rather than guessed.
    auto legacy = sizing;
    legacy.remove(QStringLiteral("version"));
    error("UnsupportedOperation", [&] {
        features::ModelingIntent::parse(catalogHole(target, face.map(), sk, pt, legacy));
    });
    legacy.insert(QStringLiteral("size"), "M8");
    auto old = features::ModelingIntent::parse(catalogHole(target, face.map(), sk, pt, legacy))
                   .map()
                   .value("sizing")
                   .toMap();
    close(old.value("counterbore_depth").toDouble(), 8.5 * mm);
    CHECK(old.value("version") == "builtin-1");
    // A newer bundled catalog is refused even when every value is stored.
    auto newer = parsed;
    newer.insert(QStringLiteral("version"), "builtin-3");
    error("UnsupportedOperation",
          [&] { features::ModelingIntent::parse(catalogHole(target, face.map(), sk, pt, newer)); });
}

void mark(QTemporaryDir &root) {
    CHECK(root.isValid());
    QFile f(root.filePath(".cad-test-root"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("disposable\n");
}

double volume(const TopoDS_Shape &s) {
    GProp_GProps g;
    BRepGProp::VolumeProperties(s, g);
    return g.Mass() * 1e-9;
}

domain::GeometryReference topFace(const TopoDS_Shape &shape, QString object, double z) {
    auto r = support_fixture::ref(object, "Face");
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        BRepAdaptor_Surface surf(TopoDS::Face(ex.Current()));
        if (surf.GetType() == GeomAbs_Plane &&
            surf.Plane().Axis().Direction().IsParallel(gp_Dir(0, 0, 1), 0.1) &&
            surf.Plane().Distance(gp_Pnt(0, 0, z * 1000.0)) < 1e-3) {
            r.topology = geometry::supportToken(ex.Current());
            return r;
        }
    }
    throw std::runtime_error("Top face not found");
}

// builtin-2 holes need the hole-catalog-v2 manifest (rank 25); older readers refuse them and
// builtin-1 projects keep their older manifest.
void storeContract() {
    QTemporaryDir root(QDir::tempPath() + "/cad-module9-cm9a-catalog-XXXXXX"),
        files(QDir::tempPath() + "/cad-module9-cm9a-catalog-files-XXXXXX");
    mark(root);
    mark(files);
    storage::ProjectStore store(root.path());
    auto project = newId(), document = newId();
    store.create(project);
    auto command = [&](QString name, QCborMap payload = QCborMap{}) {
        wire::Envelope e;
        e.command = name;
        e.context.project = project;
        e.context.document = document;
        e.revision = store.revision();
        e.payload = payload;
        return e;
    };
    store.execute(command("CreateDocument", fields({{"id", document},
                                                    {"properties_entity", newId()},
                                                    {"type", "Part"},
                                                    {"name", "CM9-A catalog"},
                                                    {"units", "mm"}})));
    sketch::Sketch block;
    block.rectangle({0, 0}, {0.040, 0.040});
    sketch::Sketch points;
    points.name = "HolePoints";
    auto point = points.point({0.020, 0.020});
    auto d = base({block, points});
    d.document = document;
    auto ext = extrude(block.id);
    ext.insert(QStringLiteral("direction1"), blind(0.020));
    auto baseId = ext.value("id").toString();
    auto evaluated = geometry::evaluateModeling(d, QCborArray{ext});
    auto face = topFace(evaluated.part.bodies[0].shape, baseId, 0.020);
    auto sizing = [](QString version, QString size) {
        return fields({{"mode", "Catalog"},
                       {"version", version},
                       {"dataset", "iso"},
                       {"standard", "ISO 4762"},
                       {"type", "SocketHeadCapScrew"},
                       {"size", size},
                       {"fit", "Medium"},
                       {"depth", 0.030}});
    };
    auto manifest = [&] {
        storage::Database db(store.workingPath(), true);
        return db.scalar("SELECT manifest FROM project_meta").toString();
    };
    // builtin-1 project first: no hole-catalog-v2 flag.
    auto legacyHole =
        catalogHole(body(baseId), face.map(), points.id, point, sizing("builtin-1", "M8"));
    store.execute(command("SetModelSupports",
                          fields({{"model", d.map()}, {"intents", QCborArray{ext, legacyHole}}})));
    CHECK(!manifest().contains(";hole-catalog-v2=1"));
    auto legacy = files.filePath("legacy-catalog.cadproj");
    store.save(command("SaveProject"), legacy);
    // builtin-2 M10 counterbore: 11 mm through, 18 mm x 10 mm counterbore.
    auto hole = catalogHole(body(baseId), face.map(), points.id, point, sizing("builtin-2", "M10"));
    store.execute(command("SetModelSupports",
                          fields({{"model", d.map()}, {"intents", QCborArray{ext, hole}}})));
    CHECK(manifest().endsWith(";sketch-pattern-definitions=1;hole-catalog-v2=1"));
    auto part = store.evaluatePart(document);
    CHECK(part.bodies.size() == 1);
    const double expected =
        (40.0 * 40 * 20 - std::numbers::pi / 4 * (18.0 * 18 * 10 + 11.0 * 11 * 10)) * 1e-9;
    close(volume(part.bodies[0].shape), expected, 1e-9);
    auto saved = files.filePath("catalog-v2.cadproj");
    store.save(command("SaveProject"), saved);
    store.close();
    store.open(saved, "Saved");
    close(volume(store.evaluatePart(document).bodies[0].shape), expected, 1e-9);
    auto stored = store.featureState(document)
                      .value("modeling")
                      .toMap()
                      .value("intents")
                      .toArray()[1]
                      .toMap()
                      .value("sizing")
                      .toMap();
    CHECK(stored.value("version") == v2 && stored.value("size") == "M10");
    store.close();
    // An older reader (rank 24 manifest) refuses the project instead of re-resolving it
    // against builtin-1.
    auto forged = files.filePath("forged.cadproj");
    CHECK(QFile::copy(saved, forged));
    {
        storage::Database db(forged);
        auto m = db.scalar("SELECT manifest FROM project_meta").toString();
        db.run("UPDATE project_meta SET manifest=?", {m.section(";hole-catalog-v2=1", 0, 0)});
    }
    error("IncompatibleSchema", [&] { store.open(forged, "Saved"); });
    // The builtin-1 project still opens and keeps its stored values.
    store.open(legacy, "Saved");
    auto legacySizing = store.featureState(document)
                            .value("modeling")
                            .toMap()
                            .value("intents")
                            .toArray()[1]
                            .toMap()
                            .value("sizing")
                            .toMap();
    CHECK(legacySizing.value("version") == "builtin-1");
    close(legacySizing.value("counterbore_depth").toDouble(), 8.5 * mm);
    store.close();
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        legacyCatalogUnchanged();
        everyEntryResolves();
        sizesPerStandard();
        spotValues();
        versioning();
        threadTables();
        sizeSearch();
        intentResolution();
        storeContract();
    });
}

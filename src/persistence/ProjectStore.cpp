#include "ProjectStore.hpp"
#include "drawing/Paint.hpp"
#include "evaluation/Plan.hpp"
#include "features/ModelingRecords.hpp"
#include "geometry/occt/ModelingFeatures.hpp"
#include "geometry/occt/Part.hpp"
#include "geometry/occt/SupportReferences.hpp"
#include "geometry/occt/Supports.hpp"
#include "model/DerivedCurve.hpp"
#include "sketch/Solver.hpp"
#include <BRep_Builder.hxx>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QTemporaryFile>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS_Compound.hxx>
#include <exception>
namespace cad::storage {
using domain::check;
namespace {
constexpr int application = 1128350800;
// Modeling provenance compares with each history record's generated/modified lists as sets.
// Their order came from OCCT map order before history sorted them, so files saved earlier
// still replay.
QCborArray canonicalProvenance(QCborArray provenance) {
    for (qsizetype f = 0; f < provenance.size(); ++f) {
        auto feature = provenance[f].toMap();
        auto history = feature.value("history").toArray();
        for (qsizetype h = 0; h < history.size(); ++h) {
            auto record = history[h].toMap();
            for (auto key : {"generated", "modified"}) {
                QStringList tokens;
                for (auto token : record.value(QString::fromLatin1(key)).toArray())
                    tokens.append(token.toString());
                tokens.sort();
                record.insert(QString::fromLatin1(key), QCborArray::fromStringList(tokens));
            }
            history[h] = record;
        }
        feature.insert(QStringLiteral("history"), history);
        provenance[f] = feature;
    }
    return provenance;
}
bool sameProvenance(const QCborArray &rebuilt, const QCborArray &stored) {
    return rebuilt == stored || canonicalProvenance(rebuilt) == canonicalProvenance(stored);
}
const QString sketchManifest = "cad-semantic-v1;SI;objects=opaque-v1;strict-schema;sketch-v1;"
                               "PlaneGCS=256fc7eff3379911ab5daf88e10182c509aa8052;adapter=1";
const QString featureManifest = sketchManifest + ";features-v1;OCCT=7.9.2;part-adapter=1";
const QString historyManifest = featureManifest + ";history-v2;fingerprint=1";
const QString exchangeManifest = historyManifest + ";exchange-v1";
const QString assemblyManifest = exchangeManifest + ";assembly-v1";
const QString drawingManifest = assemblyManifest + ";drawing-v1";
const QString coreManifest = drawingManifest + ";core-modeling-v1;sketch-relations=2";
const QString constructionManifest = coreManifest + ";sketch-groups=1";
const QString primitiveManifest = constructionManifest + ";sketch-primitives=1";
const QString editManifest = primitiveManifest + ";sketch-edits=1";
const QString dimensionManifest = editManifest + ";sketch-dimensions=1";
const QString associatedDimensionManifest = dimensionManifest + ";sketch-associated-dimensions=1";
const QString interactionManifest = associatedDimensionManifest + ";sketch-interactions=1";
const QString supportManifest = interactionManifest + ";model-supports=1";
const QString modelingManifest = supportManifest + ";modeling-intents=1";
const QString cm6Manifest = modelingManifest + ";cm6-features=1";
const QString cm7Manifest = cm6Manifest + ";cm7-spatial=1";
const QString cm8Manifest = cm7Manifest + ";cm8-sweep-loft-shell=1";
const QString cm9Manifest = cm8Manifest + ";cm9-eval-display=1";
// SolidWorks-parity SP-I: suppressed modeling intents (intent version 2).
const QString cm10Manifest = cm9Manifest + ";intent-suppression=1";
// SolidWorks-parity SP-K: rollback bar (version 2 intents with `rolled_back: true`).
const QString cm11Manifest = cm10Manifest + ";rollback=1";
// SolidWorks-parity SP-L: stored feature names (version 2 intents with `name`).
const QString cm12Manifest = cm11Manifest + ";feature-names=1";
// SolidWorks-parity SP-Q: suppressed sketches, curves and datums (support `suppressed` list).
const QString cm13Manifest = cm12Manifest + ";support-suppression=1";
// SolidWorks-parity SP-R: rolled-back sketches, curves and datums (support `rolled_back`).
const QString cm14Manifest = cm13Manifest + ";support-rollback=1";
// CM1 model-edge operands: version 2 conversions (slot-named members, member copies).
const QString cm15Manifest = cm14Manifest + ";conversion-v2=1";
// CM1 analytic conversions: version 3 conversions (parallel circles and arcs stay circular).
const QString cm16Manifest = cm15Manifest + ";conversion-v3=1";
// CM1 conic conversions: version 4 conversions (other circles and ellipses stay elliptical).
const QString cm17Manifest = cm16Manifest + ";conversion-v4=1";
// CM1 relation rows: version 5 conversions (datum planes and axes project as lines).
const QString cm18Manifest = cm17Manifest + ";conversion-v5=1";
// CM2-B: sketch pattern edit records carry an editable definition (seeds, parameters,
// skipped instances and instance members).
const QString cm19Manifest = cm18Manifest + ";sketch-pattern-definitions=1";
// CM9-A: Hole intents whose catalog sizing names the builtin-2 hole catalog.
const QString cm20Manifest = cm19Manifest + ";hole-catalog-v2=1";
// CM8-6-A: loft tangent lengths and direction vectors, sweep guide sets and feature-pattern
// skipped instances.
const QString cm21Manifest = cm20Manifest + ";cm8-cm6-options=1";
int manifestRequirement(QString value) {
    return value == cm21Manifest                  ? 26
           : value == cm20Manifest                ? 25
           : value == cm19Manifest                ? 24
           : value == cm18Manifest                ? 23
           : value == cm17Manifest                ? 22
           : value == cm16Manifest                ? 21
           : value == cm15Manifest                ? 20
           : value == cm14Manifest                ? 19
           : value == cm13Manifest                ? 18
           : value == cm12Manifest                ? 17
           : value == cm11Manifest                ? 16
           : value == cm10Manifest                ? 15
           : value == cm9Manifest                 ? 14
           : value == cm8Manifest                 ? 13
           : value == cm7Manifest                 ? 12
           : value == cm6Manifest                 ? 11
           : value == modelingManifest            ? 10
           : value == supportManifest             ? 9
           : value == interactionManifest         ? 8
           : value == associatedDimensionManifest ? 7
           : value == dimensionManifest           ? 6
           : value == editManifest                ? 5
           : value == primitiveManifest           ? 4
           : value == constructionManifest        ? 3
           : value == coreManifest                ? 2
                                                  : 0;
}
const QString manifest = "cad-semantic-v1;SI;objects=opaque-v1;strict-schema;no-feature-engine";
bool extendedCatalog(const QCborMap &intent) {
    auto sizing = intent.value("sizing").toMap();
    return intent.value("kind") == "Hole" && sizing.value("mode") == "Catalog" &&
           (!sizing.contains(QStringLiteral("diameter")) ||
            sizing.contains(QStringLiteral("custom_overrides")) ||
            sizing.contains(QStringLiteral("pitch")) ||
            sizing.contains(QStringLiteral("cosmetic_thread")) ||
            sizing.contains(QStringLiteral("thread_designation")));
}
int sketchRequirement(const QCborValue &value) {
    int result = 0;
    if (value.isArray()) {
        for (auto child : value.toArray())
            result = std::max(result, sketchRequirement(child));
    } else if (value.isMap()) {
        auto map = value.toMap();
        if ((map.value("supports").isMap() && map.value("features").isArray()) ||
            (map.contains(QStringLiteral("datums")) &&
             map.contains(QStringLiteral("attachments")) &&
             map.contains(QStringLiteral("conversions"))))
            result = 9;
        if (map.value("modeling").isMap()) {
            result = 10;
            auto modelingMap = map.value("modeling").toMap();
            if (modelingMap.value("intents").isArray()) {
                for (auto item : modelingMap.value("intents").toArray()) {
                    auto itemMap = item.toMap();
                    auto kind = itemMap.value("kind").toString();
                    if (extendedCatalog(itemMap)) {
                        result = 14;
                        break;
                    }
                    if (QStringList{"Shell", "Sweep", "Loft"}.contains(kind)) {
                        result = std::max(result, 13);
                    }
                    if (QStringList{"Hole", "CosmeticThread", "Rib", "LinearPattern",
                                    "CircularPattern", "Mirror", "Fillet", "Chamfer"}
                            .contains(kind)) {
                        result = std::max(result, 11);
                    }
                }
            }
        }
        if ((map.contains(QStringLiteral("spatial_sketches")) &&
             !map.value("spatial_sketches").toArray().isEmpty()) ||
            (map.contains(QStringLiteral("derived_curves")) &&
             !map.value("derived_curves").toArray().isEmpty())) {
            result = 12;
        }
        if (map.contains(QStringLiteral("active_plane")) ||
            QStringList{"SketchOnSketch", "SketchOnFaces", "CompositeCurve", "HelixSpiral"}
                .contains(map.value("kind").toString())) {
            result = 12;
        }
        if ((map.contains(QStringLiteral("appearance_overrides")) &&
             !map.value("appearance_overrides").toArray().isEmpty()) ||
            (map.contains(QStringLiteral("section_views")) &&
             !map.value("section_views").toArray().isEmpty()) ||
            (map.contains(QStringLiteral("materials")) &&
             !map.value("materials").toArray().isEmpty()) ||
            (map.contains(QStringLiteral("material")) &&
             !map.value("material").toMap().isEmpty()) ||
            map.contains(QStringLiteral("material_id")) ||
            QStringList{"AppearanceOverride", "SectionView", "Material", "HoleCatalogQuery",
                        "HoleCatalogResolved"}
                .contains(map.value("kind").toString())) {
            result = 14;
        }
        // A suppressed modeling intent (version 2, no legacy feature parameters).
        if (map.value("suppressed").toBool() && map.value("version").toInteger() == 2 &&
            map.contains(QStringLiteral("kind")) && !map.contains(QStringLiteral("parameters")))
            result = std::max(result, 15);
        // A rolled-back modeling intent (below the rollback bar).
        if (map.value("rolled_back").toBool() && map.value("version").toInteger() == 2 &&
            map.contains(QStringLiteral("kind")) && !map.contains(QStringLiteral("parameters")))
            result = std::max(result, 16);
        // A modeling intent with a stored FeatureManager name. Legacy features carry their
        // name next to `parameters`; sketches have no `kind`.
        if (map.value("name").isString() && map.value("version").toInteger() == 2 &&
            map.contains(QStringLiteral("kind")) && !map.contains(QStringLiteral("parameters")))
            result = std::max(result, 17);
        // A support model with suppressed sketches, curves or datums.
        if (map.contains(QStringLiteral("datums")) && map.contains(QStringLiteral("attachments")) &&
            map.contains(QStringLiteral("conversions")) &&
            !map.value("suppressed").toArray().isEmpty())
            result = std::max(result, 18);
        // A support model with rolled-back sketches, curves or datums. (An intent's
        // `rolled_back` is a boolean, not a list.)
        if (map.contains(QStringLiteral("datums")) && map.contains(QStringLiteral("attachments")) &&
            map.contains(QStringLiteral("conversions")) &&
            !map.value("rolled_back").toArray().isEmpty())
            result = std::max(result, 19);
        // A version 2 conversion (slot-named members or member copies in its sketch).
        if (map.contains(QStringLiteral("sources")) && map.contains(QStringLiteral("members")) &&
            map.contains(QStringLiteral("sketch")) && map.value("version").toInteger() == 2)
            result = std::max(result, 20);
        // A version 3 conversion (analytic circles and arcs).
        if (map.contains(QStringLiteral("sources")) && map.contains(QStringLiteral("members")) &&
            map.contains(QStringLiteral("sketch")) && map.value("version").toInteger() == 3)
            result = std::max(result, 21);
        // A version 4 conversion (conic circles and ellipses).
        if (map.contains(QStringLiteral("sources")) && map.contains(QStringLiteral("members")) &&
            map.contains(QStringLiteral("sketch")) && map.value("version").toInteger() == 4)
            result = std::max(result, 22);
        // A version 5 conversion (datum planes and axes as lines).
        if (map.contains(QStringLiteral("sources")) && map.contains(QStringLiteral("members")) &&
            map.contains(QStringLiteral("sketch")) && map.value("version").toInteger() == 5)
            result = std::max(result, 23);
        // A Hole intent (or catalog query) on a catalog newer than builtin-1. Older readers would
        // resolve its sizes against builtin-1, so they refuse it instead.
        {
            auto sizing = map.value("sizing").toMap();
            auto version = sizing.value("version").toString();
            if ((map.value("kind") == "Hole" && sizing.value("mode") == "Catalog" &&
                 version.startsWith(QStringLiteral("builtin-")) && version != "builtin-1") ||
                (map.contains(QStringLiteral("dataset")) && map.contains(QStringLiteral("fit")) &&
                 map.value("catalog").toString().startsWith(QStringLiteral("builtin-")) &&
                 map.value("catalog").toString() != "builtin-1"))
                result = std::max(result, 25);
        }
        // CM8-6-A options: loft tangent lengths or direction vectors, and feature patterns with
        // skipped instances. Older readers reject these intent keys.
        if ((map.value("kind") == "Loft" && (map.contains(QStringLiteral("start_length")) ||
                                             map.contains(QStringLiteral("end_length")) ||
                                             map.contains(QStringLiteral("start_direction")) ||
                                             map.contains(QStringLiteral("end_direction")))) ||
            ((map.value("kind") == "LinearPattern" || map.value("kind") == "CircularPattern") &&
             map.contains(QStringLiteral("skip"))))
            result = std::max(result, 26);
        // A sketch edit record with an editable pattern definition.
        if (map.contains(QStringLiteral("mode")) && map.contains(QStringLiteral("descendants")) &&
            map.contains(QStringLiteral("definition")))
            result = std::max(result, 24);
        if (map.contains(QStringLiteral("entities")) &&
            map.contains(QStringLiteral("constraints")) && map.value("version").toInteger() >= 2)
            result = std::max(result, int(map.value("version").toInteger()));
        for (auto i = map.cbegin(); i != map.cend(); ++i)
            result = std::max(result, sketchRequirement(i.value()));
    }
    return result;
}
QByteArray encode(const QCborMap &map) {
    auto bytes = QCborValue(map).toCbor(QCborValue::SortKeysInMaps);
    check(bytes.size() <= int(limits::control), "ResourceLimit",
          "Semantic delta exceeds control limit");
    return bytes;
}
QCborMap decode(const QVariant &bytes) {
    return wire::decode(bytes.toByteArray());
}
QCborMap values(std::initializer_list<std::pair<QString, QCborValue>> fields) {
    QCborMap m;
    for (const auto &f : fields)
        m.insert(f.first, f.second);
    return m;
}
QString pointer(QString root, QString project) {
    return root + "/index/" + domain::id(project);
}
QString workspaceFor(QString root, QString project) {
    QFile file(pointer(root, project));
    check(file.open(QIODevice::ReadOnly) && file.size() == 37, "RecoveryMissing",
          "No verified recovery workspace is indexed");
    auto id = QString::fromUtf8(file.readAll()).trimmed();
    return root + "/workspaces/" + domain::id(id);
}
void initializeSchema(Database &db, QString id) {
    db.exec("PRAGMA application_id=1128350800; PRAGMA user_version=1");
    db.exec(R"SQL(
CREATE TABLE project_meta(singleton INTEGER PRIMARY KEY CHECK(singleton=1),id TEXT NOT NULL UNIQUE,revision INTEGER NOT NULL CHECK(revision>=0),saved_revision INTEGER NOT NULL CHECK(saved_revision>=-1),save_generation INTEGER NOT NULL CHECK(save_generation>=0),history_cursor INTEGER NOT NULL CHECK(history_cursor>=0),manifest TEXT NOT NULL) STRICT;
CREATE TABLE documents(id TEXT PRIMARY KEY,type TEXT NOT NULL CHECK(type IN ('Part','Assembly','Drawing')),name TEXT NOT NULL CHECK(length(CAST(name AS BLOB)) BETWEEN 1 AND 128),units TEXT NOT NULL CHECK(units IN ('mm','cm','m','in')),revision INTEGER NOT NULL CHECK(revision>0)) STRICT;
CREATE TABLE entities(id TEXT PRIMARY KEY,document_id TEXT NOT NULL REFERENCES documents ON DELETE CASCADE,kind TEXT NOT NULL,version INTEGER NOT NULL CHECK(version=1)) STRICT;
CREATE UNIQUE INDEX entities_document ON entities(document_id,kind);
CREATE TABLE parameters(owner TEXT NOT NULL REFERENCES entities ON DELETE CASCADE,name TEXT NOT NULL,dimension TEXT NOT NULL CHECK(dimension IN ('length','angle','mass','scalar')),value_si REAL NOT NULL CHECK(abs(value_si)<=1e9),PRIMARY KEY(owner,name)) STRICT;
CREATE TABLE features(entity_id TEXT PRIMARY KEY REFERENCES entities,version INTEGER NOT NULL,ordinal INTEGER NOT NULL,definition BLOB NOT NULL) STRICT;
CREATE TABLE dependencies(owner TEXT NOT NULL REFERENCES entities,target TEXT NOT NULL REFERENCES entities,role TEXT NOT NULL,PRIMARY KEY(owner,target,role)) STRICT;
CREATE INDEX dependencies_target ON dependencies(target);
CREATE TABLE "references"(owner TEXT NOT NULL REFERENCES entities,target TEXT REFERENCES entities,role TEXT NOT NULL,token BLOB NOT NULL,state TEXT NOT NULL,PRIMARY KEY(owner,role)) STRICT;
CREATE TABLE sketch_entities(entity_id TEXT PRIMARY KEY REFERENCES entities,definition BLOB NOT NULL) STRICT;
CREATE TABLE constraints(entity_id TEXT PRIMARY KEY REFERENCES entities,definition BLOB NOT NULL) STRICT;
CREATE TABLE occurrences(entity_id TEXT PRIMARY KEY REFERENCES entities,definition_id TEXT NOT NULL REFERENCES documents,transform BLOB NOT NULL) STRICT;
CREATE TABLE mates(entity_id TEXT PRIMARY KEY REFERENCES entities,definition BLOB NOT NULL) STRICT;
CREATE TABLE drawing_views(entity_id TEXT PRIMARY KEY REFERENCES entities,source_id TEXT NOT NULL REFERENCES documents,source_revision INTEGER NOT NULL,definition BLOB NOT NULL) STRICT;
CREATE TABLE annotations(entity_id TEXT PRIMARY KEY REFERENCES entities,definition BLOB NOT NULL) STRICT;
CREATE TABLE objects(id TEXT NOT NULL UNIQUE CHECK(length(id)=64),kind TEXT NOT NULL CHECK(kind='attachment'),encoding TEXT NOT NULL CHECK(encoding='opaque-v1'),classification TEXT NOT NULL CHECK(classification IN ('authoritative','cache')),size INTEGER NOT NULL CHECK(size BETWEEN 1 AND 134217728),payload BLOB NOT NULL CHECK(length(payload)=size)) STRICT;
CREATE TABLE entity_objects(owner TEXT NOT NULL REFERENCES entities ON DELETE CASCADE,object_id TEXT NOT NULL REFERENCES objects(id),PRIMARY KEY(owner,object_id)) STRICT;
CREATE TABLE object_refs(root_type TEXT NOT NULL CHECK(root_type IN ('document','saved','history','job','export','recovery')),root_id TEXT NOT NULL,object_id TEXT NOT NULL REFERENCES objects(id),PRIMARY KEY(root_type,root_id,object_id)) STRICT;
CREATE INDEX object_refs_object ON object_refs(object_id);
CREATE TABLE commands(operation_id TEXT PRIMARY KEY,request_hash BLOB NOT NULL CHECK(length(request_hash)=32),document_id TEXT NOT NULL,base_revision INTEGER NOT NULL,new_revision INTEGER NOT NULL,category TEXT NOT NULL CHECK(category IN ('edit','save')),intent BLOB NOT NULL,before_delta BLOB NOT NULL,after_delta BLOB NOT NULL,outcome BLOB NOT NULL) STRICT;
CREATE UNIQUE INDEX commands_edit_revision ON commands(new_revision) WHERE category='edit';
CREATE TABLE history(position INTEGER PRIMARY KEY,operation_id TEXT NOT NULL UNIQUE REFERENCES commands(operation_id),bytes INTEGER NOT NULL CHECK(bytes>=0)) STRICT;
CREATE TABLE evaluation_results(feature_id TEXT NOT NULL REFERENCES entities,revision INTEGER NOT NULL,fingerprint BLOB NOT NULL,object_id TEXT REFERENCES objects(id),validity TEXT NOT NULL,PRIMARY KEY(feature_id,revision)) STRICT;
CREATE TABLE migrations(version INTEGER PRIMARY KEY,identity TEXT NOT NULL,checksum TEXT NOT NULL,applied_at TEXT NOT NULL) STRICT;
CREATE TABLE local_meta(singleton INTEGER PRIMARY KEY CHECK(singleton=1),saved_path TEXT NOT NULL) STRICT;
CREATE TABLE staging_files(path TEXT PRIMARY KEY,identity TEXT NOT NULL,destination TEXT NOT NULL,owner_operation TEXT NOT NULL) STRICT;
CREATE TABLE save_intents(operation_id TEXT PRIMARY KEY,request_hash BLOB NOT NULL,path TEXT NOT NULL,new_project_id TEXT NOT NULL,revision INTEGER NOT NULL,completed INTEGER NOT NULL CHECK(completed IN (0,1))) STRICT;
)SQL");
    db.run("INSERT INTO project_meta VALUES(1,?,0,-1,0,0,?)", {id, manifest});
    db.run("INSERT INTO local_meta VALUES(1,'')");
    db.run("INSERT INTO migrations VALUES(1,'initial-semantic-v1',?,?)",
           {QString::fromLatin1(
                QCryptographicHash::hash(manifest.toUtf8(), QCryptographicHash::Sha256).toHex()),
            QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)});
}
void validateModelCollection(const QCborMap &collection);
void validateDelta(const QCborMap &d) {
    if (d.empty())
        return;
    auto type = wire::text(d, "type");
    check(QStringList{"restore_document", "delete_document", "rename", "units", "set_parameter",
                      "remove_parameter", "attach_object", "detach_object", "set_sketches",
                      "set_features", "set_feature_state", "set_assembly", "set_drawing",
                      "set_model"}
              .contains(type),
          "InvalidProject", "Unsupported semantic delta in project history");
    if (type == "restore_document") {
        wire::keys(d, {"type", "id", "kind", "name", "units", "entity"});
        domain::id(wire::text(d, "id"));
        domain::id(wire::text(d, "entity"));
        domain::kind(wire::text(d, "kind"));
        domain::label(wire::text(d, "name"));
        domain::units(wire::text(d, "units"));
    } else if (type == "delete_document") {
        wire::keys(d, {"type", "id"});
        domain::id(wire::text(d, "id"));
    } else if (type == "rename" || type == "units") {
        wire::keys(d, {"type", "id", "value"});
        domain::id(wire::text(d, "id"));
        if (type == "rename")
            domain::label(wire::text(d, "value"));
        else
            domain::units(wire::text(d, "value"));
    } else {
        domain::id(wire::text(d, "owner"));
        domain::id(wire::text(d, "document"));
        if (type == "set_model") {
            wire::keys(d, {"type", "owner", "document", "collection", "sketches"});
            check(d.value("collection").isMap() && d.value("sketches").isArray(), "InvalidProject",
                  "Typed model collections required");
            validateModelCollection(d.value("collection").toMap());
            sketch::validateAccepted(d.value("sketches").toArray());
        } else if (type == "set_drawing") {
            wire::keys(d, {"type", "owner", "document", "drawing"});
            drawing::Model::parse(d.value("drawing").toMap());
        } else if (type == "set_assembly") {
            wire::keys(d, {"type", "owner", "document", "assembly"});
            assembly::Model::parse(d.value("assembly").toMap());
        } else if (type == "set_feature_state") {
            wire::keys(d, {"type", "owner", "document", "collection"});
            auto c = d.value("collection").toMap();
            wire::keys(c, {"features", "checkpoint_features", "checkpoint_sketches", "stale"});
            check(c.value("features").isArray() && c.value("checkpoint_features").isArray() &&
                      c.value("checkpoint_sketches").isArray() && c.value("stale").isBool(),
                  "InvalidProject", "Invalid history collection");
            features::parse(c.value("features").toArray());
            sketch::validateAccepted(c.value("checkpoint_sketches").toArray());
            features::parse(c.value("checkpoint_features").toArray());
        } else if (type == "set_features") {
            wire::keys(d, {"type", "owner", "document", "features"});
            check(d.value("features").isArray(), "InvalidInput", "Feature array required");
            features::parse(d.value("features").toArray());
        } else if (type == "set_sketches") {
            wire::keys(d, {"type", "owner", "document", "sketches"});
            check(d.value("sketches").isArray(), "InvalidInput", "Sketch array required");
            sketch::validateAccepted(d.value("sketches").toArray());
        } else if (type == "set_parameter") {
            wire::keys(d, {"type", "owner", "document", "name", "dimension", "value_si"});
            domain::Parameter::parse(values({{"name", d.value("name")},
                                             {"dimension", d.value("dimension")},
                                             {"value_si", d.value("value_si")}}));
        } else if (type == "remove_parameter") {
            wire::keys(d, {"type", "owner", "document", "name"});
            check(QRegularExpression("^[A-Za-z][A-Za-z0-9_]{0,63}$")
                      .match(wire::text(d, "name"))
                      .hasMatch(),
                  "InvalidProject", "Invalid parameter history name");
        } else if (type == "attach_object" || type == "detach_object") {
            wire::keys(d, {"type", "owner", "document", "hash"});
            check(QRegularExpression("^[0-9a-f]{64}$").match(wire::text(d, "hash")).hasMatch(),
                  "InvalidProject", "Invalid history object identity");
        } else
            throw domain::Error("InvalidProject", "Unsupported semantic delta in project history");
    }
}
QByteArray schemaFingerprint(Database &db) {
    QCborArray entries;
    for (const auto &row : db.rows("SELECT type,name,tbl_name,coalesce(sql,'') FROM sqlite_schema "
                                   "WHERE name NOT LIKE 'sqlite_%' ORDER BY type,name")) {
        QCborArray item;
        for (const auto &value : row)
            item.append(value.toString());
        entries.append(item);
    }
    return QCryptographicHash::hash(QCborValue(entries).toCbor(), QCryptographicHash::Sha256);
}
QByteArray expectedSchema() {
    static const QByteArray expected = [] {
        Database scratch(":memory:");
        initializeSchema(scratch, "00000000-0000-4000-8000-000000000001");
        return schemaFingerprint(scratch);
    }();
    return expected;
}
void compatible(Database &db) {
    check(db.scalar("PRAGMA application_id").toInt() == application, "InvalidProject",
          "This is not a supported CAD project");
    check(db.scalar("PRAGMA user_version").toInt() == 1, "IncompatibleSchema",
          "Project schema is unsupported; original file was not changed");
    check(QStringList{manifest,
                      sketchManifest,
                      featureManifest,
                      historyManifest,
                      exchangeManifest,
                      assemblyManifest,
                      drawingManifest,
                      coreManifest,
                      constructionManifest,
                      primitiveManifest,
                      editManifest,
                      dimensionManifest,
                      associatedDimensionManifest,
                      interactionManifest,
                      supportManifest,
                      modelingManifest,
                      cm6Manifest,
                      cm7Manifest,
                      cm8Manifest,
                      cm9Manifest,
                      cm10Manifest,
                      cm11Manifest,
                      cm12Manifest,
                      cm13Manifest,
                      cm14Manifest,
                      cm15Manifest,
                      cm16Manifest,
                      cm17Manifest,
                      cm18Manifest,
                      cm19Manifest,
                      cm20Manifest,
                      cm21Manifest}
              .contains(db.scalar("SELECT manifest FROM project_meta").toString()),
          "IncompatibleSchema",
          "Unsupported semantic/object encoding; original file was not changed");
}
QString owner(Database &db, QString document) {
    return db
        .scalar("SELECT id FROM entities WHERE document_id=? AND kind='DocumentProperties'",
                {document})
        .toString();
}
QCborArray gather(Database &db, QString document, QCborArray definitions, QString changed = {},
                  QCborArray replacement = {}) {
    QSet<QString> wanted;
    for (auto &f : features::parse(definitions)) {
        auto id = f.parameters.value("sketch").toString();
        if (!id.isEmpty())
            wanted.insert(id);
    }
    QCborArray available;
    auto include = [&](QString doc, const QCborArray &records) {
        for (auto value : records) {
            available.append(value);
            if (doc == document)
                wanted.insert(value.toMap().value("id").toString());
        }
    };
    bool seen = false;
    for (auto row : db.rows("SELECT e.document_id,s.definition FROM sketch_entities s JOIN "
                            "entities e ON e.id=s.entity_id")) {
        auto doc = row[0].toString();
        auto a = doc == changed ? replacement : decode(row[1]).value("sketches").toArray();
        seen = seen || doc == changed;
        include(doc, a);
    }
    if (!changed.isEmpty() && !seen)
        include(changed, replacement);
    // A profile shared from another Part can itself depend on other sketches.
    // Retain that semantic closure; a solved frame is not a substitute for its
    // source references when validating the unified model graph.
    qsizetype previous;
    do {
        previous = wanted.size();
        for (auto value : available) {
            auto s = value.toMap();
            if (wanted.contains(s.value("id").toString()))
                for (auto constraint : s.value("constraints").toArray()) {
                    auto c = constraint.toMap();
                    if (c.contains(QStringLiteral("reference")))
                        wanted.insert(c.value("reference").toMap().value("sketch").toString());
                }
        }
    } while (wanted.size() != previous);
    QCborArray out;
    for (auto value : available)
        if (wanted.contains(value.toMap().value("id").toString()))
            out.append(value);
    sketch::parse(out);
    return out;
}

void objectToFile(Database &database, QString hash, QIODevice &output) {
    auto rows = database.rows(
        "SELECT rowid,size FROM objects WHERE id=? AND classification='authoritative'", {hash});
    check(rows.size() == 1, "ReferenceMissing", "Required imported source blob is missing");
    auto size = rows[0][1].toLongLong();
    check(size > 0 && size <= qint64(limits::exchange), "ResourceLimit",
          "Imported source exceeds admission");
    sqlite3_blob *raw = nullptr;
    sqlcheck(sqlite3_blob_open(database.handle, "main", "objects", "payload",
                               rows[0][0].toLongLong(), 0, &raw),
             database.handle);
    std::unique_ptr<sqlite3_blob, decltype(&sqlite3_blob_close)> blob(raw, sqlite3_blob_close);
    QByteArray bytes(65536, 0);
    QCryptographicHash digest(QCryptographicHash::Sha256);
    for (qint64 at = 0; at < size; at += bytes.size()) {
        auto n = int(qMin<qint64>(bytes.size(), size - at));
        sqlcheck(sqlite3_blob_read(raw, bytes.data(), n, int(at)), database.handle);
        check(output.write(bytes.constData(), n) == n, "StorageFull",
              "Cannot stage retained import source");
        digest.addData(QByteArrayView(bytes.constData(), n));
    }
    check(digest.result().toHex() == hash.toLatin1(), "InvalidProject",
          "Imported source checksum mismatch");
}
QSet<QString> sourceHashes(QCborValue value) {
    QSet<QString> hashes;
    if (value.isArray())
        for (auto item : value.toArray())
            hashes.unite(sourceHashes(item));
    if (value.isMap()) {
        auto map = value.toMap();
        if (map.contains(QStringLiteral("source_sha256")))
            hashes.insert(wire::text(map, "source_sha256"));
        for (auto it = map.cbegin(); it != map.cend(); ++it)
            hashes.unite(sourceHashes(it.value()));
    }
    return hashes;
}
kernel::Part buildPart(Database &database, const QCborArray &sketches,
                       const QCborArray &definitions, kernel::ResultCache *cache = nullptr,
                       bool allowFailure = false) {
    // Check required blobs even when an exact result is cached.
    for (auto hash : sourceHashes(definitions))
        check(database.scalar("SELECT count(*) FROM objects WHERE id=? AND "
                              "classification='authoritative'",
                              {hash})
                      .toInt() == 1,
              "ReferenceMissing", "Imported source is missing or not authoritative");
    return kernel::Part::build(
        sketches, definitions, cache, allowFailure, [&](const features::Feature &feature) {
            QTemporaryFile source(QDir::tempPath() + "/cad-source-XXXXXX");
            check(source.open(), "PermissionDenied", "Cannot stage embedded source");
            auto p = feature.parameters;
            objectToFile(database, wire::text(p, "source_sha256"), source);
            check(source.flush(), "StorageFull", "Cannot flush embedded source");
            return exchange::read(source.fileName(), wire::text(p, "format"),
                                  wire::text(p, "units"), wire::text(p, "healing"))
                .shape;
        });
}
void validateModelCollection(const QCborMap &c) {
    auto keys =
        c.contains(QStringLiteral("supports"))
            ? QSet<QString>{"features", "supports", "support_evolution"}
        : c.contains(QStringLiteral("checkpoint_features"))
            ? QSet<QString>{"features", "checkpoint_features", "checkpoint_sketches", "stale"}
            : QSet<QString>{"features"};
    if (c.contains(QStringLiteral("modeling"))) {
        check(c.contains(QStringLiteral("supports")) && c.value("modeling").isMap(),
              "InvalidProject", "Modeling metadata requires original supports");
        keys.insert("modeling");
        features::validateModelingRecords(c.value("modeling").toMap());
    }
    wire::keys(c, keys);
    check(c.value("features").isArray(), "InvalidProject", "Typed feature collection required");
    features::parse(c.value("features").toArray());
    if (c.contains(QStringLiteral("supports"))) {
        check(c.value("supports").isMap() && c.value("support_evolution").isArray(),
              "InvalidProject", "Typed support collection and evolution required");
        check(c.value("support_evolution").toArray().size() <= 2048, "ResourceLimit",
              "Support evolution exceeds operand admission");
        QSet<QByteArray> references;
        for (auto value : c.value("support_evolution").toArray()) {
            check(value.isMap(), "InvalidProject", "Typed evolution record required");
            auto record = value.toMap();
            wire::keys(record, {"reference", "state", "resolved"});
            auto reference = domain::GeometryReference::parse(record.value("reference").toMap());
            check(!reference.topology.isEmpty() &&
                      (record.value("state") == "Direct" || record.value("state") == "History"),
                  "InvalidProject", "Only uniquely resolved topology can be retained");
            reference.topology = wire::text(record, "resolved");
            reference.validate();
            auto identity =
                QCborValue(record.value("reference")).toCbor(QCborValue::SortKeysInMaps);
            check(!references.contains(identity), "InvalidProject", "Repeated evolution reference");
            references.insert(identity);
        }
        auto model = model::SupportDefinition::parse(c.value("supports").toMap());
        check(model.features == c.value("features").toArray(), "InvalidProject",
              "Support and feature collections disagree");
    } else if (c.contains(QStringLiteral("checkpoint_features"))) {
        check(c.value("stale").isBool(), "InvalidProject", "Explicit checkpoint status required");
        features::parse(c.value("checkpoint_features").toArray());
        sketch::validateAccepted(c.value("checkpoint_sketches").toArray());
    }
}
geometry::SupportResult rebuildSupports(Database &db, const QCborMap &collection,
                                        kernel::ResultCache *cache = nullptr,
                                        const exchange::Control &control = {},
                                        std::shared_ptr<const geometry::FormerStages> former = {}) {
    return geometry::evaluateModeling(
        model::SupportDefinition::parse(collection.value("supports").toMap()),
        collection.value("modeling").toMap().value("intents").toArray(),
        [&](const QCborArray &sketches, const QCborArray &features) {
            return buildPart(db, sketches, features, cache);
        },
        control, {}, {}, -1, std::move(former));
}
// The accepted model's result stages, rebuilt only if a reference's token goes missing in
// the edited model. Used synchronously, inside the rebuild that receives it.
std::shared_ptr<const geometry::FormerStages> acceptedStages(Database &db, QCborMap accepted,
                                                             kernel::ResultCache *cache,
                                                             const exchange::Control &control) {
    if (!accepted.contains(QStringLiteral("supports")))
        return {};
    return std::make_shared<const geometry::FormerStages>(
        [&db, accepted = std::move(accepted), cache, &control] {
            return rebuildSupports(db, accepted, cache, control).part.stages;
        });
}
// Reference identity (canonical CBOR) -> the token it followed to, from one rebuild's
// evolution records.
QMap<QByteArray, QString> followedReferences(const QCborArray &evolution) {
    QMap<QByteArray, QString> followed;
    for (auto value : evolution) {
        auto record = value.toMap();
        if (record.value("state") == "Followed")
            followed.insert(
                QCborValue(record.value("reference").toMap()).toCbor(QCborValue::SortKeysInMaps),
                record.value("resolved").toString());
    }
    return followed;
}
// Replaces the token of every stored reference that followed an upstream edit.
QCborValue retarget(const QCborValue &value, const QMap<QByteArray, QString> &followed) {
    if (value.isArray()) {
        auto array = value.toArray();
        for (qsizetype i = 0; i < array.size(); ++i)
            array[i] = retarget(array[i], followed);
        return array;
    }
    if (!value.isMap())
        return value;
    auto map = value.toMap();
    if (map.contains(QStringLiteral("topology")) && map.contains(QStringLiteral("role"))) {
        try {
            auto key = QCborValue(domain::GeometryReference::parse(map).map())
                           .toCbor(QCborValue::SortKeysInMaps);
            if (followed.contains(key)) {
                map.insert(QStringLiteral("topology"), followed.value(key));
                return map;
            }
        } catch (const domain::Error &) {
            // Not a geometry reference; fall through to its members.
        }
    }
    for (auto it = map.begin(); it != map.end(); ++it)
        it.value() = retarget(it.value(), followed);
    return map;
}
QCborMap mergeSupportCollections(QCborMap modelMap, const QCborMap &priorSupports,
                                 const QCborMap &payload = {}) {
    QSet<QString> preservedIds;
    if (payload.contains(QStringLiteral("spatial_sketches"))) {
        check(payload.value("spatial_sketches").isArray(), "InvalidInput",
              "Typed spatial_sketches collection required");
        modelMap.insert(QStringLiteral("spatial_sketches"), payload.value("spatial_sketches"));
    } else if (!modelMap.contains(QStringLiteral("spatial_sketches")) &&
               priorSupports.contains(QStringLiteral("spatial_sketches"))) {
        modelMap.insert(QStringLiteral("spatial_sketches"),
                        priorSupports.value(QStringLiteral("spatial_sketches")));
        for (auto v : priorSupports.value(QStringLiteral("spatial_sketches")).toArray())
            preservedIds.insert(v.toMap().value("id").toString());
    }
    if (payload.contains(QStringLiteral("derived_curves"))) {
        check(payload.value("derived_curves").isArray(), "InvalidInput",
              "Typed derived_curves collection required");
        modelMap.insert(QStringLiteral("derived_curves"), payload.value("derived_curves"));
    } else if (!modelMap.contains(QStringLiteral("derived_curves")) &&
               priorSupports.contains(QStringLiteral("derived_curves"))) {
        modelMap.insert(QStringLiteral("derived_curves"),
                        priorSupports.value(QStringLiteral("derived_curves")));
        for (auto v : priorSupports.value(QStringLiteral("derived_curves")).toArray())
            preservedIds.insert(v.toMap().value("id").toString());
    }
    if (payload.contains(QStringLiteral("appearance_overrides"))) {
        check(payload.value("appearance_overrides").isArray(), "InvalidInput",
              "Typed appearance_overrides collection required");
        modelMap.insert(QStringLiteral("appearance_overrides"),
                        payload.value("appearance_overrides"));
    } else if (!modelMap.contains(QStringLiteral("appearance_overrides")) &&
               priorSupports.contains(QStringLiteral("appearance_overrides"))) {
        modelMap.insert(QStringLiteral("appearance_overrides"),
                        priorSupports.value(QStringLiteral("appearance_overrides")));
    }
    if (payload.contains(QStringLiteral("section_views"))) {
        check(payload.value("section_views").isArray(), "InvalidInput",
              "Typed section_views collection required");
        modelMap.insert(QStringLiteral("section_views"), payload.value("section_views"));
    } else if (!modelMap.contains(QStringLiteral("section_views")) &&
               priorSupports.contains(QStringLiteral("section_views"))) {
        modelMap.insert(QStringLiteral("section_views"),
                        priorSupports.value(QStringLiteral("section_views")));
    }
    if (payload.contains(QStringLiteral("materials"))) {
        check(payload.value("materials").isArray(), "InvalidInput",
              "Typed materials collection required");
        modelMap.insert(QStringLiteral("materials"), payload.value("materials"));
    } else if (!modelMap.contains(QStringLiteral("materials")) &&
               priorSupports.contains(QStringLiteral("materials"))) {
        modelMap.insert(QStringLiteral("materials"),
                        priorSupports.value(QStringLiteral("materials")));
    }
    if (payload.contains(QStringLiteral("material"))) {
        check(payload.value("material").isMap(), "InvalidInput", "Typed material map required");
        modelMap.insert(QStringLiteral("material"), payload.value("material"));
    } else if (!modelMap.contains(QStringLiteral("material")) &&
               priorSupports.contains(QStringLiteral("material"))) {
        modelMap.insert(QStringLiteral("material"),
                        priorSupports.value(QStringLiteral("material")));
    }
    if (!preservedIds.isEmpty() && priorSupports.contains(QStringLiteral("history"))) {
        auto priorHistory = priorSupports.value("history").toArray();
        auto currentHistory = modelMap.value("history").toArray();
        QSet<QString> currentHistorySet;
        QStringList merged;
        for (auto v : currentHistory) {
            auto hid = v.toString();
            currentHistorySet.insert(hid);
            merged.append(hid);
        }
        for (qsizetype i = 0; i < priorHistory.size(); ++i) {
            auto hid = priorHistory[i].toString();
            if (preservedIds.contains(hid) && !currentHistorySet.contains(hid)) {
                int insertIdx = 0;
                for (qsizetype p = i - 1; p >= 0; --p) {
                    auto prevId = priorHistory[p].toString();
                    int found = merged.indexOf(prevId);
                    if (found != -1) {
                        insertIdx = found + 1;
                        break;
                    }
                }
                merged.insert(insertIdx, hid);
                currentHistorySet.insert(hid);
            }
        }
        QCborArray mergedArr;
        for (const auto &id : merged)
            mergedArr.append(id);
        modelMap.insert(QStringLiteral("history"), mergedArr);
    }
    return modelMap;
}
} // namespace
ProjectStore::ProjectStore(QString recoveryDirectory, StoreOptions settings)
    : root(recoveryRoot(recoveryDirectory)), options(std::move(settings)) {
    check(options.historyEntries > 0 && options.historyEntries <= 1024 &&
              options.historyBytes > 0 && options.historyBytes <= qint64(limits::history_disk),
          "InvalidInput", "Invalid history retention budget");
    check(QDir().mkpath(root + "/index") && QDir().mkpath(root + "/workspaces"), "PermissionDenied",
          "Cannot create private recovery directories");
}
ProjectStore::~ProjectStore() = default;
void ProjectStore::point(QString stage) const {
    if (options.boundary)
        options.boundary(stage);
}
void ProjectStore::createWorkspace() {
    check(QDir(root + "/workspaces").entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() < 128,
          "ResourceLimit",
          "Recovery workspace retention is full; preserve/export older recovery before creating "
          "more");
    spaceFor(root, 1 << 20);
    workspace = root + "/workspaces/" + newId();
    check(QDir().mkdir(workspace), "PermissionDenied", "Cannot create working workspace");
    check(QFile::setPermissions(workspace, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                               QFileDevice::ExeOwner),
          "PermissionDenied", "Cannot secure workspace");
    workingLock = std::make_unique<Lock>(root, "workspace:" + workspace);
}
void ProjectStore::activate() {
    QSaveFile index(pointer(root, projectId));
    check(index.open(QIODevice::WriteOnly), "PermissionDenied", "Cannot publish recovery index");
    auto data = QFileInfo(workspace).fileName().toUtf8() + '\n';
    check(index.write(data) == data.size() && index.commit(), "StorageError",
          "Cannot publish recovery index");
    flushFile(index.fileName());
    flushFile(root + "/index", true);
}
void ProjectStore::configureWorking() {
    db->working();
    check(options.maximumPages > 0 && options.maximumPages <= 524288, "InvalidInput",
          "Invalid database page budget");
    auto pageSize = db->scalar("PRAGMA page_size").toLongLong();
    check(pageSize >= 512 && pageSize <= 65536, "InvalidProject", "Invalid database page size");
    auto quota = QString("PRAGMA max_page_count=%1")
                     .arg(qMin<qint64>(options.maximumPages, qint64(limits::project) / pageSize))
                     .toUtf8();
    db->exec(quota.constData());
    QFile::setPermissions(workingPath(), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}
void ProjectStore::close() {
    resultCache.trim();
    exactDefinitions.clear();
    assemblyMeshes.clear();
    db.reset();
    destination.reset();
    workingLock.reset();
    projectLock.reset();
    workspace.clear();
    projectId.clear();
    activeDocument.clear();
    opened.clear();
    sourcePath.clear();
}
void ProjectStore::create(QString id) {
    check(!isOpen(), "InvalidInput", "Close the current project before creating another");
    domain::id(id);
    auto lock = std::make_unique<Lock>(root, "project:" + id);
    check(!QFileInfo::exists(pointer(root, id)), "InvalidInput",
          "Project identity already exists; choose recovery instead");
    projectLock = std::move(lock);
    projectId = id;
    try {
        createWorkspace();
        db = std::make_unique<Database>(workingPath());
        configureWorking();
        Transaction tx(*db);
        initializeSchema(*db, id);
        tx.commit();
        validate(*db);
        activate();
    } catch (...) {
        close();
        throw;
    }
}
qint64 ProjectStore::revision() const {
    return db ? db->scalar("SELECT revision FROM project_meta").toLongLong() : 0;
}
namespace {
void validateSnapshot(Database &candidate, bool saved, kernel::ResultCache &resultCache) {
    compatible(candidate);
    check(candidate.scalar("PRAGMA page_count").toLongLong() *
                  candidate.scalar("PRAGMA page_size").toLongLong() <=
              qint64(limits::project),
          "ResourceLimit", "Project database exceeds the 2 GiB admission limit");
    check(schemaFingerprint(candidate) == expectedSchema(), "IncompatibleSchema",
          "Project schema differs from the compiled format; triggers/views and altered constraints "
          "are refused");
    check(candidate.scalar("PRAGMA integrity_check").toString() == "ok" &&
              candidate.rows("PRAGMA foreign_key_check").empty(),
          "InvalidProject", "Database integrity or referenced object validation failed");
    auto meta = candidate.rows(
        "SELECT id,revision,saved_revision,save_generation,history_cursor FROM project_meta");
    check(meta.size() == 1, "InvalidProject", "Project metadata must be a singleton");
    const int semanticRequirement =
        manifestRequirement(candidate.scalar("SELECT manifest FROM project_meta").toString());
    domain::id(meta[0][0].toString());
    check(meta[0][1].toLongLong() >= 0 && meta[0][2].toLongLong() <= meta[0][1].toLongLong(),
          "InvalidProject", "Invalid saved/current revisions");
    if (saved)
        check(candidate.scalar("PRAGMA journal_mode").toString() == "delete" &&
                  meta[0][2] == meta[0][1],
              "InvalidProject", "Saved project must be a standalone explicitly saved revision");
    auto docs = candidate.rows("SELECT id,type,name,units,revision FROM documents");
    check(docs.size() <= 128, "ResourceLimit", "Too many document records");
    for (const auto &d : docs) {
        domain::id(d[0].toString());
        domain::kind(d[1].toString());
        domain::label(d[2].toString());
        domain::units(d[3].toString());
        check(d[4].toLongLong() > 0 && d[4].toLongLong() <= meta[0][1].toLongLong(),
              "InvalidProject", "Invalid document revision");
    }
    for (const auto &e : candidate.rows("SELECT id,kind,version FROM entities")) {
        domain::id(e[0].toString());
        check(e[1].toString() == "DocumentProperties" && e[2].toInt() == 1, "UnsupportedOperation",
              "Unsupported authoritative entity definition");
    }
    check(candidate.scalar("SELECT count(*) FROM entities").toInt() == docs.size(),
          "InvalidProject", "Each document requires one stable properties entity");
    auto params = candidate.rows("SELECT name,dimension,value_si FROM parameters");
    check(params.size() <= 1024, "ResourceLimit", "Too many typed parameters");
    for (const auto &p : params)
        domain::Parameter::parse(values({{"name", p[0].toString()},
                                         {"dimension", p[1].toString()},
                                         {"value_si", p[2].toDouble()}}));
    for (auto table : {"dependencies", "\"references\"", "constraints", "mates", "annotations",
                       "evaluation_results"}) {
        auto sql = QString("SELECT count(*) FROM %1").arg(table).toUtf8();
        check(candidate.scalar(sql.constData()).toLongLong() == 0, "UnsupportedOperation",
              "This module cannot validate future geometry/solver definitions");
    }
    assembly::Definitions assemblyDefinitions;
    for (auto row : candidate.rows("SELECT id,type FROM documents"))
        assemblyDefinitions[row[0].toString()] = {row[1].toString(), {}};
    QSet<QString> assemblyIds;
    for (auto row : candidate.rows("SELECT e.document_id,o.definition_id,o.transform FROM "
                                   "occurrences o JOIN entities e ON e.id=o.entity_id")) {
        auto doc = row[0].toString();
        check(assemblyDefinitions.value(doc).first == "Assembly" && row[1].toString() == doc &&
                  QStringList{assemblyManifest,    drawingManifest,
                              coreManifest,        constructionManifest,
                              primitiveManifest,   editManifest,
                              dimensionManifest,   associatedDimensionManifest,
                              interactionManifest, supportManifest,
                              modelingManifest,    cm6Manifest,
                              cm7Manifest,         cm8Manifest,
                              cm9Manifest,         cm10Manifest,
                              cm11Manifest,        cm12Manifest,
                              cm13Manifest,        cm14Manifest,
                              cm15Manifest,        cm16Manifest,
                              cm17Manifest,        cm18Manifest,
                              cm19Manifest,        cm20Manifest,
                              cm21Manifest}
                      .contains(candidate.scalar("SELECT manifest FROM project_meta").toString()),
              "InvalidProject", "Invalid assembly collection owner/manifest");
        auto m = assembly::Model::parse(decode(row[2]));
        assemblyDefinitions[doc].second = m;
        for (auto &o : m.occurrences) {
            check(!assemblyIds.contains(o.id), "InvalidProject", "Assembly identity collision");
            assemblyIds.insert(o.id);
        }
        for (auto &a : m.mates) {
            check(!assemblyIds.contains(a.id), "InvalidProject", "Mate identity collision");
            assemblyIds.insert(a.id);
        }
    }
    assembly::validateGraph(assemblyDefinitions);
    for (auto row :
         candidate.rows("SELECT e.document_id,v.source_id,v.source_revision,v.definition FROM "
                        "drawing_views v JOIN entities e ON e.id=v.entity_id")) {
        check(assemblyDefinitions.value(row[0].toString()).first == "Drawing" && row[0] == row[1] &&
                  row[2].toLongLong() == 0 &&
                  QStringList{drawingManifest,
                              coreManifest,
                              constructionManifest,
                              primitiveManifest,
                              editManifest,
                              dimensionManifest,
                              associatedDimensionManifest,
                              interactionManifest,
                              supportManifest,
                              modelingManifest,
                              cm6Manifest,
                              cm7Manifest,
                              cm8Manifest,
                              cm9Manifest,
                              cm10Manifest,
                              cm11Manifest,
                              cm12Manifest,
                              cm13Manifest,
                              cm14Manifest,
                              cm15Manifest,
                              cm16Manifest,
                              cm17Manifest,
                              cm18Manifest,
                              cm19Manifest,
                              cm20Manifest,
                              cm21Manifest}
                      .contains(candidate.scalar("SELECT manifest FROM project_meta").toString()),
              "InvalidProject", "Invalid drawing collection owner/manifest");
        auto model = drawing::Model::parse(decode(row[3]));
        for (auto &sheet : model.sheets) {
            QStringList ids{sheet.id};
            for (auto &view : sheet.views)
                ids.append(view.id);
            for (auto &a : sheet.annotations)
                ids.append(a.id);
            for (auto id : ids) {
                check(!assemblyIds.contains(id), "InvalidProject", "Drawing identity collision");
                assemblyIds.insert(id);
            }
        }
    }

    QSet<QString> sketchIds = assemblyIds;
    for (auto row : candidate.rows("SELECT id FROM documents UNION SELECT id FROM entities")) {
        check(!sketchIds.contains(row[0].toString()), "InvalidProject",
              "Assembly/document identity collision");
        sketchIds.insert(row[0].toString());
    }
    for (auto row :
         candidate.rows("SELECT s.entity_id,s.definition,d.type FROM sketch_entities s JOIN "
                        "entities e ON e.id=s.entity_id JOIN documents d ON d.id=e.document_id")) {
        check(row[2].toString() == "Part", "InvalidProject", "Sketches require a Part document");
        auto collection = decode(row[1]);
        wire::keys(collection, {"sketches"});
        check(collection.value("sketches").isArray(), "InvalidProject",
              "Invalid sketch collection");
        sketch::validateAccepted(collection.value("sketches").toArray());
        for (auto value : collection.value("sketches").toArray())
            check(sketchRequirement(value) <= semanticRequirement, "IncompatibleSchema",
                  "Extended sketch semantics require the core-modeling manifest");
        for (auto &sketch : sketch::parse(collection.value("sketches").toArray())) {
            QStringList ids{sketch.id};
            for (auto &g : sketch.groups)
                ids.append(g.id);
            for (auto e : sketch.edits)
                ids.append(e.toMap().value("id").toString());
            for (auto &e : sketch.entities)
                ids.append(e.id);
            for (auto &c : sketch.constraints)
                ids.append(c.id);
            for (auto id : ids) {
                check(!sketchIds.contains(id), "InvalidProject",
                      "Project sketch identity collision");
                sketchIds.insert(id);
            }
        }
    }
    for (auto row :
         candidate.rows("SELECT f.definition,d.id,d.type,f.version,f.ordinal FROM features f JOIN "
                        "entities e ON e.id=f.entity_id JOIN documents d ON d.id=e.document_id")) {
        check(row[2].toString() == "Part" && row[3].toInt() == 1 && row[4].toInt() == 0 &&
                  QStringList{featureManifest,
                              historyManifest,
                              exchangeManifest,
                              assemblyManifest,
                              drawingManifest,
                              coreManifest,
                              constructionManifest,
                              primitiveManifest,
                              editManifest,
                              dimensionManifest,
                              associatedDimensionManifest,
                              interactionManifest,
                              supportManifest,
                              modelingManifest,
                              cm6Manifest,
                              cm7Manifest,
                              cm8Manifest,
                              cm9Manifest,
                              cm10Manifest,
                              cm11Manifest,
                              cm12Manifest,
                              cm13Manifest,
                              cm14Manifest,
                              cm15Manifest,
                              cm16Manifest,
                              cm17Manifest,
                              cm18Manifest,
                              cm19Manifest,
                              cm20Manifest,
                              cm21Manifest}
                      .contains(candidate.scalar("SELECT manifest FROM project_meta").toString()),
              "InvalidProject", "Invalid feature collection context or manifest");
        auto collection = decode(row[0]);
        if (collection.contains(QStringLiteral("supports"))) {
            check(semanticRequirement >= 9, "IncompatibleSchema",
                  "Model-support manifest required");
            validateModelCollection(collection);
            check(!collection.contains(QStringLiteral("modeling")) || semanticRequirement >= 10,
                  "IncompatibleSchema", "Modeling intent reader manifest required");
            if (collection.contains(QStringLiteral("modeling"))) {
                for (auto intent :
                     collection.value("modeling").toMap().value("intents").toArray()) {
                    auto kind = intent.toMap().value("kind").toString();
                    if (extendedCatalog(intent.toMap()))
                        check(semanticRequirement >= 14, "IncompatibleSchema",
                              "CM9 catalog hole reader manifest required");
                    if (intent.toMap().value("suppressed").toBool())
                        check(semanticRequirement >= 15, "IncompatibleSchema",
                              "Suppressed modeling intent reader manifest required");
                    if (intent.toMap().value("rolled_back").toBool())
                        check(semanticRequirement >= 16, "IncompatibleSchema",
                              "Rolled-back modeling intent reader manifest required");
                    if (intent.toMap().contains(QStringLiteral("name")))
                        check(semanticRequirement >= 17, "IncompatibleSchema",
                              "Named modeling intent reader manifest required");
                    if (QStringList{"Shell", "Sweep", "Loft"}.contains(kind)) {
                        check(semanticRequirement >= 13, "IncompatibleSchema",
                              "CM8 feature reader manifest required");
                    }
                    if (QStringList{"Hole", "CosmeticThread", "Rib", "LinearPattern",
                                    "CircularPattern", "Mirror", "Fillet", "Chamfer"}
                            .contains(kind)) {
                        check(semanticRequirement >= 11, "IncompatibleSchema",
                              "CM6 feature reader manifest required");
                    }
                }
            }
            for (auto intent : collection.value("modeling").toMap().value("intents").toArray()) {
                auto id = intent.toMap().value("id").toString();
                check(!sketchIds.contains(id), "InvalidProject", "Modeling identity collision");
                sketchIds.insert(id);
            }
            auto model = model::SupportDefinition::parse(collection.value("supports").toMap());
            check(model.document == row[1].toString(), "InvalidProject",
                  "Support document mismatch");
            if (!model.spatial_sketches.isEmpty() || !model.derived_curves.isEmpty()) {
                check(semanticRequirement >= 12, "IncompatibleSchema",
                      "CM7 spatial sketch and derived curve reader manifest required");
            }
            if (!model.appearance_overrides.isEmpty() || !model.section_views.isEmpty() ||
                !model.materials.isEmpty() || !model.material.isEmpty()) {
                check(semanticRequirement >= 14, "IncompatibleSchema",
                      "CM9 evaluation and display reader manifest required");
            }
            check(model.suppressed.isEmpty() || semanticRequirement >= 18, "IncompatibleSchema",
                  "Suppressed support reader manifest required");
            check(model.rolled_back.isEmpty() || semanticRequirement >= 19, "IncompatibleSchema",
                  "Rolled-back support reader manifest required");
            check(std::none_of(model.conversions.begin(), model.conversions.end(),
                               [](auto &c) { return c.slotIdentity || c.copies; }) ||
                      semanticRequirement >= 20,
                  "IncompatibleSchema", "Version 2 conversion reader manifest required");
            check(std::none_of(model.conversions.begin(), model.conversions.end(),
                               [](auto &c) { return c.analytic; }) ||
                      semanticRequirement >= 21,
                  "IncompatibleSchema", "Version 3 conversion reader manifest required");
            check(std::none_of(model.conversions.begin(), model.conversions.end(),
                               [](auto &c) { return c.conics; }) ||
                      semanticRequirement >= 22,
                  "IncompatibleSchema", "Version 4 conversion reader manifest required");
            check(std::none_of(model.conversions.begin(), model.conversions.end(),
                               [](auto &c) { return c.datumLines; }) ||
                      semanticRequirement >= 23,
                  "IncompatibleSchema", "Version 5 conversion reader manifest required");
            for (const auto &s : sketch::parseSpatial(model.spatial_sketches)) {
                check(!sketchIds.contains(s.id), "InvalidProject",
                      "Spatial sketch identity collision");
                sketchIds.insert(s.id);
                for (const auto &e : s.entities) {
                    check(!sketchIds.contains(e.id), "InvalidProject",
                          "Spatial entity identity collision");
                    sketchIds.insert(e.id);
                }
                for (const auto &c : s.constraints) {
                    check(!sketchIds.contains(c.id), "InvalidProject",
                          "Spatial constraint identity collision");
                    sketchIds.insert(c.id);
                }
            }
            for (const auto &c : model::parseDerivedCurves(model.derived_curves)) {
                check(!sketchIds.contains(c.id), "InvalidProject",
                      "Derived curve identity collision");
                sketchIds.insert(c.id);
            }
            for (auto &datum : model.datums) {
                auto ids = datum.outputs();
                if (!ids.contains(datum.id))
                    ids.append(datum.id);
                for (auto id : ids) {
                    check(!sketchIds.contains(id), "InvalidProject", "Datum identity collision");
                    sketchIds.insert(id);
                }
            }
            for (auto &conversion : model.conversions) {
                check(!sketchIds.contains(conversion.id), "InvalidProject",
                      "Conversion identity collision");
                sketchIds.insert(conversion.id);
            }
            for (auto &feature : features::parse(model.features)) {
                check(!sketchIds.contains(feature.id), "InvalidProject",
                      "Feature identity collision");
                sketchIds.insert(feature.id);
            }
            auto rebuilt = rebuildSupports(candidate, collection, &resultCache);
            check(!collection.contains(QStringLiteral("modeling")) ||
                      sameProvenance(
                          rebuilt.modelingProvenance,
                          collection.value("modeling").toMap().value("provenance").toArray()),
                  "InvalidProject", "Stored modeling provenance disagrees with exact replay");
            auto stored =
                candidate.scalar("SELECT definition FROM sketch_entities WHERE entity_id=?",
                                 {owner(candidate, row[1].toString())});
            check(sketch::encode(rebuilt.sketches) == decode(stored).value("sketches").toArray() &&
                      rebuilt.evolution == collection.value("support_evolution").toArray(),
                  "InvalidProject", "Stored support evaluation disagrees with exact rebuild");
            continue;
        }
        bool history = collection.contains(QStringLiteral("checkpoint_features"));
        wire::keys(collection, history ? QSet<QString>{"features", "checkpoint_features",
                                                       "checkpoint_sketches", "stale"}
                                       : QSet<QString>{"features"});
        if (history) {
            check(
                candidate.scalar("SELECT manifest FROM project_meta").toString() ==
                        historyManifest ||
                    QStringList{
                        exchangeManifest,    assemblyManifest,     drawingManifest,
                        coreManifest,        constructionManifest, primitiveManifest,
                        editManifest,        dimensionManifest,    associatedDimensionManifest,
                        interactionManifest, supportManifest,      modelingManifest,
                        cm6Manifest,         cm7Manifest,          cm8Manifest,
                        cm9Manifest,         cm10Manifest,         cm11Manifest,
                        cm12Manifest,        cm13Manifest,         cm14Manifest,
                        cm15Manifest,        cm16Manifest,         cm17Manifest,
                        cm18Manifest,        cm19Manifest,         cm20Manifest,
                        cm21Manifest}
                        .contains(candidate.scalar("SELECT manifest FROM project_meta").toString()),
                "IncompatibleSchema", "History manifest required");
            check(collection.value("stale").isBool(), "InvalidProject",
                  "Explicit result state required");
            sketch::validateAccepted(collection.value("checkpoint_sketches").toArray());
            for (auto value : collection.value("checkpoint_sketches").toArray())
                check(sketchRequirement(value) <= semanticRequirement, "IncompatibleSchema",
                      "Extended checkpoint semantics require the core-modeling manifest");
            buildPart(candidate, collection.value("checkpoint_sketches").toArray(),
                      collection.value("checkpoint_features").toArray(), &resultCache);
        }
        check(collection.value("features").isArray(), "InvalidProject",
              "Feature collection required");
        auto a = collection.value("features").toArray();
        for (auto &f : features::parse(a)) {
            check(!sketchIds.contains(f.id), "InvalidProject", "Feature identity collision");
            sketchIds.insert(f.id);
        }
        auto evaluated =
            buildPart(candidate, gather(candidate, row[1].toString(), a), a, &resultCache, history);
        if (history)
            check(evaluated.stale == collection.value("stale").toBool(), "InvalidProject",
                  "Stored stale status disagrees with semantic rebuild");
    }
    candidate.forEachRow("SELECT operation_id,request_hash,base_revision,new_revision,"
                         "intent,before_delta,after_delta,outcome FROM commands",
                         [&](const QVariantList &c) {
                             domain::id(c[0].toString());
                             check(c[1].toByteArray().size() == 32 && c[2].toLongLong() >= 0 &&
                                       c[3].toLongLong() <= meta[0][1].toLongLong(),
                                   "InvalidProject", "Invalid operation ledger");
                             for (int i = 4; i < 8; ++i) {
                                 auto value = decode(c[i]);
                                 check(sketchRequirement(value) <= semanticRequirement,
                                       "IncompatibleSchema",
                                       "Extended retained history requires the core-modeling "
                                       "manifest");
                                 if (i == 5 || i == 6)
                                     validateDelta(value);
                             }
                         });
    check(candidate
                  .scalar("SELECT count(*) FROM objects WHERE length(payload)!=size OR "
                          "size>134217728 OR size<1 OR encoding!='opaque-v1' OR kind!='attachment' "
                          "OR classification NOT IN ('authoritative','cache')")
                  .toInt() == 0,
          "InvalidProject", "Invalid object payload/encoding");
    check(
        candidate
            .rows(
                "SELECT owner FROM entity_objects WHERE object_id NOT IN (SELECT id FROM objects)")
            .empty(),
        "ReferenceMissing", "Required object is missing");
    check(candidate
                  .scalar("SELECT count(*) FROM documents d WHERE (SELECT count(*) FROM entities e "
                          "WHERE e.document_id=d.id)!=1")
                  .toInt() == 0,
          "InvalidProject", "Each document must have exactly one properties entity");
    check(candidate
                  .scalar("SELECT count(*) FROM entity_objects e WHERE NOT EXISTS(SELECT 1 FROM "
                          "object_refs r WHERE r.root_type='document' AND r.root_id=e.owner AND "
                          "r.object_id=e.object_id)")
                  .toInt() == 0,
          "InvalidProject", "Required retention root is missing");
    // Hash payloads incrementally; never materialize a large object in a result row.
    for (const auto &r : candidate.rows("SELECT rowid,id,size FROM objects")) {
        auto hashId = r[1].toString();
        check(QRegularExpression("^[0-9a-f]{64}$").match(hashId).hasMatch(), "InvalidProject",
              "Invalid content identifier");
        sqlite3_blob *raw = nullptr;
        sqlcheck(sqlite3_blob_open(candidate.handle, "main", "objects", "payload",
                                   r[0].toLongLong(), 0, &raw),
                 candidate.handle);
        std::unique_ptr<sqlite3_blob, decltype(&sqlite3_blob_close)> blob(raw, sqlite3_blob_close);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        QByteArray chunk(65536, 0);
        qint64 size = r[2].toLongLong();
        for (qint64 at = 0; at < size; at += chunk.size()) {
            int n = int(qMin<qint64>(chunk.size(), size - at));
            sqlcheck(sqlite3_blob_read(raw, chunk.data(), n, int(at)), candidate.handle);
            hash.addData(QByteArrayView(chunk.constData(), n));
        }
        check(hash.result().toHex() == hashId.toLatin1(), "InvalidProject",
              "Required object checksum failed");
    }
}
} // namespace
void ProjectStore::validate(Database &candidate, bool saved) const {
    validateSnapshot(candidate, saved, resultCache);
}
QCborMap ProjectStore::state() const {
    check(isOpen(), "InvalidInput", "No project is open");
    QCborArray docs;
    for (const auto &r :
         db->rows("SELECT id,type,name,units,revision FROM documents ORDER BY rowid")) {
        auto doc = r[0].toString();
        QCborArray params;
        auto entity = owner(*db, doc);
        for (const auto &p :
             db->rows("SELECT name,dimension,value_si FROM parameters WHERE owner=? ORDER BY name",
                      {entity}))
            params.append(values({{"name", p[0].toString()},
                                  {"dimension", p[1].toString()},
                                  {"value_si", p[2].toDouble()}}));
        docs.append(values(
            {{"id", doc},
             {"type", r[1].toString()},
             {"name", r[2].toString()},
             {"units", r[3].toString()},
             {"revision", r[4].toLongLong()},
             {"properties_entity", entity},
             {"parameters", params},
             {"features", features(doc)},
             {"feature_status", featureState(doc).value("stale").toBool() ? "Stale" : "Current"},
             {"sketches", sketches(doc)},
             {"sketch_diagnostics", sketch::validateAccepted(sketches(doc))}}));
        if (featureState(doc).contains(QStringLiteral("supports"))) {
            auto item = docs.last().toMap();
            item.insert(QStringLiteral("model_supports"), featureState(doc).value("supports"));
            if (featureState(doc).contains(QStringLiteral("modeling")))
                item.insert(QStringLiteral("modeling"), featureState(doc).value("modeling"));
            docs[docs.size() - 1] = item;
        }
        if (r[1].toString() == "Drawing") {
            auto item = docs.last().toMap();
            item.insert(QStringLiteral("drawing"), drawingModel(doc).map());
            docs[docs.size() - 1] = item;
        }
        if (r[1].toString() == "Assembly") {
            auto item = docs.last().toMap();
            item.insert(QStringLiteral("assembly"), assemblyModel(doc).map());
            docs[docs.size() - 1] = item;
        }
    }
    auto cursor = db->scalar("SELECT history_cursor FROM project_meta").toLongLong();
    return values(
        {{"project_id", projectId},
         {"revision", revision()},
         {"saved_revision", db->scalar("SELECT saved_revision FROM project_meta").toLongLong()},
         {"save_generation", db->scalar("SELECT save_generation FROM project_meta").toLongLong()},
         {"active_document", activeDocument},
         {"documents", docs},
         {"open_documents", QCborArray::fromStringList(opened)},
         {"undo_available",
          db->scalar("SELECT count(*) FROM history WHERE position<=?", {cursor}).toInt() > 0},
         {"redo_available",
          db->scalar("SELECT count(*) FROM history WHERE position>?", {cursor}).toInt() > 0},
         {"saved_path", sourcePath},
         {"recoverable", true}});
}
QCborArray ProjectStore::sketches(QString document) const {
    auto rows = db->rows("SELECT definition FROM sketch_entities WHERE entity_id=?",
                         {owner(*db, document)});
    return rows.empty() ? QCborArray{} : decode(rows[0][0]).value("sketches").toArray();
}
QCborArray ProjectStore::features(QString document) const {
    auto rows =
        db->rows("SELECT definition FROM features WHERE entity_id=?", {owner(*db, document)});
    return rows.empty() ? QCborArray{} : decode(rows[0][0]).value("features").toArray();
}
QCborMap ProjectStore::featureState(QString document) const {
    auto rows =
        db->rows("SELECT definition FROM features WHERE entity_id=?", {owner(*db, document)});
    return rows.empty() ? values({{"features", QCborArray{}}}) : decode(rows[0][0]);
}
QCborArray ProjectStore::profileSketches(QString document, QCborArray definitions) const {
    return gather(*db, document, definitions);
}
kernel::Part ProjectStore::evaluatePart(QString document, std::optional<QCborArray> candidate,
                                        bool allowFailure) const {
    auto collection = featureState(document);
    if (collection.contains(QStringLiteral("supports"))) {
        check(!candidate || *candidate == collection.value("features").toArray(),
              "UnsupportedOperation", "Edit the complete support model to retain its associations");
        return rebuildSupports(*db, collection, &resultCache).part;
    }
    auto definitions = candidate ? *candidate : features(document);
    auto result =
        buildPart(*db, profileSketches(document, definitions), definitions, &resultCache,
                  allowFailure || collection.contains(QStringLiteral("checkpoint_features")));
    if (!candidate && result.stale && collection.contains(QStringLiteral("checkpoint_features"))) {
        auto old = buildPart(*db, collection.value("checkpoint_sketches").toArray(),
                             collection.value("checkpoint_features").toArray(), &resultCache);
        old.stale = true;
        old.errors = result.errors;
        old.stages = result.stages;
        old.diagnostics = result.diagnostics;
        return old;
    }
    return result;
}
QCborMap ProjectStore::referenceCandidates(QString document, QString ownerId, QString token) const {
    auto definitions = features(document);
    auto collection = featureState(document);
    auto all = features::parse(definitions);
    auto f = std::find_if(all.begin(), all.end(), [&](auto &v) { return v.id == ownerId; });
    check(f != all.end() && (f->kind == "Fillet" || f->kind == "Chamfer"), "UnsupportedOperation",
          "Repair currently supports edge roles of fillet/chamfer");
    check(f->parameters.value("edges").toArray().contains(token), "ReferenceMissing",
          "Former edge is not owned by this feature");
    auto source = f->parameters.value("source").toString();
    auto current =
        buildPart(*db, profileSketches(document, definitions), definitions, &resultCache, true);
    auto former = buildPart(*db,
                            collection.contains(QStringLiteral("checkpoint_features"))
                                ? collection.value("checkpoint_sketches").toArray()
                                : profileSketches(document, definitions),
                            collection.contains(QStringLiteral("checkpoint_features"))
                                ? collection.value("checkpoint_features").toArray()
                                : definitions,
                            &resultCache);
    QCborMap result;
    if (current.stages.contains(source))
        result = current.reference(source, token, former);
    else
        result = values({{"state", "Missing"}, {"candidates", QCborArray{}}});
    evaluation::Plan plan(profileSketches(document, definitions), definitions);
    QByteArray hash;
    for (auto &n : plan.nodes)
        if (n.feature.id == source)
            hash = n.fingerprint;
    result.insert(QStringLiteral("owner"), ownerId);
    result.insert(QStringLiteral("source"), source);
    result.insert(QStringLiteral("token"), token);
    result.insert(QStringLiteral("source_fingerprint"), hash.toHex());
    result.insert(QStringLiteral("affected"),
                  QCborArray::fromStringList(plan.descendants.value(ownerId)));
    return result;
}
QCborMap ProjectStore::supportReferenceCandidates(QString document, const QCborMap &definition,
                                                  QString owner, int slot, QString path,
                                                  const exchange::Control &control) const {
    auto defMap =
        mergeSupportCollections(definition, featureState(document).value("supports").toMap());
    auto model = model::SupportDefinition::parse(defMap);
    check(model.document == "Self" || model.document == document, "StaleSession",
          "Support document changed");
    model.document = document;
    check(db &&
              db->scalar("SELECT type FROM documents WHERE id=?", {document}).toString() == "Part",
          "UnsupportedOperation", "Support inspection requires a Part");
    domain::id(owner);
    check(slot >= -1 && slot < 32, "InvalidInput", "Bounded support operand slot required");
    auto intents = featureState(document).value("modeling").toMap().value("intents").toArray();
    auto result = geometry::evaluateModeling(
                      model, intents,
                      [&](const QCborArray &sketches, const QCborArray &features) {
                          return buildPart(*db, sketches, features, &resultCache);
                      },
                      control, owner, path, slot,
                      acceptedStages(*db, featureState(document), &resultCache, control))
                      .inspection;
    result.insert(
        QStringLiteral("fingerprint"),
        QCryptographicHash::hash(QCborValue(model.map()).toCbor(QCborValue::SortKeysInMaps),
                                 QCryptographicHash::Sha256)
            .toHex());
    result.insert(QStringLiteral("owner"), owner);
    result.insert(QStringLiteral("slot"), slot);
    if (!path.isEmpty())
        result.insert(QStringLiteral("path"), path);
    result.insert(QStringLiteral("revision"), revision());
    check(QCborValue(result).toCbor().size() <= qsizetype(limits::control), "ResourceLimit",
          "Support inspection exceeds control admission");
    return result;
}
QCborMap ProjectStore::previewSupports(QString document, const QCborMap &definition,
                                       const exchange::Control &control,
                                       std::optional<QCborArray> intents,
                                       std::optional<double> deflection_mm) const {
    check(db &&
              db->scalar("SELECT type FROM documents WHERE id=?", {document}).toString() == "Part",
          "UnsupportedOperation", "Model support preview requires a Part document");
    auto defMap =
        mergeSupportCollections(definition, featureState(document).value("supports").toMap());
    auto model = model::SupportDefinition::parse(defMap);
    check(model.document == "Self" || model.document == document, "StaleSession",
          "Model support document changed");
    model.document = document;
    auto result = geometry::evaluateModeling(
        model,
        intents ? *intents
                : featureState(document).value("modeling").toMap().value("intents").toArray(),
        [&](const QCborArray &sketches, const QCborArray &features) {
            return buildPart(*db, sketches, features, &resultCache);
        },
        control, {}, {}, -1, acceptedStages(*db, featureState(document), &resultCache, control));
    auto map = result.map(revision());
    if (deflection_mm && !result.part.bodies.empty()) {
        auto packed = pack(result.part.mesh(*deflection_mm));
        map.insert(QStringLiteral("display_manifest"), packed.manifest);
        map.insert(QStringLiteral("_display_bytes"), packed.bytes);
    }
    return map;
}
QCborMap ProjectStore::modelingInputs(QString document, const QCborMap &definition,
                                      const QCborArray &intents,
                                      const exchange::Control &control) const {
    check(db && db->scalar("SELECT type FROM documents WHERE id=?", {document}) == "Part",
          "UnsupportedOperation", "Modeling inspection requires a Part");
    auto defMap =
        mergeSupportCollections(definition, featureState(document).value("supports").toMap());
    auto model = model::SupportDefinition::parse(defMap);
    check(model.document == "Self" || model.document == document, "StaleSession",
          "Model document changed");
    model.document = document;
    auto evaluated = geometry::evaluateModeling(
        model, intents,
        [&](const QCborArray &sketches, const QCborArray &features) {
            return buildPart(*db, sketches, features, &resultCache);
        },
        control);
    QCborArray bodies, references;
    for (const auto &body : evaluated.part.bodies) {
        QString source;
        for (auto it = evaluated.order.crbegin(); it != evaluated.order.crend(); ++it) {
            auto stage = evaluated.part.stages.value(*it);
            if (stage.IsNull())
                continue;
            TopTools_IndexedMapOfShape solids;
            TopExp::MapShapes(stage, TopAbs_SOLID, solids);
            if (stage.IsSame(body.shape) || solids.Contains(body.shape)) {
                source = *it;
                break;
            }
        }
        check(!source.isEmpty(), "ReferenceMissing", "Current producing body stage unavailable");
        domain::GeometryReference reference;
        reference.object = source;
        bodies.append(values({{"source", reference.map()}, {"body", body.id}}));
        for (auto kind : {TopAbs_FACE, TopAbs_EDGE, TopAbs_VERTEX}) {
            TopTools_IndexedMapOfShape shapes;
            TopExp::MapShapes(body.shape, kind, shapes);
            for (int i = 1; i <= shapes.Extent(); ++i) {
                reference.role = kind == TopAbs_FACE   ? "Face"
                                 : kind == TopAbs_EDGE ? "Edge"
                                                       : "Vertex";
                reference.topology = geometry::supportToken(shapes(i));
                references.append(reference.map());
            }
        }
    }
    geometry::SupportReferences scene;
    scene.document = document;
    scene.planes = evaluated.planes;
    scene.axes = evaluated.axes;
    scene.stages = evaluated.part.stages;
    for (const auto &sketch : evaluated.sketches)
        scene.sketches.insert(sketch.id, sketch);
    scene.spatialSketches = evaluated.spatialSketches;
    scene.derived = evaluated.derived;
    QCborArray geometry;
    auto operands = references;
    for (const auto &sketch : evaluated.sketches) {
        domain::GeometryReference ref;
        ref.object = sketch.id;
        ref.role = "Plane";
        operands.append(ref.map());
        for (const auto &entity : sketch.entities) {
            if (entity.kind != "Line" && entity.kind != "Point")
                continue;
            ref.role = entity.kind == "Point" ? "Point" : "Curve";
            ref.entity = entity.id;
            operands.append(ref.map());
        }
    }
    for (auto it = evaluated.spatialSketches.cbegin(); it != evaluated.spatialSketches.cend();
         ++it) {
        for (const auto &entity : it.value().entities) {
            if (entity.construction)
                continue;
            domain::GeometryReference ref;
            ref.object = it.key();
            ref.role = entity.kind == "Point" ? "Point" : "Curve";
            ref.entity = entity.id;
            operands.append(ref.map());
        }
    }
    for (auto it = evaluated.derived.cbegin(); it != evaluated.derived.cend(); ++it) {
        for (const auto &sc : it.value()) {
            domain::GeometryReference ref;
            ref.object = it.key();
            ref.role = "Curve";
            if (!sc.key.isEmpty() && sc.key != it.key())
                ref.entity = sc.key;
            operands.append(ref.map());
        }
    }
    for (auto it = evaluated.planes.cbegin(); it != evaluated.planes.cend(); ++it) {
        domain::GeometryReference ref;
        ref.object = it.key();
        ref.role = "Plane";
        operands.append(ref.map());
    }
    for (auto it = evaluated.axes.cbegin(); it != evaluated.axes.cend(); ++it) {
        domain::GeometryReference ref;
        ref.object = it.key();
        ref.role = "Axis";
        operands.append(ref.map());
    }
    for (auto value : operands) {
        auto ref = domain::GeometryReference::parse(value.toMap());
        try {
            sketch::Vec3 origin, direction, u{1, 0, 0};
            if (ref.role == "Face" || ref.role == "Plane") {
                auto frame = scene.plane(ref);
                origin = frame.origin;
                u = frame.u;
                direction = geometry::coordinates(
                    geometry::vector(frame.u).Crossed(geometry::vector(frame.v)));
            } else if (ref.role == "Vertex" || ref.role == "Point") {
                origin = geometry::siPoint(scene.point(ref));
                direction = {0, 0, 1};
            } else if (ref.role == "Curve") {
                try {
                    auto axis = scene.axis(ref);
                    origin = axis.origin;
                    direction = axis.direction;
                } catch (const domain::Error &) {
                    auto c = scene.curve(ref);
                    origin = geometry::siPoint(c.curve->Value(c.first));
                    gp_Pnt p;
                    gp_Vec tan;
                    c.curve->D1(c.first, p, tan);
                    if (tan.SquareMagnitude() > 1e-12)
                        direction = geometry::coordinates(tan.Normalized());
                    else
                        direction = {0, 0, 1};
                }
            } else {
                auto axis = scene.axis(ref);
                origin = axis.origin;
                direction = axis.direction;
            }
            geometry.append(values({{"reference", ref.map()},
                                    {"origin", features::array(origin)},
                                    {"direction", features::array(direction)},
                                    {"u", features::array(u)}}));
        } catch (const domain::Error &error) {
            if (error.code != "UnsupportedOperation" && error.code != "InvalidGeometry" &&
                error.code != "InvalidInput")
                throw;
        }
    }
    auto reply = values({{"version", 1},
                         {"revision", revision()},
                         {"bodies", bodies},
                         {"references", references},
                         {"geometry", geometry},
                         {"sketches", sketch::encode(evaluated.sketches)}});
    check(QCborValue(reply).toCbor().size() <= qsizetype(limits::control), "ResourceLimit",
          "Modeling inputs exceed control admission");
    return reply;
}
QCborMap ProjectStore::modelingReferenceCandidates(QString document, const QCborMap &definition,
                                                   const QCborArray &intents, QString ownerId,
                                                   QString path,
                                                   const exchange::Control &control) const {
    check(db &&
              db->scalar("SELECT type FROM documents WHERE id=?", {document}).toString() == "Part",
          "UnsupportedOperation", "Modeling inspection requires a Part");
    auto model = model::SupportDefinition::parse(definition);
    check(model.document == "Self" || model.document == document, "StaleSession",
          "Modeling document changed");
    model.document = document;
    domain::id(ownerId);
    auto result = geometry::evaluateModeling(
                      model, intents,
                      [&](const QCborArray &sketches, const QCborArray &features) {
                          return buildPart(*db, sketches, features, &resultCache);
                      },
                      control, ownerId, path, -1,
                      acceptedStages(*db, featureState(document), &resultCache, control))
                      .inspection;
    result.insert(
        QStringLiteral("fingerprint"),
        QCryptographicHash::hash(QCborValue(values({{"model", model.map()}, {"intents", intents}}))
                                     .toCbor(QCborValue::SortKeysInMaps),
                                 QCryptographicHash::Sha256)
            .toHex());
    result.insert(QStringLiteral("owner"), ownerId);
    result.insert(QStringLiteral("path"), path);
    result.insert(QStringLiteral("revision"), revision());
    check(QCborValue(result).toCbor().size() <= qsizetype(limits::control), "ResourceLimit",
          "Modeling inspection exceeds control admission");
    return result;
}
QCborMap ProjectStore::supportGeometry(QString document, const exchange::Control &control) const {
    check(db &&
              db->scalar("SELECT type FROM documents WHERE id=?", {document}).toString() == "Part",
          "UnsupportedOperation", "Datum inspection requires a Part document");
    auto collection = featureState(document);
    auto result = values({{"version", 1},
                          {"document", document},
                          {"revision", revision()},
                          {"datums", QCborArray{}}});
    if (collection.contains(QStringLiteral("supports"))) {
        const auto evaluated = rebuildSupports(*db, collection, &resultCache, control);
        result.insert(QStringLiteral("datums"), evaluated.datumGeometry());
        const auto frames = evaluated.sectionGeometry();
        if (!frames.isEmpty())
            result.insert(QStringLiteral("section_frames"), frames);
    }
    return result;
}
QCborMap ProjectStore::outcome(QString op) const {
    domain::id(op);
    auto rows = db->rows("SELECT new_revision,outcome FROM commands WHERE operation_id=?", {op});
    return rows.empty() ? values({{"operation", op}, {"outcome", "Unknown"}, {"durable", false}})
                        : values({{"operation", op},
                                  {"outcome", "DurablyRecorded"},
                                  {"durable", true},
                                  {"revision", rows[0][0].toLongLong()},
                                  {"result", decode(rows[0][1])}});
}
QCborMap ProjectStore::deltaFor(const wire::Envelope &e, QCborMap &inverse,
                                const exchange::Control &control) {
    auto &p = e.payload;
    auto doc = e.context.document;
    auto entity = owner(*db, doc);
    if (e.command == "CreateDocument" || e.command == "NewProject") {
        wire::keys(p, {"id", "type", "name", "units", "properties_entity"});
        auto id = domain::id(wire::text(p, "id")),
             properties = domain::id(wire::text(p, "properties_entity"));
        check(db->scalar("SELECT count(*) FROM documents").toInt() < 128, "ResourceLimit",
              "Document limit reached");
        auto type = domain::kind(wire::text(p, "type")),
             name = domain::label(wire::text(p, "name")),
             unit = domain::units(wire::text(p, "units"));
        inverse = values({{"type", "delete_document"}, {"id", id}});
        return values({{"type", "restore_document"},
                       {"id", id},
                       {"kind", type},
                       {"name", name},
                       {"units", unit},
                       {"entity", properties}});
    }
    check(!entity.isEmpty(), "ReferenceMissing", "Select an open document");
    if (e.command == "SetDrawing" || e.command == "UpdateDrawing") {
        check(db->scalar("SELECT type FROM documents WHERE id=?", {doc}).toString() == "Drawing",
              "UnsupportedOperation", "Select a Drawing document");
        wire::keys(p, e.command == "SetDrawing" ? QSet<QString>{"drawing"} : QSet<QString>{});
        auto model = e.command == "SetDrawing" ? drawing::Model::parse(p.value("drawing").toMap())
                                               : drawingModel(doc);
        for (auto &sheet : model.sheets) {
            for (auto &view : sheet.views) {
                check(view.source != doc, "DependencyCycle", "Drawing cannot project itself");
                try {
                    auto src = drawing::source(view.source, assemblyLoader());
                    if (e.command == "UpdateDrawing" || view.sourceRevision == 0)
                        view.sourceRevision = src.revision;
                } catch (const domain::Error &) {
                    check(view.sourceRevision > 0, "ReferenceMissing",
                          "New drawing views require an exact source");
                }
            }
            if (!sheet.bomSource.isEmpty()) {
                check(db->scalar("SELECT type FROM documents WHERE id=?", {sheet.bomSource})
                              .toString() == "Assembly",
                      "ReferenceMissing", "BOM source must be an Assembly");
                if (e.command == "UpdateDrawing" || sheet.bomRevision == 0)
                    sheet.bomRevision = drawing::source(sheet.bomSource, assemblyLoader()).revision;
            }
        }
        drawing::render(model, assemblyLoader());
        inverse = values({{"type", "set_drawing"},
                          {"owner", entity},
                          {"document", doc},
                          {"drawing", drawingModel(doc).map()}});
        return values({{"type", "set_drawing"},
                       {"owner", entity},
                       {"document", doc},
                       {"drawing", model.map()}});
    }
    if (e.command == "SetAssembly") {
        wire::keys(p, {"assembly"});
        check(db->scalar("SELECT type FROM documents WHERE id=?", {doc}).toString() == "Assembly",
              "UnsupportedOperation", "Select an Assembly document");
        auto model = assembly::Model::parse(p.value("assembly").toMap());
        assembly::Definitions definitions;
        for (auto row : db->rows("SELECT id,type FROM documents"))
            definitions[row[0].toString()] = {
                row[1].toString(),
                row[0].toString() == doc ? model : assemblyModel(row[0].toString())};
        assembly::validateGraph(definitions);
        QSet<QString> identities;
        for (auto row : db->rows("SELECT id FROM documents UNION SELECT id FROM entities"))
            identities.insert(row[0].toString());
        for (auto d : definitions.keys()) {
            for (auto &s : sketch::parse(sketches(d))) {
                identities.insert(s.id);
                for (auto &x : s.entities)
                    identities.insert(x.id);
                for (auto &x : s.constraints)
                    identities.insert(x.id);
            }
            for (auto &f : features::parse(features(d)))
                identities.insert(f.id);
            if (d != doc) {
                for (auto &o : definitions[d].second.occurrences)
                    identities.insert(o.id);
                for (auto &m : definitions[d].second.mates)
                    identities.insert(m.id);
            }
        }
        for (auto &o : model.occurrences) {
            check(!identities.contains(o.id), "InvalidInput", "Occurrence identity collision");
            identities.insert(o.id);
        }
        for (auto &m : model.mates) {
            check(!identities.contains(m.id), "InvalidInput", "Mate identity collision");
            identities.insert(m.id);
        }
        auto loader = assemblyLoader();
        auto solved = assembly::solve(model, [&](const assembly::Reference &r) {
            return assembly::reference(r, model, loader);
        });
        check(
            solved.valid, "ConstraintConflict",
            QString::fromUtf8(QCborValue(solved.map()).toDiagnosticNotation().toUtf8()).left(3000));
        model = solved.model;
        for (auto &o : model.occurrences) {
            auto target = definitions.find(o.definition);
            check(target == definitions.end() || target->first == "Part" ||
                      target->first == "Assembly",
                  "UnsupportedOperation", "Cannot insert a drawing");
            if (target != definitions.end())
                o.sourceRevision =
                    db->scalar("SELECT revision FROM documents WHERE id=?", {o.definition})
                        .toLongLong();
        }
        inverse = values({{"type", "set_assembly"},
                          {"owner", entity},
                          {"document", doc},
                          {"assembly", assemblyModel(doc).map()}});
        return values({{"type", "set_assembly"},
                       {"owner", entity},
                       {"document", doc},
                       {"assembly", model.map()}});
    }
    if (e.command == "ResolveModelingReference") {
        wire::keys(p, {"model", "intents", "owner", "path", "replacement", "fingerprint"});
        check(p.value("model").isMap() && p.value("intents").isArray(), "InvalidInput",
              "Complete pending modeling definition required");
        auto ownerId = wire::text(p, "owner"), path = wire::text(p, "path");
        auto inspection = modelingReferenceCandidates(
            doc, p.value("model").toMap(), p.value("intents").toArray(), ownerId, path, control);
        check(inspection.value("fingerprint") == p.value("fingerprint"), "StaleRevision",
              "Pending model changed before repair");
        check(inspection.value("replacements").toArray().contains(p.value("replacement")),
              "InvalidInput", "Choose a current exact modeling candidate");
        auto intents = features::replaceIntentReference(
            p.value("intents").toArray(), ownerId, path,
            domain::GeometryReference::parse(p.value("replacement").toMap()));
        auto commit = e;
        commit.command = "SetModelSupports";
        commit.payload = values({{"model", p.value("model")}, {"intents", intents}});
        return deltaFor(commit, inverse, control);
    }
    if (e.command == "SetModelSupports" || e.command == "ResolveSupportReference") {
        check(db->scalar("SELECT type FROM documents WHERE id=?", {doc}).toString() == "Part",
              "UnsupportedOperation", "Model supports require a Part");
        check(p.value("model").isMap(), "InvalidInput", "Support model map required");
        auto modelMap = mergeSupportCollections(p.value("model").toMap(),
                                                featureState(doc).value("supports").toMap(), p);
        auto model = model::SupportDefinition::parse(modelMap);
        check(model.document == "Self" || model.document == doc, "StaleSession",
              "Support document changed");
        model.document = doc;
        if (e.command == "ResolveSupportReference") {
            QSet<QString> allowed{"model", "owner", "replacement", "fingerprint"};
            if (p.contains(QStringLiteral("slot")))
                allowed.insert(QStringLiteral("slot"));
            if (p.contains(QStringLiteral("path")))
                allowed.insert(QStringLiteral("path"));
            if (p.contains(QStringLiteral("spatial_sketches")))
                allowed.insert(QStringLiteral("spatial_sketches"));
            if (p.contains(QStringLiteral("derived_curves")))
                allowed.insert(QStringLiteral("derived_curves"));
            if (p.contains(QStringLiteral("appearance_overrides")))
                allowed.insert(QStringLiteral("appearance_overrides"));
            if (p.contains(QStringLiteral("section_views")))
                allowed.insert(QStringLiteral("section_views"));
            if (p.contains(QStringLiteral("materials")))
                allowed.insert(QStringLiteral("materials"));
            if (p.contains(QStringLiteral("material")))
                allowed.insert(QStringLiteral("material"));
            wire::keys(p, allowed);
            auto id = domain::id(wire::text(p, "owner"));
            int slot = p.contains(QStringLiteral("slot")) ? int(wire::integer(p, "slot")) : 0;
            check(slot >= -1 && slot < 32, "InvalidInput", "Bounded support operand slot required");
            QString path = p.contains(QStringLiteral("path")) ? wire::text(p, "path") : QString{};
            auto inspection = supportReferenceCandidates(doc, model.map(), id, slot, path, control);
            check(inspection.value("fingerprint") == p.value("fingerprint"), "StaleRevision",
                  "Support model changed before repair");
            check(inspection.value("replacements").toArray().contains(p.value("replacement")),
                  "InvalidInput", "Choose one of the current exact typed candidates");
            auto replacementMap = p.value("replacement").toMap();
            bool replaced = false;
            for (auto &datum : model.datums)
                if (datum.id == id || datum.outputs().contains(id)) {
                    check(size_t(slot) < datum.references.size(), "InvalidInput",
                          "Missing operand slot");
                    datum.references[size_t(slot)] =
                        domain::GeometryReference::parse(replacementMap);
                    replaced = true;
                }
            for (auto &conversion : model.conversions)
                if (conversion.id == id) {
                    check(size_t(slot) < conversion.sources.size(), "InvalidInput",
                          "Missing operand slot");
                    conversion.sources[size_t(slot)] =
                        domain::GeometryReference::parse(replacementMap);
                    replaced = true;
                }
            for (auto &attachment : model.attachments)
                if (attachment.sketch == id && slot == 0) {
                    attachment.reference = domain::GeometryReference::parse(replacementMap);
                    replaced = true;
                }
            auto parsedDerived = model::parseDerivedCurves(model.derived_curves);
            for (auto &c : parsedDerived) {
                if (c.id == id) {
                    if (path == "branch" ||
                        (path.isEmpty() && (c.sketchOnSketch || c.sketchOnFaces) &&
                         (slot == -1 ||
                          (slot == 0 && replacementMap.contains(QStringLiteral("token")))))) {
                        auto branchSel = model::BranchSelection::parse(replacementMap);
                        if (c.sketchOnSketch)
                            c.sketchOnSketch->branch = branchSel;
                        if (c.sketchOnFaces)
                            c.sketchOnFaces->branch = branchSel;
                        replaced = true;
                    } else if (c.sketchOnSketch) {
                        auto ref = domain::GeometryReference::parse(replacementMap);
                        if (path == "sketch1" || (path.isEmpty() && slot == 0))
                            c.sketchOnSketch->sketch1 = ref;
                        else if (path == "sketch2" || (path.isEmpty() && slot == 1))
                            c.sketchOnSketch->sketch2 = ref;
                        replaced = true;
                    } else if (c.sketchOnFaces) {
                        auto ref = domain::GeometryReference::parse(replacementMap);
                        if (path == "sketch" || (path.isEmpty() && slot == 0))
                            c.sketchOnFaces->sketch = ref;
                        else if (path == "direction" ||
                                 (path.isEmpty() && c.sketchOnFaces->direction.has_value() &&
                                  slot == int(c.sketchOnFaces->faces.size()) + 1))
                            c.sketchOnFaces->direction = ref;
                        else if (path.startsWith("faces/")) {
                            auto fidx = size_t(path.section('/', 1, 1).toULongLong());
                            check(fidx < c.sketchOnFaces->faces.size(), "InvalidInput",
                                  "Missing face slot");
                            c.sketchOnFaces->faces[fidx] = ref;
                        } else if (path.isEmpty() && slot >= 1 &&
                                   slot <= int(c.sketchOnFaces->faces.size()))
                            c.sketchOnFaces->faces[size_t(slot - 1)] = ref;
                        replaced = true;
                    } else if (c.compositeCurve) {
                        size_t memIdx = path.startsWith("members/")
                                            ? size_t(path.section('/', 1, 1).toULongLong())
                                            : size_t(slot);
                        check(memIdx < c.compositeCurve->members.size(), "InvalidInput",
                              "Missing operand slot");
                        c.compositeCurve->members[memIdx].source =
                            domain::GeometryReference::parse(replacementMap);
                        replaced = true;
                    } else if (c.helixSpiral) {
                        auto ref = domain::GeometryReference::parse(replacementMap);
                        if (path == "axis" || (path.isEmpty() && slot == 0))
                            c.helixSpiral->axis = ref;
                        else if (path == "center" || (path.isEmpty() && slot == 1))
                            c.helixSpiral->center = ref;
                        replaced = true;
                    }
                }
            }
            if (replaced && !parsedDerived.empty())
                model.derived_curves = model::encodeDerivedCurves(parsedDerived);
            auto parsedSpatial = sketch::parseSpatial(model.spatial_sketches);
            for (auto &s : parsedSpatial) {
                if (s.id == id) {
                    auto ref = domain::GeometryReference::parse(replacementMap);
                    if (path.startsWith("constraints/")) {
                        auto cid = path.section('/', 1, 1);
                        for (auto &cn : s.constraints) {
                            if (cn.id == cid) {
                                cn.plane = ref;
                                replaced = true;
                                break;
                            }
                        }
                    } else if (size_t(slot) < s.constraints.size()) {
                        s.constraints[size_t(slot)].plane = ref;
                        replaced = true;
                    }
                }
            }
            if (replaced && !parsedSpatial.empty())
                model.spatial_sketches = sketch::encodeSpatial(parsedSpatial);
            auto parsedOverrides = model.appearance_overrides;
            for (qsizetype i = 0; i < parsedOverrides.size(); ++i) {
                auto o = features::AppearanceOverride::parse(parsedOverrides[i].toMap());
                if (o.id == id) {
                    o.faceReference = domain::GeometryReference::parse(replacementMap);
                    parsedOverrides[i] = o.map();
                    replaced = true;
                    break;
                }
            }
            if (replaced)
                model.appearance_overrides = parsedOverrides;
            auto parsedViews = model.section_views;
            for (qsizetype i = 0; i < parsedViews.size(); ++i) {
                auto sv = features::SectionView::parse(parsedViews[i].toMap());
                if (sv.id == id) {
                    sv.support = domain::GeometryReference::parse(replacementMap);
                    parsedViews[i] = sv.map();
                    replaced = true;
                    break;
                }
            }
            if (replaced)
                model.section_views = parsedViews;
            check(replaced, "ReferenceMissing", "Support owner is missing");
        } else {
            QSet<QString> allowed{"model"};
            if (p.contains(QStringLiteral("intents")))
                allowed.insert(QStringLiteral("intents"));
            if (p.contains(QStringLiteral("spatial_sketches")))
                allowed.insert(QStringLiteral("spatial_sketches"));
            if (p.contains(QStringLiteral("derived_curves")))
                allowed.insert(QStringLiteral("derived_curves"));
            if (p.contains(QStringLiteral("appearance_overrides")))
                allowed.insert(QStringLiteral("appearance_overrides"));
            if (p.contains(QStringLiteral("section_views")))
                allowed.insert(QStringLiteral("section_views"));
            if (p.contains(QStringLiteral("materials")))
                allowed.insert(QStringLiteral("materials"));
            if (p.contains(QStringLiteral("material")))
                allowed.insert(QStringLiteral("material"));
            wire::keys(p, allowed);
        }
        check(!p.contains(QStringLiteral("intents")) || p.value("intents").isArray(),
              "InvalidInput", "Typed modeling intents required");
        const auto accepted = featureState(doc);
        auto priorModeling = accepted.value("modeling").toMap();
        // Anchor a legacy ordinal to the accepted geometry before validating upstream edits.
        QMap<QString, QCborMap> priorCurves;
        for (auto value : accepted.value("supports").toMap().value("derived_curves").toArray())
            priorCurves.insert(value.toMap().value("id").toString(), value.toMap());
        auto legacyBranch = [](const QCborMap &branch) {
            return branch.value("index").isInteger() &&
                   branch.value("token") ==
                       QString("branch/%1").arg(branch.value("index").toInteger());
        };
        std::optional<geometry::SupportResult> priorResult;
        for (qsizetype i = 0; i < model.derived_curves.size(); ++i) {
            auto curve = model.derived_curves[i].toMap();
            auto definition = curve.value("definition").toMap();
            auto branch = definition.value("branch").toMap();
            if (!legacyBranch(branch))
                continue;
            const auto id = curve.value("id").toString();
            auto prior = priorCurves.value(id).value("definition").toMap();
            auto priorBranch = prior.take(QStringLiteral("branch")).toMap();
            auto operands = definition;
            operands.remove(QStringLiteral("branch"));
            if (prior != operands || priorBranch.isEmpty() ||
                priorBranch.value("index") != branch.value("index"))
                continue;
            auto token = priorBranch.value("token").toString();
            if (legacyBranch(priorBranch)) {
                if (!priorResult)
                    priorResult = rebuildSupports(*db, accepted, &resultCache, control);
                const auto resolved = priorResult->derived.value(id);
                token = resolved.empty() ? QString{} : resolved.front().projectionToken;
            }
            check(!token.isEmpty(), "ReferenceMissing", "Select the projection branch explicitly");
            branch.insert(QStringLiteral("token"), token);
            definition.insert(QStringLiteral("branch"), branch);
            curve.insert(QStringLiteral("definition"), definition);
            model.derived_curves[i] = curve;
        }
        auto intents = p.contains(QStringLiteral("intents"))
                           ? p.value("intents").toArray()
                           : priorModeling.value("intents").toArray();
        for (qsizetype i = 0; i < intents.size(); ++i) {
            check(intents[i].isMap(), "InvalidInput", "Versioned modeling intent required");
            intents[i] = features::ModelingIntent::parse(intents[i].toMap()).map();
        }
        auto collection = values({{"features", model.features},
                                  {"supports", model.map()},
                                  {"support_evolution", QCborArray{}}});
        if (p.contains(QStringLiteral("intents")) || !priorModeling.empty())
            collection.insert(
                QStringLiteral("modeling"),
                values({{"version", 1}, {"intents", intents}, {"provenance", QCborArray{}}}));
        auto result = rebuildSupports(*db, collection, &resultCache, control,
                                      acceptedStages(*db, accepted, &resultCache, control));
        if (auto followed = followedReferences(result.evolution); !followed.isEmpty()) {
            // A face, edge or vertex reference followed the upstream edit. Store the token
            // it followed to, then rebuild so the stored model resolves without the former
            // result.
            model = model::SupportDefinition::parse(retarget(model.map(), followed).toMap());
            for (qsizetype i = 0; i < intents.size(); ++i)
                intents[i] = retarget(intents[i], followed);
            collection.insert(QStringLiteral("features"), model.features);
            collection.insert(QStringLiteral("supports"), model.map());
            if (collection.contains(QStringLiteral("modeling")))
                collection.insert(
                    QStringLiteral("modeling"),
                    values({{"version", 1}, {"intents", intents}, {"provenance", QCborArray{}}}));
            result = rebuildSupports(*db, collection, &resultCache, control);
        }
        for (qsizetype i = 0; i < model.derived_curves.size(); ++i) {
            auto curve = model.derived_curves[i].toMap();
            const auto exact = result.derived.value(curve.value("id").toString());
            if (exact.empty() || exact.front().projectionToken.isEmpty())
                continue;
            auto definition = curve.value("definition").toMap();
            auto branch = definition.value("branch").toMap();
            branch.insert(QStringLiteral("token"), exact.front().projectionToken);
            definition.insert(QStringLiteral("branch"), branch);
            curve.insert(QStringLiteral("definition"), definition);
            model.derived_curves[i] = curve;
        }
        collection.insert(QStringLiteral("supports"), model.map());
        if (collection.contains(QStringLiteral("modeling")))
            collection.insert(QStringLiteral("modeling"),
                              values({{"version", 1},
                                      {"intents", intents},
                                      {"provenance", result.modelingProvenance}}));
        collection.insert(QStringLiteral("support_evolution"), result.evolution);
        inverse = values({{"type", "set_model"},
                          {"owner", entity},
                          {"document", doc},
                          {"collection", featureState(doc)},
                          {"sketches", sketches(doc)}});
        return values({{"type", "set_model"},
                       {"owner", entity},
                       {"document", doc},
                       {"collection", collection},
                       {"sketches", sketch::encode(result.sketches)}});
    }
    if (QStringList{"SetSketches", "SetFeatures", "CommitHistory", "ResolveReference"}.contains(
            e.command))
        check(!featureState(doc).contains(QStringLiteral("supports")), "UnsupportedOperation",
              "Edit the complete support model to preserve its associations");
    if (e.command == "SetFeatures" || e.command == "CommitHistory" ||
        e.command == "ResolveReference") {
        QCborArray incoming;
        if (e.command == "ResolveReference") {
            wire::keys(p, {"owner", "token", "replacement", "source_fingerprint"});
            auto ownerId = domain::id(wire::text(p, "owner"));
            auto token = wire::text(p, "token");
            auto resolution = referenceCandidates(doc, ownerId, token);
            check(resolution.value("source_fingerprint") == p.value("source_fingerprint"),
                  "StaleRevision", "Source result changed before reference repair");
            check(resolution.value("candidates").toArray().contains(p.value("replacement")),
                  "InvalidInput", "Choose one of the current constrained candidates");
            auto all = features::parse(features(doc));
            for (auto &f : all)
                if (f.id == ownerId) {
                    auto edges = f.parameters.value("edges").toArray();
                    for (qsizetype i = 0; i < edges.size(); ++i)
                        if (edges[i].toString() == token)
                            edges[i] = p.value("replacement");
                    f.parameters.insert(QStringLiteral("edges"), edges);
                }
            incoming = features::encode(all);
        } else {
            wire::keys(p, {"features"});
            check(p.value("features").isArray(), "InvalidInput", "Feature array required");
            incoming = p.value("features").toArray();
        }
        check(db->scalar("SELECT type FROM documents WHERE id=?", {doc}).toString() == "Part",
              "UnsupportedOperation", "Features require a Part");
        QSet<QString> ids;
        for (auto row : db->rows("SELECT id FROM documents UNION SELECT id FROM entities"))
            ids.insert(row[0].toString());
        for (auto row : db->rows("SELECT id FROM documents")) {
            auto d = row[0].toString();
            for (auto &s : sketch::parse(sketches(d))) {
                ids.insert(s.id);
                for (auto &v : s.entities)
                    ids.insert(v.id);
                for (auto &v : s.constraints)
                    ids.insert(v.id);
            }
            if (d != doc)
                for (auto &f : features::parse(features(d)))
                    ids.insert(f.id);
        }
        for (auto &f : features::parse(incoming)) {
            check(!ids.contains(f.id), "InvalidInput", "Feature identity collision");
            ids.insert(f.id);
        }
        auto evaluated = buildPart(*db, profileSketches(doc, incoming), incoming, &resultCache,
                                   e.command == "CommitHistory");
        if (e.command == "CommitHistory") {
            auto old = featureState(doc);
            auto checkpoint = old;
            if (!old.contains(QStringLiteral("checkpoint_features")))
                checkpoint = values({{"features", features(doc)},
                                     {"checkpoint_features", features(doc)},
                                     {"checkpoint_sketches", profileSketches(doc, features(doc))},
                                     {"stale", false}});
            auto next = values(
                {{"features", incoming},
                 {"checkpoint_features",
                  evaluated.stale ? checkpoint.value("checkpoint_features") : QCborValue(incoming)},
                 {"checkpoint_sketches", evaluated.stale
                                             ? checkpoint.value("checkpoint_sketches")
                                             : QCborValue(profileSketches(doc, incoming))},
                 {"stale", evaluated.stale}});
            inverse = values({{"type", "set_feature_state"},
                              {"owner", entity},
                              {"document", doc},
                              {"collection", checkpoint}});
            return values({{"type", "set_feature_state"},
                           {"owner", entity},
                           {"document", doc},
                           {"collection", next}});
        }
        inverse = values({{"type", "set_features"},
                          {"owner", entity},
                          {"document", doc},
                          {"features", features(doc)}});
        auto previousCollection = featureState(doc);
        if (previousCollection.contains(QStringLiteral("checkpoint_features")))
            inverse = values({{"type", "set_feature_state"},
                              {"owner", entity},
                              {"document", doc},
                              {"collection", previousCollection}});
        return values({{"type", "set_features"},
                       {"owner", entity},
                       {"document", doc},
                       {"features", incoming}});
    }
    if (e.command == "SetSketches") {
        wire::keys(p, {"sketches"});
        check(p.value("sketches").isArray(), "InvalidInput", "Sketch array required");
        check(db->scalar("SELECT type FROM documents WHERE id=?", {doc}).toString() == "Part",
              "UnsupportedOperation", "Sketch editing requires a Part document");
        auto solved = sketch::evaluate(p.value("sketches").toArray(), sketches(doc));
        auto all = sketch::parse(solved.value("sketches").toArray());
        qint64 total = QCborValue(solved.value("sketches")).toCbor().size();
        for (auto row : db->rows("SELECT s.definition FROM sketch_entities s JOIN entities e ON "
                                 "e.id=s.entity_id WHERE e.document_id!=?",
                                 {doc}))
            total += row[0].toByteArray().size();
        check(total <= 262144, "ResourceLimit",
              "Project sketch data exceeds the 256 KiB control-projection budget");
        QSet<QString> ids;
        for (auto row : db->rows("SELECT id FROM documents UNION SELECT id FROM entities"))
            ids.insert(row[0].toString());
        for (auto row : db->rows("SELECT id FROM documents WHERE id!=?", {doc}))
            for (auto &other : sketch::parse(sketches(row[0].toString()))) {
                ids.insert(other.id);
                for (auto &e : other.entities)
                    ids.insert(e.id);
                for (auto &c : other.constraints)
                    ids.insert(c.id);
            }
        for (auto row : db->rows("SELECT id FROM documents"))
            for (auto &f : features::parse(features(row[0].toString())))
                ids.insert(f.id);
        for (auto &s : all) {
            QStringList incoming{s.id};
            for (auto &e : s.entities)
                incoming.append(e.id);
            for (auto &c : s.constraints)
                incoming.append(c.id);
            for (auto id : incoming) {
                check(!ids.contains(id), "InvalidInput", "Project identity collision");
                ids.insert(id);
            }
        }
        for (auto row : db->rows("SELECT id FROM documents")) {
            auto other = row[0].toString();
            auto defs = features(other);
            buildPart(*db, gather(*db, other, defs, doc, sketch::encode(all)), defs, &resultCache);
        }
        inverse = values({{"type", "set_sketches"},
                          {"owner", entity},
                          {"document", doc},
                          {"sketches", sketches(doc)}});
        return values({{"type", "set_sketches"},
                       {"owner", entity},
                       {"document", doc},
                       {"sketches", sketch::encode(all)}});
    }
    if (e.command == "RenameDocument" || e.command == "SetDocumentUnits") {
        bool name = e.command == "RenameDocument";
        wire::keys(p, {name ? "name" : "units"});
        auto sql = name ? "SELECT name FROM documents WHERE id=?"
                        : "SELECT units FROM documents WHERE id=?";
        auto value =
            name ? domain::label(wire::text(p, "name")) : domain::units(wire::text(p, "units"));
        inverse = values({{"type", name ? "rename" : "units"},
                          {"id", doc},
                          {"value", db->scalar(sql, {doc}).toString()}});
        return values({{"type", name ? "rename" : "units"}, {"id", doc}, {"value", value}});
    }
    if (e.command == "SetParameter" || e.command == "RemoveParameter") {
        QString name;
        domain::Parameter parameter;
        if (e.command == "SetParameter") {
            parameter = domain::Parameter::parse(p);
            name = parameter.name;
        } else {
            wire::keys(p, {"name"});
            name = wire::text(p, "name");
            check(QRegularExpression("^[A-Za-z][A-Za-z0-9_]{0,63}$").match(name).hasMatch(),
                  "InvalidInput", "Invalid parameter name");
        }
        auto old = db->rows("SELECT dimension,value_si FROM parameters WHERE owner=? AND name=?",
                            {entity, name});
        inverse = values(
            {{"type", "remove_parameter"}, {"owner", entity}, {"name", name}, {"document", doc}});
        if (!old.empty()) {
            inverse.insert(QStringLiteral("type"), "set_parameter");
            inverse.insert(QStringLiteral("dimension"), old[0][0].toString());
            inverse.insert(QStringLiteral("value_si"), old[0][1].toDouble());
        }
        if (e.command == "RemoveParameter") {
            check(!old.empty(), "ReferenceMissing", "Parameter does not exist");
            return values({{"type", "remove_parameter"},
                           {"owner", entity},
                           {"name", name},
                           {"document", doc}});
        }
        check(!old.empty() || db->scalar("SELECT count(*) FROM parameters").toInt() < 1024,
              "ResourceLimit", "Project parameter limit reached");
        auto delta = parameter.map();
        delta.insert(QStringLiteral("type"), "set_parameter");
        delta.insert(QStringLiteral("owner"), entity);
        delta.insert(QStringLiteral("document"), doc);
        return delta;
    }
    if (e.command == "DetachObject") {
        wire::keys(p, {"object"});
        auto hash = wire::text(p, "object");
        check(db->scalar("SELECT count(*) FROM entity_objects WHERE owner=? AND object_id=?",
                         {entity, hash})
                      .toInt() == 1,
              "ReferenceMissing", "Attachment is absent");
        inverse = values(
            {{"type", "attach_object"}, {"owner", entity}, {"hash", hash}, {"document", doc}});
        return values(
            {{"type", "detach_object"}, {"owner", entity}, {"hash", hash}, {"document", doc}});
    }
    throw domain::Error("UnsupportedOperation", "Unsupported project command");
}
void ProjectStore::apply(const QCborMap &d, qint64 revision) {
    const int retainedRequirement =
        manifestRequirement(db->scalar("SELECT manifest FROM project_meta").toString());

    validateDelta(d);
    auto type = wire::text(d, "type");
    if (type == "restore_document") {
        auto id = wire::text(d, "id");
        db->run(
            "INSERT INTO documents VALUES(?,?,?,?,?)",
            {id, wire::text(d, "kind"), wire::text(d, "name"), wire::text(d, "units"), revision});
        db->run("INSERT INTO entities VALUES(?,?,'DocumentProperties',1)",
                {wire::text(d, "entity"), id});
        activeDocument = id;
        if (!opened.contains(id))
            opened.append(id);
    } else if (type == "delete_document") {
        auto id = wire::text(d, "id");
        db->run("DELETE FROM documents WHERE id=?", {id});
        opened.removeAll(id);
        if (activeDocument == id)
            activeDocument = opened.isEmpty() ? QString() : opened.first();
    } else if (type == "rename" || type == "units")
        db->run(type == "rename" ? "UPDATE documents SET name=?,revision=? WHERE id=?"
                                 : "UPDATE documents SET units=?,revision=? WHERE id=?",
                {wire::text(d, "value"), revision, wire::text(d, "id")});
    else {
        auto entity = wire::text(d, "owner");
        check(db->scalar("SELECT count(*) FROM entities WHERE id=? AND document_id=?",
                         {entity, wire::text(d, "document")})
                      .toInt() == 1,
              "ReferenceMissing", "History entity/document context no longer resolves");
        if (type == "set_model") {
            auto c = d.value("collection").toMap();
            auto sketches = d.value("sketches").toArray();
            if (c.contains(QStringLiteral("supports"))) {
                auto rebuilt = rebuildSupports(*db, c, &resultCache);
                check(!c.contains(QStringLiteral("modeling")) ||
                          sameProvenance(rebuilt.modelingProvenance,
                                         c.value("modeling").toMap().value("provenance").toArray()),
                      "InvalidProject", "Model delta provenance disagrees with exact replay");
                check(sketch::encode(rebuilt.sketches) == sketches &&
                          rebuilt.evolution == c.value("support_evolution").toArray(),
                      "InvalidProject", "Model delta disagrees with exact evaluation");
            }
            db->run("INSERT INTO features VALUES(?,1,0,?) ON CONFLICT(entity_id) DO UPDATE SET "
                    "definition=excluded.definition",
                    {entity, encode(c)});
            db->run("INSERT INTO sketch_entities VALUES(?,?) ON CONFLICT(entity_id) DO UPDATE SET "
                    "definition=excluded.definition",
                    {entity, encode(values({{"sketches", sketches}}))});
        } else if (type == "set_drawing") {
            auto model = drawing::Model::parse(d.value("drawing").toMap());
            if (model.sheets.empty())
                db->run("DELETE FROM drawing_views WHERE entity_id=?", {entity});
            else
                db->run("INSERT INTO drawing_views VALUES(?,?,0,?) ON CONFLICT(entity_id) DO "
                        "UPDATE SET definition=excluded.definition",
                        {entity, wire::text(d, "document"), encode(model.map())});
            db->run("UPDATE project_meta SET manifest=?", {drawingManifest});
        } else if (type == "set_assembly") {
            auto model = assembly::Model::parse(d.value("assembly").toMap());
            if (model.occurrences.empty() && model.mates.empty())
                db->run("DELETE FROM occurrences WHERE entity_id=?", {entity});
            else
                db->run("INSERT INTO occurrences VALUES(?,?,?) ON CONFLICT(entity_id) DO UPDATE "
                        "SET transform=excluded.transform",
                        {entity, wire::text(d, "document"), encode(model.map())});
            db->run("UPDATE project_meta SET manifest=?", {assemblyManifest});
            exactDefinitions.clear();
            if (std::any_of(model.occurrences.begin(), model.occurrences.end(),
                            [](auto &o) { return o.unloaded; }))
                resultCache.trim();
        } else if (type == "set_feature_state") {
            auto collection = d.value("collection").toMap();
            buildPart(*db, collection.value("checkpoint_sketches").toArray(),
                      collection.value("checkpoint_features").toArray(), &resultCache);
            auto defs = collection.value("features").toArray();
            auto evaluated = buildPart(*db, profileSketches(wire::text(d, "document"), defs), defs,
                                       &resultCache, true);
            check(evaluated.stale == collection.value("stale").toBool(), "StaleRevision",
                  "History result changed; refresh impact preview");
            if (defs.empty())
                db->run("DELETE FROM features WHERE entity_id=?", {entity});
            else
                db->run("INSERT INTO features VALUES(?,1,0,?) ON CONFLICT(entity_id) DO UPDATE SET "
                        "definition=excluded.definition",
                        {entity, encode(collection)});
            db->run("UPDATE project_meta SET manifest=? WHERE manifest NOT IN "
                    "(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                    {historyManifest,     exchangeManifest,
                     assemblyManifest,    drawingManifest,
                     coreManifest,        constructionManifest,
                     primitiveManifest,   editManifest,
                     dimensionManifest,   associatedDimensionManifest,
                     interactionManifest, supportManifest,
                     modelingManifest,    cm6Manifest,
                     cm7Manifest,         cm8Manifest,
                     cm9Manifest,         cm10Manifest,
                     cm11Manifest,        cm12Manifest,
                     cm13Manifest,        cm14Manifest,
                     cm15Manifest,        cm16Manifest,
                     cm17Manifest,        cm18Manifest,
                     cm19Manifest,        cm20Manifest,
                     cm21Manifest});
        } else if (type == "set_features") {
            auto a = d.value("features").toArray();
            buildPart(*db, profileSketches(wire::text(d, "document"), a), a, &resultCache);
            if (a.empty())
                db->run("DELETE FROM features WHERE entity_id=?", {entity});
            else
                db->run("INSERT INTO features VALUES(?,1,0,?) ON CONFLICT(entity_id) DO UPDATE SET "
                        "definition=excluded.definition",
                        {entity, encode(values({{"features", a}}))});
            db->run("UPDATE project_meta SET manifest=? WHERE manifest NOT IN (?,?,?,?)",
                    {featureManifest, historyManifest, exchangeManifest, assemblyManifest,
                     drawingManifest});
        } else if (type == "set_sketches") {
            buildPart(*db,
                      gather(*db, wire::text(d, "document"), features(wire::text(d, "document")),
                             wire::text(d, "document"), d.value("sketches").toArray()),
                      features(wire::text(d, "document")), &resultCache);
            auto bytes = encode(values({{"sketches", d.value("sketches")}}));
            if (d.value("sketches").toArray().empty())
                db->run("DELETE FROM sketch_entities WHERE entity_id=?", {entity});
            else
                db->run(
                    "INSERT INTO sketch_entities VALUES(?,?) ON CONFLICT(entity_id) DO UPDATE SET "
                    "definition=excluded.definition",
                    {entity, bytes});
            db->run("UPDATE project_meta SET manifest=? WHERE manifest NOT IN "
                    "(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                    {sketchManifest,      featureManifest,      historyManifest,
                     exchangeManifest,    assemblyManifest,     drawingManifest,
                     coreManifest,        constructionManifest, primitiveManifest,
                     editManifest,        dimensionManifest,    associatedDimensionManifest,
                     interactionManifest, supportManifest,      modelingManifest,
                     cm6Manifest,         cm7Manifest,          cm8Manifest,
                     cm9Manifest,         cm10Manifest,         cm11Manifest,
                     cm12Manifest,        cm13Manifest,         cm14Manifest,
                     cm15Manifest,        cm16Manifest,         cm17Manifest,
                     cm18Manifest,        cm19Manifest,         cm20Manifest,
                     cm21Manifest});
        } else if (type == "set_parameter")
            db->run("INSERT INTO parameters VALUES(?,?,?,?) ON CONFLICT(owner,name) DO UPDATE SET "
                    "dimension=excluded.dimension,value_si=excluded.value_si",
                    {entity, wire::text(d, "name"), wire::text(d, "dimension"),
                     d.value("value_si").toDouble()});
        else if (type == "remove_parameter")
            db->run("DELETE FROM parameters WHERE owner=? AND name=?",
                    {entity, wire::text(d, "name")});
        else if (type == "attach_object")
            db->run("INSERT INTO entity_objects VALUES(?,?)", {entity, wire::text(d, "hash")});
        else if (type == "detach_object")
            db->run("DELETE FROM entity_objects WHERE owner=? AND object_id=?",
                    {entity, wire::text(d, "hash")});
        else
            throw domain::Error("InvalidProject", "Unknown semantic delta");
        db->run("UPDATE documents SET revision=? WHERE id=?",
                {revision, wire::text(d, "document")});
    }
    if ((type == "set_features" || type == "set_feature_state" || type == "set_model") &&
        !sourceHashes(d).empty())
        db->run("UPDATE project_meta SET manifest=?",
                {db->scalar("SELECT count(*) FROM drawing_views").toInt() > 0
                     ? drawingManifest
                     : (db->scalar("SELECT count(*) FROM occurrences").toInt() > 0
                            ? assemblyManifest
                            : exchangeManifest)});
    if (type == "set_sketches")
        for (auto row : db->rows("SELECT id FROM documents")) {
            auto doc = row[0].toString();
            auto c = featureState(doc);
            if (c.contains(QStringLiteral("checkpoint_features")) && !c.value("stale").toBool()) {
                auto defs = c.value("features").toArray();
                c.insert(QStringLiteral("checkpoint_features"), defs);
                c.insert(QStringLiteral("checkpoint_sketches"), profileSketches(doc, defs));
                db->run("UPDATE features SET definition=? WHERE entity_id=?",
                        {encode(c), owner(*db, doc)});
            }
        }
    if (db->scalar("SELECT count(*) FROM occurrences").toInt() > 0)
        db->run("UPDATE project_meta SET manifest=?", {assemblyManifest});
    if (db->scalar("SELECT count(*) FROM drawing_views").toInt() > 0)
        db->run("UPDATE project_meta SET manifest=?", {drawingManifest});

    // The reader requirement is sticky across undo and other document types: retained
    // history may still contain extended sketches even when the active state does not.
    auto required = std::max(retainedRequirement, sketchRequirement(d));
    if (required >= 2)
        db->run("UPDATE project_meta SET manifest=?", {required >= 26   ? cm21Manifest
                                                       : required >= 25 ? cm20Manifest
                                                       : required >= 24 ? cm19Manifest
                                                       : required >= 23 ? cm18Manifest
                                                       : required >= 22 ? cm17Manifest
                                                       : required >= 21 ? cm16Manifest
                                                       : required >= 20 ? cm15Manifest
                                                       : required >= 19 ? cm14Manifest
                                                       : required >= 18 ? cm13Manifest
                                                       : required >= 17 ? cm12Manifest
                                                       : required >= 16 ? cm11Manifest
                                                       : required >= 15 ? cm10Manifest
                                                       : required >= 14 ? cm9Manifest
                                                       : required >= 13 ? cm8Manifest
                                                       : required >= 12 ? cm7Manifest
                                                       : required >= 11 ? cm6Manifest
                                                       : required >= 10 ? modelingManifest
                                                       : required >= 9  ? supportManifest
                                                       : required >= 8  ? interactionManifest
                                                       : required >= 7 ? associatedDimensionManifest
                                                       : required >= 6 ? dimensionManifest
                                                       : required >= 5 ? editManifest
                                                       : required >= 4 ? primitiveManifest
                                                       : required >= 3 ? constructionManifest
                                                                       : coreManifest});
    exactDefinitions.clear();
    if (type != "set_assembly" && type != "rename" && type != "units")
        assemblyMeshes.clear();
    db->exec("DELETE FROM object_refs WHERE root_type IN ('document','recovery')");
    db->exec("INSERT INTO object_refs SELECT 'document',owner,object_id FROM entity_objects");
    db->exec("INSERT INTO object_refs SELECT 'recovery','current',object_id FROM entity_objects "
             "GROUP BY object_id");
    for (auto row : db->rows("SELECT entity_id,definition FROM features"))
        for (auto hash : sourceHashes(decode(row[1]))) {
            check(
                db->scalar(
                      "SELECT count(*) FROM objects WHERE id=? AND classification='authoritative'",
                      {hash})
                        .toInt() == 1,
                "ReferenceMissing", "Required imported source is unavailable");
            db->run("INSERT OR IGNORE INTO object_refs VALUES('document',?,?)", {row[0], hash});
        }
}
void ProjectStore::record(const wire::Envelope &e, QByteArray hash, QCborMap before, QCborMap after,
                          qint64 rev, QString category) {
    auto result =
        values({{"revision", rev}, {"status", category == "save" ? "Saved" : "Recoverable"}});
    db->run("INSERT INTO commands VALUES(?,?,?,?,?,?,?,?,?,?)",
            {e.operation, hash, e.context.document, e.revision, rev, category,
             encode(values({{"command", e.command}, {"payload", e.payload}})), encode(before),
             encode(after), encode(result)});
}
void ProjectStore::retainHistory() {
    while (db->scalar("SELECT count(*) FROM history").toInt() > options.historyEntries ||
           db->scalar("SELECT coalesce(sum(bytes),0) FROM history").toLongLong() >
               options.historyBytes)
        db->exec("DELETE FROM history WHERE position=(SELECT min(position) FROM history)");
    db->exec("DELETE FROM object_refs WHERE root_type='history'");
    for (const auto &r : db->rows("SELECT c.operation_id,c.before_delta,c.after_delta FROM history "
                                  "h JOIN commands c ON c.operation_id=h.operation_id"))
        for (int i = 1; i <= 2; ++i) {
            auto d = decode(r[i]);
            for (auto source : sourceHashes(d))
                db->run("INSERT OR IGNORE INTO object_refs VALUES('history',?,?)", {r[0], source});
            if (d.contains(QStringLiteral("hash")))
                db->run("INSERT OR IGNORE INTO object_refs VALUES('history',?,?)",
                        {r[0], wire::text(d, "hash")});
        }
}
QCborMap ProjectStore::mutate(const wire::Envelope &e, const exchange::Control &control) {
    auto hash = domain::requestHash(e);
    auto prior = db->rows("SELECT request_hash FROM commands WHERE operation_id=?", {e.operation});
    if (!prior.empty()) {
        check(prior[0][0].toByteArray() == hash, "InvalidInput",
              "Operation ID was reused with different semantic content");
        return outcome(e.operation);
    }
    control.checkpoint("Before compute", 0);
    point("before_compute");
    check(e.context.project == projectId, "StaleSession", "Project identity changed");
    check(e.revision == revision(), "StaleRevision", "Project changed; refresh before editing");
    check(revision() < INT64_MAX - 1, "ResourceLimit", "Revision counter exhausted");
    check(db->scalar("SELECT count(*) FROM commands").toLongLong() < 100000, "ResourceLimit",
          "Durable operation ledger requires archival before further edits");
    auto previousActive = activeDocument;
    auto previousOpened = opened;
    bool committed = false;
    Transaction tx(*db);
    try {
        qint64 next = revision() + 1,
               cursor = db->scalar("SELECT history_cursor FROM project_meta").toLongLong();
        QCborMap before, after;
        if (e.command == "Undo" || e.command == "Redo") {
            wire::keys(e.payload, {});
            bool undo = e.command == "Undo";
            auto step =
                db->rows(undo ? "SELECT h.position,c.before_delta,c.after_delta FROM history h "
                                "JOIN commands c ON c.operation_id=h.operation_id WHERE "
                                "h.position<=? ORDER BY h.position DESC LIMIT 1"
                              : "SELECT h.position,c.before_delta,c.after_delta FROM history h "
                                "JOIN commands c ON c.operation_id=h.operation_id WHERE "
                                "h.position>? ORDER BY h.position LIMIT 1",
                         {cursor});
            check(!step.empty(), "HistoryBoundary",
                  undo ? "Undo retention boundary reached" : "No redo step is available");
            before = decode(step[0][undo ? 2 : 1]);
            after = decode(step[0][undo ? 1 : 2]);
            apply(after, next);
            cursor = step[0][0].toLongLong() - (undo ? 1 : 0);
        } else {
            after = deltaFor(e, before, control);
            apply(after, next);
            db->run("DELETE FROM history WHERE position>?", {cursor});
            ++cursor;
        }
        point("after_compute");
        control.checkpoint("After compute", 90);
        db->run("UPDATE project_meta SET revision=?,history_cursor=?", {next, cursor});
        record(e, hash, before, after, next, "edit");
        if (e.command != "Undo" && e.command != "Redo")
            db->run("INSERT INTO history VALUES(?,?,?)",
                    {cursor, e.operation, encode(before).size() + encode(after).size()});
        retainHistory();
        check(QCborValue(state()).toCbor().size() + QCborValue(e.map()).toCbor().size() + 4096 <=
                  qint64(limits::control),
              "ResourceLimit", "Project reply exceeds the bounded control-frame budget");
        if (e.command == "SetDrawing" || e.command == "UpdateDrawing" ||
            (after.value("type") == "set_drawing") || after.value("type") == "set_model")
            validate(*db);
        point("before_commit");
        control.checkpoint("Before durable commit", 99);
        tx.commit();
        committed = true;
        point("after_commit");
        return outcome(e.operation);
    } catch (...) {
        if (!committed) {
            activeDocument = previousActive;
            opened = previousOpened;
        }
        throw;
    }
}
QCborMap ProjectStore::execute(const wire::Envelope &e, const exchange::Control &control) {
    check(isOpen(), "InvalidInput", "Open or create a project first");
    if (e.command == "SwitchDocument" || e.command == "CloseDocument") {
        wire::keys(e.payload, {});
        check(e.context.project == projectId && e.revision == revision(), "StaleRevision",
              "Document context changed");
        check(
            db->scalar("SELECT count(*) FROM documents WHERE id=?", {e.context.document}).toInt() ==
                1,
            "ReferenceMissing", "Document does not exist");
        if (e.command == "SwitchDocument") {
            activeDocument = e.context.document;
            if (!opened.contains(activeDocument))
                opened.append(activeDocument);
        } else {
            opened.removeAll(e.context.document);
            activeDocument = opened.isEmpty() ? QString() : opened.first();
        }
        return {};
    }
    return mutate(e, control);
}
QCborMap ProjectStore::inspect(QString path) const {
    path = canonicalDestination(path);
    QFile header(path);
    check(header.open(QIODevice::ReadOnly) && header.size() <= qint64(limits::project),
          "InvalidProject", "Saved project cannot be read");
    auto bytes = header.read(100);
    check(bytes.size() == 100 && bytes.startsWith(QByteArray("SQLite format 3\0", 16)) &&
              bytes[18] == 1 && bytes[19] == 1,
          "InvalidProject",
          "Saved projects must be standalone SQLite snapshots, not live WAL databases");
    header.close();
    Database saved(path, true);
    saved.exec("BEGIN");
    validate(saved, true);
    auto id = saved.scalar("SELECT id FROM project_meta").toString();
    auto savedRevision = saved.scalar("SELECT revision FROM project_meta").toLongLong();
    qint64 recoverable = -1;
    if (QFileInfo::exists(pointer(root, id))) {
        try {
            auto work = workspaceFor(root, id);
            Database candidate(work + "/working.sqlite", true);
            candidate.exec("BEGIN");
            validate(candidate);
            if (candidate.scalar("SELECT id FROM project_meta").toString() == id)
                recoverable = candidate.scalar("SELECT revision FROM project_meta").toLongLong();
        } catch (const domain::Error &) { /* An invalid recovery is never advertised as valid. Saved
                                             state remains readable. */
        }
    }
    return values({{"project_id", id},
                   {"saved_revision", savedRevision},
                   {"recoverable_revision", recoverable},
                   {"path", path}});
}
void ProjectStore::open(QString file, QString choice) {
    check(!isOpen(), "InvalidInput", "Close the current project first");
    check(choice == "Saved" || choice == "Recoverable", "InvalidInput",
          "Choose Saved or Recoverable explicitly");
    auto held = std::make_unique<DestinationLocks>(root, file);
    auto info = inspect(held->path);
    auto id = wire::text(info, "project_id");
    if (choice == "Recoverable") {
        held.reset();
        recover(id);
        return;
    }
    projectLock = std::make_unique<Lock>(root, "project:" + id);
    projectId = id;
    sourcePath = held->path;
    destination = std::move(held);
    try {
        createWorkspace();
        {
            Database source(sourcePath, true);
            Database target(workingPath());
            backup(source, target, options.boundary);
            validate(target, true);
            check(target.scalar("SELECT id FROM project_meta").toString() == id, "InvalidProject",
                  "Saved identity changed during open");
        }
        db = std::make_unique<Database>(workingPath());
        configureWorking();
        db->run("UPDATE local_meta SET saved_path=?", {sourcePath});
        opened.clear();
        for (const auto &r : db->rows("SELECT id FROM documents ORDER BY rowid"))
            opened.append(r[0].toString());
        activeDocument = opened.isEmpty() ? QString() : opened.first();
        activate();
    } catch (...) {
        close();
        throw;
    }
}
void ProjectStore::recover(QString id) {
    check(!isOpen(), "InvalidInput", "Close the current project first");
    domain::id(id);
    projectLock = std::make_unique<Lock>(root, "project:" + id);
    projectId = id;
    try {
        workspace = workspaceFor(root, id);
        check(!QFileInfo(workspace).isSymLink() && !QFileInfo(workingPath()).isSymLink(),
              "PermissionDenied", "Recovery cannot follow redirected workspace files");
        workingLock = std::make_unique<Lock>(root, "workspace:" + workspace);
        db = std::make_unique<Database>(workingPath());
        validate(*db);
        check(db->scalar("SELECT id FROM project_meta").toString() == id, "InvalidProject",
              "Recovery index identity mismatch");
        configureWorking();
        cleanupStaging();
        sourcePath = db->scalar("SELECT saved_path FROM local_meta").toString();
        if (!sourcePath.isEmpty())
            destination = std::make_unique<DestinationLocks>(root, sourcePath);
        reconcile();
        db->exec("DELETE FROM object_refs WHERE root_type IN ('job','export')");
        opened.clear();
        for (const auto &r : db->rows("SELECT id FROM documents ORDER BY rowid"))
            opened.append(r[0].toString());
        activeDocument = opened.isEmpty() ? QString() : opened.first();
    } catch (...) {
        close();
        throw;
    }
}
QCborArray ProjectStore::recoveryOffers() const {
    QCborArray offers;
    auto indices = QDir(root + "/index").entryList(QDir::Files | QDir::NoSymLinks);
    check(indices.size() <= 128, "ResourceLimit",
          "Recovery index exceeds the bounded project count");
    for (const auto &id : indices) {
        if (!wire::uuid(id))
            continue;
        try {
            auto work = workspaceFor(root, id);
            if (QFileInfo(work).isSymLink() || QFileInfo(work + "/working.sqlite").isSymLink())
                continue;
            Database candidate(work + "/working.sqlite", true);
            candidate.exec("BEGIN");
            validate(candidate);
            auto current = candidate.scalar("SELECT revision FROM project_meta").toLongLong(),
                 saved = candidate.scalar("SELECT saved_revision FROM project_meta").toLongLong();
            offers.append(
                values({{"project_id", id},
                        {"revision", current},
                        {"saved_revision", saved},
                        {"path", candidate.scalar("SELECT saved_path FROM local_meta").toString()},
                        {"newer_than_saved", current > saved}}));
        } catch (const domain::Error &) {
            offers.append(values({{"project_id", id}, {"invalid", true}}));
        }
    }
    return offers;
}
namespace {
void putSaveRecord(Database &db, const wire::Envelope &e, const QByteArray &hash, QString project,
                   qint64 rev) {
    auto answer = values({{"revision", rev}, {"status", "Saved"}, {"saved_project_id", project}});
    db.run("INSERT OR IGNORE INTO commands VALUES(?,?,?,?,?,'save',?,?,?,?)",
           {e.operation, hash, e.context.document, e.revision, rev,
            encode(values({{"command", e.command}, {"payload", e.payload}})), encode({}),
            encode({}), encode(answer)});
}
} // namespace
QCborMap ProjectStore::save(const wire::Envelope &request, QString path, bool saveAs) {
    check(isOpen(), "InvalidInput", "No project is open");
    bool portable = request.command == "PortableCopy";
    saveAs = saveAs || portable;
    auto copyManifest = portable ? closure() : QCborMap{};
    path = canonicalDestination(path);
    check(path != workingPath() && !path.startsWith(root + '/'), "InvalidInput",
          "Saved destinations must be outside private recovery storage");
    validate(*db);
    cleanupStaging();
    auto e = request;
    QString newProject = saveAs ? domain::id(wire::text(e.payload, "new_project_id")) : projectId;
    e.payload =
        values({{"destination_hash",
                 QString::fromLatin1(
                     QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex())},
                {"new_project_id", newProject}});
    if (portable)
        e.payload.insert(QStringLiteral("copy_manifest"), copyManifest);
    auto hash = domain::requestHash(e);
    auto existing =
        db->rows("SELECT request_hash FROM commands WHERE operation_id=?", {e.operation});
    if (!existing.empty()) {
        check(existing[0][0].toByteArray() == hash, "InvalidInput",
              "Operation ID reused with different save content");
        return outcome(e.operation);
    }
    check(!saveAs || newProject != projectId, "InvalidInput",
          "Save As needs a new project identity");
    check(db->scalar("SELECT count(*) FROM commands").toLongLong() < 100000, "ResourceLimit",
          "Durable ledger admission limit reached");
    check(db->scalar("SELECT count(*) FROM save_intents WHERE completed=0").toInt() < 32,
          "ResourceLimit", "Review uncertain saves before issuing more save requests");
    check(e.context.project == projectId && e.revision == revision(), "StaleRevision",
          "Requested snapshot revision is no longer current");
    check(!saveAs || sourcePath.isEmpty() || path != canonicalDestination(sourcePath),
          "InvalidInput", "Save As cannot replace its source project");
    std::unique_ptr<Lock> newIdentity;
    if (saveAs)
        newIdentity = std::make_unique<Lock>(root, "project:" + newProject);
    std::unique_ptr<DestinationLocks> newDestination;
    if (!destination || destination->path != path) {
        newDestination = std::make_unique<DestinationLocks>(root, path);
    }
    if (QFileInfo::exists(path)) {
        auto old = inspect(path);
        check(!saveAs && wire::text(old, "project_id") == projectId, "InvalidInput",
              "Destination belongs to another project; choose a different filename");
        Database saved(path, true);
        check(manifestRequirement(db->scalar("SELECT manifest FROM project_meta").toString()) <=
                  manifestRequirement(saved.scalar("SELECT manifest FROM project_meta").toString()),
              "UpgradeCopyRequired",
              "New sketch semantics require a newer reader. Use Save As with a new filename "
              "to preserve the original project for older readers.");
    }
    spaceFor(QFileInfo(path).absolutePath(),
             QFileInfo(workingPath()).size() * 2 + QFileInfo(path).size() * 2 + (8LL << 20));
    {
        Transaction tx(*db);
        db->run(
            "INSERT INTO save_intents VALUES(?,?,?,?,?,0) ON CONFLICT(operation_id) DO UPDATE SET "
            "request_hash=excluded.request_hash,path=excluded.path,new_project_id=excluded.new_"
            "project_id,revision=excluded.revision",
            {e.operation, hash, path, newProject, revision()});
        tx.commit();
    }
    // A failed attempt before publication has no uncertain saved outcome. Retain
    // intents once rename may have started, including a failed directory flush.
    struct SaveAttempt {
        Database &database;
        QString operation;
        int exceptions = std::uncaught_exceptions();
        bool publicationStarted = false;
        ~SaveAttempt() noexcept {
            if (!publicationStarted && std::uncaught_exceptions() > exceptions) {
                try {
                    database.run("DELETE FROM save_intents WHERE operation_id=?", {operation});
                } catch (...) {
                    // Preserve the original error; recovery can reconcile this intent.
                }
            }
        }
    } attempt{*db, e.operation};
    StagedFile stage(QFileInfo(path).absolutePath() + "/.cad-snapshot-XXXXXX");
    check(stage.open(), "PermissionDenied", "Cannot create snapshot beside destination");
    auto temp = stage.fileName();
    db->run("INSERT INTO staging_files VALUES(?,?,?,?)",
            {temp, fileIdentity(temp), path, e.operation});
    auto savedRevision = revision();
    {
        Database target(temp);
        backup(*db, target, options.boundary);
        {
            Transaction tx(target);
            target.run("UPDATE project_meta SET "
                       "id=?,saved_revision=revision,save_generation=save_generation+1",
                       {newProject});
            target.exec("UPDATE local_meta SET saved_path=''; DELETE FROM save_intents; DELETE "
                        "FROM staging_files; DELETE FROM object_refs WHERE root_type IN "
                        "('saved','job','export')");
            target.exec("INSERT INTO object_refs SELECT 'saved','snapshot',object_id FROM "
                        "object_refs WHERE root_type='document' GROUP BY object_id");
            putSaveRecord(target, e, hash, newProject, savedRevision);
            tx.commit();
        }
        target.exec("PRAGMA journal_mode=DELETE; PRAGMA synchronous=FULL");
        validate(target, true);
        check(target.scalar("SELECT revision FROM project_meta").toLongLong() == savedRevision,
              "StaleRevision", "Snapshot did not retain the pinned revision");
    }
    point("snapshot_validated");
    flushFile(temp);
    if (QFileInfo::exists(path)) {
        StagedFile backupStage(QFileInfo(path).absolutePath() + "/.cad-backup-XXXXXX");
        check(backupStage.open(), "PermissionDenied", "Cannot stage previous saved snapshot");
        auto prior = backupStage.fileName();
        check(QFile::remove(prior) && QFile::copy(path, prior), "StorageError",
              "Cannot preserve previous saved snapshot");
        db->run("INSERT INTO staging_files VALUES(?,?,?,?)",
                {prior, fileIdentity(prior), path, e.operation});
        flushFile(prior);
        publish(prior, path + ".bak");
    }
    point("before_publication");
    attempt.publicationStarted = true;
    publish(temp, path);
    stage.setAutoRemove(false);
    point("after_publication");
    {
        Transaction tx(*db);
        putSaveRecord(*db, e, hash, newProject, savedRevision);
        db->run("UPDATE save_intents SET completed=1 WHERE operation_id=?", {e.operation});
        if (!saveAs) {
            db->run("UPDATE project_meta SET saved_revision=?,save_generation=save_generation+1",
                    {savedRevision});
            db->run("UPDATE local_meta SET saved_path=?", {path});
            db->exec("DELETE FROM object_refs WHERE root_type='saved'");
            db->exec("INSERT INTO object_refs SELECT 'saved','snapshot',object_id FROM "
                     "object_refs WHERE root_type='document' GROUP BY object_id");
        }
        tx.commit();
    }
    db->run("DELETE FROM staging_files WHERE owner_operation=?", {e.operation});
    db->exec("DELETE FROM save_intents WHERE completed=1");
    point("save_recorded");
    auto answer = outcome(e.operation);
    if (saveAs && !portable) {
        newDestination.reset();
        newIdentity.reset();
        close();
        open(path, "Saved");
    } else if (!portable) {
        sourcePath = path;
        if (newDestination)
            destination = std::move(newDestination);
        destination->file.reset();
    }
    return answer;
}
void ProjectStore::cleanupStaging() {
    for (const auto &row : db->rows("SELECT path,identity,destination FROM staging_files")) {
        auto path = row[0].toString(), dest = row[2].toString();
        auto name = QFileInfo(path).fileName();
        check(QFileInfo(path).absolutePath() == QFileInfo(dest).absolutePath() &&
                  (name.startsWith(".cad-snapshot-") || name.startsWith(".cad-backup-") ||
                   name.startsWith(".cad-pdf-")),
              "InvalidProject", "Unrecognized staging ownership record");
        if (QFileInfo::exists(path)) {
            check(!QFileInfo(path).isSymLink() && fileIdentity(path) == row[1].toString(),
                  "PermissionDenied", "Staged file identity changed; preserved for inspection");
            check(QFile::remove(path), "PermissionDenied", "Cannot clean abandoned staged file");
        }
        db->run("DELETE FROM staging_files WHERE path=?", {path});
    }
    for (const auto &file :
         QDir(workspace).entryInfoList({".object-*"}, QDir::Files | QDir::NoSymLinks))
        check(QFile::remove(file.absoluteFilePath()), "PermissionDenied",
              "Cannot release abandoned private object staging");
}
void ProjectStore::reconcile() {
    for (const auto &row : db->rows("SELECT operation_id,request_hash,path,new_project_id,revision "
                                    "FROM save_intents WHERE completed=0")) {
        auto op = row[0].toString(), path = row[2].toString(), newProject = row[3].toString();
        if (!QFileInfo::exists(path))
            continue;
        try {
            Database saved(path, true);
            validate(saved, true);
            auto recorded =
                saved.rows("SELECT request_hash,outcome FROM commands WHERE operation_id=?", {op});
            if (recorded.empty() || recorded[0][0].toByteArray() != row[1].toByteArray() ||
                saved.scalar("SELECT id FROM project_meta").toString() != newProject)
                continue;
            Transaction tx(*db);
            auto command = saved.rows(
                "SELECT "
                "operation_id,request_hash,document_id,base_revision,new_revision,category,intent,"
                "before_delta,after_delta,outcome FROM commands WHERE operation_id=?",
                {op});
            auto c = command.first();
            db->run("INSERT OR IGNORE INTO commands VALUES(?,?,?,?,?,?,?,?,?,?)", c);
            db->run("UPDATE save_intents SET completed=1 WHERE operation_id=?", {op});
            if (newProject == projectId) {
                db->run("UPDATE project_meta SET "
                        "saved_revision=?,save_generation=max(save_generation,?)",
                        {row[4], saved.scalar("SELECT save_generation FROM project_meta")});
                db->run("UPDATE local_meta SET saved_path=?", {path});
                sourcePath = path;
                db->exec("DELETE FROM object_refs WHERE root_type='saved'");
                for (const auto &object :
                     saved.rows("SELECT object_id FROM entity_objects GROUP BY object_id")) {
                    if (db->scalar("SELECT count(*) FROM objects WHERE id=?", {object[0]}).toInt())
                        db->run("INSERT INTO object_refs VALUES('saved','snapshot',?)",
                                {object[0]});
                }
            }
            tx.commit();
        } catch (const domain::Error
                     &) { /* Not a verified publication; report no fabricated Saved result. */
        }
    }
}
QString ProjectStore::attach(const wire::Envelope &e, QIODevice &input, qint64 declared,
                             QString classification) {
    check(isOpen() && e.context.project == projectId, "StaleSession",
          "Open the matching project before attaching data");
    wire::keys(e.payload, {"size", "expected_sha256", "classification"});
    check(wire::integer(e.payload, "size") == declared &&
              wire::text(e.payload, "classification") == classification,
          "InvalidInput", "Object metadata does not match the streamed request");
    check(classification == "authoritative" || classification == "cache", "InvalidInput",
          "Unknown object classification");
    check(declared > 0 && declared <= qint64(limits::object), "ResourceLimit",
          "Object exceeds the 128 MiB stream limit");
    auto hashRequest = domain::requestHash(e);
    auto previous =
        db->rows("SELECT request_hash FROM commands WHERE operation_id=?", {e.operation});
    if (!previous.empty()) {
        check(previous[0][0].toByteArray() == hashRequest, "InvalidInput",
              "Operation ID reused with other object content");
        return wire::text(decode(db->scalar("SELECT after_delta FROM commands WHERE operation_id=?",
                                            {e.operation})),
                          "hash");
    }
    auto entity = owner(*db, e.context.document);
    check(!entity.isEmpty(), "ReferenceMissing", "No document properties entity");
    check(e.revision == revision(), "StaleRevision", "Refresh before attaching data");
    check(db->scalar("SELECT count(*) FROM commands").toLongLong() < 100000, "ResourceLimit",
          "Durable ledger admission limit reached");
    spaceFor(workspace, declared * 3);
    QTemporaryFile staged(workspace + "/.object-XXXXXX");
    check(staged.open(), "PermissionDenied", "Cannot create bounded object staging file");
    QCryptographicHash digest(QCryptographicHash::Sha256);
    qint64 total = 0;
    while (total < declared) {
        auto chunk = input.read(qMin<qint64>(65536, declared - total));
        check(!chunk.isEmpty(), "InvalidInput", "Object stream ended before its declared size");
        check(staged.write(chunk) == chunk.size(), "StorageFull", "Cannot stage object stream");
        digest.addData(chunk);
        total += chunk.size();
    }
    check(input.read(1).isEmpty(), "ResourceLimit", "Object stream exceeds its declared size");
    check(staged.flush(), "StorageFull", "Object staging flush failed");
    QString hash = QString::fromLatin1(digest.result().toHex());
    check(wire::text(e.payload, "expected_sha256") == hash, "InvalidInput",
          "Object source changed from the requested content hash");
    Transaction tx(*db);
    qint64 next = revision() + 1;
    auto before = values({{"type", "detach_object"},
                          {"owner", entity},
                          {"hash", hash},
                          {"document", e.context.document}}),
         after = values({{"type", "attach_object"},
                         {"owner", entity},
                         {"hash", hash},
                         {"document", e.context.document}});
    if (!db->scalar("SELECT count(*) FROM objects WHERE id=?", {hash}).toInt()) {
        db->run("INSERT INTO objects VALUES(?,'attachment','opaque-v1',?,?,zeroblob(?))",
                {hash, classification, declared, declared});
        auto row = sqlite3_last_insert_rowid(db->handle);
        sqlite3_blob *raw = nullptr;
        sqlcheck(sqlite3_blob_open(db->handle, "main", "objects", "payload", row, 1, &raw),
                 db->handle);
        std::unique_ptr<sqlite3_blob, decltype(&sqlite3_blob_close)> blob(raw, sqlite3_blob_close);
        check(staged.seek(0), "StorageError", "Cannot rewind staged object");
        qint64 at = 0;
        while (at < declared) {
            auto bytes = staged.read(65536);
            check(!bytes.isEmpty(), "StorageError", "Cannot read staged object");
            sqlcheck(sqlite3_blob_write(raw, bytes.constData(), bytes.size(), int(at)), db->handle);
            at += bytes.size();
        }
        blob.reset();
    } else if (classification == "authoritative")
        db->run("UPDATE objects SET classification='authoritative' WHERE id=?", {hash});
    check(db->scalar("SELECT count(*) FROM entity_objects WHERE owner=? AND object_id=?",
                     {entity, hash})
                  .toInt() == 0,
          "InvalidInput", "Object is already attached");
    apply(after, next);
    auto cursor = db->scalar("SELECT history_cursor FROM project_meta").toLongLong();
    db->run("DELETE FROM history WHERE position>?", {cursor});
    db->run("UPDATE project_meta SET revision=?,history_cursor=?", {next, cursor + 1});
    record(e, hashRequest, before, after, next, "edit");
    db->run("INSERT INTO history VALUES(?,?,?)",
            {cursor + 1, e.operation, encode(before).size() + encode(after).size()});
    retainHistory();
    point("before_commit");
    tx.commit();
    point("after_commit");
    return hash;
}
void ProjectStore::retain(QString type, QString id, QString hash) {
    check(type == "job" || type == "export", "InvalidInput",
          "Only active jobs/exports may add runtime roots");
    domain::id(id);
    check(
        db->scalar("SELECT count(*) FROM object_refs WHERE root_type IN ('job','export')").toInt() <
            256,
        "ResourceLimit", "Active retention root limit reached");
    db->run("INSERT OR IGNORE INTO object_refs VALUES(?,?,?)", {type, id, hash});
}
void ProjectStore::release(QString type, QString id) {
    check(type == "job" || type == "export", "InvalidInput",
          "Cannot release authoritative recovery/history roots");
    db->run("DELETE FROM object_refs WHERE root_type=? AND root_id=?", {type, id});
}
void ProjectStore::collect() {
    Transaction tx(*db);
    retainHistory();
    db->exec("DELETE FROM objects WHERE id NOT IN (SELECT object_id FROM object_refs UNION SELECT "
             "object_id FROM entity_objects)");
    tx.commit();
}
void ProjectStore::migrationCopy(QString source, QString destination, const Boundary &observer) {
    source = canonicalDestination(source);
    destination = canonicalDestination(destination);
    check(source != destination && !QFileInfo::exists(destination), "InvalidInput",
          "Migration must preserve the source and target a new file");
    Database old(source, true);
    old.exec("BEGIN");
    kernel::ResultCache cache;
    validateSnapshot(old, true, cache);
    auto prior = old.scalar("SELECT manifest FROM project_meta").toString();
    check(prior != drawingManifest && prior != coreManifest && prior != constructionManifest &&
              prior != primitiveManifest && prior != editManifest && prior != dimensionManifest &&
              prior != associatedDimensionManifest && prior != interactionManifest &&
              prior != supportManifest && prior != modelingManifest && prior != cm6Manifest &&
              prior != cm7Manifest && prior != cm8Manifest && prior != cm9Manifest &&
              prior != cm10Manifest && prior != cm11Manifest && prior != cm12Manifest &&
              prior != cm13Manifest && prior != cm14Manifest && prior != cm15Manifest &&
              prior != cm16Manifest && prior != cm17Manifest && prior != cm18Manifest &&
              prior != cm19Manifest && prior != cm20Manifest && prior != cm21Manifest,
          "IncompatibleSchema", "Project already uses the current semantic manifest");
    spaceFor(QFileInfo(destination).absolutePath(), QFileInfo(source).size() * 2);
    StagedFile staged(QFileInfo(destination).absolutePath() + "/.cad-migration-XXXXXX");
    check(staged.open(), "PermissionDenied", "Cannot stage migration copy");
    auto path = staged.fileName();
    {
        Database copy(path);
        backup(old, copy, observer);
        copy.exec("PRAGMA journal_mode=DELETE");
        if (observer)
            observer("migration_copy_ready");
        Transaction tx(copy);
        copy.run("UPDATE project_meta SET manifest=?", {drawingManifest});
        copy.run("INSERT INTO migrations VALUES(2,'semantic-manifest-to-drawing-v1',?,?)",
                 {QString::fromLatin1(
                      QCryptographicHash::hash(prior.toUtf8(), QCryptographicHash::Sha256).toHex()),
                  QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)});
        tx.commit();
        validateSnapshot(copy, true, cache);
        if (observer)
            observer("migration_validated");
    }
    flushFile(path);
    if (observer)
        observer("migration_before_publication");
    publishNew(path, destination);
}
QCborMap ProjectStore::importGeometry(const wire::Envelope &request, QString path,
                                      const exchange::Control &control) {
    check(isOpen() && request.context.project == projectId, "StaleSession",
          "Open the matching project");
    auto e = request;
    wire::keys(e.payload, {"format", "units", "healing", "feature_id", "name", "expected_sha256"});
    auto sourceHash = wire::text(e.payload, "expected_sha256");
    check(sourceHash.isEmpty() || QRegularExpression("^[0-9a-f]{64}$").match(sourceHash).hasMatch(),
          "InvalidInput", "Choose a source content hash");
    auto requestHash = domain::requestHash(e);
    auto prior = db->rows("SELECT request_hash FROM commands WHERE operation_id=?", {e.operation});
    if (!prior.empty() && !sourceHash.isEmpty()) {
        check(prior[0][0].toByteArray() == requestHash, "InvalidInput",
              "Import operation reused with different content");
        return outcome(e.operation);
    }
    features::Feature imported;
    imported.id = domain::id(wire::text(e.payload, "feature_id"));
    imported.name = domain::label(wire::text(e.payload, "name"));
    imported.kind = "Imported";
    QFile input(path);
    check(input.open(QIODevice::ReadOnly), "PermissionDenied", "Cannot open chosen import source");
    auto size = input.size();
    check(size > 0 && size <= qint64(limits::exchange), "ResourceLimit",
          "Import source exceeds 100 MiB admission");
    spaceFor(workspace, size * 4 + (8LL << 20));
    QTemporaryFile staged(workspace + "/.import-XXXXXX");
    check(staged.open(), "PermissionDenied", "Cannot stage source");
    QCryptographicHash digest(QCryptographicHash::Sha256);
    qint64 total = 0;
    while (total < size) {
        control.checkpoint("Retaining source", int(total * 10 / size));
        auto bytes = input.read(qMin<qint64>(65536, size - total));
        check(!bytes.isEmpty() && staged.write(bytes) == bytes.size(), "StorageFull",
              "Cannot stage import source");
        digest.addData(bytes);
        total += bytes.size();
    }
    auto actualHash = QString::fromLatin1(digest.result().toHex());
    check(input.read(1).isEmpty() && (sourceHash.isEmpty() || sourceHash == actualHash),
          "InvalidInput", "Source changed after selection");
    sourceHash = actualHash;
    e.payload.insert(QStringLiteral("expected_sha256"), sourceHash);
    requestHash = domain::requestHash(e);
    if (!prior.empty()) {
        check(prior[0][0].toByteArray() == requestHash, "InvalidInput",
              "Import operation reused with different source content");
        return outcome(e.operation);
    }
    check(e.revision == revision(), "StaleRevision", "Project changed before import");
    check(revision() < INT64_MAX - 1 &&
              db->scalar("SELECT count(*) FROM commands").toLongLong() < 100000,
          "ResourceLimit", "Revision or durable ledger admission exhausted");
    check(db->scalar("SELECT type FROM documents WHERE id=?", {e.context.document}).toString() ==
              "Part",
          "UnsupportedOperation", "Import requires a Part document");

    check(staged.flush(), "StorageFull", "Cannot flush staged source");
    auto result =
        exchange::read(staged.fileName(), wire::text(e.payload, "format"),
                       wire::text(e.payload, "units"), wire::text(e.payload, "healing"), control);
    imported.parameters = values({{"source_sha256", sourceHash},
                                  {"format", e.payload.value("format")},
                                  {"units", e.payload.value("units")},
                                  {"healing", e.payload.value("healing")},
                                  {"source_name", domain::label(QFileInfo(path).fileName())},
                                  {"report", result.report},
                                  {"operation", "NewBody"}});
    features::Feature::parse(imported.map());
    auto definitions = features(e.context.document);
    definitions.append(imported.map());
    control.checkpoint("Preparing durable import", 90);
    Transaction tx(*db);
    if (!db->scalar("SELECT count(*) FROM objects WHERE id=?", {sourceHash}).toInt()) {
        db->run(
            "INSERT INTO objects VALUES(?,'attachment','opaque-v1','authoritative',?,zeroblob(?))",
            {sourceHash, size, size});
        sqlite3_blob *raw = nullptr;
        sqlcheck(sqlite3_blob_open(db->handle, "main", "objects", "payload",
                                   sqlite3_last_insert_rowid(db->handle), 1, &raw),
                 db->handle);
        std::unique_ptr<sqlite3_blob, decltype(&sqlite3_blob_close)> blob(raw, sqlite3_blob_close);
        check(staged.seek(0), "StorageError", "Cannot rewind import source");
        for (qint64 at = 0; at < size;) {
            control.checkpoint("Writing retained source", 92);
            auto bytes = staged.read(65536);
            check(!bytes.isEmpty(), "StorageError", "Staged source is truncated");
            sqlcheck(sqlite3_blob_write(raw, bytes.constData(), bytes.size(), int(at)), db->handle);
            at += bytes.size();
        }
    } else
        db->run("UPDATE objects SET classification='authoritative' WHERE id=?", {sourceHash});
    auto edit = e;
    edit.command = "SetFeatures";
    edit.payload = values({{"features", definitions}});
    QCborMap before;
    // Builds against the transaction's retained source; no partial source/feature commit.
    auto after = deltaFor(edit, before);
    auto next = revision() + 1;
    apply(after, next);
    db->run("UPDATE project_meta SET manifest=? WHERE manifest NOT IN "
            "(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
            {db->scalar("SELECT count(*) FROM drawing_views").toInt() > 0
                 ? drawingManifest
                 : (db->scalar("SELECT count(*) FROM occurrences").toInt() > 0 ? assemblyManifest
                                                                               : exchangeManifest),
             coreManifest,
             constructionManifest,
             primitiveManifest,
             editManifest,
             dimensionManifest,
             associatedDimensionManifest,
             interactionManifest,
             supportManifest,
             modelingManifest,
             cm6Manifest,
             cm7Manifest,
             cm8Manifest,
             cm9Manifest,
             cm10Manifest,
             cm11Manifest,
             cm12Manifest,
             cm13Manifest,
             cm14Manifest,
             cm15Manifest,
             cm16Manifest,
             cm17Manifest,
             cm18Manifest,
             cm19Manifest,
             cm20Manifest,
             cm21Manifest});
    auto cursor = db->scalar("SELECT history_cursor FROM project_meta").toLongLong();
    db->run("DELETE FROM history WHERE position>?", {cursor});
    db->run("UPDATE project_meta SET revision=?,history_cursor=?", {next, cursor + 1});
    record(e, requestHash, before, after, next, "edit");
    db->run("INSERT INTO history VALUES(?,?,?)",
            {cursor + 1, e.operation, encode(before).size() + encode(after).size()});
    retainHistory();
    check(QCborValue(state()).toCbor().size() + 8192 <= qint64(limits::control), "ResourceLimit",
          "Import reply exceeds control budget");
    control.checkpoint("Committing import", 98);
    point("before_commit");
    tx.commit();
    point("after_commit");
    return outcome(e.operation);
}
QCborMap ProjectStore::exportGeometry(const wire::Envelope &e, QString path,
                                      const exchange::Control &control) {
    check(isOpen() && e.context.project == projectId && e.revision == revision(), "StaleRevision",
          "Export requires the declared current revision");
    wire::keys(e.payload, {"format", "units", "deflection_mm", "body", "overwrite"});
    check(e.payload.value("overwrite").isBool(), "InvalidInput",
          "Explicit overwrite choice required");
    auto kind = wire::text(e.payload, "format"), unit = wire::text(e.payload, "units"),
         body = wire::text(e.payload, "body");
    auto detail = features::number(e.payload, "deflection_mm", .01, 5);
    path = canonicalDestination(path);
    check(!path.startsWith(root + '/') && path != sourcePath, "InvalidInput",
          "Export must be outside project/recovery storage");
    check(exchange::format(path) == kind, "InvalidInput", "Filename and export format disagree");
    check(!QFileInfo::exists(path) || e.payload.value("overwrite").toBool(), "InvalidInput",
          "Destination exists; choose overwrite explicitly");
    auto semantic = e;
    semantic.payload.insert(
        QStringLiteral("destination_hash"),
        QString::fromLatin1(
            QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex()));
    auto hashRequest = domain::requestHash(semantic);
    auto previous =
        db->rows("SELECT request_hash,outcome FROM commands WHERE operation_id=?", {e.operation});
    if (!previous.empty()) {
        check(previous[0][0].toByteArray() == hashRequest, "InvalidInput",
              "Export operation reused with different content");
        return decode(previous[0][1]);
    }
    check(db->scalar("SELECT count(*) FROM commands").toLongLong() < 100000, "ResourceLimit",
          "Export ledger admission exhausted");
    auto part = evaluatePart(e.context.document);
    check(!part.stale, "StaleRevision", "Exact export refuses a stale last-valid result");
    TopoDS_Compound selected;
    BRep_Builder builder;
    builder.MakeCompound(selected);
    int count = 0;
    for (auto &b : part.bodies)
        if (body.isEmpty() || b.id == body) {
            builder.Add(selected, b.shape);
            ++count;
        }
    check(count > 0, "ReferenceMissing", "Select valid bodies to export");
    DestinationLocks destinationLock(root, path);
    // Refuse every saved/recovery project, including a differently named SQLite file.
    if (QFileInfo::exists(path)) {
        QFile old(path);
        check(old.open(QIODevice::ReadOnly), "PermissionDenied",
              "Cannot inspect export destination");
        check(!old.read(16).startsWith("SQLite format 3"), "InvalidInput",
              "Cannot overwrite a project database with geometry");
    }
    spaceFor(QFileInfo(path).absolutePath(), 2 * qint64(limits::exchange));
    StagedFile stage(QFileInfo(path).absolutePath() + "/.cad-export-XXXXXX");
    check(stage.open(), "PermissionDenied", "Cannot stage export beside destination");
    auto temp = stage.fileName();
    auto report = exchange::write(selected, temp, kind, unit, detail, control);
    if (kind != "STL") {
        auto roundtrip = exchange::read(temp, kind, "File", "None", control);
        auto a = exchange::invariants(selected), b = exchange::invariants(roundtrip.shape);
        auto volume = a.value("volume_mm3").toDouble(), area = a.value("area_mm2").toDouble();
        check(a.value("solids") == b.value("solids") &&
                  std::abs(volume - b.value("volume_mm3").toDouble()) <=
                      qMax(1e-5, std::abs(volume) * 1e-6) &&
                  std::abs(area - b.value("area_mm2").toDouble()) <=
                      qMax(1e-5, std::abs(area) * 1e-6),
              "InvalidGeometry", "Export round-trip invariants failed; destination preserved");
        report.insert(QStringLiteral("round_trip"), b);
    }
    report.insert(QStringLiteral("revision"), e.revision);
    QFile output(temp);
    check(output.open(QIODevice::ReadOnly), "StorageError", "Cannot hash export");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    check(hash.addData(&output), "StorageError", "Cannot hash export");
    report.insert(QStringLiteral("sha256"), QString::fromLatin1(hash.result().toHex()));
    output.close();
    control.checkpoint("Publishing export", 99);
    point("export_before_publication");
    flushFile(temp);
    try {
        publish(temp, path);
        stage.setAutoRemove(false);
        // Record only the completed publication. A crash between rename and this record
        // leaves an explicitly uncertain outcome; inspect the file/checksum before retry.
        Transaction tx(*db);
        db->run("INSERT INTO commands VALUES(?,?,?,?,?,'save',?,?,?,?)",
                {e.operation, hashRequest, e.context.document, e.revision, e.revision,
                 encode(values({{"command", e.command}, {"payload", semantic.payload}})),
                 encode({}), encode({}), encode(report)});
        point("export_after_publication");
        tx.commit();
    } catch (...) {
        if (!QFileInfo::exists(temp))
            throw domain::Error("PublicationUncertain",
                                "Export output was published, but its durable outcome/flush was "
                                "not confirmed. Inspect the file and checksum before retrying.");
        throw;
    }
    // Cancellation after publication must never be represented as Canceled.
    return report;
}
QCborMap ProjectStore::closure() const {
    check(isOpen(), "InvalidInput", "Open a project before portable copy");
    validate(*db);
    for (auto row : db->rows("SELECT id FROM documents WHERE type='Drawing'")) {
        auto result = drawingResult(row[0].toString());
        check(result.value("current").toBool(), "StaleResult",
              "Update views/repair annotations before a complete portable drawing copy");
    }
    for (auto row : db->rows("SELECT id FROM documents WHERE type='Assembly'")) {
        auto model = assemblyModel(row[0].toString());
        for (auto &o : model.occurrences)
            check(db->scalar("SELECT count(*) FROM documents WHERE id=?", {o.definition}).toInt() ==
                      1,
                  "ReferenceMissing", "Portable closure contains an unresolved definition");
        for (auto &o : model.occurrences)
            o.unloaded = false;
        auto solution = assembly::solve(model, [&](const assembly::Reference &ref) {
            return assembly::reference(ref, model, assemblyLoader());
        });
        check(solution.valid, "ReferenceMissing",
              "Repair or resolve assembly mates before a complete portable copy");
    }
    QCborArray documents, objects;
    for (auto row : db->rows("SELECT id,revision FROM documents ORDER BY id"))
        documents.append(values({{"id", row[0].toString()}, {"revision", row[1].toLongLong()}}));
    // All project-local part definitions are copied, including cross-document profiles and undo
    // roots.
    for (auto row :
         db->rows("SELECT id,size FROM objects WHERE classification='authoritative' ORDER BY id"))
        objects.append(values({{"sha256", row[0].toString()}, {"bytes", row[1].toLongLong()}}));
    check(objects.size() <= 4096, "ResourceLimit", "Portable manifest object admission exceeded");
    return values(
        {{"version", 1},
         {"source_project", projectId},
         {"source_revision", revision()},
         {"policy", "Copied; all project-local Part/Assembly/Drawing definitions and retained "
                    "authoritative sources; no external links"},
         {"documents", documents},
         {"objects", objects},
         {"complete", true}});
}
assembly::Model ProjectStore::assemblyModel(QString document) const {
    auto data = db->scalar("SELECT o.transform FROM occurrences o JOIN entities e ON "
                           "e.id=o.entity_id WHERE e.document_id=?",
                           {document});
    return data.isNull() ? assembly::Model{} : assembly::Model::parse(decode(data));
}
assembly::Loader ProjectStore::assemblyLoader() const {
    return [this](QString document, bool exact) {
        auto rows = db->rows("SELECT type,name,revision FROM documents WHERE id=?", {document});
        check(rows.size() == 1, "ReferenceMissing", "Component definition is unresolved");
        assembly::Definition definition;
        definition.kind = rows[0][0].toString();
        definition.name = rows[0][1].toString();
        definition.revision = rows[0][2].toLongLong();
        if (definition.kind == "Assembly") {
            auto key = "Assembly:" + document + ":" + QString::number(revision());
            if (exactDefinitions.contains(key))
                return exactDefinitions.value(key);
            auto model = assemblyModel(document);
            auto solved = assembly::solve(model, [&](const assembly::Reference &r) {
                return assembly::reference(r, model, assemblyLoader());
            });
            definition.assembly = solved.valid ? solved.model : model;
            definition.stale = !solved.valid;
            exactDefinitions[key] = definition;
            while (exactDefinitions.size() > 32)
                exactDefinitions.erase(exactDefinitions.begin());
        } else if (definition.kind == "Part") {
            auto key = document + ":" + QString::number(revision());
            definition.stale = featureState(document).value("stale").toBool();
            if (exact) {
                if (!exactDefinitions.contains(key)) {
                    definition.part = evaluatePart(document);
                    definition.stale = definition.part.stale;
                    exactDefinitions[key] = definition;
                    while (exactDefinitions.size() > 32)
                        exactDefinitions.erase(exactDefinitions.begin());
                }
                return exactDefinitions.value(key);
            }
        }
        return definition;
    };
}
QCborMap ProjectStore::assemblyResult(QString document, std::optional<QCborMap> candidate,
                                      bool exact) const {
    check(db->scalar("SELECT type FROM documents WHERE id=?", {document}).toString() == "Assembly",
          "UnsupportedOperation", "Select an Assembly");
    auto model = candidate ? assembly::Model::parse(*candidate) : assemblyModel(document);
    assembly::Definitions graph;
    for (auto row : db->rows("SELECT id,type FROM documents"))
        graph[row[0].toString()] = {row[1].toString(), row[0].toString() == document
                                                           ? model
                                                           : assemblyModel(row[0].toString())};
    assembly::validateGraph(graph);
    auto loader = assemblyLoader();
    auto solution = assembly::solve(model, [&](const assembly::Reference &ref) {
        return assembly::reference(ref, model, loader);
    });
    auto scene = assembly::scene(solution.valid ? solution.model : model, loader, assemblyMeshes);
    QCborMap answer = sketch::fields({{"assembly_result", solution.map()},
                                      {"occurrence_states", scene.states},
                                      {"bom", scene.bom},
                                      {"part_stale", !solution.valid || scene.stale},
                                      {"mesh_definitions", scene.meshDefinitions},
                                      {"exact_definitions", exactDefinitions.size()},
                                      {"coarse_cache_entries", assemblyMeshes.size()},
                                      {"resolved_on_demand", exact}});
    if (scene.display.instances.empty())
        answer.insert(QStringLiteral("part_empty"), true);
    else {
        auto packed = pack(scene.display);
        answer.insert(QStringLiteral("display_manifest"), packed.manifest);
        answer.insert(QStringLiteral("_display_bytes"), packed.bytes);
    }
    return answer;
}
QCborMap ProjectStore::assemblyReferences(QString document, QString occurrence) const {
    auto model = assemblyModel(document);
    auto it = std::find_if(model.occurrences.begin(), model.occurrences.end(),
                           [&](auto &o) { return o.id == occurrence; });
    check(it != model.occurrences.end(), "ReferenceMissing", "Select an occurrence");
    return sketch::fields(
        {{"occurrence", occurrence},
         {"candidates", assembly::references(occurrence, it->definition, assemblyLoader())}});
}
QCborArray ProjectStore::assemblyInterference(QString document) const {
    auto model = assemblyModel(document);
    auto loader = assemblyLoader();
    auto solution = assembly::solve(
        model, [&](const assembly::Reference &r) { return assembly::reference(r, model, loader); });
    check(solution.valid, "StaleResult", "Exact interference requires resolved current mates");
    return assembly::interference(solution.model, loader);
}
} // namespace cad::storage

namespace cad::storage {
drawing::Model ProjectStore::drawingModel(QString document) const {
    auto data = db->scalar("SELECT v.definition FROM drawing_views v JOIN entities e ON "
                           "e.id=v.entity_id WHERE e.document_id=?",
                           {document});
    return data.isNull() ? drawing::Model{} : drawing::Model::parse(decode(data));
}
QCborMap ProjectStore::drawingResult(QString document, std::optional<QCborMap> candidate) const {
    check(db->scalar("SELECT type FROM documents WHERE id=?", {document}).toString() == "Drawing",
          "UnsupportedOperation", "Select a Drawing");
    return drawing::render(candidate ? drawing::Model::parse(*candidate) : drawingModel(document),
                           assemblyLoader());
}
QCborMap ProjectStore::exportDrawing(const wire::Envelope &e, QString path,
                                     const exchange::Control &control) {
    wire::keys(e.payload, {"overwrite"});
    check(e.payload.value("overwrite").isBool(), "InvalidInput",
          "Explicit overwrite choice required");
    check(e.context.project == projectId && e.revision == revision(), "StaleRevision",
          "Drawing changed before export");
    control.checkpoint("Projecting drawing", 0);
    auto result = drawingResult(e.context.document);
    path = canonicalDestination(path);
    check(!path.endsWith(".cadproj", Qt::CaseInsensitive) && path != sourcePath &&
              path != workingPath() && !path.startsWith(root + "/"),
          "InvalidInput", "Choose a PDF output outside project/recovery storage");
    check(!QFileInfo::exists(path) || e.payload.value("overwrite").toBool(), "PermissionDenied",
          "Confirm PDF replacement");
    DestinationLocks locks(root, path);
    spaceFor(QFileInfo(path).absolutePath(), 4LL << 20);
    StagedFile stage(QFileInfo(path).absolutePath() + "/.cad-pdf-XXXXXX");
    check(stage.open(), "PermissionDenied", "Cannot stage PDF");
    auto name = stage.fileName();
    QFile staged(name);
    check(staged.open(QIODevice::WriteOnly), "PermissionDenied", "Cannot stage PDF");
    db->run("INSERT INTO staging_files VALUES(?,?,?,?)",
            {name, fileIdentity(name), path, e.operation});
    bool published = false;
    try {
        control.checkpoint("Writing vector PDF", 90);
        drawing::pdf(result, staged);
        check(staged.flush() && staged.error() == QFileDevice::NoError, "StorageError",
              "Cannot flush PDF");
        staged.close();
        flushFile(name);
        point("pdf_before_publication");
        control.checkpoint("Publishing vector PDF", 99);
        publish(name, path);
        published = true;
        point("pdf_after_publication");
        db->run("DELETE FROM staging_files WHERE path=?", {name});
    } catch (...) {
        published = published || !QFileInfo::exists(name);
        try {
            db->run("DELETE FROM staging_files WHERE path=?", {name});
        } catch (...) {
        }
        if (published)
            throw domain::Error("UncertainExport",
                                "Vector PDF was published but its final acknowledgement/flush is "
                                "uncertain; inspect the destination before retrying");
        throw;
    }
    return values({{"format", "PDF"},
                   {"pages", result.value("sheets").toArray().size()},
                   {"raster_fallback", false},
                   {"current", true}});
}
} // namespace cad::storage

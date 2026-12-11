#include "Supports.hpp"
#include "DerivedCurve.hpp"
#include "evaluation/Plan.hpp"
#include "features/Catalogs.hpp"
#include "sketch/Dependencies.hpp"
#include "sketch/SpatialSketch.hpp"
#include <algorithm>
#include <numbers>
namespace cad::model {
using domain::check;
using sketch::fields;
namespace {
double number(const QCborMap &m, QString key, double low, double high) {
    auto v = m.value(key);
    check(v.isDouble() || v.isInteger(), "InvalidInput", "Numeric support parameter required");
    auto n = v.toDouble();
    check(std::isfinite(n) && n >= low && n <= high, "InvalidInput",
          "Support parameter outside finite bounds: " + key);
    return n;
}
bool plane(const domain::GeometryReference &r) {
    return r.role == "Plane" || r.role == "Face";
}
bool curve(const domain::GeometryReference &r) {
    return r.role == "Curve" || r.role == "Edge";
}
bool line(const domain::GeometryReference &r) {
    return curve(r) || r.role == "Axis";
}
bool point(const domain::GeometryReference &r) {
    return r.role == "Point" || r.role == "Vertex" ||
           (curve(r) && (!r.endpoint.isEmpty() || r.parameter));
}
} // namespace
void Datum::validate() const {
    domain::id(id);
    check(references.size() <= 3, "ResourceLimit", "At most three datum references");
    for (auto &r : references)
        r.validate();
    check(kind == "DatumPlane" || kind == "DatumAxis", "InvalidInput", "Typed datum kind required");
    auto count = references.size();
    bool valid = false;
    if (mode == "Principal") {
        auto key = kind == "DatumPlane" ? QString("plane") : QString("axis");
        wire::keys(parameters, {key});
        auto choices =
            kind == "DatumPlane" ? QStringList{"XY", "XZ", "YZ"} : QStringList{"X", "Y", "Z"};
        valid = count == 0 && choices.contains(wire::text(parameters, key));
    } else if (kind == "DatumPlane") {
        if (mode == "Offset") {
            wire::keys(parameters, {"distance", "count"});
            auto distance = number(parameters, "distance", -1000, 1000);
            auto n = wire::integer(parameters, "count", 32);
            check(n >= 1 && (n == 1 || std::abs(distance) > 1e-9), "InvalidInput",
                  "Multiple planes require a nonzero spacing");
            valid = count == 1 && plane(references[0]);
        } else if (mode == "Angle") {
            wire::keys(parameters, {"angle"});
            number(parameters, "angle", -2 * std::numbers::pi, 2 * std::numbers::pi);
            valid = count == 2 && plane(references[0]) && line(references[1]);
        } else if (mode == "TangentSurface") {
            wire::keys(parameters, {"u_fraction", "v_fraction"});
            number(parameters, "u_fraction", 0, 1);
            number(parameters, "v_fraction", 0, 1);
            valid = count == 1 && references[0].role == "Face";
        } else if (mode == "Midplane") {
            wire::keys(parameters, {"bisector"});
            check(QStringList{"", "Internal", "External"}.contains(
                      wire::text(parameters, "bisector")),
                  "InvalidInput", "Choose the plane bisector explicitly");
            valid = count == 2 && plane(references[0]) && plane(references[1]);
        } else {
            wire::keys(parameters, {});
            valid =
                (mode == "ParallelPoint" && count == 2 && plane(references[0]) &&
                 point(references[1])) ||
                (mode == "ThreePoints" && count == 3 && point(references[0]) &&
                 point(references[1]) && point(references[2])) ||
                (mode == "LinePoint" && count == 2 && line(references[0]) &&
                 point(references[1])) ||
                (mode == "TwoLines" && count == 2 && line(references[0]) && line(references[1])) ||
                (mode == "NormalCurve" && count == 1 && curve(references[0]) &&
                 point(references[0]));
        }
    } else {
        wire::keys(parameters, {});
        valid =
            (mode == "FaceAxis" && count == 1 && references[0].role == "Face") ||
            (mode == "Line" && count == 1 && line(references[0])) ||
            (mode == "TwoPlanes" && count == 2 && plane(references[0]) && plane(references[1])) ||
            (mode == "TwoPoints" && count == 2 && point(references[0]) && point(references[1])) ||
            (mode == "PointNormal" && count == 2 && point(references[0]) && plane(references[1]));
    }
    check(valid, "InvalidInput", "Datum mode requires matching typed reference operands");
}
QStringList Datum::outputs() const {
    validate();
    QStringList result{id};
    if (kind == "DatumPlane" && mode == "Offset")
        for (qint64 i = 1; i < parameters.value("count").toInteger(); ++i)
            result.append(QUuid::createUuidV5(QUuid(id), "offset/" + QByteArray::number(i))
                              .toString(QUuid::WithoutBraces));
    return result;
}
QCborMap Datum::map() const {
    validate();
    QCborArray refs;
    for (auto &r : references)
        refs.append(r.map());
    return fields({{"version", 1},
                   {"id", id},
                   {"kind", kind},
                   {"mode", mode},
                   {"references", refs},
                   {"parameters", parameters},
                   {"reversed", reversed}});
}
Datum Datum::parse(const QCborMap &m) {
    wire::keys(m, {"version", "id", "kind", "mode", "references", "parameters", "reversed"});
    check(wire::integer(m, "version") == 1, "IncompatibleSchema", "Unsupported datum version");
    check(m.value("references").isArray() && m.value("references").toArray().size() <= 3 &&
              m.value("parameters").isMap() && m.value("reversed").isBool(),
          "InvalidInput", "Typed datum fields required");
    Datum d;
    d.id = wire::text(m, "id");
    d.kind = wire::text(m, "kind");
    d.mode = wire::text(m, "mode");
    for (auto v : m.value("references").toArray()) {
        check(v.isMap(), "InvalidInput", "Typed geometry reference required");
        d.references.push_back(domain::GeometryReference::parse(v.toMap()));
    }
    d.parameters = m.value("parameters").toMap();
    d.reversed = m.value("reversed").toBool();
    d.validate();
    return d;
}
QCborMap Attachment::map() const {
    domain::id(sketch);
    reference.validate();
    check(plane(reference) && std::isfinite(offset) && std::abs(offset) <= 1000 &&
              std::isfinite(angle) && std::abs(angle) <= 2 * std::numbers::pi,
          "InvalidInput", "Attachment requires a plane/face and finite SI offset/angle");
    return fields({{"version", 1},
                   {"sketch", sketch},
                   {"reference", reference.map()},
                   {"offset", offset},
                   {"angle", angle},
                   {"reversed", reversed}});
}
Attachment Attachment::parse(const QCborMap &m) {
    wire::keys(m, {"version", "sketch", "reference", "offset", "angle", "reversed"});
    check(wire::integer(m, "version") == 1, "IncompatibleSchema", "Unsupported attachment version");
    check(m.value("reference").isMap() && m.value("reversed").isBool(), "InvalidInput",
          "Typed attachment fields required");
    Attachment a;
    a.sketch = wire::text(m, "sketch");
    a.reference = domain::GeometryReference::parse(m.value("reference").toMap());
    a.offset = number(m, "offset", -1000, 1000);
    a.angle = number(m, "angle", -2 * std::numbers::pi, 2 * std::numbers::pi);
    a.reversed = m.value("reversed").toBool();
    a.map();
    return a;
}
QCborMap Conversion::map() const {
    domain::id(id);
    domain::id(sketch);
    check(!sources.empty() && sources.size() <= 32, "ResourceLimit",
          "Convert selects 1–32 sources");
    check(std::isfinite(scale) && scale >= 1e-6 && scale <= 1e6 && std::isfinite(angle) &&
              std::abs(angle) <= 2 * std::numbers::pi,
          "InvalidInput", "Finite positive conversion scale and radian angle required");
    for (auto value : {center.x, center.y, translation.x, translation.y})
        check(std::isfinite(value) && std::abs(value) <= 1000, "InvalidInput",
              "Finite SI transform required");
    check(members.size() <= 256, "ResourceLimit",
          "Generated member declaration admission exceeded");
    QCborMap declared;
    for (auto it = members.cbegin(); it != members.cend(); ++it) {
        domain::id(it.key());
        check(it.value() == "Point" || it.value() == "Curve", "InvalidInput",
              "Typed generated member declaration required");
        declared.insert(it.key(), it.value());
    }
    QCborArray refs;
    for (auto &r : sources) {
        r.validate();
        check(curve(r) || r.role == "Point" || r.role == "Vertex" || r.role == "Face" ||
                  (datumLines && (r.role == "Plane" || r.role == "Axis")),
              "InvalidInput", "Convert requires an exact point/curve/edge/face");
        refs.append(r.map());
    }
    auto result = fields({{"version", version()},
                          {"id", id},
                          {"sketch", sketch},
                          {"sources", refs},
                          {"angle", angle},
                          {"scale", scale},
                          {"center", QCborArray{center.x, center.y}},
                          {"translation", QCborArray{translation.x, translation.y}},
                          {"construction", construction},
                          {"members", declared}});
    if (slotIdentity)
        result.insert(QStringLiteral("identity"), "Slot");
    if (copies)
        result.insert(QStringLiteral("copies"), true);
    check(!conics || analytic, "InvalidInput", "Conic conversion keeps circles analytic");
    check(!datumLines || conics, "InvalidInput", "A datum-line conversion keeps conics");
    if (analytic)
        result.insert(QStringLiteral("curves"), conics ? "Conic" : "Analytic");
    return result;
}
Conversion Conversion::parse(const QCborMap &m) {
    auto version = wire::integer(m, "version");
    check(version >= 1 && version <= 5, "IncompatibleSchema", "Unsupported conversion version");
    QSet<QString> keys{"version", "id",     "sketch",      "sources",      "angle",
                       "scale",   "center", "translation", "construction", "members"};
    if (version >= 2)
        for (auto key : {QStringLiteral("identity"), QStringLiteral("copies")})
            if (m.contains(key))
                keys.insert(key);
    if (version >= 3)
        keys.insert(QStringLiteral("curves"));
    wire::keys(m, keys);
    check(m.value("sources").isArray() && m.value("sources").toArray().size() <= 32 &&
              m.value("construction").isBool(),
          "InvalidInput", "Typed conversion fields required");
    Conversion c;
    c.id = wire::text(m, "id");
    c.sketch = wire::text(m, "sketch");
    for (auto value : m.value("sources").toArray()) {
        check(value.isMap(), "InvalidInput", "Typed conversion reference required");
        c.sources.push_back(domain::GeometryReference::parse(value.toMap()));
    }
    c.angle = number(m, "angle", -2 * std::numbers::pi, 2 * std::numbers::pi);
    c.scale = number(m, "scale", 1e-6, 1e6);
    auto point = [&](QString key) {
        auto value = m.value(key);
        check(value.isArray() && value.toArray().size() == 2, "InvalidInput",
              "Two SI transform coordinates required");
        auto a = value.toArray();
        auto p = fields({{"x", a[0]}, {"y", a[1]}});
        return cad::sketch::Vec2{number(p, "x", -1000, 1000), number(p, "y", -1000, 1000)};
    };
    c.center = point("center");
    c.translation = point("translation");
    c.construction = m.value("construction").toBool();
    if (m.contains(QStringLiteral("identity"))) {
        check(m.value("identity") == QStringLiteral("Slot"), "InvalidInput",
              "Conversion identity must be Slot");
        c.slotIdentity = true;
    }
    if (m.contains(QStringLiteral("copies"))) {
        check(m.value("copies").toBool(), "InvalidInput", "Conversion copies must be true");
        c.copies = true;
    }
    if (version >= 3) {
        check(m.value("curves") ==
                  (version == 3 ? QStringLiteral("Analytic") : QStringLiteral("Conic")),
              "InvalidInput",
              "A version 3 conversion keeps analytic curves; versions 4 and 5 conics");
        c.analytic = true;
        c.conics = version >= 4;
        c.datumLines = version == 5;
    }
    check(version != 2 || c.slotIdentity || c.copies, "InvalidInput",
          "A version 2 conversion names its slots or copies");
    check(m.value("members").isMap() && m.value("members").toMap().size() <= 256, "ResourceLimit",
          "Bounded generated member declarations required");
    auto declared = m.value("members").toMap();
    for (auto it = declared.cbegin(); it != declared.cend(); ++it) {
        check(it.key().isString() && it.value().isString(), "InvalidInput",
              "Typed generated member declaration required");
        c.members.insert(it.key().toString(), it.value().toString());
    }
    c.map();
    return c;
}
std::vector<evaluation::GraphNode> SupportDefinition::nodes() const {
    check(datums.size() <= 32 && attachments.size() <= 16 && conversions.size() <= 32,
          "ResourceLimit", "Bounded support definition collections required");
    auto parsed = cad::sketch::parse(sketches);
    QMap<QString, QMap<QString, QString>> declared;
    for (auto &c : conversions) {
        c.map();
        for (auto it = c.members.cbegin(); it != c.members.cend(); ++it) {
            check(!declared[c.sketch].contains(it.key()), "InvalidInput",
                  "Repeated generated member declaration");
            declared[c.sketch].insert(it.key(), it.value());
        }
    }
    evaluation::Plan plan(sketches, features, declared);
    auto nodes = cad::sketch::dependencyNodes(parsed);
    QMap<QString, size_t> sketchNodes;
    for (size_t i = 0; i < nodes.size(); ++i) {
        sketchNodes.insert(nodes[i].id, i);
        auto members = declared.value(nodes[i].id);
        for (auto it = members.cbegin(); it != members.cend(); ++it)
            nodes[i].members.insert(it.key(), it.value());
    }
    for (auto &feature : plan.nodes) {
        evaluation::GraphNode node{feature.feature.id, "Feature", {}, {}};
        for (auto id : plan.geometryGraph.dependencies(node.id)) {
            domain::GeometryReference r;
            r.object = id;
            node.references.push_back(r);
        }
        nodes.push_back(node);
    }
    for (auto &d : datums)
        for (auto id : d.outputs())
            nodes.push_back({id, d.kind, d.references, {}});
    QSet<QString> attached;
    for (auto &a : attachments) {
        a.map();
        check(sketchNodes.contains(a.sketch), "ReferenceMissing", "Attachment sketch is missing");
        check(!attached.contains(a.sketch), "InvalidInput",
              "Sketch has multiple support definitions");
        attached.insert(a.sketch);
        nodes[sketchNodes.value(a.sketch)].references.push_back(a.reference);
    }
    for (auto &c : conversions) {
        c.map();
        check(sketchNodes.contains(c.sketch), "ReferenceMissing", "Conversion sketch is missing");
        auto sources = c.sources;
        for (auto &a : attachments)
            if (a.sketch == c.sketch)
                sources.push_back(a.reference);
        nodes.push_back({c.id, "DerivedCurve", sources, {}});
        domain::GeometryReference r;
        r.object = c.id;
        nodes[sketchNodes.value(c.sketch)].references.push_back(r);
    }
    if (!spatial_sketches.isEmpty()) {
        auto parsedSpatial = cad::sketch::parseSpatial(spatial_sketches);
        for (const auto &s : parsedSpatial)
            nodes.push_back(s.graphNode());
    }
    if (!derived_curves.isEmpty()) {
        auto parsedDerived = cad::model::parseDerivedCurves(derived_curves);
        for (const auto &c : parsedDerived)
            nodes.push_back(c.graphNode());
    }
    return nodes;
}
QString SupportDefinition::suppressionUnit(const QString &node) const {
    for (auto &c : conversions)
        if (c.id == node)
            return c.sketch;
    for (auto &d : datums)
        if (d.outputs().contains(node))
            return d.id;
    for (auto *collection : {&sketches, &spatial_sketches, &derived_curves})
        for (auto value : *collection)
            if (value.toMap().value("id").toString() == node)
                return node;
    return {};
}
evaluation::Graph SupportDefinition::graph(bool validateHistory) const {
    for (auto *ids : {&suppressed, &rolled_back}) {
        check(ids->size() <= 132 && QSet<QString>(ids->begin(), ids->end()).size() == ids->size(),
              "InvalidInput", "Unique bounded suppressed or rolled-back supports required");
        for (auto &id : *ids)
            check(suppressionUnit(id) == id, "ReferenceMissing",
                  "Suppressed or rolled-back sketch, curve or datum is missing");
    }
    auto local = nodes();
    QSet<QString> identities;
    for (const auto &node : local)
        identities.insert(node.id);
    // Intent stages are stored beside supports and validated together in the worker. A
    // planar sketch may be attached to a face of a modeling intent, as a 3D sketch or a
    // derived curve may use one: the worker checks that reference against the full graph.
    for (auto &node : local)
        if (node.kind == "SpatialSketch" || node.kind == "DerivedCurve" || node.kind == "Sketch")
            std::erase_if(node.references, [&](const auto &ref) {
                ref.validate();
                return (ref.document == "Self" || ref.document == document) &&
                       !identities.contains(ref.object) &&
                       (ref.role == "Face" || ref.role == "Edge" || ref.role == "Vertex");
            });
    auto graph = evaluation::Graph(local, validateHistory ? history : QStringList{}, document);
    check(!validateHistory || history.size() == qsizetype(local.size()), "InvalidInput",
          "Complete explicit model history required");
    return graph;
}
void SupportDefinition::sequence() {
    // A removed support is no longer suppressed or rolled back.
    for (auto *ids : {&suppressed, &rolled_back})
        ids->removeIf([&](const QString &id) { return suppressionUnit(id) != id; });
    auto dependencies = graph(false);
    auto priority = history;
    for (auto id : dependencies.order())
        if (!priority.contains(id))
            priority.append(id);
    QStringList ordered;
    auto nodes = dependencies.order();
    while (ordered.size() < nodes.size()) {
        bool advanced = false;
        for (auto id : priority) {
            if (!nodes.contains(id) || ordered.contains(id))
                continue;
            auto sources = dependencies.dependencies(id);
            if (std::all_of(sources.begin(), sources.end(),
                            [&](auto source) { return ordered.contains(source); })) {
                ordered.append(id);
                advanced = true;
            }
        }
        check(advanced, "DependencyCycle", "Cannot order the complete support model");
    }
    history = ordered;
}
QCborMap SupportDefinition::map() const {
    QCborArray ds, as, cs, hs;
    for (auto &d : datums)
        ds.append(d.map());
    for (auto &a : attachments)
        as.append(a.map());
    for (auto &c : conversions)
        cs.append(c.map());
    for (auto id : history)
        hs.append(id);
    auto result = fields({{"version", 1},
                          {"document", document},
                          {"sketches", sketches},
                          {"features", features},
                          {"datums", ds},
                          {"attachments", as},
                          {"conversions", cs},
                          {"history", hs}});
    if (!spatial_sketches.isEmpty())
        result.insert(QStringLiteral("spatial_sketches"), spatial_sketches);
    if (!derived_curves.isEmpty())
        result.insert(QStringLiteral("derived_curves"), derived_curves);
    if (!appearance_overrides.isEmpty())
        result.insert(QStringLiteral("appearance_overrides"), appearance_overrides);
    if (!section_views.isEmpty())
        result.insert(QStringLiteral("section_views"), section_views);
    if (!materials.isEmpty())
        result.insert(QStringLiteral("materials"), materials);
    if (!material.isEmpty())
        result.insert(QStringLiteral("material"), material);
    for (auto [key, list] :
         {std::pair{"suppressed", &suppressed}, std::pair{"rolled_back", &rolled_back}})
        if (!list->isEmpty()) {
            QCborArray ids;
            for (auto &id : *list)
                ids.append(id);
            result.insert(QString::fromLatin1(key), ids);
        }
    check(QCborValue(result).toCbor().size() <= qsizetype(limits::control), "ResourceLimit",
          "Support preview exceeds control admission");
    graph();
    return result;
}
SupportDefinition SupportDefinition::parse(const QCborMap &m) {
    check(QCborValue(m).toCbor().size() <= qsizetype(limits::control), "ResourceLimit",
          "Support preview exceeds control admission");
    QSet<QString> expectedKeys{"version", "document",    "sketches",    "features",
                               "datums",  "attachments", "conversions", "history"};
    if (m.contains(QStringLiteral("spatial_sketches")))
        expectedKeys.insert(QStringLiteral("spatial_sketches"));
    if (m.contains(QStringLiteral("derived_curves")))
        expectedKeys.insert(QStringLiteral("derived_curves"));
    if (m.contains(QStringLiteral("appearance_overrides")))
        expectedKeys.insert(QStringLiteral("appearance_overrides"));
    if (m.contains(QStringLiteral("section_views")))
        expectedKeys.insert(QStringLiteral("section_views"));
    if (m.contains(QStringLiteral("materials")))
        expectedKeys.insert(QStringLiteral("materials"));
    if (m.contains(QStringLiteral("material")))
        expectedKeys.insert(QStringLiteral("material"));
    if (m.contains(QStringLiteral("suppressed")))
        expectedKeys.insert(QStringLiteral("suppressed"));
    if (m.contains(QStringLiteral("rolled_back")))
        expectedKeys.insert(QStringLiteral("rolled_back"));
    wire::keys(m, expectedKeys);
    check(wire::integer(m, "version") == 1, "IncompatibleSchema",
          "Unsupported support preview version");
    for (auto key : {"sketches", "features", "datums", "attachments", "conversions", "history"})
        check(m.value(QString::fromLatin1(key)).isArray(), "InvalidInput",
              "Typed support collection required");
    check(m.value("datums").toArray().size() <= 32 &&
              m.value("attachments").toArray().size() <= 16 &&
              m.value("conversions").toArray().size() <= 32 &&
              m.value("history").toArray().size() <= 132,
          "ResourceLimit", "Support preview collection admission exceeded");
    SupportDefinition d;
    d.document = wire::text(m, "document");
    d.sketches = m.value("sketches").toArray();
    d.features = m.value("features").toArray();
    if (m.contains(QStringLiteral("spatial_sketches"))) {
        check(m.value("spatial_sketches").isArray(), "InvalidInput",
              "Typed spatial_sketches collection required");
        d.spatial_sketches = m.value("spatial_sketches").toArray();
    }
    if (m.contains(QStringLiteral("derived_curves"))) {
        check(m.value("derived_curves").isArray(), "InvalidInput",
              "Typed derived_curves collection required");
        d.derived_curves = m.value("derived_curves").toArray();
    }
    if (m.contains(QStringLiteral("appearance_overrides"))) {
        check(m.value("appearance_overrides").isArray(), "InvalidInput",
              "Typed appearance_overrides collection required");
        check(m.value("appearance_overrides").toArray().size() <= 256, "ResourceLimit",
              "Appearance overrides exceed admission limit");
        for (auto v : m.value("appearance_overrides").toArray()) {
            check(v.isMap(), "InvalidInput", "Appearance override map required");
            features::AppearanceOverride::parse(v.toMap());
        }
        d.appearance_overrides = m.value("appearance_overrides").toArray();
    }
    if (m.contains(QStringLiteral("section_views"))) {
        check(m.value("section_views").isArray(), "InvalidInput",
              "Typed section_views collection required");
        check(m.value("section_views").toArray().size() <= 64, "ResourceLimit",
              "Section views exceed admission limit");
        for (auto v : m.value("section_views").toArray()) {
            check(v.isMap(), "InvalidInput", "Section view map required");
            features::SectionView::parse(v.toMap());
        }
        d.section_views = m.value("section_views").toArray();
    }
    if (m.contains(QStringLiteral("materials"))) {
        check(m.value("materials").isArray(), "InvalidInput",
              "Typed materials collection required");
        check(m.value("materials").toArray().size() <= 64, "ResourceLimit",
              "Materials exceed admission limit");
        for (auto v : m.value("materials").toArray()) {
            check(v.isMap(), "InvalidInput", "Material map required");
            features::Material::parse(v.toMap());
        }
        d.materials = m.value("materials").toArray();
    }
    if (m.contains(QStringLiteral("material"))) {
        check(m.value("material").isMap(), "InvalidInput", "Typed material map required");
        features::Material::parse(m.value("material").toMap());
        d.material = m.value("material").toMap();
    }
    auto each = [&](QString key, auto parse) {
        for (auto value : m.value(key).toArray()) {
            check(value.isMap(), "InvalidInput", "Semantic support record required");
            parse(value.toMap());
        }
    };
    each("datums", [&](auto map) { d.datums.push_back(Datum::parse(map)); });
    each("attachments", [&](auto map) { d.attachments.push_back(Attachment::parse(map)); });
    each("conversions", [&](auto map) { d.conversions.push_back(Conversion::parse(map)); });
    for (auto value : m.value("history").toArray()) {
        check(value.isString(), "InvalidInput", "History object identity required");
        d.history.append(domain::id(value.toString()));
    }
    for (auto [key, list] :
         {std::pair{"suppressed", &d.suppressed}, std::pair{"rolled_back", &d.rolled_back}}) {
        // Written only when something is suppressed or rolled back.
        auto name = QString::fromLatin1(key);
        if (!m.contains(name))
            continue;
        check(m.value(name).isArray() && !m.value(name).toArray().isEmpty() &&
                  m.value(name).toArray().size() <= 132,
              "InvalidInput", "Non-empty bounded support state list required");
        for (auto value : m.value(name).toArray()) {
            check(value.isString(), "InvalidInput", "Support state identity required");
            list->append(domain::id(value.toString()));
        }
    }
    d.graph();
    return d;
}
} // namespace cad::model

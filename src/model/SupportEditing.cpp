#include "SupportEditing.hpp"
#include <QUuid>
#include <algorithm>
#include <cmath>
namespace cad::model {
namespace {
bool near(double a, double b) {
    return std::abs(a - b) <= 1e-12 * std::max(1.0, std::max(std::abs(a), std::abs(b)));
}
bool same(const std::vector<double> &a, const std::vector<double> &b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), near);
}
// A converted member is read-only: the edited copy must still be the accepted one.
bool sameEntity(const sketch::Entity &a, const sketch::Entity &b) {
    return a.id == b.id && a.kind == b.kind && a.construction == b.construction &&
           near(a.point.x, b.point.x) && near(a.point.y, b.point.y) && a.a == b.a && a.b == b.b &&
           near(a.radius, b.radius) && near(a.start, b.start) && near(a.sweep, b.sweep) &&
           a.poles == b.poles && same(a.weights, b.weights) && same(a.knots, b.knots) &&
           a.multiplicities == b.multiplicities && a.degree == b.degree;
}
bool sameFix(const sketch::Constraint &a, const sketch::Constraint &b) {
    return a.id == b.id && a.kind == b.kind && a.a == b.a && a.b == b.b && near(a.value, b.value) &&
           near(a.second, b.second) && a.driving == b.driving && a.expression == b.expression;
}
} // namespace
// Convert Entities fixes each generated point, and dimensions each generated circle, arc or
// ellipse, with a constraint whose identity derives from its member's (geometry/occt/Convert.cpp).
bool generatedConstraint(const sketch::Constraint &c, const QSet<QString> &generated) {
    return QStringList{"Fixed", "Diameter", "Radius", "MinorRadius", "StartAngle", "Sweep"}
               .contains(c.kind) &&
           generated.contains(c.a) &&
           c.id == QUuid::createUuidV5(QUuid(c.a), c.kind.toLower().toUtf8())
                       .toString(QUuid::WithoutBraces);
}
SupportDefinition editableSupports(const QCborMap &document) {
    if (document.contains(QStringLiteral("model_supports")))
        return SupportDefinition::parse(document.value("model_supports").toMap());
    SupportDefinition model;
    model.document = domain::id(document.value("id").toString());
    model.sketches = document.value("sketches").toArray();
    model.features = document.value("features").toArray();
    model.sequence();
    return model;
}
SupportDefinition editSupportedFeatures(const QCborMap &document, QCborArray features) {
    auto model = editableSupports(document);
    model.features = features;
    model.sequence();
    model.map();
    return model;
}
bool convertedSketch(const QCborMap &document, QString sketch) {
    if (!document.contains(QStringLiteral("model_supports")))
        return false;
    auto model = editableSupports(document);
    return std::any_of(model.conversions.begin(), model.conversions.end(),
                       [&](auto &c) { return c.sketch == sketch; });
}
QSet<QString> convertedMembers(const QCborMap &document, QString sketch) {
    if (!document.contains(QStringLiteral("model_supports")))
        return {};
    auto model = editableSupports(document);
    QSet<QString> result;
    bool converted = false;
    for (auto &c : model.conversions)
        if (c.sketch == sketch) {
            converted = true;
            for (auto it = c.members.cbegin(); it != c.members.cend(); ++it)
                result.insert(it.key());
        }
    if (!converted)
        return {};
    QSet<QString> stored;
    for (auto &s : sketch::parse(model.sketches))
        if (s.id == sketch)
            for (auto &e : s.entities)
                stored.insert(e.id);
    for (auto &s : sketch::parse(document.value("sketches").toArray()))
        if (s.id == sketch)
            for (auto &e : s.entities)
                if (!stored.contains(e.id))
                    result.insert(e.id);
    return result;
}
SupportDefinition editSupportedSketches(const QCborMap &document, QCborArray sketches) {
    auto model = editableSupports(document);
    auto original = sketch::parse(model.sketches);
    auto accepted = sketch::parse(document.value("sketches").toArray());
    auto edited = sketch::parse(sketches);
    for (auto &s : edited) {
        auto old =
            std::find_if(accepted.begin(), accepted.end(), [&](auto &v) { return v.id == s.id; });
        auto base =
            std::find_if(original.begin(), original.end(), [&](auto &v) { return v.id == s.id; });
        if (old != accepted.end() && old->map() == s.map() && base != original.end()) {
            s = *base; // Retain original definitions of every untouched descendant.
            continue;
        }
        std::vector<Conversion *> conversions;
        for (auto &c : model.conversions)
            if (c.sketch == s.id)
                conversions.push_back(&c);
        if (!conversions.empty()) {
            // Drawn geometry, relations and dimensions may join the converted members. The
            // members themselves stay read-only and stay in the stored sketch, declared by
            // their conversion, so the rebuild replaces them with the current projection.
            domain::check(old != accepted.end(), "UnsupportedOperation",
                          "Converted members are read-only; edit their source or conversion "
                          "definition");
            QSet<QString> declared;
            for (auto *c : conversions)
                for (auto it = c->members.cbegin(); it != c->members.cend(); ++it)
                    declared.insert(it.key());
            auto generated = convertedMembers(document, s.id);
            for (auto &e : old->entities) {
                if (!generated.contains(e.id))
                    continue;
                auto edited = std::find_if(s.entities.begin(), s.entities.end(),
                                           [&](auto &v) { return v.id == e.id; });
                domain::check(edited != s.entities.end() && sameEntity(*edited, e),
                              "UnsupportedOperation",
                              "Converted members are read-only; edit their source or "
                              "conversion definition");
                if (declared.contains(e.id))
                    continue;
                domain::check(conversions.size() == 1, "UnsupportedOperation",
                              "Preview the conversions of this sketch before editing it");
                conversions[0]->members.insert(e.id, e.kind == "Point" ? "Point" : "Curve");
            }
            for (auto *c : conversions)
                c->copies = true;
            for (auto &c : old->constraints) {
                if (!generatedConstraint(c, generated))
                    continue;
                auto edited = std::find_if(s.constraints.begin(), s.constraints.end(),
                                           [&](auto &v) { return v.id == c.id; });
                domain::check(edited != s.constraints.end() && sameFix(*edited, c),
                              "UnsupportedOperation",
                              "Converted members are read-only; edit their source or "
                              "conversion definition");
            }
        }
        if (base != original.end() &&
            std::any_of(model.attachments.begin(), model.attachments.end(),
                        [&](auto &a) { return a.sketch == s.id; }))
            s.frame = base->frame; // Attachment reevaluation owns the world frame.
    }
    model.sketches = sketch::encode(edited);
    model.sequence();
    model.map();
    return model;
}
SupportDefinition editSupportedSpatialSketches(const QCborMap &document,
                                               QCborArray spatialSketches) {
    auto model = editableSupports(document);
    model.spatial_sketches = spatialSketches;
    model.sequence();
    model.map();
    return model;
}
SupportDefinition editSupportedDerivedCurves(const QCborMap &document, QCborArray derivedCurves) {
    auto model = editableSupports(document);
    model.derived_curves = derivedCurves;
    model.sequence();
    model.map();
    return model;
}
} // namespace cad::model

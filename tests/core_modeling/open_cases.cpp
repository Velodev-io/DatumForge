// CM2-D: engine and store cases of the CM2 acceptance rows CM2-C left open. Every candidate
// is solved, encoded at schema 5, parsed back and compared, so the edit records and pattern
// definitions round-trip through the store format.
//  - Power trim drag trace and click and move (CM-041, T3 p. 11)
//  - Trim to closest drag to extend (CM-045, T3 pp. 12-13)
//  - Dynamic extend to the apparent intersection of a chosen boundary out of reach (CM-046,
//    T3 pp. 11-12)
//  - Chamfer of lines that do not intersect (CM-054, T3 p. 26)
//  - Display instance count (CM-067, T3 p. 15)
//  - A line ending square on the mirror line merges with its mirror (CM-075, T3 p. 21)
#include "sketch/LineEditing.hpp"
#include "sketch/Solver.hpp"
#include "support/check.hpp"
#include <QCoreApplication>
#include <numbers>
using namespace cad;
using sketch::fields;
namespace {
const double mm = 1e-3;
sketch::Sketch candidate(const sketch::Sketch &s, QCborMap request,
                         QCborArray *disclosure = nullptr) {
    auto result = sketch::previewLineEdit(s, request);
    auto out = sketch::Sketch::parse(result.value("candidate").toMap());
    CHECK(sketch::solve(out).valid);
    CHECK(out.map().value("version").toInteger() == 5);
    // The store format round-trips the candidate, edit records included.
    CHECK(sketch::Sketch::parse(out.map()).map() == out.map());
    if (disclosure)
        *disclosure = result.value("affected_constraints").toArray();
    return out;
}
sketch::Vec2 at(const sketch::Sketch &s, const QString &point) {
    auto p = s.entity(point).point;
    return {p.x / mm, p.y / mm};
}
// The non-construction lines, as end pairs in millimetres.
bool hasLine(const sketch::Sketch &s, sketch::Vec2 p, sketch::Vec2 q, double tol = 1e-9) {
    for (auto &e : s.entities)
        if (e.kind == "Line") {
            auto a = at(s, e.a), b = at(s, e.b);
            auto same = [&](sketch::Vec2 u, sketch::Vec2 v) {
                return std::hypot(u.x - v.x, u.y - v.y) <= tol;
            };
            if ((same(a, p) && same(b, q)) || (same(a, q) && same(b, p)))
                return true;
        }
    return false;
}
int count(const sketch::Sketch &s, const QString &kind) {
    return int(std::count_if(s.entities.begin(), s.entities.end(),
                             [&](auto &e) { return e.kind == kind; }));
}
int relations(const sketch::Sketch &s, const QString &kind) {
    return int(std::count_if(s.constraints.begin(), s.constraints.end(),
                             [&](auto &c) { return c.kind == kind; }));
}
QString line(sketch::Sketch &s, sketch::Vec2 a, sketch::Vec2 b, bool construction = false) {
    return s.line(s.point({a.x * mm, a.y * mm}, construction),
                  s.point({b.x * mm, b.y * mm}, construction), construction);
}
QCborArray trace(std::initializer_list<sketch::Vec2> points) {
    QCborArray out;
    for (auto p : points) {
        out.append(p.x * mm);
        out.append(p.y * mm);
    }
    return out;
}

void powerTrimTrace() {
    sketch::Sketch s;
    line(s, {0, 0}, {40, 0});
    line(s, {10, -10}, {10, 10});
    line(s, {30, -10}, {30, 10});
    // The trace meets the left vertical, then the horizontal, then the right vertical; each is
    // trimmed where the trace crosses it, between its closest intersections.
    auto out = candidate(s, fields({{"mode", "Power trim"}, {"trace", trace({{5, 2}, {35, -2}})}}));
    CHECK(count(out, "Line") == 4);
    CHECK(hasLine(out, {10, -10}, {10, 0}));
    CHECK(hasLine(out, {0, 0}, {10, 0}));
    CHECK(hasLine(out, {30, 0}, {40, 0}));
    CHECK(hasLine(out, {30, 0}, {30, 10}));
    CHECK(out.edits.size() == 3);
    for (auto record : out.edits)
        CHECK(record.toMap().value("mode").toString() == "Power trim");
    // A trace of several segments: the second segment's crossing is trimmed too.
    auto bent = candidate(
        s, fields({{"mode", "Power trim"}, {"trace", trace({{20, 5}, {20, -5}, {35, -5}})}}));
    CHECK(hasLine(bent, {0, 0}, {10, 0}) && hasLine(bent, {30, 0}, {40, 0}));
    CHECK(hasLine(bent, {30, 0}, {30, 10}));
    CHECK(hasLine(bent, {10, -10}, {10, 10}));
    CHECK(count(bent, "Line") == 4);
    // A trace that crosses nothing, or does not move, is refused.
    rejects([&] {
        candidate(s, fields({{"mode", "Power trim"}, {"trace", trace({{50, 5}, {50, -5}})}}));
    });
    rejects([&] {
        candidate(s, fields({{"mode", "Power trim"}, {"trace", trace({{5, 2}, {5, 2}})}}));
    });
    rejects([&] {
        candidate(s, fields({{"mode", "Power trim"}, {"trace", QCborArray{1.0, 2.0, 3.0}}}));
    });
    rejects([&] {
        candidate(s, fields({{"mode", "Power trim"},
                             {"trace", QCborArray{0.0, 0.0, std::numeric_limits<double>::infinity(),
                                                  1.0}}}));
    });
}

void powerTrimMove() {
    sketch::Sketch s;
    auto h = line(s, {0, 0}, {20, 0});
    auto end = s.entity(h).b;
    sketch::Constraint horizontal;
    horizontal.kind = "Horizontal";
    horizontal.a = h;
    s.constraints.push_back(horizontal);
    auto request = [&](QString point, sketch::Vec2 to) {
        return fields({{"mode", "Power trim"},
                       {"source", h},
                       {"end", point},
                       {"to_x", to.x * mm},
                       {"to_y", to.y * mm}});
    };
    // Extend: the end follows the pointer projected on the line; the line keeps its identity
    // and its Horizontal relation.
    auto longer = candidate(s, request(end, {35, 3}));
    CHECK(hasLine(longer, {0, 0}, {35, 0}));
    CHECK(longer.entity(h).b == end && relations(longer, "Horizontal") == 1);
    CHECK(longer.edits.last().toMap().value("mode").toString() == "Power trim");
    // Shorten, and move the start.
    CHECK(hasLine(candidate(s, request(end, {12, -1})), {0, 0}, {12, 0}));
    CHECK(hasLine(candidate(s, request(s.entity(h).a, {-8, 2})), {-8, 0}, {20, 0}));
    // The end may not reach or pass the other end.
    rejects([&] { candidate(s, request(end, {-5, 0})); });
    rejects([&] { candidate(s, request(end, {0, 0})); });
    // A point that is not an end of the line is refused.
    auto other = line(s, {20, 0}, {20, 10});
    rejects([&] { candidate(s, request(s.entity(other).b, {30, 0})); });
    // An end shared with another curve: the other curve stays; the line gets its own end.
    s.entity(other).a = end;
    auto shared = candidate(s, request(end, {28, 0}));
    CHECK(hasLine(shared, {0, 0}, {28, 0}) && hasLine(shared, {20, 0}, {20, 10}));
    CHECK(shared.entity(other).a == end && shared.entity(h).b != end);
    // A constraint on the moved end is disclosed.
    sketch::Constraint coincident;
    coincident.kind = "Coincident";
    coincident.a = end;
    coincident.b = s.entity(other).b;
    s.entity(other).a = s.point({20 * mm, 0});
    sketch::Sketch fixed = s;
    sketch::Constraint fix;
    fix.kind = "Fixed";
    fix.a = end;
    fix.value = 20 * mm;
    fix.second = 0;
    fixed.constraints.push_back(fix);
    QCborArray disclosed;
    auto moved = candidate(fixed, request(end, {25, 0}), &disclosed);
    CHECK(disclosed.size() == 1 && disclosed[0].toMap().value("kind").toString() == "Fixed");
    CHECK(relations(moved, "Fixed") == 0 && relations(moved, "Horizontal") == 1);
    // Only lines.
    auto circle = s.circle(s.point({50 * mm, 0}), 5 * mm);
    rejects([&] {
        candidate(s, fields({{"mode", "Power trim"},
                             {"source", circle},
                             {"end", s.entity(circle).a},
                             {"to_x", 0.06},
                             {"to_y", 0.0}}));
    });
}

void dragExtend() {
    sketch::Sketch s;
    auto h = line(s, {0, 0}, {20, 0});
    auto v = line(s, {30, -10}, {30, 10});
    auto drag = [&](QString to, sketch::Vec2 release) {
        return fields({{"mode", "Trim to closest"},
                       {"source", h},
                       {"boundaries", QCborArray{to}},
                       {"to_x", release.x * mm},
                       {"to_y", release.y * mm}});
    };
    auto out = candidate(s, drag(v, {30, 5}));
    CHECK(hasLine(out, {0, 0}, {30, 0}));
    CHECK(out.edits.last().toMap().value("mode").toString() == "Trim to closest");
    // Released on a curve behind the start: the start extends.
    auto left = line(s, {-12, -4}, {-12, 4});
    CHECK(hasLine(candidate(s, drag(left, {-12, 1})), {-12, 0}, {20, 0}));
    // A curve short of the line's path: its apparent intersection.
    auto shortLine = line(s, {50, 5}, {50, 15});
    CHECK(hasLine(candidate(s, drag(shortLine, {50, 10})), {0, 0}, {50, 0}));
    // A circle the path misses cannot be reached.
    auto ring = s.circle(s.point({60 * mm, 20 * mm}), 5 * mm);
    rejects([&] { candidate(s, drag(ring, {60, 15})); });
    // Released on nothing (no boundary) is refused.
    rejects([&] {
        candidate(s, fields({{"mode", "Trim to closest"},
                             {"source", h},
                             {"boundaries", QCborArray{}},
                             {"to_x", .03},
                             {"to_y", 0.0}}));
    });
}

void dynamicExtendApparent() {
    sketch::Sketch s;
    auto h = line(s, {0, 0}, {20, 0});
    auto shortLine = line(s, {30, 5}, {30, 15});
    auto request = [&](QCborArray boundaries) {
        return fields({{"mode", "Dynamic extend"},
                       {"source", h},
                       {"boundaries", boundaries},
                       {"pick_x", 17 * mm},
                       {"pick_y", 0.}});
    };
    // Chosen and out of reach: the apparent intersection.
    auto out = candidate(s, request({shortLine}));
    CHECK(hasLine(out, {0, 0}, {30, 0}));
    CHECK(out.edits.last().toMap().value("mode").toString() == "Dynamic extend");
    // An arc out of reach: the circle of the arc.
    auto arc = s.arc(s.point({50 * mm, 0}), 5 * mm, std::numbers::pi / 4, std::numbers::pi / 2);
    CHECK(hasLine(candidate(s, request({arc})), {0, 0}, {45, 0}));
    // Every curve, none beyond the end: refused with the message, as before.
    try {
        sketch::previewLineEdit(s, request({}));
        CHECK(false);
    } catch (const domain::Error &e) {
        CHECK(e.code == "ReferenceMissing");
    }
    // A chosen boundary with no apparent intersection either: the message.
    auto parallel = line(s, {25, 5}, {40, 5});
    try {
        sketch::previewLineEdit(s, request({parallel}));
        CHECK(false);
    } catch (const domain::Error &e) {
        CHECK(e.code == "ReferenceMissing" && QString(e.what()).contains("cannot be extended"));
    }
}

void chamferApart() {
    sketch::Sketch s;
    auto horizontal = line(s, {-30, 0}, {-5, 0});
    auto vertical = line(s, {0, 5}, {0, 30});
    auto request = [&](double distance) {
        return fields({{"mode", "Chamfer"},
                       {"source", horizontal},
                       {"boundaries", QCborArray{vertical}},
                       {"method", "Equal distance"},
                       {"distance", distance * mm}});
    };
    // The chamfer is measured from the lines' apparent corner (0, 0).
    auto out = candidate(s, request(10));
    CHECK(hasLine(out, {-30, 0}, {-10, 0}) && hasLine(out, {0, 10}, {0, 30}));
    CHECK(hasLine(out, {-10, 0}, {0, 10}));
    // A distance shorter than the gap extends the lines to the chamfer.
    auto near = candidate(s, request(3));
    CHECK(hasLine(near, {-30, 0}, {-3, 0}) && hasLine(near, {0, 3}, {0, 30}));
    CHECK(hasLine(near, {-3, 0}, {0, 3}));
    // Unequal distances, and angle and distance.
    auto unequal = candidate(s, fields({{"mode", "Chamfer"},
                                        {"source", horizontal},
                                        {"boundaries", QCborArray{vertical}},
                                        {"method", "Unequal distance"},
                                        {"distance1", 10 * mm},
                                        {"distance2", 20 * mm}}));
    CHECK(hasLine(unequal, {-10, 0}, {0, 20}));
    // A distance beyond a line's far end consumes it: refused, as is a parallel pair.
    rejects([&] { candidate(s, request(31)); });
    auto parallel = line(s, {-30, 10}, {-5, 10});
    rejects([&] {
        candidate(s, fields({{"mode", "Chamfer"},
                             {"source", horizontal},
                             {"boundaries", QCborArray{parallel}},
                             {"distance", 2 * mm}}));
    });
}

void displayInstanceCount() {
    sketch::Sketch s;
    auto seed = s.circle(s.point({20 * mm, 0}), 2 * mm);
    auto out = candidate(s, fields({{"mode", "Circular pattern"},
                                    {"source", seed},
                                    {"count", 6},
                                    {"display_count", true}}));
    auto record = out.edits.last().toMap();
    auto parameters = record.value("definition").toMap().value("parameters").toMap();
    CHECK(parameters.value("display_count").toBool());
    // Edit Sketch Pattern keeps it unless changed, and can clear it.
    auto edited = candidate(
        out,
        fields({{"mode", "Edit pattern"}, {"edit", record.value("id").toString()}, {"count", 4}}));
    auto kept = edited.edits.last().toMap().value("definition").toMap().value("parameters").toMap();
    CHECK(kept.value("display_count").toBool() && kept.value("count").toInteger() == 4);
    auto cleared = candidate(out, fields({{"mode", "Edit pattern"},
                                          {"edit", record.value("id").toString()},
                                          {"display_count", false}}));
    CHECK(!cleared.edits.last()
               .toMap()
               .value("definition")
               .toMap()
               .value("parameters")
               .toMap()
               .value("display_count")
               .toBool());
    // A linear pattern takes it too; a definition without it is still valid.
    auto linear = candidate(s, fields({{"mode", "Linear pattern"},
                                       {"source", seed},
                                       {"count1", 3},
                                       {"display_count", true}}));
    CHECK(linear.edits.last()
              .toMap()
              .value("definition")
              .toMap()
              .value("parameters")
              .toMap()
              .value("display_count")
              .toBool());
    auto plain =
        candidate(s, fields({{"mode", "Circular pattern"}, {"source", seed}, {"count", 3}}));
    CHECK(!plain.edits.last()
               .toMap()
               .value("definition")
               .toMap()
               .value("parameters")
               .toMap()
               .contains(QStringLiteral("display_count")));
    rejects([&] {
        candidate(s, fields({{"mode", "Circular pattern"},
                             {"source", seed},
                             {"count", 3},
                             {"display_count", 1}}));
    });
}

void mirrorMerge() {
    // T3 Tutorial 2 step 3: the bottom line, drawn from the origin on the centerline, merges
    // with its mirror into one line through the origin.
    sketch::Sketch s;
    auto origin = s.point({0, 0});
    auto axis = s.line(origin, s.point({0, 110 * mm}), true);
    auto corner = s.point({-75 * mm, 0});
    auto bottom = s.line(origin, corner);
    auto side = s.line(corner, s.point({-75 * mm, 30 * mm}));
    auto out = candidate(s, fields({{"mode", "Dynamic mirror"},
                                    {"entities", QCborArray{bottom, side}},
                                    {"mirror_line", axis}}));
    CHECK(hasLine(out, {-75, 0}, {75, 0}) && hasLine(out, {-75, 0}, {-75, 30}) &&
          hasLine(out, {75, 0}, {75, 30}));
    CHECK(count(out, "Line") == 4);
    auto made = out.edits.last().toMap().value("descendants").toArray();
    CHECK(made.size() == 2 && made[0].toString() == bottom);
    // The origin stays on the centerline as the line's midpoint; the line is square to it;
    // the corner and its mirror are symmetric; the mirrored side shares the merged line's end.
    CHECK(relations(out, "Midpoint") == 1 && relations(out, "Perpendicular") == 1);
    CHECK(relations(out, "Symmetric") == 1);
    CHECK(out.entity(made[1].toString()).a == out.entity(bottom).b ||
          out.entity(made[1].toString()).a == out.entity(bottom).a);
    // With the line's own Horizontal relation, no Perpendicular is added.
    sketch::Constraint horizontal;
    horizontal.kind = "Horizontal";
    horizontal.a = bottom;
    auto flat = s;
    flat.constraints.push_back(horizontal);
    auto merged = candidate(flat, fields({{"mode", "Dynamic mirror"},
                                          {"entities", QCborArray{bottom}},
                                          {"mirror_line", axis}}));
    CHECK(relations(merged, "Perpendicular") == 0 && relations(merged, "Midpoint") == 1);
    CHECK(sketch::solve(merged).status != "Redundant");
    // Its length dimension no longer holds: disclosed.
    sketch::Constraint length;
    length.kind = "Length";
    length.a = bottom;
    length.value = 75 * mm;
    auto sized = flat;
    sized.constraints.push_back(length);
    QCborArray disclosed;
    auto resized = candidate(
        sized,
        fields(
            {{"mode", "Dynamic mirror"}, {"entities", QCborArray{bottom}}, {"mirror_line", axis}}),
        &disclosed);
    CHECK(disclosed.size() == 1 && disclosed[0].toMap().value("kind").toString() == "Length");
    CHECK(relations(resized, "Length") == 0);
    // Mirror (not dynamic) merges too, with the midpoint relation only.
    auto plain = candidate(
        s, fields({{"mode", "Mirror"}, {"entities", QCborArray{bottom}}, {"mirror_line", axis}}));
    CHECK(hasLine(plain, {-75, 0}, {75, 0}) && relations(plain, "Perpendicular") == 0);
    // A slanted line ending on the mirror line does not merge.
    auto slanted = s.line(s.point({-20 * mm, 50 * mm}), s.point({0, 60 * mm}));
    auto vee = candidate(s, fields({{"mode", "Dynamic mirror"},
                                    {"entities", QCborArray{slanted}},
                                    {"mirror_line", axis}}));
    CHECK(hasLine(vee, {-20, 50}, {0, 60}) && hasLine(vee, {20, 50}, {0, 60}));
    // A square line with neither end on the mirror line does not merge.
    auto apart = s.line(s.point({-30 * mm, 80 * mm}), s.point({-10 * mm, 80 * mm}));
    auto two = candidate(s, fields({{"mode", "Dynamic mirror"},
                                    {"entities", QCborArray{apart}},
                                    {"mirror_line", axis}}));
    CHECK(hasLine(two, {-30, 80}, {-10, 80}) && hasLine(two, {30, 80}, {10, 80}));
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        powerTrimTrace();
        powerTrimMove();
        dragExtend();
        dynamicExtendApparent();
        chamferApart();
        displayInstanceCount();
        mirrorMerge();
    });
}

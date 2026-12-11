#include "TopologyFollow.hpp"
#include "SupportReferences.hpp"
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRep_Tool.hxx>
#include <QHash>
#include <QStringList>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <algorithm>
#include <vector>
namespace cad::geometry {
namespace {
// Bounded so a follow attempt stays cheap next to the rebuild that needs it.
constexpr int nodeLimit = 8192;

QString direction(gp_Dir d, bool signedDirection) {
    double v[3]{d.X(), d.Y(), d.Z()};
    if (!signedDirection) {
        // An axis or a line has no preferred sense: use the one whose first clear
        // component is positive.
        for (double c : v)
            if (std::abs(c) > 1e-6) {
                if (c < 0)
                    for (double &x : v)
                        x = -x;
                break;
            }
    }
    QStringList parts;
    for (double c : v)
        parts.append(QString::number(std::abs(c) < 5e-7 ? 0.0 : c, 'f', 6));
    return parts.join(',');
}

struct Graph {
    TopTools_IndexedMapOfShape faces, edges, vertices;
    std::vector<std::vector<int>> adjacent;
    std::vector<QString> labels;
    int size() const {
        return faces.Extent() + edges.Extent() + vertices.Extent();
    }
    int index(TopAbs_ShapeEnum kind, int i) const {
        return kind == TopAbs_FACE   ? i - 1
               : kind == TopAbs_EDGE ? faces.Extent() + i - 1
                                     : faces.Extent() + edges.Extent() + i - 1;
    }
    bool build(const TopoDS_Shape &shape, bool oriented) {
        TopExp::MapShapes(shape, TopAbs_FACE, faces);
        TopExp::MapShapes(shape, TopAbs_EDGE, edges);
        TopExp::MapShapes(shape, TopAbs_VERTEX, vertices);
        if (size() > nodeLimit)
            return false;
        adjacent.assign(size_t(size()), {});
        labels.assign(size_t(size()), {});
        auto link = [&](int a, int b) {
            adjacent[size_t(a)].push_back(b);
            adjacent[size_t(b)].push_back(a);
        };
        for (int i = 1; i <= faces.Extent(); ++i) {
            auto face = TopoDS::Face(faces(i));
            BRepAdaptor_Surface surface(face, false);
            QString label = "F" + QString::number(int(surface.GetType()));
            if (oriented) {
                if (surface.GetType() == GeomAbs_Plane) {
                    auto n = surface.Plane().Axis().Direction();
                    if (face.Orientation() == TopAbs_REVERSED)
                        n.Reverse();
                    label += "/" + direction(n, true);
                } else if (surface.GetType() == GeomAbs_Cylinder) {
                    label += "/" + direction(surface.Cylinder().Axis().Direction(), false);
                } else if (surface.GetType() == GeomAbs_Cone) {
                    label += "/" + direction(surface.Cone().Axis().Direction(), false);
                }
            }
            labels[size_t(index(TopAbs_FACE, i))] = label;
            TopTools_IndexedMapOfShape bounding;
            TopExp::MapShapes(face, TopAbs_EDGE, bounding);
            for (int j = 1; j <= bounding.Extent(); ++j)
                link(index(TopAbs_FACE, i), index(TopAbs_EDGE, edges.FindIndex(bounding(j))));
        }
        for (int i = 1; i <= edges.Extent(); ++i) {
            auto edge = TopoDS::Edge(edges(i));
            QString label = "E";
            if (!BRep_Tool::Degenerated(edge)) {
                BRepAdaptor_Curve curve(edge);
                label += QString::number(int(curve.GetType()));
                if (oriented && curve.GetType() == GeomAbs_Line)
                    label += "/" + direction(curve.Line().Direction(), false);
            } else {
                label += "d";
            }
            labels[size_t(index(TopAbs_EDGE, i))] = label;
            TopTools_IndexedMapOfShape ends;
            TopExp::MapShapes(edge, TopAbs_VERTEX, ends);
            for (int j = 1; j <= ends.Extent(); ++j)
                link(index(TopAbs_EDGE, i), index(TopAbs_VERTEX, vertices.FindIndex(ends(j))));
        }
        for (int i = 1; i <= vertices.Extent(); ++i)
            labels[size_t(index(TopAbs_VERTEX, i))] = "V";
        return true;
    }
};

QString follow(const TopoDS_Shape &former, const TopoDS_Shape &current, TopAbs_ShapeEnum kind,
               const QString &token, bool oriented, bool &sameStructure) {
    sameStructure = false;
    Graph before, after;
    if (!before.build(former, oriented) || !after.build(current, oriented))
        return {};
    if (before.faces.Extent() != after.faces.Extent() ||
        before.edges.Extent() != after.edges.Extent() ||
        before.vertices.Extent() != after.vertices.Extent())
        return {};
    const auto &shapes = kind == TopAbs_FACE   ? before.faces
                         : kind == TopAbs_EDGE ? before.edges
                                               : before.vertices;
    int source = -1;
    for (int i = 1; i <= shapes.Extent(); ++i)
        if (supportToken(shapes(i)) == token) {
            if (source >= 0)
                return {};
            source = before.index(kind, i);
        }
    if (source < 0)
        return {};

    // Joint colour refinement: one dictionary, so a colour means the same in both graphs.
    const int n = before.size();
    std::vector<int> colour(size_t(2 * n));
    QHash<QString, int> dictionary;
    auto intern = [&](const QString &signature) {
        auto it = dictionary.find(signature);
        if (it == dictionary.end())
            it = dictionary.insert(signature, int(dictionary.size()));
        return it.value();
    };
    for (int i = 0; i < n; ++i) {
        colour[size_t(i)] = intern(before.labels[size_t(i)]);
        colour[size_t(n + i)] = intern(after.labels[size_t(i)]);
    }
    int classes = int(dictionary.size());
    for (int round = 0; round < 2 * n; ++round) {
        dictionary.clear();
        std::vector<int> next(colour.size());
        for (int side = 0; side < 2; ++side) {
            const auto &graph = side == 0 ? before : after;
            for (int i = 0; i < n; ++i) {
                std::vector<int> around;
                for (int j : graph.adjacent[size_t(i)])
                    around.push_back(colour[size_t(side * n + j)]);
                std::sort(around.begin(), around.end());
                QString signature = QString::number(colour[size_t(side * n + i)]) + ':';
                for (int c : around)
                    signature += QString::number(c) + ',';
                next[size_t(side * n + i)] = intern(signature);
            }
        }
        colour = std::move(next);
        if (int(dictionary.size()) == classes)
            break;
        classes = int(dictionary.size());
    }

    QHash<int, int> countBefore, countAfter;
    for (int i = 0; i < n; ++i) {
        ++countBefore[colour[size_t(i)]];
        ++countAfter[colour[size_t(n + i)]];
    }
    if (countBefore != countAfter)
        return {};
    sameStructure = true;
    const int wanted = colour[size_t(source)];
    if (countBefore.value(wanted) != 1)
        return {};
    for (int i = 0; i < n; ++i)
        if (colour[size_t(n + i)] == wanted) {
            const auto &found = kind == TopAbs_FACE   ? after.faces
                                : kind == TopAbs_EDGE ? after.edges
                                                      : after.vertices;
            const int first = kind == TopAbs_FACE   ? 0
                              : kind == TopAbs_EDGE ? after.faces.Extent()
                                                    : after.faces.Extent() + after.edges.Extent();
            if (i < first || i >= first + found.Extent())
                return {};
            return supportToken(found(i - first + 1));
        }
    return {};
}
} // namespace

QString followTopology(const TopoDS_Shape &former, const TopoDS_Shape &current,
                       TopAbs_ShapeEnum kind, const QString &token) {
    if (former.IsNull() || current.IsNull() || token.isEmpty() ||
        (kind != TopAbs_FACE && kind != TopAbs_EDGE && kind != TopAbs_VERTEX))
        return {};
    bool sameStructure = false;
    auto followed = follow(former, current, kind, token, true, sameStructure);
    if (!followed.isEmpty() || sameStructure)
        return followed;
    return follow(former, current, kind, token, false, sameStructure);
}
} // namespace cad::geometry

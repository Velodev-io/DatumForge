// A face, edge or vertex reference follows an upstream edit that keeps the referenced
// result's topology, and is never guessed otherwise.
#include "SupportFixture.hpp"
#include "geometry/occt/SupportReferences.hpp"
#include "geometry/occt/TopologyFollow.hpp"
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeWedge.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <QCoreApplication>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
using namespace cad;
using namespace support_fixture;
namespace {
// The one sub-shape of `kind` whose centre (vertex: position) is at `at` (mm).
TopoDS_Shape at(const TopoDS_Shape &shape, TopAbs_ShapeEnum kind, gp_Pnt at) {
    TopoDS_Shape found;
    int count = 0;
    for (TopExp_Explorer it(shape, kind); it.More(); it.Next()) {
        gp_Pnt c;
        if (kind == TopAbs_VERTEX) {
            c = BRep_Tool::Pnt(TopoDS::Vertex(it.Current()));
        } else {
            GProp_GProps g;
            if (kind == TopAbs_FACE)
                BRepGProp::SurfaceProperties(it.Current(), g);
            else
                BRepGProp::LinearProperties(it.Current(), g);
            c = g.CentreOfMass();
        }
        if (c.Distance(at) < 1e-7 && !found.IsSame(it.Current())) {
            found = it.Current();
            ++count;
        }
    }
    CHECK(count == 1);
    return found;
}
geometry::SupportReferences scene(QString object, const TopoDS_Shape &current,
                                  const TopoDS_Shape &former, int *loads = nullptr) {
    geometry::SupportReferences s;
    s.stages.insert(object, current);
    s.former = std::make_shared<const geometry::FormerStages>([object, former, loads] {
        if (loads)
            ++*loads;
        return QMap<QString, TopoDS_Shape>{{object, former}};
    });
    return s;
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return run([] {
        // A depth edit: the 40 x 30 x 10 block becomes 20 high. Every token of the top
        // face, its edges and its corners changes; the topology does not.
        auto low = BRepPrimAPI_MakeBox(40, 30, 10).Shape();
        auto high = BRepPrimAPI_MakeBox(40, 30, 20).Shape();
        const QString object = newId();
        auto top = ref(object, "Face");
        top.topology = geometry::supportToken(at(low, TopAbs_FACE, {20, 15, 10}));
        auto edge = ref(object, "Edge");
        edge.topology = geometry::supportToken(at(low, TopAbs_EDGE, {20, 30, 10}));
        auto corner = ref(object, "Vertex");
        corner.topology = geometry::supportToken(at(low, TopAbs_VERTEX, {40, 30, 10}));
        int loads = 0;
        auto s = scene(object, high, low, &loads);
        for (auto [reference, kind, moved] :
             {std::tuple{top, TopAbs_FACE, gp_Pnt(20, 15, 20)},
              std::tuple{edge, TopAbs_EDGE, gp_Pnt(20, 30, 20)},
              std::tuple{corner, TopAbs_VERTEX, gp_Pnt(40, 30, 20)}}) {
            auto expected = at(high, kind, moved);
            auto inspection = s.inspect(reference);
            CHECK(inspection.value("state") == "Followed");
            CHECK(inspection.value("candidates").toArray() ==
                  QCborArray{geometry::supportToken(expected)});
            CHECK(s.topology(reference).IsSame(expected));
        }
        // The former result is loaded once, and only because a token was missing.
        CHECK(loads == 1);
        CHECK(s.evolution.size() == 3);
        for (auto value : s.evolution)
            CHECK(value.toMap().value("state") == "Followed");
        near(s.plane(top).origin[2], .02);
        // A token still present resolves directly and never loads the former result.
        int untouched = 0;
        auto direct = scene(object, low, high, &untouched);
        CHECK(direct.inspect(top).value("state") == "Direct");
        CHECK(untouched == 0);

        // A change of topology: a hole through the block adds faces. Nothing follows.
        auto drilled =
            BRepAlgoAPI_Cut(high, BRepPrimAPI_MakeBox(gp_Pnt(5, 5, -1), 5, 5, 30).Shape()).Shape();
        auto changed = scene(object, drilled, low);
        CHECK(changed.inspect(top).value("state") == "Missing");
        error("ReferenceMissing", [&] { changed.topology(top); });

        // Two like blocks, both raised: each top face has a twin, so neither is chosen.
        auto pair = [](const TopoDS_Shape &block) {
            gp_Trsf shift;
            shift.SetTranslation(gp_Vec(100, 0, 0));
            TopoDS_Compound c;
            BRep_Builder b;
            b.MakeCompound(c);
            b.Add(c, block);
            b.Add(c, BRepBuilderAPI_Transform(block, shift, true).Shape());
            return TopoDS_Shape(c);
        };
        auto twins = scene(object, pair(high), pair(low));
        CHECK(twins.inspect(top).value("state") == "Missing");
        error("ReferenceMissing", [&] { twins.topology(top); });

        // A changed slope: the sloped face of a wedge turns, so the directions differ, and
        // without them the six faces of the block are alike. Nothing follows.
        auto steep = BRepPrimAPI_MakeWedge(40, 30, 10, 20).Shape();
        auto shallow = BRepPrimAPI_MakeWedge(40, 30, 10, 30).Shape();
        auto side = ref(object, "Face");
        side.topology = geometry::supportToken(at(shallow, TopAbs_FACE, {15, 30, 5}));
        CHECK(geometry::followTopology(shallow, steep, TopAbs_FACE, side.topology).isEmpty());
        CHECK(scene(object, steep, shallow).inspect(side).value("state") == "Missing");

        // The direct call agrees with the scene, and an unknown token follows nowhere.
        CHECK(geometry::followTopology(low, high, TopAbs_FACE, top.topology) ==
              geometry::supportToken(at(high, TopAbs_FACE, {20, 15, 20})));
        CHECK(
            geometry::followTopology(low, high, TopAbs_FACE, "face/" + QString(64, 'a')).isEmpty());
    });
}

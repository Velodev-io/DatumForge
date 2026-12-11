#pragma once
#include "Sketch.hpp"
#include <QSet>
namespace cad::sketch {
struct RectangleParameters {
    Vec2 anchor;
    double width = 0, side = 0, rotation = 0, sideAngle = 0;
};
QStringList rectangleMethods();
int rectangleInputCount(QString method);
std::array<Vec2, 4> rectangleVertices(QString method, const std::vector<Vec2> &inputs);
const ConstructionGroup *constructionOf(const Sketch &sketch, QString member);
QStringList constructionMembers(const ConstructionGroup &group);
QString createRectangle(Sketch &sketch, QString method, const std::vector<Vec2> &inputs,
                        bool construction = false);
void validateConstructions(const Sketch &sketch, QSet<QString> &identities);
RectangleParameters rectangleParameters(const Sketch &sketch, const ConstructionGroup &group);
void resizeRectangle(Sketch &sketch, const ConstructionGroup &group, RectangleParameters values);
Sketch dragConstruction(const Sketch &sketch, const ConstructionGroup &group, QString member,
                        Vec2 delta);
Sketch eraseConstruction(const Sketch &sketch, const ConstructionGroup &group);
void checkConstructionEdit(const Sketch &before, const Sketch &after,
                           const ConstructionGroup &group);
// CM-263 Perimeter Circle: a Circle from three clicks on its periphery. picks[i] is the
// entity under click i, if any: a click on a line, circle or arc makes the circle tangent
// to it, and a click on a point puts the point on the circle. Three lines give the
// tangent circle (inscribed or escribed) whose contact points lie nearest the clicks;
// otherwise the circle starts through the three clicks and the solver applies the
// relations. Returns the circle id.
QString createPerimeterCircle(Sketch &sketch, const std::array<Vec2, 3> &clicks,
                              const std::array<QString, 3> &picks, bool construction = false);
} // namespace cad::sketch

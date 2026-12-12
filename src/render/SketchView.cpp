#include "SketchView.hpp"
#include "sketch/Constructions.hpp"
#include "sketch/Curves.hpp"
#include "sketch/Dimensions.hpp"
#include "sketch/Editing.hpp"
#include "sketch/Slots.hpp"
#include <QApplication>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QWheelEvent>
#include <cmath>
namespace cad {
namespace {
constexpr double pi = 3.14159265358979323846, tau = 2 * pi;
double angle(sketch::Vec2 center, sketch::Vec2 at) {
    return std::atan2(at.y - center.y, at.x - center.x);
}
using Rows = std::array<sketch::Vec3, 3>;
const Rows identity{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
double dot(const sketch::Vec3 &a, const sketch::Vec3 &b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
sketch::Vec3 cross(const sketch::Vec3 &a, const sketch::Vec3 &b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
sketch::Vec3 unit(sketch::Vec3 a) {
    double n = std::sqrt(dot(a, a));
    return {a[0] / n, a[1] / n, a[2] / n};
}
// Right-handed orthonormal rows from the first two; snaps to the identity so that a view
// rotated back (or a standard view matching the plane) is exactly Normal To again.
Rows orthonormal(sketch::Vec3 right, sketch::Vec3 up) {
    right = unit(right);
    double along = dot(up, right);
    up = unit({up[0] - along * right[0], up[1] - along * right[1], up[2] - along * right[2]});
    Rows rows{right, up, cross(right, up)};
    bool near = true;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            near = near && std::abs(rows[i][j] - identity[i][j]) < 1e-9;
    return near ? identity : rows;
}
// Camera-space rotation by `degrees` about axis 0 (right), 1 (up) or 2 (view).
Rows rotation(int axis, double degrees) {
    double c = std::cos(degrees * pi / 180), s = std::sin(degrees * pi / 180);
    if (axis == 0)
        return {{{1, 0, 0}, {0, c, -s}, {0, s, c}}};
    if (axis == 1)
        return {{{c, 0, s}, {0, 1, 0}, {-s, 0, c}}};
    return {{{c, -s, 0}, {s, c, 0}, {0, 0, 1}}};
}
Rows multiply(const Rows &a, const Rows &b) {
    Rows out{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
    return out;
}
} // namespace
SketchView::SketchView(QWidget *p) : QWidget(p) {
    setObjectName("sketchViewport");
    setAccessibleName("Planar sketch viewport");
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(240, 200);
}
void SketchView::keepFocus(bool wanted) {
    if (wanted == refocus)
        return;
    refocus = wanted;
    if (wanted)
        qApp->installEventFilter(this);
    else
        qApp->removeEventFilter(this);
}
void SketchView::restoreFocus() {
    if (!refocus || !isVisible() || !isEnabled())
        return;
    keepFocus(false);
    if (editable)
        setFocus(Qt::OtherFocusReason);
}
bool SketchView::eventFilter(QObject *, QEvent *e) {
    // A click outside the canvas while it is away means the user chose another widget.
    if (e->type() == QEvent::MouseButtonPress &&
        !rect().contains(mapFromGlobal(static_cast<QMouseEvent *>(e)->globalPosition()).toPoint()))
        keepFocus(false);
    return false;
}
void SketchView::showSketch(sketch::Sketch s, QString selected, bool editing) {
    bool changed = !present || drawing.map() != s.map();
    // Editing a sketch starts Normal To its plane (SP-B); the user may rotate away after.
    bool session = editing && (!present || !editable || drawing.id != s.id);
    drawing = std::move(s);
    if (changed) {
        curveDisplay.clear();
        // At most 256 entities, 129 local display points each; no exact objects.
        for (auto &e : drawing.entities)
            if (sketch::advancedCurve(e.kind)) {
                auto [first, last] = sketch::curveRange(e);
                auto &points = curveDisplay[e.id];
                points.reserve(129);
                for (int i = 0; i <= 128; ++i)
                    points.push_back(
                        sketch::curveValue(drawing, e, first + (last - first) * i / 128));
            }
    }
    selectedId = selected;
    editable = editing;
    present = true;
    if (session && tilted()) {
        view = identity;
        syncCamera();
    }
    setAccessibleDescription(drawing.name + (editable ? " · Sketch draft" : " · Accepted sketch") +
                             (editable && arcTool() ? " · " + arcPrompt() : ""));
    if (editable && tool == "Smart Dimension")
        setAccessibleDescription(dimensionPrompt);
    if (editable && tool == "Rectangle")
        setRectangleInput(rectangleMethod, rectangleInputs);
    if (editable && tool == "Slot")
        setSlotInput(slotMethod, slotInputs);
    if (!inferenceGuides.empty()) {
        QStringList names;
        for (auto &c : inferenceGuides)
            names << (c.kind == "CurveTangent" ? "Tangent" : c.kind);
        names.removeDuplicates();
        setAccessibleDescription(accessibleDescription() + " · Unconfirmed: " + names.join(", "));
    }
    update();
}
void SketchView::setSelectedIds(QStringList ids) {
    if (ids == selectedIds)
        return;
    selectedIds = std::move(ids);
    update();
}
void SketchView::showInferenceGuides(std::vector<sketch::Constraint> guides) {
    inferenceGuides = std::move(guides);
    if (present)
        showSketch(drawing, selectedId, editable);
    else
        update();
}
void SketchView::showDimensionInput(QStringList operands, QString prompt) {
    dimensionOperands = std::move(operands);
    dimensionPrompt = std::move(prompt);
    setAccessibleDescription(dimensionPrompt);
    setCursor(dimensionPrompt.isEmpty() ? Qt::ArrowCursor : Qt::CrossCursor);
    update();
}
void SketchView::clearSketch() {
    drawing = {};
    inferenceGuides.clear();
    curveDisplay.clear();
    editable = present = false;
    setAccessibleDescription("No sketch · choose a support plane and New sketch");
    cancelPointerInput();
    update();
}
void SketchView::setTool(QString name) {
    cancelPointerInput();
    tool = std::move(name);
    if (arcTool())
        setAccessibleDescription(arcPrompt());
    update();
}
void SketchView::setInputAnchor(std::optional<sketch::Vec2> anchor) {
    if (anchor && !inputAnchor)
        cursor = *anchor;
    inputAnchor = anchor;
    update();
}
void SketchView::setRectangleInput(QString method, std::vector<sketch::Vec2> inputs) {
    rectangleMethod = std::move(method);
    rectangleInputs = std::move(inputs);
    if (tool == "Rectangle") {
        QString next =
            rectangleInputs.empty()
                ? (rectangleMethod.contains("Center") ? "center" : "first corner")
            : rectangleInputs.size() == 1 && sketch::rectangleInputCount(rectangleMethod) == 3
                ? (rectangleMethod.contains("Center") ? "edge midpoint" : "second corner")
                : "final corner";
        setAccessibleDescription(rectangleMethod + " Rectangle · choose " + next);
    }
    update();
}
void SketchView::setSlotInput(QString method, std::vector<sketch::Vec2> inputs) {
    slotMethod = std::move(method);
    slotInputs = std::move(inputs);
    if (tool == "Slot") {
        QString next = slotInputs.empty()
                           ? (slotMethod.contains("Centerpoint") ? "center" : "start center")
                       : int(slotInputs.size()) == sketch::slotInputCount(slotMethod) - 1 ? "width"
                       : slotInputs.size() == 1      ? "end center"
                       : slotMethod == "3 Point Arc" ? "arc bend"
                                                     : "end angle";
        setAccessibleDescription(slotMethod + " Slot · choose " + next + " · Esc to cancel");
    }
    update();
}
void SketchView::setCurveInput(QString kind, std::vector<sketch::Vec2> inputs, int degree,
                               bool closed) {
    curveInputs = std::move(inputs);
    curveDegree = degree;
    curveClosed = closed;
    if (kind == "Perimeter Circle")
        setAccessibleDescription(
            QString("Perimeter Circle · click point %1 of 3 on the circle · click a line to make "
                    "it tangent · Esc to cancel")
                .arg(std::min<int>(curveInputs.size() + 1, 3)));
    if (sketch::advancedCurve(kind)) {
        QStringList stages =
            kind == "Parabola" ? QStringList{"focus", "vertex", "first extent", "last extent"}
                               : QStringList{"center", "major axis", "minor axis", "start", "end"};
        setAccessibleDescription(
            kind == "Spline"
                ? QString("Spline · add control points · Enter to complete · Esc to cancel")
                : kind + " · choose " +
                      stages[std::min(int(curveInputs.size()), int(stages.size() - 1))] +
                      " · Esc to cancel");
    }
    update();
}
bool SketchView::cancelPointerInput() {
    bool active = circleCenter.has_value() || inputAnchor.has_value() || arcCenter.has_value();
    circleCenter.reset();
    inputAnchor.reset();
    rectangleInputs.clear();
    slotInputs.clear();
    curveInputs.clear();
    arcCenter.reset();
    arcStart.reset();
    arcSweep = 0;
    tangentSeed.reset();
    tangentDirection.reset();
    arcPressed = false;
    normalIntent = false;
    continuation.reset();
    continuationAway = false;
    primitivePressed = false;
    if (!dragging.isEmpty()) {
        dragging.clear();
        emit dragCanceled();
        active = true;
    }
    update();
    return active;
}
// With the identity rows these reduce exactly to the Normal To mapping
// (x - cx) * scale and cx + (px - w / 2) / scale.
QPointF SketchView::screen(sketch::Vec2 p) const {
    double x = p.x - cameraCenter.x, y = p.y - cameraCenter.y;
    return {width() / 2. + (view[0][0] * x + view[0][1] * y) * scale,
            height() / 2. - (view[1][0] * x + view[1][1] * y) * scale};
}
QPointF SketchView::screen3(sketch::Vec3 p) const {
    double x = p[0] - cameraCenter.x, y = p[1] - cameraCenter.y;
    return {width() / 2. + (view[0][0] * x + view[0][1] * y + view[0][2] * p[2]) * scale,
            height() / 2. - (view[1][0] * x + view[1][1] * y + view[1][2] * p[2]) * scale};
}
QPointF SketchView::spatialScreen(const sketch::Vec3 &world) const {
    auto frame = viewFrame();
    auto normal = cross(frame.u, frame.v);
    sketch::Vec3 d{world[0] - frame.origin[0], world[1] - frame.origin[1],
                   world[2] - frame.origin[2]};
    return screen3({dot(frame.u, d), dot(frame.v, d), dot(normal, d)});
}
sketch::Vec2 SketchView::planeOffset(double x, double y) const {
    // The orthographic view ray through camera point (x, y) meets the plane at depth t.
    // Seen almost edge-on the ray is nearly parallel to the plane: project instead.
    double t = std::abs(view[2][2]) > .02 ? -(view[0][2] * x + view[1][2] * y) / view[2][2] : 0.;
    return {view[0][0] * x + view[1][0] * y + view[2][0] * t,
            view[0][1] * x + view[1][1] * y + view[2][1] * t};
}
sketch::Vec2 SketchView::local(QPointF p) const {
    auto offset = planeOffset((p.x() - width() / 2.) / scale, -(p.y() - height() / 2.) / scale);
    return {cameraCenter.x + offset.x, cameraCenter.y + offset.y};
}
void SketchView::panBy(QPointF pixels) {
    auto offset = planeOffset(pixels.x() / scale, -pixels.y() / scale);
    cameraCenter.x -= offset.x;
    cameraCenter.y -= offset.y;
    update();
    syncCamera();
}
bool SketchView::tilted() const {
    return view != identity;
}
void SketchView::applyView(std::array<sketch::Vec3, 3> rows) {
    view = rows;
    if (circleCenter || inputAnchor || arcCenter)
        cursor = snapPoint(local(previous));
    if (arcCenter)
        moveArc(cursor);
    update();
    syncCamera();
}
void SketchView::rotateView(double aboutUp, double aboutRight, double aboutView) {
    auto turned = multiply(
        multiply(rotation(0, aboutRight), multiply(rotation(1, aboutUp), rotation(2, aboutView))),
        view);
    applyView(orthonormal(turned[0], turned[1]));
}
void SketchView::orientView(sketch::Vec3 right, sketch::Vec3 up) {
    auto plane = viewFrame();
    auto normal = cross(plane.u, plane.v);
    auto local = [&](const sketch::Vec3 &a) {
        return sketch::Vec3{dot(plane.u, a), dot(plane.v, a), dot(normal, a)};
    };
    applyView(orthonormal(local(right), local(up)));
}
void SketchView::normalView() {
    applyView(identity);
}
void SketchView::setActivePlane(const QString &p) {
    auto camera = cameraFrame();
    bool keep = tilted();
    activePlane = p;
    if (keep)
        orientView(camera.u, camera.v);
    update();
    syncCamera();
}
sketch::Frame SketchView::cameraFrame() const {
    auto plane = viewFrame();
    if (!tilted())
        return plane;
    auto normal = cross(plane.u, plane.v);
    auto world = [&](const sketch::Vec3 &a) {
        sketch::Vec3 out;
        for (int i = 0; i < 3; ++i)
            out[i] = a[0] * plane.u[i] + a[1] * plane.v[i] + a[2] * normal[i];
        return out;
    };
    auto rows = orthonormal(world(view[0]), world(view[1]));
    sketch::Frame camera;
    camera.origin = plane.origin;
    camera.u = rows[0];
    camera.v = rows[1];
    return camera;
}
void SketchView::drawRound(QPainter &p, sketch::Vec2 center, double radius, double start,
                           double sweep) const {
    bool full = std::abs(sweep) >= tau - 1e-12;
    if (!tilted()) {
        double r = radius * scale;
        auto c = screen(center);
        QRectF box(c.x() - r, c.y() - r, 2 * r, 2 * r);
        if (full)
            p.drawEllipse(box);
        else
            p.drawArc(box, qRound(start * 180 / pi * 16), qRound(sweep * 180 / pi * 16));
        return;
    }
    // Rotated off the plane a circle is seen as an ellipse.
    int steps = std::max(8, int(std::ceil(std::abs(sweep) / tau * 96)));
    QPolygonF points;
    for (int i = 0; i <= steps; ++i) {
        double a = start + sweep * i / steps;
        points << screen({center.x + radius * std::cos(a), center.y + radius * std::sin(a)});
    }
    if (full)
        p.drawPolygon(points);
    else
        p.drawPolyline(points);
}
sketch::Vec2 SketchView::snapPoint(sketch::Vec2 p) const {
    return drawing.snap(p, 8. / scale, property("gridEnabled").toBool() ? .001 : 0);
}
void SketchView::fit() {
    if (drawing.entities.empty()) {
        cameraCenter = {};
        scale = 6000;
        update();
        syncCamera();
        return;
    }
    // Bounds on the screen axes; with the view Normal To these are the plane axes.
    double left = 1e100, right = -1e100, bottom = 1e100, top = -1e100;
    auto include = [&](sketch::Vec2 p, double r = 0.) {
        double x = view[0][0] * p.x + view[0][1] * p.y, y = view[1][0] * p.x + view[1][1] * p.y;
        left = std::min(left, x - r);
        right = std::max(right, x + r);
        bottom = std::min(bottom, y - r);
        top = std::max(top, y + r);
    };
    for (auto &e : drawing.entities)
        if (e.kind == "Point")
            include(e.point);
        else if (e.kind == "Circle" || e.kind == "Arc")
            include(drawing.entity(e.a).point, e.radius);
        else if (sketch::advancedCurve(e.kind)) {
            for (auto point : curveDisplay.value(e.id))
                include(point);
        }
    cameraCenter = planeOffset((left + right) / 2., (bottom + top) / 2.);
    scale = std::clamp(std::min(std::max(40, width() - 96) / std::max(right - left, 1e-9),
                                std::max(40, height() - 144) / std::max(top - bottom, 1e-9)),
                       .01, 1e12);
    update();
    syncCamera();
}
void SketchView::zoomAt(QPointF at, double factor) {
    auto before = local(at);
    scale = std::clamp(scale * factor, .01, 1e12);
    auto after = local(at);
    cameraCenter.x += before.x - after.x;
    cameraCenter.y += before.y - after.y;
    if (circleCenter || inputAnchor || arcCenter)
        cursor = snapPoint(local(previous));
    if (arcCenter)
        moveArc(cursor);
    update();
    syncCamera();
}
sketch::Frame SketchView::viewFrame() const {
    if (!is3D)
        return drawing.frame;
    sketch::Frame frame;
    if (activePlane == "YZ") {
        frame.u = {0, 1, 0};
        frame.v = {0, 0, 1};
    } else if (activePlane == "ZX") {
        frame.u = {0, 0, 1};
        frame.v = {1, 0, 0};
    }
    return frame;
}
bool SketchView::event(QEvent *e) {
    if (e->type() == QEvent::Show)
        lastCamera.clear(); // The 3D view may have moved while the canvas was hidden.
    if (e->type() == QEvent::Resize) {
        bool handled = QWidget::event(e);
        syncCamera();
        return handled;
    }
    if (e->type() == QEvent::FocusOut || e->type() == QEvent::WindowDeactivate) {
        spaceDown = false;
        unsetCursor();
    }
    // Workspace refreshes hide and re-show the 3D view, and the canvas is disabled while
    // the worker is busy. Either moves the keyboard to another widget, where Esc and A
    // would no longer reach the sketch; take it back when the canvas returns.
    if (e->type() == QEvent::FocusOut && editable && (!isVisible() || !isEnabled()))
        keepFocus(true);
    if (e->type() == QEvent::FocusIn)
        keepFocus(false);
    if (refocus && (e->type() == QEvent::Show || e->type() == QEvent::EnabledChange)) {
        bool handled = QWidget::event(e);
        restoreFocus();
        if (refocus)
            QMetaObject::invokeMethod(this, [this] { restoreFocus(); }, Qt::QueuedConnection);
        return handled;
    }
    if (e->type() == QEvent::NativeGesture) {
        auto *g = static_cast<QNativeGestureEvent *>(e);
        if (g->gestureType() == Qt::ZoomNativeGesture)
            zoomAt(g->position(), std::clamp(1. + g->value(), .1, 10.));
        else if (g->gestureType() == Qt::PanNativeGesture)
            panBy(g->delta());
        e->accept();
        return true;
    }
    return QWidget::event(e);
}
void SketchView::syncCamera() {
    if (!overlay)
        return;
    auto frame = viewFrame();
    std::vector<double> camera{cameraCenter.x,   cameraCenter.y,  scale,           double(width()),
                               double(height()), frame.origin[0], frame.origin[1], frame.origin[2],
                               frame.u[0],       frame.u[1],      frame.u[2],      frame.v[0],
                               frame.v[1],       frame.v[2]};
    for (auto &row : view)
        camera.insert(camera.end(), row.begin(), row.end());
    if (camera != lastCamera) {
        lastCamera = camera;
        emit cameraChanged(); // Receivers only schedule a 3D repaint.
    }
}
void SketchView::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    bool dark = palette().color(QPalette::Window).lightness() < 128;
    QColor background = dark ? QColor(23, 30, 40) : QColor(246, 248, 251);
    QColor ink = dark ? QColor(105, 210, 245) : QColor(38, 112, 174);
    if (overlay) {
        // The 3D viewport underneath shows the model, planes and origin.
        syncCamera();
    } else {
        p.fillRect(rect(), background);
        p.setPen(QPen(dark ? QColor(58, 68, 82) : QColor(205, 214, 225), 1));
        auto o = screen({0, 0});
        p.drawLine(QPointF(0, o.y()), QPointF(width(), o.y()));
        p.drawLine(QPointF(o.x(), 0), QPointF(o.x(), height()));
    }

    if (is3D) {
        for (const auto &e : spatialDrawing.entities) {
            bool selected = e.id == selectedId || selectedIds.contains(e.id) ||
                            dimensionOperands.contains(e.id);
            p.setPen(QPen(selected ? QColor(255, 197, 74) : ink, selected ? 3 : 2,
                          e.construction ? Qt::DashLine : Qt::SolidLine));
            if (e.kind == "Point") {
                p.drawEllipse(spatialScreen(e.point), 3, 3);
            } else if (e.kind == "Line") {
                p.drawLine(spatialScreen(spatialDrawing.entity(e.a).point),
                           spatialScreen(spatialDrawing.entity(e.b).point));
            } else if (e.kind == "Arc") {
                p.drawLine(spatialScreen(spatialDrawing.entity(e.a).point),
                           spatialScreen(spatialDrawing.entity(e.b).point));
            } else if (e.kind == "Spline") {
                QPolygonF poly;
                for (const auto &pole : e.poles)
                    poly << spatialScreen(spatialDrawing.entity(pole).point);
                p.drawPolyline(poly);
            }
        }
        // Draw 3D triad and active plane indicator
        p.save();
        int triadX = 50, triadY = height() - 50, len = 28;
        if (tilted()) {
            // Rotated: the world axes as the camera sees them.
            auto frame = viewFrame();
            auto normal = cross(frame.u, frame.v);
            const char *names[] = {"X", "Y", "Z"};
            const QColor colors[] = {QColor(230, 60, 60), QColor(60, 200, 60),
                                     QColor(60, 100, 240)};
            for (int i = 0; i < 3; ++i) {
                sketch::Vec3 axis{};
                axis[i] = 1;
                sketch::Vec3 local{dot(frame.u, axis), dot(frame.v, axis), dot(normal, axis)};
                QPointF tip(triadX + len * dot(view[0], local), triadY - len * dot(view[1], local));
                p.setPen(QPen(colors[i], 2));
                p.drawLine(QPointF(triadX, triadY), tip);
                p.drawText(tip + QPointF(3, 4), names[i]);
            }
        } else {
            p.setPen(QPen(activePlane == "XY" || activePlane == "ZX" ? QColor(230, 60, 60)
                                                                     : QColor(140, 60, 60),
                          2));
            p.drawLine(triadX, triadY, triadX + len, triadY);
            p.drawText(triadX + len + 3, triadY + 4, "X");

            p.setPen(QPen(activePlane == "XY" || activePlane == "YZ" ? QColor(60, 200, 60)
                                                                     : QColor(60, 130, 60),
                          2));
            p.drawLine(triadX, triadY, triadX, triadY - len);
            p.drawText(triadX - 4, triadY - len - 3, "Y");

            p.setPen(QPen(activePlane == "YZ" || activePlane == "ZX" ? QColor(60, 100, 240)
                                                                     : QColor(60, 80, 150),
                          2));
            p.drawLine(triadX, triadY, triadX - int(len * 0.7), triadY + int(len * 0.7));
            p.drawText(triadX - int(len * 0.7) - 10, triadY + int(len * 0.7) + 4, "Z");
        }

        p.setPen(QPen(dark ? Qt::white : Qt::black));
        p.drawText(triadX - 25, triadY - len - 12,
                   QString("Plane: %1 (Tab to switch)").arg(activePlane));
        p.restore();
        return;
    }

    for (auto &e : drawing.entities) {
        bool selected =
            e.id == selectedId || selectedIds.contains(e.id) || dimensionOperands.contains(e.id);
        p.setPen(QPen(selected ? QColor(255, 197, 74) : ink, selected ? 3 : 2,
                      e.construction ? Qt::DashLine : Qt::SolidLine));
        if (e.kind == "Point") {
            auto q = screen(e.point);
            p.drawEllipse(q, 3, 3);
            continue;
        }
        auto a = screen(drawing.entity(e.a).point);
        if (sketch::advancedCurve(e.kind)) {
            QPolygonF poly;
            for (auto point : curveDisplay.value(e.id))
                poly << screen(point);
            p.drawPolyline(poly);
        } else if (e.kind == "Line")
            p.drawLine(a, screen(drawing.entity(e.b).point));
        else
            drawRound(p, drawing.entity(e.a).point, e.radius, e.kind == "Circle" ? 0 : e.start,
                      e.kind == "Circle" ? tau : e.sweep);
    }
    if (tool == "Select / drag" && !selectedId.isEmpty()) {
        auto found = std::find_if(drawing.entities.begin(), drawing.entities.end(),
                                  [&](auto &e) { return e.id == selectedId; });
        if (found != drawing.entities.end()) {
            p.setPen(QPen(QColor(255, 197, 74), 1.5));
            p.setBrush(background);
            auto handle = [&](sketch::Vec2 q) {
                auto at = screen(q);
                p.drawRect(QRectF(at.x() - 4, at.y() - 4, 8, 8));
            };
            if (auto r = sketch::rectangleOf(drawing, selectedId))
                for (auto &id : r->points)
                    handle(drawing.entity(id).point);
            else if (sketch::advancedCurve(found->kind)) {
                QPolygonF polygon;
                for (auto id : sketch::controlPoints(*found)) {
                    auto q = drawing.entity(id).point;
                    handle(q);
                    polygon << screen(q);
                }
                p.drawPolyline(polygon);
            } else if (found->kind == "Circle" || found->kind == "Arc") {
                auto c = drawing.entity(found->a).point;
                if (found->kind == "Circle")
                    for (auto d : std::array<sketch::Vec2, 4>{{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}})
                        handle({c.x + d.x * found->radius, c.y + d.y * found->radius});
            } else if (found->kind == "Line") {
                handle(drawing.entity(found->a).point);
                handle(drawing.entity(found->b).point);
            } else
                handle(found->point);
            p.setBrush(Qt::NoBrush);
        }
    }
    p.setPen(QPen(QColor(255, 197, 74), 2, Qt::DashLine));
    if (circleCenter) {
        double r = sketch::length(*circleCenter, cursor);
        drawRound(p, *circleCenter, r, 0, tau);
        QString units = property("units").toString();
        if (units.isEmpty())
            units = "mm";
        auto at = screen(cursor);
        at.setX(std::clamp(at.x() + 12, 14., std::max(14., width() - 190.)));
        at.setY(std::clamp(at.y() - 15, 48., std::max(48., height() - 35.)));
        p.drawText(at, "R " + QString::number(r / domain::toSI(1, "length", units), 'g', 7) + " " +
                           units);

    } else if (arcCenter && tool == "Arc") {
        auto center = screen(*arcCenter);
        double radius = sketch::length(*arcCenter, arcStart ? *arcStart : cursor);
        auto start = arcStart ? *arcStart : cursor;
        auto first = screen(start);
        p.drawLine(center, first);
        p.drawEllipse(center, 3, 3);
        p.drawEllipse(first, 3, 3);
        if (!arcStart)
            drawRound(p, *arcCenter, radius, 0, tau);
        else if (sketch::length(*arcCenter, cursor) > 1e-9) {
            double end = angle(*arcCenter, cursor);
            p.drawLine(center, screen({arcCenter->x + radius * std::cos(end),
                                       arcCenter->y + radius * std::sin(end)}));
            p.setPen(QPen(QColor(255, 197, 74), 2));
            drawRound(p, *arcCenter, radius, angle(*arcCenter, *arcStart), arcSweep);
        }
        QString units = property("units").toString();
        if (units.isEmpty())
            units = "mm";
        auto at = screen(cursor);
        QString label =
            "R " + QString::number(radius / domain::toSI(1, "length", units), 'g', 7) + " " + units;
        if (arcStart)
            label += " | " + QString::number(std::abs(arcSweep) * 180 / pi, 'g', 6) +
                     QChar(0x00b0) + (arcSweep < 0 ? " CW" : " CCW");
        at.setX(
            std::clamp(at.x() + 12, 14.,
                       std::max(14., width() - p.fontMetrics().horizontalAdvance(label) - 14.)));
        at.setY(std::clamp(at.y() - 15, 48., std::max(48., height() - 55.)));
        p.drawText(at, label);
    } else if (arcCenter) {
        p.drawEllipse(screen(*arcCenter), 3, 3);
        if (arcStart) {
            p.drawLine(screen(*arcCenter), screen(*arcStart));
            p.drawEllipse(screen(*arcStart), 3, 3);
        } else if (tool == "3 Point Arc")
            p.drawLine(screen(*arcCenter), screen(cursor));
        if (auto arc = arcPreview()) {
            p.setPen(QPen(QColor(255, 197, 74), 2));
            drawRound(p, arc->center, arc->radius, arc->start, arc->sweep);
            auto units = property("units").toString();
            if (units.isEmpty())
                units = "mm";
            QString label =
                "R " + QString::number(arc->radius / domain::toSI(1, "length", units), 'g', 7) +
                " " + units + " | " + QString::number(arc->sweep * 180 / pi, 'g', 6) +
                QChar(0x00b0);
            if (tangentSeed)
                label += normalIntent ? " Normal" : " Tangent";
            auto at = screen(cursor);
            at.setX(std::clamp(
                at.x() + 12, 14.,
                std::max(14., width() - p.fontMetrics().horizontalAdvance(label) - 14.)));
            at.setY(std::clamp(at.y() - 15, 48., std::max(48., height() - 55.)));
            p.drawText(at, label);
        }
    } else if (inputAnchor) {
        if (sketch::advancedCurve(tool)) {
            auto inputs = curveInputs;
            inputs.push_back(cursor);
            try {
                sketch::Sketch preview;
                QString id;
                if (tool == "Spline" && inputs.size() >= size_t(curveDegree + 1))
                    id = sketch::createSpline(preview, inputs, curveDegree, curveClosed);
                else if (tool != "Spline" && int(inputs.size()) == sketch::curveInputCount(tool))
                    id = sketch::createCurveInput(preview, tool, inputs);
                else if (tool == "EllipticalArc" && inputs.size() >= 3)
                    id = sketch::createEllipse(preview, inputs[0], inputs[1], inputs[2]);
                if (!id.isEmpty()) {
                    auto &e = preview.entity(id);
                    auto [a, b] = sketch::curveRange(e);
                    QPolygonF polygon;
                    for (int i = 0; i <= 96; ++i)
                        polygon << screen(sketch::curveValue(preview, e, a + (b - a) * i / 96));
                    p.drawPolyline(polygon);
                }
            } catch (const domain::Error &) {
            }
            QPolygonF controls;
            for (auto q : inputs)
                controls << screen(q);
            p.drawPolyline(controls);
        } else if (tool == "Slot") {
            auto inputs = slotInputs;
            inputs.push_back(cursor);
            if (int(inputs.size()) == sketch::slotInputCount(slotMethod)) {
                try {
                    sketch::Sketch preview;
                    sketch::createSlot(preview, slotMethod, inputs);
                    for (auto &e : preview.entities)
                        if (e.kind == "Line")
                            p.drawLine(screen(preview.entity(e.a).point),
                                       screen(preview.entity(e.b).point));
                        else if (e.kind == "Arc")
                            drawRound(p, preview.entity(e.a).point, e.radius, e.start, e.sweep);
                } catch (const domain::Error &) {
                }
            } else
                p.drawLine(screen(*inputAnchor), screen(cursor));
        } else if (tool == "Perimeter Circle") {
            // CM-263: the circle through the clicks so far and the pointer.
            auto inputs = curveInputs;
            inputs.push_back(cursor);
            for (auto q : inputs)
                p.drawEllipse(screen(q), 3, 3);
            if (inputs.size() == 3) {
                try {
                    sketch::Sketch preview;
                    auto &e = preview.entity(sketch::createPerimeterCircle(
                        preview, {inputs[0], inputs[1], inputs[2]}, {}));
                    drawRound(p, preview.entity(e.a).point, e.radius, 0, tau);
                } catch (const domain::Error &) {
                }
            } else
                p.drawLine(screen(*inputAnchor), screen(cursor));
        } else if (tool == "Rectangle") {
            auto inputs = rectangleInputs;
            inputs.push_back(cursor);
            if (int(inputs.size()) == sketch::rectangleInputCount(rectangleMethod)) {
                try {
                    auto corners = sketch::rectangleVertices(rectangleMethod, inputs);
                    QPolygonF polygon;
                    for (auto q : corners)
                        polygon << screen(q);
                    p.drawPolygon(polygon);
                    if (rectangleMethod.contains("Center")) {
                        p.drawLine(screen(corners[0]), screen(corners[2]));
                        p.drawLine(screen(corners[1]), screen(corners[3]));
                    }
                } catch (const domain::Error &) {
                }
            } else
                p.drawLine(screen(*inputAnchor), screen(cursor));
        } else
            p.drawLine(screen(*inputAnchor), screen(cursor));
    }
    if (editable && (tool == "Rectangle" || tool == "Slot" || tool == "Perimeter Circle" ||
                     sketch::advancedCurve(tool))) {
        p.setPen(dark ? QColor(255, 218, 140) : QColor(142, 86, 11));
        p.drawText(QPointF(14, 52), accessibleDescription());
    }
    for (size_t i = 0; i < std::min(size_t(32), inferenceGuides.size()); ++i) {
        auto &c = inferenceGuides[i];
        auto position = [&](QString id) {
            auto &e = drawing.entity(id);
            if (e.kind == "Point")
                return screen(e.point);
            if (e.kind == "Line")
                return (screen(drawing.entity(e.a).point) + screen(drawing.entity(e.b).point)) / 2;
            auto range = sketch::curveRange(e);
            return screen(sketch::curveValue(drawing, e, (range.first + range.second) / 2));
        };
        QPointF a = position(c.a), b = c.b.isEmpty() ? a : position(c.b);
        if (c.b.isEmpty() && drawing.entity(c.a).kind == "Line") {
            auto &line = drawing.entity(c.a);
            a = screen(drawing.entity(line.a).point);
            b = screen(drawing.entity(line.b).point);
        }
        p.setPen(QPen(QColor(45, 145, 255), 1.5, Qt::DashLine));
        p.drawLine(a, b);
        p.drawEllipse(a, 6, 6);
        QString label = (c.kind == "CurveTangent" ? QString("Tangent") : c.kind) + " (unconfirmed)";
        auto at = (a + b) / 2 + QPointF(10, -12 - int(i % 4) * 18);
        QRectF box(
            at + QPointF(-3, -p.fontMetrics().ascent() - 2),
            QSizeF(p.fontMetrics().horizontalAdvance(label) + 6, p.fontMetrics().height() + 4));
        p.fillRect(box, background);
        p.drawText(at, label);
    }
    p.setPen(dark ? QColor(255, 218, 140) : QColor(142, 86, 11));
    QVector<QRectF> dimensionLabels;
    dimensionHits.clear();
    dimensionTexts.clear();
    static const QRegularExpression literal("^[+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)(?:[eE][+-]?["
                                            "0-9]+)?(?:\\s+(?:mm|cm|m|in|deg|rad))?$");
    for (auto &c : drawing.constraints)
        if (sketch::dimensional(c.kind)) {
            auto &e = drawing.entity(c.a);
            auto pos = screen(e.kind == "Point" ? e.point : drawing.entity(e.a).point);
            if (e.kind == "Line") {
                auto end = screen(drawing.entity(e.b).point);
                pos = (pos + end) / 2;
            }
            QString unit = sketch::angularDimension(c.kind) ? "deg" : property("units").toString();
            if (unit.isEmpty())
                unit = "mm";
            double n = c.value /
                       domain::toSI(1, sketch::angularDimension(c.kind) ? "angle" : "length", unit);
            QString expression = c.expression.trimmed();
            bool named = !expression.isEmpty() && !literal.match(expression).hasMatch();
            QString label = c.kind + " " + QString::number(n, 'g', 7) + " " + unit;
            if (c.kind == "CenterlineDiameter")
                label = "Ø " + QString::number(n, 'g', 7) + " " + unit;
            else if (c.kind == "ArcLength")
                label = "Arc length " + QString::number(n, 'g', 7) + " " + unit;
            else if (c.kind == "PathLength")
                label = "Path length " + QString::number(n, 'g', 7) + " " + unit;
            else if (c.kind == "HorizontalOrdinate" || c.kind == "VerticalOrdinate")
                label = (c.kind == "HorizontalOrdinate" ? "X " : "Y ") +
                        QString::number(n, 'g', 7) + " " + unit;
            if (!c.driving)
                label = "(" + label + ")";
            if (named)
                label += " [" + p.fontMetrics().elidedText(expression, Qt::ElideRight, 180) + "]";
            double labelWidth = p.fontMetrics().horizontalAdvance(label);
            double labelHeight = p.fontMetrics().height();
            auto anchor = pos;
            if (c.placement)
                pos = screen(*c.placement) + QPointF(-8, 12);
            pos.setX(std::clamp(pos.x() + 8, 12.0, std::max(12.0, width() - labelWidth - 12)));
            pos.setY(std::clamp(pos.y() - 12, 65.0, std::max(65.0, height() - 35.0)));
            QRectF bounds(pos.x() - 3, pos.y() - p.fontMetrics().ascent() - 2, labelWidth + 6,
                          labelHeight + 4);
            auto base = bounds;
            int rows = std::max(1, int(height() / (labelHeight + 8)));
            for (int row = 0; row < 2 * rows; ++row) {
                auto candidate =
                    base.translated(0, (row % 2 ? 1 : -1) * ((row + 1) / 2) * (labelHeight + 8));
                if (candidate.top() < 48 || candidate.bottom() > height() - 30)
                    continue;
                bool overlaps =
                    std::any_of(dimensionLabels.begin(), dimensionLabels.end(), [&](auto &placed) {
                        return placed.adjusted(-2, -2, 2, 2).intersects(candidate);
                    });
                if (!overlaps) {
                    bounds = candidate;
                    break;
                }
            }
            dimensionLabels.push_back(bounds);
            dimensionHits.insert(c.id, bounds);
            dimensionTexts.insert(c.id, label);
            p.save();
            p.setPen(QPen(dark ? QColor(255, 218, 140, 110) : QColor(142, 86, 11, 110), 1));
            p.drawLine(anchor, bounds.topLeft() + QPointF(0, bounds.height() / 2));
            p.restore();
            p.fillRect(bounds, dark ? QColor(25, 31, 40, 235) : QColor(250, 250, 250, 235));
            p.drawText(bounds.topLeft() + QPointF(3, p.fontMetrics().ascent() + 2), label);
        }
    // Dynamic Mirror: the symmetry symbol (two short bars across the line) at both ends of
    // the mirror line while it is on (T3 p. 21).
    if (!mirrorLine.isEmpty() &&
        std::any_of(drawing.entities.begin(), drawing.entities.end(),
                    [&](auto &e) { return e.id == mirrorLine && e.kind == "Line"; })) {
        auto &axis = drawing.entity(mirrorLine);
        auto a = screen(drawing.entity(axis.a).point), b = screen(drawing.entity(axis.b).point);
        auto along = b - a;
        double size = std::hypot(along.x(), along.y());
        if (size > 1) {
            along /= size;
            QPointF across(-along.y(), along.x());
            p.save();
            p.setPen(QPen(QColor(45, 145, 255), 2));
            for (auto [end, inward] : {std::pair{a, along}, std::pair{b, -along}})
                for (double step : {8.0, 13.0}) {
                    auto centre = end + inward * step;
                    p.drawLine(centre - across * 6, centre + across * 6);
                }
            p.restore();
        }
    }
    // The gray drag trace of a Trim / extend press (T3 p. 11).
    if (trimPressed && trimTrace.size() > 1) {
        p.save();
        p.setPen(QPen(QColor(128, 128, 128), 1.5));
        QPolygonF trail;
        for (auto point : trimTrace)
            trail << screen(point);
        p.drawPolyline(trail);
        p.restore();
    }
    // Display instance count (T3 p. 15): the number of instances of each sketch pattern that
    // shows it, at a circular pattern's centre or at a linear pattern's first seed.
    instanceCounts.clear();
    for (auto value : drawing.edits) {
        auto record = value.toMap();
        auto definition = record.value("definition").toMap();
        auto parameters = definition.value("parameters").toMap();
        if (!parameters.value("display_count").toBool())
            continue;
        bool circular = record.value("mode").toString() == "Circular pattern";
        int total = circular ? int(parameters.value("count").toInteger())
                             : int(parameters.value("count1").toInteger() *
                                   parameters.value("count2").toInteger());
        sketch::Vec2 anchor{parameters.value("center_x").toDouble(),
                            parameters.value("center_y").toDouble()};
        if (!circular) {
            auto seeds = definition.value("entities").toArray();
            auto seed =
                std::find_if(drawing.entities.begin(), drawing.entities.end(), [&](auto &e) {
                    return !seeds.isEmpty() && e.id == seeds.first().toString();
                });
            if (seed == drawing.entities.end())
                continue;
            anchor = drawing.entity(seed->a).point;
        }
        QString label = QString::number(total) + " instances";
        instanceCounts.append(label);
        auto at = screen(anchor) + QPointF(10, 18);
        QRectF box(
            at + QPointF(-3, -p.fontMetrics().ascent() - 2),
            QSizeF(p.fontMetrics().horizontalAdvance(label) + 6, p.fontMetrics().height() + 4));
        p.save();
        p.fillRect(box, dark ? QColor(25, 31, 40, 235) : QColor(250, 250, 250, 235));
        p.setPen(dark ? QColor(140, 200, 255) : QColor(20, 90, 170));
        p.drawRect(box);
        p.drawText(at, label);
        p.restore();
    }
    p.setPen(palette().color(QPalette::WindowText));
    p.drawText(QRect(14, 10, width() - 28, 30), Qt::TextWordWrap,
               present ? drawing.name + (editable ? " · Editing · " + tool : "")
                       : "Choose Sketch to start");
    if (editable && tool == "Smart Dimension") {
        p.drawText(QRect(14, height() - 48, width() - 28, 44), Qt::TextWordWrap, dimensionPrompt);
    } else if (editable && arcTool()) {
        p.drawText(QRect(14, height() - 42, width() - 28, 38), Qt::TextWordWrap, arcPrompt());
    } else if (editable && (tool == "Line" || tool == "Polyline")) {
        p.drawText(QRect(14, height() - 42, width() - 28, 38), Qt::TextWordWrap,
                   "Click vertices · Move away and return to the last endpoint for Tangent Arc · "
                   "Click the tool again to select");
    } else if (editable && drawing.entities.empty() && !circleCenter && !inputAnchor)
        p.drawText(QRect(14, height() - 32, width() - 28, 24),
                   tool == "Select / drag" ? "Choose a sketch tool above"
                                           : "Click to place geometry · Esc to select");
}
bool SketchView::arcTool() const {
    return tool == "Arc" || tool == "3 Point Arc" || tool == "Tangent Arc";
}
QString SketchView::arcPrompt() const {
    if (tool == "3 Point Arc") {
        if (!arcCenter)
            return "3 Point Arc: click the start point · Esc to select";
        if (!arcStart)
            return "Move/click the end point, then move to bend the arc · Esc to cancel";
        return arcPreview() ? "Move to size the bend/radius, then click to finish · Esc to cancel"
                            : "Move off the chord to make a nondegenerate arc · Esc to cancel";
    }
    if (tool == "Tangent Arc") {
        if (!tangentSeed)
            return "Tangent Arc: choose a line/arc endpoint (select the source curve at shared "
                   "endpoints)";
        return arcPreview()
                   ? "Click or release to finish · Return to the start to change tangent/normal "
                     "intent · Esc to cancel"
                   : "Move away along the tangent or normal, then bend the arc · Esc to cancel";
    }
    if (!arcCenter)
        return "Centerpoint arc: click the center · Esc to select";
    if (!arcStart)
        return "Move/click the start point to size radius/angle, or drag/release · Esc to cancel";
    if (!arcPreview())
        return "Move around the center to choose an end point (between 0 and 360 degrees) · Esc to "
               "cancel";
    return "Click the end point to finish the arc · Esc to cancel";
}
std::optional<sketch::ArcConstruction> SketchView::arcPreview() const {
    if (!arcCenter)
        return {};
    if (tool == "3 Point Arc")
        return arcStart ? sketch::threePointArc(*arcCenter, *arcStart, cursor) : std::nullopt;
    if (tool == "Tangent Arc")
        return tangentDirection ? sketch::tangentArc(*arcCenter, *tangentDirection, cursor)
                                : std::nullopt;
    if (!arcStart || sketch::length(*arcCenter, cursor) <= 1e-9 || std::abs(arcSweep) <= 1e-8 ||
        std::abs(arcSweep) >= tau - 1e-8)
        return {};
    double start = angle(*arcCenter, *arcStart);
    if (arcSweep < 0)
        start += arcSweep;
    return sketch::ArcConstruction{*arcCenter, sketch::length(*arcCenter, *arcStart),
                                   std::remainder(start, tau), std::abs(arcSweep),
                                   arcSweep < 0 ? 1 : 0};
}
std::optional<SketchView::Endpoint> SketchView::endpointAt(QPointF at) const {
    std::optional<Endpoint> found;
    double best = 8.;
    bool ambiguous = false;
    for (auto &e : drawing.entities)
        if (e.kind == "Line" || e.kind == "Arc")
            for (int end = 0; end < 2; ++end) {
                auto point = sketch::curveEnd(drawing, e, end);
                double distance = QLineF(at, screen(point)).length();
                if (distance > 8)
                    continue;
                if (e.id == selectedId)
                    return Endpoint{e.id, end, point, sketch::outgoing(drawing, e, end)};
                if (distance < best - 0.1) {
                    found = Endpoint{e.id, end, point, sketch::outgoing(drawing, e, end)};
                    best = distance;
                    ambiguous = false;
                } else if (found && std::abs(distance - best) <= 0.1 && found->curve != e.id)
                    ambiguous = true;
            }
    return ambiguous ? std::nullopt : found;
}
void SketchView::beginTangent(QString curve, int end) {
    auto &e = drawing.entity(curve);
    tangentSeed =
        Endpoint{curve, end, sketch::curveEnd(drawing, e, end), sketch::outgoing(drawing, e, end)};
    arcCenter = tangentSeed->point;
    cursor = *arcCenter;
    tangentDirection.reset();
    normalIntent = false;
    setAccessibleDescription(arcPrompt());
    update();
}
void SketchView::continueFrom(QString curve, int end) {
    auto &e = drawing.entity(curve);
    continuation =
        Endpoint{curve, end, sketch::curveEnd(drawing, e, end), sketch::outgoing(drawing, e, end)};
    continuationAway = false;
}
void SketchView::finishArc() {
    auto arc = arcPreview();
    if (!arc)
        return;
    auto source = tangentSeed;
    bool normal = normalIntent;
    cancelPointerInput();
    if (source)
        emit arcJoined(arc->center.x, arc->center.y, arc->radius, arc->start, arc->sweep,
                       source->curve, arc->originalStart, source->end, normal);
    else
        emit arcCreated(arc->center.x, arc->center.y, arc->radius, arc->start, arc->sweep);
}
void SketchView::moveArc(sketch::Vec2 at) {
    cursor = at;
    if (tool == "Tangent Arc" && tangentSeed) {
        if (sketch::length(*arcCenter, at) <= 8. / scale) {
            tangentDirection.reset();
            normalIntent = false;
        } else if (!tangentDirection) {
            auto t = tangentSeed->direction;
            sketch::Vec2 delta{at.x - arcCenter->x, at.y - arcCenter->y}, n{-t.y, t.x};
            double along = delta.x * t.x + delta.y * t.y, across = delta.x * n.x + delta.y * n.y;
            normalIntent = std::abs(across) > std::abs(along);
            auto v = normalIntent ? n : t;
            double sign = (normalIntent ? across : along) < 0 ? -1 : 1;
            tangentDirection = sketch::Vec2{v.x * sign, v.y * sign};
        }
    } else if (tool == "Arc" && arcStart && sketch::length(*arcCenter, cursor) > 1e-9) {
        double next = angle(*arcCenter, cursor);
        arcSweep = std::clamp(arcSweep + std::remainder(next - arcLastAngle, tau), -tau, tau);
        arcLastAngle = next;
    }
}
QString SketchView::pick(QPointF p, bool curvesOnly) const {
    if (is3D) {
        QString best;
        double d = 12;
        for (const auto &e : spatialDrawing.entities) {
            if (e.kind == "Point") {
                double distance = QLineF(p, spatialScreen(e.point)).length();
                if (distance < d) {
                    d = distance;
                    best = e.id;
                }
            }
        }
        if (!best.isEmpty())
            return best;
        for (const auto &e : spatialDrawing.entities) {
            if (e.kind == "Line") {
                auto a = spatialScreen(spatialDrawing.entity(e.a).point);
                auto b = spatialScreen(spatialDrawing.entity(e.b).point);
                auto ab = b - a;
                double n = QPointF::dotProduct(ab, ab);
                double t = n > 0 ? std::clamp(QPointF::dotProduct(p - a, ab) / n, 0., 1.) : 0.;
                double distance = QLineF(p, a + t * ab).length();
                if (distance < d) {
                    d = distance;
                    best = e.id;
                }
            }
        }
        return best;
    }
    QString best;
    double d = 9;
    // Endpoints have priority over adjacent curves within the pick radius.
    for (auto &e : drawing.entities)
        if (e.kind == "Point" && !curvesOnly) {
            double distance = QLineF(p, screen(e.point)).length();
            if (distance < d) {
                d = distance;
                best = e.id;
            }
        }
    if (!best.isEmpty())
        return best;
    for (auto &e : drawing.entities) {
        double distance = 1e20;
        if (e.kind == "Point" && curvesOnly)
            continue;
        if (e.kind == "Point")
            distance = QLineF(p, screen(e.point)).length();
        else {
            auto a = screen(drawing.entity(e.a).point);
            if (sketch::advancedCurve(e.kind)) {
                auto points = curveDisplay.constFind(e.id);
                if (points == curveDisplay.cend() || points->empty())
                    continue;
                auto a = screen(points->front());
                for (size_t i = 1; i < points->size(); ++i) {
                    auto b = screen((*points)[i]), v = b - a;
                    double n = QPointF::dotProduct(v, v);
                    double t = n > 0 ? std::clamp(QPointF::dotProduct(p - a, v) / n, 0., 1.) : 0.;
                    distance = std::min(distance, QLineF(p, a + t * v).length());
                    a = b;
                }
            } else if (e.kind == "Line") {
                auto b = screen(drawing.entity(e.b).point);
                auto ab = b - a;
                double t = std::clamp(QPointF::dotProduct(p - a, ab) / QPointF::dotProduct(ab, ab),
                                      0.0, 1.0);
                distance = QLineF(p, a + t * ab).length();
            } else if (tilted()) {
                // Rotated: the nearest point on the circle, measured on the screen.
                auto c = drawing.entity(e.a).point, v = local(p);
                double along = std::atan2(v.y - c.y, v.x - c.x);
                distance = QLineF(p, screen({c.x + e.radius * std::cos(along),
                                             c.y + e.radius * std::sin(along)}))
                               .length();
                if (e.kind == "Arc" &&
                    std::fmod(along - e.start + 12.566370614359172, 6.283185307179586) > e.sweep)
                    distance = 1e20;
            } else {
                distance = std::abs(QLineF(p, a).length() - e.radius * scale);
                if (e.kind == "Arc") {
                    auto v = local(p);
                    auto c = drawing.entity(e.a).point;
                    double t =
                        std::fmod(std::atan2(v.y - c.y, v.x - c.x) - e.start + 12.566370614359172,
                                  6.283185307179586);
                    if (t > e.sweep)
                        distance = 1e20;
                }
            }
        }
        if (distance < d) {
            d = distance;
            best = e.id;
        }
    }
    return best;
}
void SketchView::mousePressEvent(QMouseEvent *e) {
    setFocus();
    previous = e->pos();
    // Alt+left moves the view over the 3D model (trackpads), as in the 3D view.
    if (e->button() != Qt::LeftButton || spaceDown ||
        (overlay && (e->modifiers() & Qt::AltModifier)))
        return;
    if (editable && tool == "Smart Dimension") {
        auto at = local(e->position());
        emit dimensionPicked(pick(e->position()), at.x, at.y);
        return;
    }
    if (editable && tool == "Select / drag")
        for (auto &hit : dimensionHits)
            if (hit.contains(e->position()))
                return;
    pressedAt = e->pos();
    primitivePressed = false;
    if (editable && tool == "Trim / extend") {
        // A click trims (on release); a press and drag traces (Power trim) or drags a curve
        // to another (Trim to closest).
        trimPressed = true;
        trimTrace = {local(e->position())};
        pressedPick = pick(e->position(), true);
        trimEnd.clear();
        trimEndCurve.clear();
        if (auto end = endpointAt(e->position());
            end && drawing.entity(end->curve).kind == "Line") {
            auto &line = drawing.entity(end->curve);
            trimEnd = end->end == 0 ? line.a : line.b;
            trimEndCurve = end->curve;
        }
        return;
    }
    if (editable && tool != "Select / drag") {
        if (arcTool()) {
            arcPressed = true;
            arcPressStage = arcCenter ? (arcStart ? 2 : 1) : 0;
            auto at = snapPoint(local(e->position()));
            cursor = at;
            if (tool == "Tangent Arc") {
                if (!tangentSeed) {
                    tangentSeed = endpointAt(e->position());
                    if (tangentSeed) {
                        arcCenter = tangentSeed->point;
                        cursor = *arcCenter;
                    }
                } else {
                    moveArc(at);
                    finishArc();
                }
            } else if (!arcCenter) {
                arcCenter = at;
                arcSweep = 0;
            } else if (!arcStart) {
                if (sketch::length(*arcCenter, at) > 1e-9) {
                    arcStart = at;
                    arcLastAngle = angle(*arcCenter, at);
                    arcSweep = 0;
                }
            } else {
                moveArc(at);
                finishArc();
            }
            setAccessibleDescription(arcPrompt());
            update();
        } else if (tool == "Circle") {
            secondPress = circleCenter.has_value();
            primitivePressed = true;
            if (secondPress)
                finishCircle(e->position());
            else {
                circleCenter = snapPoint(local(e->position()));
                cursor = *circleCenter;
                update();
            }
        } else {
            secondPress = inputAnchor.has_value();
            primitivePressed = tool == "Rectangle" || tool == "Line" || tool == "Slot" ||
                               sketch::advancedCurve(tool);
            auto p = snapPoint(local(e->position()));
            pressedPick = pick(e->position());
            if (!((sketch::advancedCurve(tool) && !curveInputs.empty() &&
                   sketch::length(p, curveInputs.back()) < 1e-9) ||
                  (tool == "Rectangle" && rectangleInputs.size() == 2 &&
                   sketch::length(p, rectangleInputs.back()) < 1e-9) ||
                  (tool == "Slot" && !slotInputs.empty() &&
                   sketch::length(p, slotInputs.back()) < 1e-9)))
                emit clicked(p.x, p.y);
        }
        return;
    }
    auto id = pick(e->position());
    // Ctrl/Cmd-click or Shift-click adds to the selection or removes from it, in pick order,
    // as in SOLIDWORKS; it starts no drag. A modified click on empty space keeps the
    // selection.
    if (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::ShiftModifier)) {
        if (!id.isEmpty())
            emit selectionToggled(id);
        else if (overlay && editable)
            emit modelClicked(e->position(), e->modifiers());
        return;
    }
    emit selected(id);
    if (overlay && editable && id.isEmpty())
        emit modelClicked(e->position(), e->modifiers());
    if (editable && !id.isEmpty()) {
        dragging = id;
        lastDragGlobal = e->globalPosition().toPoint();
        auto p = local(e->position());
        emit dragStarted(id, p.x, p.y);
    }
}
void SketchView::mouseMoveEvent(QMouseEvent *e) {
    auto mods = e->modifiers();
    bool middle = e->buttons() & Qt::MiddleButton;
    bool altLeft = overlay && (e->buttons() & Qt::LeftButton) && (mods & Qt::AltModifier);
    bool spacePan = spaceDown && (e->buttons() & Qt::LeftButton);
    if (middle || altLeft || spacePan) {
        auto d = e->position() - previous;
        // SP-S: over the 3D view the SolidWorks mouse applies while sketching: middle rotates,
        // Ctrl+middle pans, Shift+middle zooms; Alt+left rotates and Alt+Shift+left pans for
        // trackpads. The flat canvas (no 3D view) keeps middle-button panning.
        bool panning = spacePan || !overlay ||
                       (middle && (mods & (Qt::ControlModifier | Qt::MetaModifier))) ||
                       (altLeft && (mods & Qt::ShiftModifier));
        bool zooming = !panning && middle && (mods & Qt::ShiftModifier);
        if (panning)
            panBy(d);
        else if (zooming)
            zoomAt(QPointF(width() / 2., height() / 2.), std::exp(-d.y() * .01));
        else
            rotateView(d.x() * .5, d.y() * .5);
    }
    previous = e->pos();
    if (editable && tool == "Smart Dimension" && e->buttons() == Qt::NoButton) {
        auto at = local(e->position());
        emit dimensionMoved(at.x, at.y);
    }
    if (editable && continuation && (tool == "Line" || tool == "Polyline") &&
        !(e->buttons() & Qt::MiddleButton) && !spaceDown) {
        double distance = QLineF(e->position(), screen(continuation->point)).length();
        if (distance > 20)
            continuationAway = true;
        else if (continuationAway && distance <= 8) {
            auto next = *continuation;
            continuation.reset();
            emit tangentTransition(next.curve, next.end);
        }
    }
    if (editable && arcCenter) {
        moveArc(snapPoint(local(e->position())));
        if (accessibleDescription() != arcPrompt())
            setAccessibleDescription(arcPrompt());
        update();
    }
    if (editable && (circleCenter || inputAnchor)) {
        cursor = snapPoint(local(e->position()));
        update();
    }
    if (trimPressed && (e->buttons() & Qt::LeftButton)) {
        auto p = local(e->position());
        if (QLineF(screen(trimTrace.back()), e->position()).length() >= 2) {
            trimTrace.push_back(p);
            update();
        }
    }
    if (!dragging.isEmpty() && (e->buttons() & Qt::LeftButton)) {
        lastDragGlobal = e->globalPosition().toPoint();
        auto p = local(e->position());
        emit dragged(dragging, p.x, p.y);
    }
}
void SketchView::finishCircle(QPointF at) {
    if (!circleCenter)
        return;
    auto center = *circleCenter, end = snapPoint(local(at));
    double r = sketch::length(center, end);
    if (r > 1e-9) {
        circleCenter.reset();
        emit circleCreated(center.x, center.y, r);
    }
    update();
}
void SketchView::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && arcPressed) {
        arcPressed = false;
        if (arcCenter &&
            QLineF(pressedAt, e->position()).length() >= QApplication::startDragDistance()) {
            auto at = snapPoint(local(e->position()));
            if (tool == "Tangent Arc") {
                moveArc(at);
                finishArc();
            } else if (arcPressStage == 0 && !arcStart && sketch::length(*arcCenter, at) > 1e-9) {
                arcStart = at;
                arcLastAngle = angle(*arcCenter, at);
                arcSweep = 0;
                cursor = at;
            }
        }
        setAccessibleDescription(arcPrompt());
        update();
        return;
    }
    if (e->button() != Qt::LeftButton)
        return;
    if (trimPressed) {
        trimPressed = false;
        auto path = std::exchange(trimTrace, {});
        if (QLineF(pressedAt, e->position()).length() < QApplication::startDragDistance()) {
            auto p = snapPoint(path.front());
            emit clicked(p.x, p.y);
        } else {
            path.push_back(local(e->position()));
            QVector<double> flat;
            for (auto point : path)
                flat << point.x << point.y;
            emit traced(pressedPick, pick(e->position(), true), flat);
        }
        update();
        return;
    }
    if (primitivePressed &&
        (!secondPress || tool == "Rectangle" || tool == "Slot" || sketch::advancedCurve(tool)) &&
        QLineF(pressedAt, e->position()).length() >= QApplication::startDragDistance()) {
        if (tool == "Circle")
            finishCircle(e->position());
        else if (inputAnchor) {
            auto p = snapPoint(local(e->position()));
            emit clicked(p.x, p.y);
            // SolidWorks click-drag: one line, no chain; the tool stays active.
            if (tool == "Line")
                emit chainEnded();
        }
    }
    primitivePressed = false;
    if (!dragging.isEmpty()) {
        if (e->globalPosition().toPoint() != lastDragGlobal) {
            auto p = local(e->position());
            emit dragged(dragging, p.x, p.y);
        }
        dragging.clear();
        emit dragFinished();
    }
}
void SketchView::wheelEvent(QWheelEvent *e) {
    if (!e->pixelDelta().isNull() && !(e->modifiers() & Qt::ControlModifier)) {
        panBy(e->pixelDelta());
        if (circleCenter || inputAnchor)
            cursor = snapPoint(local(previous));
    } else
        zoomAt(e->position(), std::exp(e->angleDelta().y() / 1000.));
    e->accept();
}
void SketchView::mouseDoubleClickEvent(QMouseEvent *e) {
    // The first press of the double-click placed the vertex; this ends the chain.
    if (editable && e->button() == Qt::LeftButton && (tool == "Line" || tool == "Polyline")) {
        emit chainEnded();
        return;
    }
    if (editable && e->button() == Qt::LeftButton)
        for (auto i = dimensionHits.cbegin(); i != dimensionHits.cend(); ++i)
            if (i.value().contains(e->position())) {
                emit dimensionEditRequested(i.key());
                return;
            }
    if (e->button() == Qt::LeftButton)
        emit editRequested(pick(e->position()));
}
void SketchView::contextMenuEvent(QContextMenuEvent *e) {
    auto id = pick(e->pos());
    emit selected(id);
    QMenu menu(this);
    if (editable && (tool == "Line" || tool == "Polyline")) {
        auto *end = menu.addAction("End chain");
        end->setEnabled(inputAnchor.has_value());
        connect(end, &QAction::triggered, this, &SketchView::chainEnded);
        menu.addSeparator();
    }
    auto *edit = menu.addAction("Edit sketch");
    bool rectangle = !id.isEmpty() && sketch::rectangleOf(drawing, id).has_value();
    auto *remove = menu.addAction(rectangle ? "Delete rectangle" : "Delete selection");
    remove->setEnabled(editable && !id.isEmpty());
    auto *fitAction = menu.addAction("Zoom to fit");
    auto *normal = menu.addAction("Normal To");
    normal->setEnabled(tilted());
    auto *chosen = menu.exec(e->globalPos());
    if (chosen == edit)
        emit editRequested(id);
    else if (chosen == remove)
        emit deleteRequested();
    else if (chosen == fitAction)
        fit();
    else if (chosen == normal)
        normalView();
}
void SketchView::keyPressEvent(QKeyEvent *e) {
    if (is3D && e->key() == Qt::Key_Tab) {
        emit planeSwitched();
        e->accept();
        return;
    }
    if (e->key() == Qt::Key_Escape)
        emit canceled();
    else if (editable && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) &&
             tool == "Spline")
        emit completePrimitive();
    else if (e->key() == Qt::Key_Space) {
        spaceDown = true;
        setCursor(Qt::OpenHandCursor);
        e->accept();
    } else if (e->key() == Qt::Key_F)
        fit();
    else if (editable && e->key() == Qt::Key_A && e->modifiers() == Qt::NoModifier)
        emit lineArcToggled();
    else if (overlay && (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right ||
                         e->key() == Qt::Key_Up || e->key() == Qt::Key_Down)) {
        // SolidWorks arrow keys: rotate 15 degrees, Shift 90; Alt+Left/Right turn about the
        // view direction.
        double step = e->modifiers() & Qt::ShiftModifier ? 90 : 15;
        double sign = e->key() == Qt::Key_Left || e->key() == Qt::Key_Up ? -1 : 1;
        if (e->modifiers() & Qt::AltModifier) {
            if (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right)
                rotateView(0, 0, -sign * step);
        } else if (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right)
            rotateView(sign * step, 0);
        else
            rotateView(0, sign * step);
        e->accept();
    } else if (editable && (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace))
        emit deleteRequested();
    else
        QWidget::keyPressEvent(e);
}
void SketchView::keyReleaseEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_Space) {
        spaceDown = false;
        unsetCursor();
        e->accept();
    } else
        QWidget::keyReleaseEvent(e);
}
} // namespace cad

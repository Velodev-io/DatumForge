#pragma once
#include "sketch/ArcGeometry.hpp"
#include "sketch/Sketch.hpp"
#include "sketch/SpatialSketch.hpp"
#include <QWidget>
#include <array>
#include <optional>
class QPainter;
namespace cad {
class SketchView : public QWidget {
    Q_OBJECT
    sketch::Sketch drawing;
    bool is3D = false;
    QString activePlane = "XY";
    sketch::SpatialSketch spatialDrawing;
    QMap<QString, std::vector<sketch::Vec2>> curveDisplay;
    QString selectedId, dragging;
    // Every selected entity, in pick order, drawn in the selection colour (CM1 picking).
    QStringList selectedIds;
    QStringList dimensionOperands;
    QString dimensionPrompt;
    QMap<QString, QRectF> dimensionHits;
    // The text of each dimension label as last painted, by constraint id.
    QMap<QString, QString> dimensionTexts;
    // Display instance count: the labels of the sketch patterns that show it, as painted.
    QStringList instanceCounts;
    // Dynamic Mirror while drawing: the mirror line, marked at both ends.
    QString mirrorLine;
    std::vector<sketch::Constraint> inferenceGuides;
    double scale = 6000;
    sketch::Vec2 cameraCenter;
    bool editable = false;
    bool present = false;
    // SP-B: drawn transparently over the 3D viewport, which follows this camera.
    bool overlay = false;
    std::vector<double> lastCamera;
    // SP-S: the camera may be rotated off the sketch plane (SolidWorks lets the view rotate
    // while sketching). Rows are the screen right, screen up and toward-viewer axes in plane
    // coordinates (u, v, normal); the identity is Normal To. The view is orthographic, so
    // plane and screen stay related by an affine map and drawing and picking keep working
    // on the plane under the cursor.
    std::array<sketch::Vec3, 3> view{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    bool tilted() const;
    void applyView(std::array<sketch::Vec3, 3> rows);
    // Plane offset (metres) seen at camera offset (x, y) metres from the view centre.
    sketch::Vec2 planeOffset(double x, double y) const;
    void panBy(QPointF pixels);
    // Screen position of a point in plane coordinates with a height along the normal.
    QPointF screen3(sketch::Vec3 p) const;
    // Screen position of a 3D sketch point (world metres) seen from the active plane.
    QPointF spatialScreen(const sketch::Vec3 &world) const;
    // Circle or arc through screen(): an ellipse once the view is rotated.
    void drawRound(QPainter &p, sketch::Vec2 center, double radius, double start,
                   double sweep) const;
    // Overlay mode: tells the 3D view when the 2D camera moved. Called wherever the camera
    // changes and again at paint time, so registration never waits for a repaint.
    void syncCamera();
    QString tool = "Select / drag";
    QString rectangleMethod = "Corner";
    std::vector<sketch::Vec2> rectangleInputs;
    QString slotMethod = "Straight";
    std::vector<sketch::Vec2> slotInputs;
    std::vector<sketch::Vec2> curveInputs;
    int curveDegree = 3;
    bool curveClosed = false;
    std::optional<sketch::Vec2> circleCenter, inputAnchor;
    std::optional<sketch::Vec2> arcCenter, arcStart;
    double arcLastAngle = 0, arcSweep = 0;
    struct Endpoint {
        QString curve;
        int end = 0;
        sketch::Vec2 point, direction;
    };
    std::optional<Endpoint> tangentSeed;
    std::optional<sketch::Vec2> tangentDirection;
    bool normalIntent = false, arcPressed = false;
    int arcPressStage = 0;
    std::optional<Endpoint> continuation;
    bool continuationAway = false;
    sketch::Vec2 cursor;
    QPoint previous, pressedAt;
    QPoint lastDragGlobal;
    QString pressedPick;
    // Trim / extend: the press, the drag trace in sketch coordinates and the line or arc end
    // pressed, if any.
    bool trimPressed = false;
    std::vector<sketch::Vec2> trimTrace;
    QString trimEnd, trimEndCurve;
    bool primitivePressed = false, secondPress = false, spaceDown = false;
    // The canvas held the keyboard when a refresh hid or disabled it for a moment.
    bool refocus = false;
    void keepFocus(bool wanted);
    void restoreFocus();
    void zoomAt(QPointF at, double factor);
    void finishCircle(QPointF at);
    void moveArc(sketch::Vec2 at);
    QString arcPrompt() const;
    bool arcTool() const;
    std::optional<sketch::ArcConstruction> arcPreview() const;
    std::optional<Endpoint> endpointAt(QPointF position) const;
    void finishArc();

  protected:
    bool event(QEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

  public:
    explicit SketchView(QWidget *parent = nullptr);
    void showSketch(sketch::Sketch sketch, QString selected, bool editing);
    // The whole selection, in pick order, for the highlight. The first id stays selectedId.
    void setSelectedIds(QStringList ids);
    QStringList selection() const {
        return selectedIds;
    }
    void clearSketch();
    void showInferenceGuides(std::vector<sketch::Constraint> guides);
    void showDimensionInput(QStringList operands, QString prompt);
    void setTool(QString name);
    void setDynamicMirrorLine(QString line) {
        if (line != mirrorLine) {
            mirrorLine = line;
            update();
        }
    }
    QString dynamicMirrorLine() const {
        return mirrorLine;
    }
    void setInputAnchor(std::optional<sketch::Vec2> anchor);
    void setRectangleInput(QString method, std::vector<sketch::Vec2> inputs);
    void setSlotInput(QString method, std::vector<sketch::Vec2> inputs);
    void setCurveInput(QString kind, std::vector<sketch::Vec2> inputs, int degree, bool closed);
    bool cancelPointerInput();
    bool sizingCircle() const {
        return circleCenter.has_value();
    }
    bool sizingArc() const {
        return arcCenter.has_value();
    }
    void beginTangent(QString curve, int end);
    void continueFrom(QString curve, int end);
    // Curve end a Line/Polyline chain continues from, if a chain is live.
    std::optional<std::pair<QString, int>> chainEnd() const {
        return continuation ? std::optional(std::pair{continuation->curve, continuation->end})
                            : std::nullopt;
    }
    QPointF screen(sketch::Vec2 p) const;
    sketch::Vec2 local(QPointF p) const;
    QString pick(QPointF p, bool curvesOnly = false) const;
    // Entity under the pointer at the last click-tool press (CM-263 Perimeter Circle).
    QString pressedEntity() const {
        return pressedPick;
    }
    // The line end under the last Trim / extend press: its point and its line, or empty.
    QString trimPressedEnd() const {
        return trimEnd;
    }
    QString trimPressedEndCurve() const {
        return trimEndCurve;
    }
    QRectF dimensionLabelRect(QString id) const {
        return dimensionHits.value(id);
    }
    // The dimension labels as last painted.
    QStringList dimensionLabels() const {
        return dimensionTexts.values();
    }
    QStringList instanceCountLabels() const {
        return instanceCounts;
    }
    void fit();
    sketch::Vec2 snapPoint(sketch::Vec2 point) const;
    void setOverlay(bool enabled) {
        overlay = enabled;
        update();
    }
    bool overlayMode() const {
        return overlay;
    }
    // Plane the canvas draws on, in world metres: the sketch frame, or the active
    // principal plane of a 3D sketch.
    sketch::Frame viewFrame() const;
    // SP-S: the camera's world frame: plane origin, screen right and screen up. Equals
    // viewFrame() while the view is Normal To the plane.
    sketch::Frame cameraFrame() const;
    bool normalToPlane() const {
        return !tilted();
    }
    // Rotates the view about the screen up, screen right and view axes (degrees), as the
    // 3D view does for a middle-button drag.
    void rotateView(double aboutUp, double aboutRight, double aboutView = 0);
    // Orients the view to world screen axes (a standard view) or back Normal To the plane.
    void orientView(sketch::Vec3 right, sketch::Vec3 up);
    void normalView();
    sketch::Vec2 viewCenter() const {
        return cameraCenter;
    }
    double pixelsPerMetre() const {
        return scale;
    }
    void set3D(bool enabled) {
        if (enabled != is3D)
            view = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}; // A new session starts Normal To.
        is3D = enabled;
        update();
    }
    bool is3DMode() const {
        return is3D;
    }
    // Tab in a 3D sketch: Normal To the new plane, or the same rotated view of the model.
    void setActivePlane(const QString &p);
    QString currentActivePlane() const {
        return activePlane;
    }
    void setSpatialDrawing(const sketch::SpatialSketch &s) {
        spatialDrawing = s;
        update();
    }
  signals:
    // Plane, centre, zoom or size changed since the last paint.
    void cameraChanged();
    void planeSwitched();
    void clicked(double x, double y);
    // Trim / extend: a press and drag across the canvas. `pressed` and `released` are the
    // curves under the press and the release; `trace` is x0, y0, x1, y1, ... in sketch units.
    void traced(QString pressed, QString released, QVector<double> trace);
    void completePrimitive();
    void selected(QString id);
    // Ctrl/Cmd-click or Shift-click on an entity: add it to the selection or remove it.
    void selectionToggled(QString id);
    // Over the 3D view, a selection click that hits no sketch entity: the model below may
    // take it (model edges, vertices and faces picked for Convert Entities while sketching).
    void modelClicked(QPointF position, Qt::KeyboardModifiers modifiers);
    void dragged(QString point, double x, double y);
    void circleCreated(double x, double y, double radius);
    void arcCreated(double x, double y, double radius, double start, double sweep);
    void arcJoined(double x, double y, double radius, double start, double sweep, QString source,
                   int ownEnd, int sourceEnd, bool normal);
    void tangentTransition(QString source, int end);
    // Double-click, End chain or a click-drag line: the chain stops, the tool stays.
    void chainEnded();
    // A: switch a live chain between Line and Tangent Arc.
    void lineArcToggled();
    void dragStarted(QString entity, double x, double y);
    void dragFinished();
    void dragCanceled();
    void editRequested(QString entity);
    void dimensionEditRequested(QString constraint);
    void dimensionPicked(QString entity, double x, double y);
    void dimensionMoved(double x, double y);
    void deleteRequested();
    void canceled();
};
} // namespace cad

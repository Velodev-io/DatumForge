#pragma once
#include "model/DatumGeometry.hpp"
#include "protocol/Client.hpp"
#include <QElapsedTimer>
#include <QLabel>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QPointer>
#include <utility>
namespace cad {
struct DisplayDatum {
    model::DatumGeometry geometry;
    bool visible = true;
};
class Viewport : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
    MeshPtr mesh;
    Selection selection;
    // Edges and vertices picked with Ctrl/Cmd or Shift, for Convert Entities (CM1 picking).
    QList<Selection> picks;
    QOpenGLShaderProgram shader;
    QOpenGLBuffer buffer{QOpenGLBuffer::VertexBuffer};
    QOpenGLBuffer normalBuffer{QOpenGLBuffer::VertexBuffer};
    QVector<QVector3D> normals; // Smooth per-face vertex normals, parallel to mesh->vertices
    bool originVisible = true;
    QOpenGLVertexArrayObject vao;
    QLabel overlay{this};
    QPointer<QWidget> headsUp, sketchOverlay;
    QVector<QVector3D> sketchSegments; // Accepted sketches shown in 3D, mm, line pairs
    QStringList sketchOwners;          // Sketch id per line pair in sketchSegments
    QString highlightedSketchId;
    QString sceneLabel = "mm · Reference scene";
    QString mode = "Shaded with edges", filter = "Face", graphicsDetails;
    QVector3D center;
    // SolidWorks isometric: camera on the (+X, +Y, +Z) diagonal, Y up.
    float yaw = -45, pitch = 35.264f, distance = 100, span = 50;
    QVector2D pan;
    std::vector<DisplayDatum> datums;
    QQuaternion orientation;
    bool customOrientation = false;
    QPoint previous, press;
    bool componentDrag = false, cosmeticThreadsVisible = true;
    QString draggedOccurrence;
    bool manipulatorActive = false;
    QString manipulatorKind;
    QVector3D manipulatorOrigin;
    QVector3D manipulatorDirection;
    double manipulatorDepth = 10.0;
    double manipulatorAngle = 0.0, manipulatorMaximum = 89.9;
    bool manipulatorReverse = false;
    bool manipulatorDragging = false;
    bool initialized = false, failed = false, stale = false, orthographic = true;
    bool shadowsEnabled = false;
    bool sectionActive = false;
    QVector3D sectionOrigin;
    QVector3D sectionNormal{0, 0, 1};
    double sectionOffset = 0.0;
    bool sectionFlip = false;
    QMap<QString, QString> faceFeatures;
    QVector4D sectionCapColor{0.8f, 0.4f, 0.2f, 1.0f};
    QMap<QString, QVector4D> faceColorOverrides;
    QMap<QString, QVector4D> featureColorOverrides;
    QMap<QString, QVector4D> bodyColorOverrides;
    std::optional<QVector4D> partColorOverride;
    QList<double> frameTimes;
    QElapsedTimer frameClock;
    QMatrix4x4 matrix() const;
    QMatrix4x4 projectionMatrix() const;
    QMatrix4x4 viewMatrix() const;
    QMatrix4x4 rotationMatrix() const;
    static void standardAngles(const QString &view, float &yaw, float &pitch);
    // The view ray through a widget position (origin on the near plane, unit direction);
    // false when the view matrix is singular.
    bool viewRay(QPointF pos, QVector3D &origin, QVector3D &direction) const;
    // Nearest displayed mesh triangle on a ray, honouring the section plane, or -1. On a hit,
    // `distance` is the ray distance and `occurrence` the triangle's instance id.
    int nearestTriangle(QVector3D origin, QVector3D direction, float &distance,
                        QString *occurrence = nullptr) const;
    void draw(const QVector<QVector3D> &vertices, GLenum primitive, const QVector4D &color,
              const Instance &instance);
    void drawLit(const QVector<QVector3D> &vertices, const QVector<QVector3D> &vertexNormals,
                 const QVector4D &color, const Instance &instance);
    void drawBackground();
    void drawTriad();
    void computeNormals();
    void cleanup();

  protected:
    void initializeGL() override;
    void paintGL() override;
    void resizeGL(int, int) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void resizeEvent(QResizeEvent *) override;

  public:
    explicit Viewport(QWidget *parent = nullptr);
    ~Viewport() override;
    void setMesh(MeshPtr value);
    void setComponentDrag(bool enabled) {
        componentDrag = enabled;
    }
    void setSelection(Selection value);
    void setPicks(QList<Selection> value);
    const QList<Selection> &picked() const {
        return picks;
    }
    // The edge an "Edge" selection belongs to: body/edge-token, without the display segment.
    static QString edgeKey(const QString &entity) {
        return entity.section(QStringLiteral("/segment/"), 0, 0);
    }
    // Screen position of a picked edge's display midpoint or a picked vertex, for tests and
    // for callers that point at geometry; empty if it is not displayed.
    std::optional<QPointF> pickPoint(const Selection &s) const;
    // A "Vertex" selection names its body and displayed position (millimetres):
    // <body>/vertex/x,y,z.
    static QString vertexId(const QString &body, QVector3D at);
    static std::optional<QVector3D> vertexOf(const QString &entity);
    void setStale(bool value);
    void setContext(QString value) {
        sceneLabel = std::move(value);
        setStale(stale);
    }
    void setMode(QString value);
    void setCosmeticThreadsVisible(bool value) {
        cosmeticThreadsVisible = value;
        update();
    }
    void setFilter(QString value) {
        filter = value;
    }
    // Floating Heads-up View toolbar kept centred along the top edge.
    void setHeadsUpBar(QWidget *bar) {
        headsUp = bar;
        placeHeadsUp();
    }
    void placeHeadsUp();
    // SP-B: the sketch canvas fills the graphics area above the model.
    void setSketchOverlay(QWidget *canvas) {
        sketchOverlay = canvas;
        placeHeadsUp();
    }
    // Orthographic Normal To the sketch plane, matching the canvas centre (mm) and
    // half-height (mm) so sketch geometry lies exactly over the model.
    bool lockToSketch(const sketch::Frame &frame, QVector3D centerMM, float halfHeightMM);
    // Display-only sketch curves; the worker owns exact geometry. `owners` names the
    // sketch of each segment (one entry per vertex pair) so a click selects the sketch.
    void setSketchSegments(QVector<QVector3D> segmentsMM, QStringList owners = {}) {
        bool firstContent = !mesh && sketchSegments.isEmpty() && !segmentsMM.isEmpty();
        sketchSegments = std::move(segmentsMM);
        sketchOwners = std::move(owners);
        if (!sketchOwners.contains(highlightedSketchId))
            highlightedSketchId.clear();
        if (firstContent)
            fit(); // A Part with only sketches opens framed on them.
        update();
    }
    const QVector<QVector3D> &displayedSketchSegments() const {
        return sketchSegments;
    }
    // Sketch whose displayed curves pass within a few pixels of `pos`, if any. Curves
    // hidden behind the part are not picked, as they are not drawn (SolidWorks).
    QString pickSketch(QPointF pos) const;
    // Selected sketch, drawn in the selection colour (SolidWorks highlights picked sketches).
    void setHighlightedSketch(const QString &id) {
        if (id == highlightedSketchId)
            return;
        highlightedSketchId = id;
        update();
    }
    QString highlightedSketch() const {
        return highlightedSketchId;
    }
    void setOriginVisible(bool value) {
        originVisible = value;
        update();
    }
    QString displayMode() const {
        return mode;
    }
    void fit();
    void setView(QString view);
    // Screen right and up axes (world) of a standard view: Front, Top, Right or Isometric.
    static std::pair<QVector3D, QVector3D> standardAxes(const QString &view);
    void setDatums(std::vector<DisplayDatum> values);
    bool normalTo(const sketch::Frame &frame);
    QVector<QVector3D> datumSegments(QString id) const;
    Selection pick(QPointF position) const;
    QPointF project(QVector3D point) const;
    QString graphicsDescription() const;
    QList<double> samples() const {
        return frameTimes;
    }
    float cameraDistance() const {
        return distance;
    }
    QVector2D cameraPan() const {
        return pan;
    }
    void setExtrudeManipulator(QVector3D origin, QVector3D direction, double depthMM,
                               bool reverse = false);
    void setDraftManipulator(QVector3D origin, QVector3D normal, double angleDeg,
                             double maximum = 89.9);
    void clearManipulators();
    bool hasManipulator() const {
        return manipulatorActive;
    }
    void dragExtrudeDepthHandle(double deltaMM);
    void dragDraftAngleHandle(double deltaDeg);
    void setShadows(bool enabled);
    bool shadows() const {
        return shadowsEnabled;
    }
    void setSectionClipping(bool active, QVector3D origin = {}, QVector3D normal = {0, 0, 1},
                            double offsetMM = 0.0, bool flip = false);
    bool sectionClippingActive() const {
        return sectionActive;
    }
    QVector3D sectionClippingOrigin() const {
        return sectionOrigin;
    }
    QVector3D sectionClippingNormal() const {
        return sectionNormal;
    }
    double sectionClippingOffset() const {
        return sectionOffset;
    }
    bool sectionClippingFlipped() const {
        return sectionFlip;
    }
    void setSectionCapColor(const QVector4D &color) {
        sectionCapColor = color;
        update();
    }
    QVector4D getSectionCapColor() const {
        return sectionCapColor;
    }
    void setFaceFeatures(QMap<QString, QString> owners) {
        faceFeatures = std::move(owners);
        update();
    }
    void setFaceAppearance(const QString &faceId, const QVector4D &rgba);
    void setFeatureAppearance(const QString &featureId, const QVector4D &rgba);
    void setBodyAppearance(const QString &bodyId, const QVector4D &rgba);
    void setPartAppearance(const std::optional<QVector4D> &rgba);
    void clearAppearanceOverrides();
    QVector4D resolveAppearance(const QString &faceId, const QVector4D &base) const;
  signals:
    void selected(cad::Selection selection);
    // Ctrl/Cmd-click or Shift-click on an edge, vertex or face: add it to the picks or remove it.
    void selectionToggled(cad::Selection selection);
    // A left click on displayed sketch curves selects that sketch.
    void sketchPicked(QString sketchId);
    void componentDragged(QString occurrence, QVector3D deltaMM);
    void depthManipulatorMoved(double newDepthMM);
    void depthManipulatorReleased(double finalDepthMM);
    void draftManipulatorMoved(double newAngleDeg);
    void draftManipulatorReleased(double finalAngleDeg);
    void graphicsFailed(QString reason);
    // Right-click in the graphics area (SolidWorks context menu), with the entity under it.
    void contextRequested(QPoint globalPosition, cad::Selection hit);
};
} // namespace cad

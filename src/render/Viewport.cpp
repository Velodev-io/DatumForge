#include "Viewport.hpp"
#include <QContextMenuEvent>
#include <QLineF>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QPainter>
#include <QResizeEvent>
#include <QWheelEvent>
#include <cmath>
#include <limits>
#include <numbers>
#include <unordered_map>
namespace cad {
Viewport::Viewport(QWidget *parent) : QOpenGLWidget(parent) {
    setObjectName("viewport");
    setAccessibleName("Reference geometry viewport");
    setFocusPolicy(Qt::StrongFocus);
    overlay.setObjectName("viewportOverlay");
    overlay.setAttribute(Qt::WA_TransparentForMouseEvents);
    // Only warnings (stale display, graphics failure) appear over the model, as in SolidWorks.
    overlay.setStyleSheet("color:#4a3300;background:rgba(255,236,179,235);padding:6px;");
    overlay.move(12, 12);
    setStale(false);
}
Viewport::~Viewport() {
    if (context())
        disconnect(context(), nullptr, this, nullptr);
    cleanup();
}
void Viewport::cleanup() {
    if (initialized && context()) {
        makeCurrent();
        buffer.destroy();
        normalBuffer.destroy();
        vao.destroy();
        shader.removeAllShaders();
        doneCurrent();
        initialized = false;
    }
}
void Viewport::initializeGL() {
    initializeOpenGLFunctions();
    graphicsDetails =
        QString::fromLatin1(reinterpret_cast<const char *>(glGetString(GL_VERSION))) + "; " +
        QString::fromLatin1(reinterpret_cast<const char *>(glGetString(GL_RENDERER))) + "; " +
        QString::fromLatin1(reinterpret_cast<const char *>(glGetString(GL_VENDOR)));
    connect(context(), &QOpenGLContext::aboutToBeDestroyed, this, &Viewport::cleanup,
            Qt::DirectConnection);
    bool okay = shader.addShaderFromSourceCode(
        QOpenGLShader::Vertex,
        "#version 330 core\n"
        "layout(location=0) in vec3 position;\n"
        "layout(location=1) in vec3 normal;\n"
        "uniform mat4 matrix;\n"
        "uniform mat3 normalMatrix;\n"
        "uniform vec4 clipPlane;\n"
        "uniform int clipActive;\n"
        "out vec3 viewNormal;\n"
        "void main(){\n"
        "    if (clipActive != 0) {\n"
        "        gl_ClipDistance[0] = dot(clipPlane.xyz, position) + clipPlane.w;\n"
        "    } else {\n"
        "        gl_ClipDistance[0] = 1.0;\n"
        "    }\n"
        "    viewNormal = normalMatrix * normal;\n"
        "    gl_Position = matrix * vec4(position, 1.0);\n"
        "}");
    okay =
        okay &&
        shader.addShaderFromSourceCode(
            QOpenGLShader::Fragment,
            "#version 330 core\n"
            "in vec3 viewNormal;\n"
            "out vec4 pixel;\n"
            "uniform vec4 color;\n"
            "uniform int lit;\n"
            "void main(){\n"
            "    if (lit == 0) { pixel = color; return; }\n"
            "    vec3 n = normalize(viewNormal);\n"
            "    if (n.z < 0.0) n = -n;\n" // Two-sided: always light the visible side.
            "    vec3 key = normalize(vec3(-0.35, 0.55, 0.75));\n"
            "    vec3 fill = normalize(vec3(0.6, -0.25, 0.6));\n"
            // Capped so a face seen head-on (Normal To while sketching) stays grey.
            "    float diffuse = min(0.40 + 0.32 * n.z + 0.18 * max(dot(n, key), 0.0) +\n"
            "                        0.06 * max(dot(n, fill), 0.0), 0.86);\n"
            "    float spec = pow(max(dot(n, normalize(key + vec3(0, 0, 1))), 0.0), 48.0);\n"
            "    pixel = vec4(min(color.rgb * diffuse + vec3(0.22 * spec), vec3(1.0)), color.a);\n"
            "}");
    okay = okay && shader.link() && vao.create() && buffer.create() && normalBuffer.create();
    if (!okay) {
        failed = true;
        overlay.setText("Graphics initialization failed: " + shader.log());
        overlay.adjustSize();
        overlay.setVisible(true);
        emit graphicsFailed(overlay.text());
        return;
    }
    initialized = true;
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    frameClock.start();
}
QMatrix4x4 Viewport::projectionMatrix() const {
    QMatrix4x4 m;
    float aspect = float(qMax(width(), 1)) / qMax(height(), 1);
    if (orthographic)
        m.ortho(-span * aspect, span * aspect, -span, span, .1f, 100000.f);
    else
        m.perspective(40, aspect, .1f, 100000.f);
    return m;
}
QMatrix4x4 Viewport::rotationMatrix() const {
    QMatrix4x4 m;
    if (customOrientation)
        m.rotate(orientation);
    else {
        m.rotate(pitch, 1, 0, 0);
        m.rotate(yaw, 0, 1, 0);
    }
    return m;
}
QMatrix4x4 Viewport::viewMatrix() const {
    QMatrix4x4 m;
    m.translate(pan.x(), pan.y(), -distance);
    m *= rotationMatrix();
    m.translate(-center);
    return m;
}
QMatrix4x4 Viewport::matrix() const {
    return projectionMatrix() * viewMatrix();
}
static QVector<QVector3D> dashify(const QVector<QVector3D> &edges, float dashLen = 2.0f,
                                  float gapLen = 1.5f) {
    QVector<QVector3D> dashes;
    dashes.reserve(edges.size() * 4);
    for (int i = 0; i + 1 < edges.size(); i += 2) {
        const auto &p1 = edges[i];
        const auto &p2 = edges[i + 1];
        auto delta = p2 - p1;
        float len = delta.length();
        if (len < 1e-4f)
            continue;
        auto dir = delta / len;
        float step = dashLen + gapLen;
        float t = 0.0f;
        while (t < len) {
            float tEnd = std::min(t + dashLen, len);
            dashes.append(p1 + dir * t);
            dashes.append(p1 + dir * tEnd);
            t += step;
        }
    }
    return dashes;
}
void Viewport::draw(const QVector<QVector3D> &vertices, GLenum primitive, const QVector4D &color,
                    const Instance &instance) {
    if (vertices.empty())
        return;
    auto m = matrix();
    m.translate(instance.translation);
    m.rotate(instance.rotation);
    shader.setUniformValue("matrix", m);
    shader.setUniformValue("color", color);
    if (sectionActive) {
        shader.setUniformValue("clipActive", 1);
        QVector3D n = sectionFlip ? -sectionNormal : sectionNormal;
        QVector3D p0 = sectionOrigin + sectionNormal * float(sectionOffset);
        QVector3D nLocal = instance.rotation.inverted().rotatedVector(n);
        float dLocal = QVector3D::dotProduct(n, instance.translation - p0);
        shader.setUniformValue("clipPlane", QVector4D(nLocal.x(), nLocal.y(), nLocal.z(), dLocal));
#ifndef GL_CLIP_DISTANCE0
#define GL_CLIP_DISTANCE0 0x3000
#endif
        glEnable(GL_CLIP_DISTANCE0);
    } else {
        shader.setUniformValue("clipActive", 0);
#ifndef GL_CLIP_DISTANCE0
#define GL_CLIP_DISTANCE0 0x3000
#endif
        glDisable(GL_CLIP_DISTANCE0);
    }
    shader.setUniformValue("lit", 0);
    shader.disableAttributeArray(1);
    shader.setAttributeValue(1, QVector3D(0, 0, 1));
    buffer.bind();
    buffer.allocate(vertices.constData(), int(vertices.size() * sizeof(QVector3D)));
    shader.enableAttributeArray(0);
    shader.setAttributeBuffer(0, GL_FLOAT, 0, 3, sizeof(QVector3D));
    glDrawArrays(primitive, 0, vertices.size());
}
void Viewport::drawLit(const QVector<QVector3D> &vertices, const QVector<QVector3D> &vertexNormals,
                       const QVector4D &color, const Instance &instance) {
    if (vertices.empty() || vertexNormals.size() != vertices.size()) {
        draw(vertices, GL_TRIANGLES, color, instance);
        return;
    }
    auto m = viewMatrix();
    m.translate(instance.translation);
    m.rotate(instance.rotation);
    shader.setUniformValue("matrix", projectionMatrix() * m);
    shader.setUniformValue("normalMatrix", m.normalMatrix());
    shader.setUniformValue("color", color);
    if (sectionActive) {
        shader.setUniformValue("clipActive", 1);
        QVector3D n = sectionFlip ? -sectionNormal : sectionNormal;
        QVector3D p0 = sectionOrigin + sectionNormal * float(sectionOffset);
        QVector3D nLocal = instance.rotation.inverted().rotatedVector(n);
        float dLocal = QVector3D::dotProduct(n, instance.translation - p0);
        shader.setUniformValue("clipPlane", QVector4D(nLocal.x(), nLocal.y(), nLocal.z(), dLocal));
        glEnable(GL_CLIP_DISTANCE0);
    } else {
        shader.setUniformValue("clipActive", 0);
        glDisable(GL_CLIP_DISTANCE0);
    }
    shader.setUniformValue("lit", 1);
    buffer.bind();
    buffer.allocate(vertices.constData(), int(vertices.size() * sizeof(QVector3D)));
    shader.enableAttributeArray(0);
    shader.setAttributeBuffer(0, GL_FLOAT, 0, 3, sizeof(QVector3D));
    normalBuffer.bind();
    normalBuffer.allocate(vertexNormals.constData(), int(vertexNormals.size() * sizeof(QVector3D)));
    shader.enableAttributeArray(1);
    shader.setAttributeBuffer(1, GL_FLOAT, 0, 3, sizeof(QVector3D));
    glDrawArrays(GL_TRIANGLES, 0, vertices.size());
    shader.disableAttributeArray(1);
    shader.setUniformValue("lit", 0);
    buffer.bind();
}
void Viewport::drawBackground() {
    // SolidWorks-style vertical gradient: pale blue-grey at the top to near white below.
    const QVector3D top(.80f, .85f, .91f), bottom(.99f, .99f, 1.f);
    int w = qMax(1, int(width() * devicePixelRatioF())),
        h = qMax(1, int(height() * devicePixelRatioF()));
    constexpr int bands = 64;
    glEnable(GL_SCISSOR_TEST);
    for (int i = 0; i < bands; ++i) {
        int y0 = h * i / bands, y1 = h * (i + 1) / bands;
        auto c = bottom + (top - bottom) * ((i + .5f) / bands);
        glScissor(0, y0, w, y1 - y0);
        glClearColor(c.x(), c.y(), c.z(), 1);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glDisable(GL_SCISSOR_TEST);
    glClear(GL_DEPTH_BUFFER_BIT);
}
void Viewport::drawTriad() {
    // Reference triad in the lower-left corner, rotating with the view.
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    auto r = rotationMatrix();
    QPointF origin(46, height() - 46);
    struct Axis {
        QVector3D direction;
        QColor color;
        const char *label;
    };
    for (auto axis :
         {Axis{{1, 0, 0}, QColor("#d63031"), "X"}, Axis{{0, 1, 0}, QColor("#2b9348"), "Y"},
          Axis{{0, 0, 1}, QColor("#1f6fc5"), "Z"}}) {
        auto v = r.mapVector(axis.direction);
        QPointF tip = origin + QPointF(v.x(), -v.y()) * 30;
        painter.setPen(QPen(axis.color, 2.2, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(origin, tip);
        painter.drawText(QRectF(tip.x() - 8, tip.y() - 8, 16, 16), Qt::AlignCenter, axis.label);
    }
    painter.end();
}
void Viewport::computeNormals() {
    normals.clear();
    if (!mesh)
        return;
    // Average area-weighted normals of coincident corners within one B-rep face, so curved
    // faces shade smoothly while edges between faces stay crisp.
    struct Key {
        quint32 role;
        qint64 x, y, z;
        bool operator==(const Key &o) const {
            return role == o.role && x == o.x && y == o.y && z == o.z;
        }
    };
    struct Hash {
        size_t operator()(const Key &k) const {
            size_t h = std::hash<qint64>()(k.x);
            h = h * 1000003u ^ std::hash<qint64>()(k.y);
            h = h * 1000003u ^ std::hash<qint64>()(k.z);
            return h * 31u ^ k.role;
        }
    };
    auto key = [&](quint32 role, const QVector3D &v) {
        return Key{role, qint64(std::llround(v.x() * 1000.)), qint64(std::llround(v.y() * 1000.)),
                   qint64(std::llround(v.z() * 1000.))};
    };
    std::unordered_map<Key, QVector3D, Hash> sums;
    sums.reserve(size_t(mesh->vertices.size()));
    auto triangles = qsizetype(mesh->triangleRoles.size());
    for (qsizetype t = 0; t < triangles; ++t) {
        auto a = mesh->vertices[mesh->indices[t * 3]], b = mesh->vertices[mesh->indices[t * 3 + 1]],
             c = mesh->vertices[mesh->indices[t * 3 + 2]];
        auto n = QVector3D::crossProduct(b - a, c - a);
        for (auto v : {a, b, c})
            sums[key(mesh->triangleRoles[t], v)] += n;
    }
    normals.resize(mesh->vertices.size());
    for (qsizetype t = 0; t < triangles; ++t)
        for (int k = 0; k < 3; ++k) {
            auto index = mesh->indices[t * 3 + k];
            normals[index] = sums[key(mesh->triangleRoles[t], mesh->vertices[index])].normalized();
        }
}
void Viewport::paintGL() {
    if (!initialized || failed) {
        glClearColor(.93f, .93f, .93f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        return;
    }
    // QPainter overlays (triad) change GL state; restore it every frame.
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    drawBackground();
    auto began = frameClock.nsecsElapsed();
    {
        QOpenGLVertexArrayObject::Binder bound(&vao);
        shader.bind();
        if (originVisible) {
            // Model origin: short X/Y/Z arrows sized to the view, never pickable.
            float length = qMax(.5f, span * .12f);
            draw({{0, 0, 0}, {length, 0, 0}}, GL_LINES, QVector4D(.84f, .19f, .19f, 1), Instance{});
            draw({{0, 0, 0}, {0, length, 0}}, GL_LINES, QVector4D(.17f, .58f, .28f, 1), Instance{});
            draw({{0, 0, 0}, {0, 0, length}}, GL_LINES, QVector4D(.12f, .44f, .77f, 1), Instance{});
        }
        if (mesh) {
            if (normals.size() != mesh->vertices.size())
                computeNormals();
            QVector<QVector3D> triangles, triangleNormals;
            triangles.reserve(mesh->indices.size());
            triangleNormals.reserve(mesh->indices.size());
            for (auto i : mesh->indices) {
                triangles.append(mesh->vertices[i]);
                triangleNormals.append(normals[i]);
            }
            // SolidWorks default part grey; stale results are washed out.
            const QVector4D base =
                stale ? QVector4D(.86, .87, .89, 1) : QVector4D(.80, .82, .86, 1);
            bool hasAppearanceOverrides =
                !faceColorOverrides.isEmpty() || !featureColorOverrides.isEmpty() ||
                !bodyColorOverrides.isEmpty() || partColorOverride.has_value();
            for (const auto &instance : mesh->instances) {
                auto first = instance.firstTriangle;
                auto count = instance.triangleCount < 0 ? mesh->triangleRoles.size()
                                                        : instance.triangleCount;
                auto firstEdge = instance.firstEdge;
                auto edgeCount = instance.edgeCount < 0 ? mesh->edgeIds.size() : instance.edgeCount;
                auto localTriangles = triangles.mid(first * 3, count * 3);
                auto localNormals = triangleNormals.mid(first * 3, count * 3);
                if (mode != "Wireframe") {
                    glEnable(GL_POLYGON_OFFSET_FILL);
                    glPolygonOffset(1, 1);
                    if (mode == "Hidden edges" || mode == "Hidden lines visible" ||
                        mode == "Hidden Lines Visible") {
                        // Depth-only fill hides back edges while the background stays visible.
                        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                        draw(localTriangles, GL_TRIANGLES, QVector4D(1, 1, 1, 1), instance);
                        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                    } else if (!hasAppearanceOverrides) {
                        drawLit(localTriangles, localNormals, base, instance);
                    } else {
                        QMap<quint32, QVector<QVector3D>> colorGroups, normalGroups;
                        QMap<quint32, QVector4D> colorMap;
                        for (int t = first; t < first + count; ++t) {
                            quint32 role = mesh->triangleRoles[t];
                            QString faceId = role < quint32(mesh->faceIds.size())
                                                 ? mesh->faceIds[role]
                                                 : QString();
                            QVector4D col = resolveAppearance(faceId, base);
                            quint32 key = (quint32(qBound(0, int(col.x() * 255.f), 255)) << 24) |
                                          (quint32(qBound(0, int(col.y() * 255.f), 255)) << 16) |
                                          (quint32(qBound(0, int(col.z() * 255.f), 255)) << 8) |
                                          (quint32(qBound(0, int(col.w() * 255.f), 255)));
                            colorMap[key] = col;
                            for (int k = 0; k < 3; ++k) {
                                auto index = mesh->indices[t * 3 + k];
                                colorGroups[key].append(mesh->vertices[index]);
                                normalGroups[key].append(normals[index]);
                            }
                        }
                        for (auto it = colorGroups.cbegin(); it != colorGroups.cend(); ++it) {
                            drawLit(it.value(), normalGroups.value(it.key()),
                                    colorMap.value(it.key()), instance);
                        }
                    }
                    glDisable(GL_POLYGON_OFFSET_FILL);
                }
                QVector<QVector3D> ordinaryEdges, threadEdges;
                for (int e = firstEdge; e < firstEdge + edgeCount; ++e) {
                    auto &lines =
                        mesh->edgeIds[e].startsWith("cosmetic/") ? threadEdges : ordinaryEdges;
                    lines.append(mesh->edges[e * 2]);
                    lines.append(mesh->edges[e * 2 + 1]);
                }
                if (mode != "Shaded")
                    draw(ordinaryEdges, GL_LINES,
                         mode == "Shaded with edges" ? QVector4D(.06, .06, .08, 1)
                                                     : QVector4D(.12, .12, .15, 1),
                         instance);
                if (mode == "Hidden lines visible" || mode == "Hidden Lines Visible") {
                    auto dashedEdges = dashify(ordinaryEdges);
                    glDepthMask(GL_FALSE);
                    glDepthFunc(GL_GREATER);
                    draw(dashedEdges, GL_LINES, QVector4D(.55, .57, .62, 1), instance);
                    glDepthFunc(GL_LEQUAL);
                    glDepthMask(GL_TRUE);
                }
                if (cosmeticThreadsVisible)
                    draw(threadEdges, GL_LINES, QVector4D(.95, .75, .3, 1), instance);
                if (!picks.empty()) {
                    // Convert Entities picks: whole edges, and a small cross at each vertex.
                    QVector<QVector3D> picked;
                    for (const auto &p : picks) {
                        if (p.occurrence != instance.id)
                            continue;
                        if (p.kind == "Edge") {
                            for (int e = firstEdge; e < firstEdge + edgeCount; ++e)
                                if (edgeKey(mesh->edgeIds[e]) == edgeKey(p.entity)) {
                                    picked.append(mesh->edges[e * 2]);
                                    picked.append(mesh->edges[e * 2 + 1]);
                                }
                        } else if (p.kind == "Vertex") {
                            if (auto at = vertexOf(p.entity)) {
                                float r = float(span) * .012f;
                                for (auto axis :
                                     {QVector3D(r, 0, 0), QVector3D(0, r, 0), QVector3D(0, 0, r)}) {
                                    picked.append(*at - axis);
                                    picked.append(*at + axis);
                                }
                            }
                        }
                    }
                    if (!picked.empty())
                        draw(picked, GL_LINES, QVector4D(.2, .5, .95, 1), instance);
                    // Picked faces are shaded like a selected face.
                    QVector<QVector3D> faces;
                    for (const auto &p : picks) {
                        if (p.occurrence != instance.id || p.kind != "Face")
                            continue;
                        int role = mesh->faceIds.indexOf(p.entity);
                        for (int t = first; role >= 0 && t < first + count; ++t)
                            if (mesh->triangleRoles[t] == quint32(role))
                                for (int j = 0; j < 3; ++j)
                                    faces.append(mesh->vertices[mesh->indices[t * 3 + j]]);
                    }
                    if (!faces.empty())
                        draw(faces, GL_TRIANGLES, QVector4D(.2, .5, .95, 1), instance);
                }
                if (selection.occurrence != instance.id)
                    continue;
                QVector<QVector3D> highlight;
                if (selection.kind == "Face") {
                    int role = mesh->faceIds.indexOf(selection.entity);
                    for (int t = first; t < first + count; ++t)
                        if (mesh->triangleRoles[t] == quint32(role))
                            for (int j = 0; j < 3; ++j)
                                highlight.append(mesh->vertices[mesh->indices[t * 3 + j]]);
                    draw(highlight, GL_TRIANGLES, QVector4D(.2, .5, .95, 1), instance);
                } else if (selection.kind == "Edge") {
                    int role = mesh->edgeIds.indexOf(selection.entity);
                    if (role >= 0) {
                        highlight = {mesh->edges[role * 2], mesh->edges[role * 2 + 1]};
                        draw(highlight, GL_LINES, QVector4D(.2, .5, .95, 1), instance);
                    }
                } else
                    draw(ordinaryEdges, GL_LINES, QVector4D(.2, .5, .95, 1), instance);
            }
            if (shadowsEnabled && (mode == "Shaded" || mode == "Shaded with edges")) {
                float y0 = mesh->minimum.y() - 0.05f;
                QVector3D L(0.3f, 1.0f, 0.2f);
                L.normalize();
                QVector<QVector3D> shadowTriangles;
                for (const auto &instance : mesh->instances) {
                    auto first = instance.firstTriangle;
                    auto count = instance.triangleCount < 0 ? mesh->triangleRoles.size()
                                                            : instance.triangleCount;
                    for (int t = first; t < first + count; ++t) {
                        for (int k = 0; k < 3; ++k) {
                            auto w = instance.map(mesh->vertices[mesh->indices[t * 3 + k]]);
                            float tRay = (w.y() - y0) / L.y();
                            shadowTriangles.append(
                                {w.x() - tRay * L.x(), y0, w.z() - tRay * L.z()});
                        }
                    }
                }
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glDepthMask(GL_FALSE);
                draw(shadowTriangles, GL_TRIANGLES, QVector4D(0.04f, 0.05f, 0.07f, 0.35f),
                     Instance{});
                glDepthMask(GL_TRUE);
                glDisable(GL_BLEND);
            }
        }
        // Unabsorbed sketches in SolidWorks sketch blue, drawn over coplanar faces.
        if (!sketchSegments.isEmpty()) {
            glDepthFunc(GL_LEQUAL);
            QVector4D sketchBlue(.13f, .38f, .78f, 1), selectedBlue(.05f, .66f, .98f, 1);
            if (highlightedSketchId.isEmpty() || sketchOwners.size() * 2 != sketchSegments.size())
                draw(sketchSegments, GL_LINES, sketchBlue, Instance{});
            else {
                QVector<QVector3D> normal, selected;
                for (int i = 0; i + 1 < sketchSegments.size(); i += 2) {
                    auto &out = sketchOwners[i / 2] == highlightedSketchId ? selected : normal;
                    out << sketchSegments[i] << sketchSegments[i + 1];
                }
                if (!normal.isEmpty())
                    draw(normal, GL_LINES, sketchBlue, Instance{});
                if (!selected.isEmpty())
                    draw(selected, GL_LINES, selectedBlue, Instance{});
            }
        }
        for (auto &d : datums)
            if (d.visible)
                draw(datumSegments(d.geometry.id), GL_LINES,
                     selection.entity == d.geometry.id ? QVector4D(.2, .5, .95, 1)
                     : stale                           ? QVector4D(.6, .62, .66, 1)
                                                       : QVector4D(.35, .55, .8, 1),
                     Instance{});
        if (manipulatorActive && manipulatorKind == "Depth") {
            auto dir = manipulatorReverse ? -manipulatorDirection : manipulatorDirection;
            auto tip = manipulatorOrigin + dir * float(manipulatorDepth);
            QVector<QVector3D> lines{manipulatorOrigin, tip};
            draw(lines, GL_LINES, QVector4D(1.f, .75f, .1f, 1.f), Instance{});
            auto side = QVector3D::crossProduct(dir, QVector3D(0, 0, 1));
            if (side.lengthSquared() < 0.01f)
                side = QVector3D::crossProduct(dir, QVector3D(0, 1, 0));
            side.normalize();
            auto up = QVector3D::crossProduct(dir, side).normalized();
            float head = 2.f;
            QVector<QVector3D> headLines{tip, tip - dir * head + side * (head * .5f),
                                         tip, tip - dir * head - side * (head * .5f),
                                         tip, tip - dir * head + up * (head * .5f),
                                         tip, tip - dir * head - up * (head * .5f)};
            draw(headLines, GL_LINES, QVector4D(1.f, .85f, .2f, 1.f), Instance{});
        } else if (manipulatorActive && manipulatorKind == "Draft") {
            auto norm = manipulatorDirection;
            auto side = QVector3D::crossProduct(norm, QVector3D(0, 0, 1));
            if (side.lengthSquared() < 0.01f)
                side = QVector3D::crossProduct(norm, QVector3D(0, 1, 0));
            side.normalize();
            auto up = QVector3D::crossProduct(norm, side).normalized();
            float radius = 25.f;
            QVector<QVector3D> arcLines;
            arcLines.push_back(manipulatorOrigin);
            arcLines.push_back(manipulatorOrigin + side * radius);
            int steps = 16;
            float rad = float(manipulatorAngle * std::numbers::pi / 180.0);
            for (int i = 0; i <= steps; ++i) {
                float theta = rad * float(i) / float(steps);
                auto pt =
                    manipulatorOrigin + (side * std::cos(theta) + up * std::sin(theta)) * radius;
                arcLines.push_back(pt);
                if (i > 0 && i < steps)
                    arcLines.push_back(pt);
            }
            arcLines.push_back(manipulatorOrigin);
            draw(arcLines, GL_LINES, QVector4D(0.2f, 0.75f, 1.f, 1.f), Instance{});
        }
        shader.release();
        buffer.release();
    }
    drawTriad();
    frameTimes.append(double(frameClock.nsecsElapsed() - began) / 1e6);
    if (frameTimes.size() > 1000)
        frameTimes.removeFirst();
}
void Viewport::placeHeadsUp() {
    if (sketchOverlay)
        sketchOverlay->setGeometry(rect());
    if (!headsUp)
        return;
    headsUp->adjustSize();
    headsUp->move(qMax(0, (width() - headsUp->width()) / 2), 6);
    headsUp->raise();
    // Status banner (stale/failed) sits under the Heads-up toolbar instead of behind it.
    overlay.move(12, headsUp->y() + headsUp->height() + 6);
}
void Viewport::resizeEvent(QResizeEvent *e) {
    QOpenGLWidget::resizeEvent(e);
    placeHeadsUp();
}
void Viewport::resizeGL(int, int) {
    update();
}
void Viewport::setMesh(MeshPtr value) {
    bool first = !mesh;
    mesh = std::move(value);
    normals.clear();
    if (mesh)
        computeNormals();
    // Picks that the new result no longer displays are dropped.
    picks.removeIf([&](const Selection &p) {
        if (!mesh)
            return true;
        if (p.kind == "Face")
            return !mesh->faceIds.contains(p.entity);
        for (int e = 0; e < mesh->edgeIds.size(); ++e) {
            if (p.kind == "Edge" && edgeKey(mesh->edgeIds[e]) == edgeKey(p.entity))
                return false;
            if (p.kind == "Vertex")
                if (auto at = vertexOf(p.entity))
                    for (auto end : {mesh->edges[e * 2], mesh->edges[e * 2 + 1]})
                        if ((end - *at).length() < 1e-3f)
                            return false;
        }
        return true;
    });
    if (first && mesh)
        fit();
    update();
}
void Viewport::setSelection(Selection value) {
    selection = std::move(value);
    update();
}
void Viewport::setPicks(QList<Selection> value) {
    picks = std::move(value);
    update();
}
QString Viewport::vertexId(const QString &body, QVector3D at) {
    return body + QStringLiteral("/vertex/%1,%2,%3")
                      .arg(double(at.x()), 0, 'f', 4)
                      .arg(double(at.y()), 0, 'f', 4)
                      .arg(double(at.z()), 0, 'f', 4);
}
std::optional<QVector3D> Viewport::vertexOf(const QString &entity) {
    auto parts = entity.section(QStringLiteral("/vertex/"), 1).split(',');
    if (parts.size() != 3)
        return {};
    bool a, b, c;
    QVector3D at(parts[0].toFloat(&a), parts[1].toFloat(&b), parts[2].toFloat(&c));
    if (!a || !b || !c)
        return {};
    return at;
}
std::optional<QPointF> Viewport::pickPoint(const Selection &s) const {
    if (!mesh)
        return {};
    for (const auto &instance : mesh->instances) {
        if (instance.id != s.occurrence)
            continue;
        if (s.kind == "Vertex") {
            if (auto at = vertexOf(s.entity))
                return project(instance.map(*at));
            return {};
        }
        int last = instance.edgeCount < 0 ? int(mesh->edgeIds.size())
                                          : instance.firstEdge + instance.edgeCount;
        QVector<int> segments;
        for (int e = instance.firstEdge; e < last; ++e)
            if (edgeKey(mesh->edgeIds[e]) == edgeKey(s.entity))
                segments.append(e);
        if (segments.empty())
            return {};
        int e = segments[segments.size() / 2];
        return project(instance.map((mesh->edges[e * 2] + mesh->edges[e * 2 + 1]) / 2));
    }
    return {};
}
void Viewport::setStale(bool value) {
    stale = value;
    if (failed) {
        update();
        return;
    }
    // SolidWorks shows no permanent viewport banner; only stale/failed states are announced.
    overlay.setText((stale ? "Rebuild required · " : "") + sceneLabel + " · " + mode);
    overlay.adjustSize();
    overlay.setVisible(stale);
    update();
}
void Viewport::setMode(QString value) {
    mode = std::move(value);
    setStale(stale);
}
void Viewport::fit() {
    if (!mesh && datums.empty() && sketchSegments.isEmpty())
        return;
    QVector3D low, high;
    bool first = true;
    if (mesh)
        for (auto &instance : mesh->instances)
            for (int t = instance.firstTriangle;
                 t < (instance.triangleCount < 0 ? mesh->triangleRoles.size()
                                                 : instance.firstTriangle + instance.triangleCount);
                 ++t)
                for (int k = 0; k < 3; ++k) {
                    auto v = instance.map(mesh->vertices[mesh->indices[t * 3 + k]]);
                    if (first) {
                        low = high = v;
                        first = false;
                    } else
                        for (int j = 0; j < 3; ++j) {
                            low[j] = qMin(low[j], v[j]);
                            high[j] = qMax(high[j], v[j]);
                        }
                }
    for (auto &d : datums)
        if (d.visible)
            for (auto v : datumSegments(d.geometry.id)) {
                if (first) {
                    low = high = v;
                    first = false;
                } else
                    for (int j = 0; j < 3; ++j) {
                        low[j] = qMin(low[j], v[j]);
                        high[j] = qMax(high[j], v[j]);
                    }
            }
    for (auto &v : sketchSegments) {
        if (first) {
            low = high = v;
            first = false;
        } else
            for (int j = 0; j < 3; ++j) {
                low[j] = qMin(low[j], v[j]);
                high[j] = qMax(high[j], v[j]);
            }
    }
    if (first)
        return;
    center = (low + high) / 2;
    float radius = qMax((high - low).length() / 2, 1.f);
    float aspect = float(qMax(width(), 1)) / qMax(height(), 1);
    span = radius * 1.25f / qMin(1.f, aspect);
    distance = span / std::tan(qDegreesToRadians(20.f)) + radius;
    pan = {};
    update();
}
void Viewport::setView(QString view) {
    customOrientation = false;
    // SolidWorks standard views are orthographic: Front looks down -Z, Top down -Y with
    // +Z toward the bottom of the screen, Right down -X, Isometric from (+X, +Y, +Z).
    orthographic = true;
    standardAngles(view, yaw, pitch);
    fit();
}
void Viewport::standardAngles(const QString &view, float &yaw, float &pitch) {
    yaw = view == "Right" ? -90.f : view == "Isometric" ? -45.f : 0.f;
    pitch = view == "Top" ? 90.f : view == "Isometric" ? 35.264f : 0.f;
}
std::pair<QVector3D, QVector3D> Viewport::standardAxes(const QString &view) {
    float yaw = 0, pitch = 0;
    standardAngles(view, yaw, pitch);
    QMatrix4x4 m;
    m.rotate(pitch, 1, 0, 0);
    m.rotate(yaw, 0, 1, 0);
    return {m.row(0).toVector3D(), m.row(1).toVector3D()};
}
void Viewport::setDatums(std::vector<DisplayDatum> values) {
    datums = std::move(values);
    update();
}
bool Viewport::normalTo(const sketch::Frame &frame) {
    try {
        frame.validate();
    } catch (const std::exception &) {
        return false;
    }
    auto vector = [](sketch::Vec3 p) { return QVector3D(p[0], p[1], p[2]); };
    auto u = vector(frame.u), v = vector(frame.v), n = QVector3D::crossProduct(u, v);
    QMatrix3x3 rotation;
    for (int j = 0; j < 3; ++j) {
        rotation(0, j) = u[j];
        rotation(1, j) = v[j];
        rotation(2, j) = n[j];
    }
    orientation = QQuaternion::fromRotationMatrix(rotation);
    customOrientation = true;
    orthographic = true;
    center = vector(frame.origin) * 1000;
    pan = {};
    update();
    return true;
}
bool Viewport::lockToSketch(const sketch::Frame &frame, QVector3D centerMM, float halfHeightMM) {
    if (!normalTo(frame))
        return false;
    center = centerMM;
    span = qBound(.001f, halfHeightMM, 1e7f);
    // Keep the whole model in front of the orthographic camera.
    distance = qMax(distance, span * 4);
    if (mesh)
        distance = qMax(distance, (mesh->maximum - mesh->minimum).length() * 2 +
                                      (mesh->maximum + mesh->minimum - center * 2).length());
    update();
    return true;
}
QVector<QVector3D> Viewport::datumSegments(QString id) const {
    auto vector = [](sketch::Vec3 p) { return QVector3D(p[0], p[1], p[2]); };
    for (auto &display : datums) {
        auto &d = display.geometry;
        if (d.id != id)
            continue;
        auto o = vector(d.frame.origin) * 1000;
        float size = 10;
        if (d.kind == "DatumAxis") {
            auto direction = vector(d.direction) * size;
            return {o - direction, o + direction};
        }
        auto u = vector(d.frame.u) * size, v = vector(d.frame.v) * size;
        return {o - u - v, o + u - v, o + u - v,    o + u + v,    o + u + v,    o - u + v,
                o - u + v, o - u - v, o - u * .15f, o + u * .15f, o - v * .15f, o + v * .15f};
    }
    return {};
}
QPointF Viewport::project(QVector3D point) const {
    auto p = matrix() * QVector4D(point, 1);
    if (p.w() <= 0)
        return {-1e9, -1e9};
    return {(p.x() / p.w() + 1) * width() / 2, (1 - p.y() / p.w()) * height() / 2};
}
QString Viewport::pickSketch(QPointF pos) const {
    if (stale || failed || sketchOwners.size() * 2 != sketchSegments.size())
        return {};
    // A curve point is hidden when the part lies in front of it on the view ray through
    // it. Curves on a face are coplanar with it and stay pickable within the tolerance.
    auto hidden = [&](QVector3D point) {
        QVector3D origin, direction;
        float distance = std::numeric_limits<float>::max();
        if (!mesh || !viewRay(project(point), origin, direction) ||
            nearestTriangle(origin, direction, distance) < 0)
            return false;
        return QVector3D::dotProduct(point - origin, direction) >
               distance + qMax(.01f, span * .001f);
    };
    QString hit;
    double best = 6; // pixels
    for (int i = 0; i + 1 < sketchSegments.size(); i += 2) {
        auto a = project(sketchSegments[i]), b = project(sketchSegments[i + 1]), ab = b - a;
        if (std::abs(a.x()) >= 1e8 || std::abs(b.x()) >= 1e8)
            continue;
        auto length2 = QPointF::dotProduct(ab, ab);
        double t =
            length2 > 1e-12 ? qBound(0., QPointF::dotProduct(pos - a, ab) / length2, 1.) : 0.;
        auto pixels = QLineF(pos, a + ab * t).length();
        if (pixels < best &&
            !hidden(sketchSegments[i] * float(1 - t) + sketchSegments[i + 1] * float(t))) {
            best = pixels;
            hit = sketchOwners[i / 2];
        }
    }
    return hit;
}
bool Viewport::viewRay(QPointF pos, QVector3D &origin, QVector3D &direction) const {
    bool invertible = false;
    auto inverse = matrix().inverted(&invertible);
    if (!invertible)
        return false;
    QVector3D screen(float(pos.x() * 2 / width() - 1), float(1 - pos.y() * 2 / height()), -1);
    origin = inverse.map(screen);
    screen.setZ(1);
    direction = (inverse.map(screen) - origin).normalized();
    return true;
}
int Viewport::nearestTriangle(QVector3D origin, QVector3D direction, float &distance,
                              QString *occurrence) const {
    if (!mesh)
        return -1;
    auto intersect = [&](QVector3D a, QVector3D b, QVector3D c) {
        auto e1 = b - a, e2 = c - a, p = QVector3D::crossProduct(direction, e2);
        float det = QVector3D::dotProduct(e1, p);
        if (std::abs(det) < 1e-7)
            return -1.f;
        float inv = 1 / det;
        auto s = origin - a;
        float u = QVector3D::dotProduct(s, p) * inv;
        if (u < 0 || u > 1)
            return -1.f;
        auto q = QVector3D::crossProduct(s, e1);
        float v = QVector3D::dotProduct(direction, q) * inv;
        if (v < 0 || u + v > 1)
            return -1.f;
        return QVector3D::dotProduct(e2, q) * inv;
    };
    int nearest = -1;
    for (const auto &instance : mesh->instances)
        for (int t = instance.firstTriangle;
             t < (instance.triangleCount < 0 ? mesh->triangleRoles.size()
                                             : instance.firstTriangle + instance.triangleCount);
             ++t) {
            auto a = instance.map(mesh->vertices[mesh->indices[t * 3]]),
                 b = instance.map(mesh->vertices[mesh->indices[t * 3 + 1]]),
                 c = instance.map(mesh->vertices[mesh->indices[t * 3 + 2]]);
            float d = intersect(a, b, c);
            if (d >= 0 && d < distance) {
                if (sectionActive) {
                    QVector3D n = sectionFlip ? -sectionNormal : sectionNormal;
                    QVector3D p0 = sectionOrigin + sectionNormal * float(sectionOffset);
                    if (QVector3D::dotProduct(origin + direction * d - p0, n) < 0.0f)
                        continue;
                }
                distance = d;
                nearest = t;
                if (occurrence)
                    *occurrence = instance.id;
            }
        }
    return nearest;
}
Selection Viewport::pick(QPointF pos) const {
    if (stale || failed)
        return {};
    if (filter == "Datum") {
        Selection hit;
        double best = 9, depth = std::numeric_limits<double>::max();
        for (auto &d : datums) {
            if (!d.visible)
                continue;
            auto vertices = datumSegments(d.geometry.id);
            for (int i = 0; i + 1 < vertices.size(); i += 2) {
                auto a = project(vertices[i]), b = project(vertices[i + 1]), ab = b - a;
                if (std::abs(a.x()) >= 1e8 || std::abs(b.x()) >= 1e8)
                    continue;
                auto length2 = QPointF::dotProduct(ab, ab);
                double t = length2 > 1e-12
                               ? qBound(0., QPointF::dotProduct(pos - a, ab) / length2, 1.)
                               : 0.;
                auto pixels = QLineF(pos, a + ab * t).length();
                auto p = matrix() * QVector4D(vertices[i] * (1 - t) + vertices[i + 1] * t, 1);
                double z = p.z() / p.w();
                if (p.w() <= 0 || z < -1 || z > 1)
                    continue;
                if (pixels < best - .01 || (std::abs(pixels - best) < .01 && z < depth)) {
                    best = pixels;
                    depth = z;
                    hit = {d.geometry.kind, d.geometry.id, {}};
                }
            }
        }
        return hit;
    }
    if (!mesh)
        return {};
    QVector3D near, direction;
    if (!viewRay(pos, near, direction))
        return {};
    float closest = std::numeric_limits<float>::max();
    Selection hit;
    QString occurrence;
    if (auto t = nearestTriangle(near, direction, closest, &occurrence); t >= 0)
        hit = {"Face", mesh->faceIds[mesh->triangleRoles[t]], occurrence};
    if (filter == "Body" || filter == "Component") {
        if (!hit.empty())
            return {filter,
                    wire::uuid(hit.entity.left(36)) ? hit.entity.left(36)
                                                    : QString("body/reference-box"),
                    hit.occurrence};
        return {};
    }
    if (filter == "Vertex") {
        // Edge ends of the display mesh. The UI names the vertex by its displayed position;
        // the worker's exact references decide which model vertex that is.
        Selection vertexHit;
        double best = 9;
        float depth = std::numeric_limits<float>::max();
        for (const auto &instance : mesh->instances) {
            int last = instance.edgeCount < 0 ? int(mesh->edgeIds.size())
                                              : instance.firstEdge + instance.edgeCount;
            for (int e = instance.firstEdge; e < last; ++e) {
                const auto &id = mesh->edgeIds[e];
                if (id.startsWith("cosmetic/"))
                    continue;
                auto key = edgeKey(id);
                QVector<QVector3D> ends;
                if (e == instance.firstEdge || edgeKey(mesh->edgeIds[e - 1]) != key)
                    ends.append(mesh->edges[e * 2]);
                if (e + 1 >= last || edgeKey(mesh->edgeIds[e + 1]) != key)
                    ends.append(mesh->edges[e * 2 + 1]);
                for (auto end : ends) {
                    auto world = instance.map(end);
                    double pixels = QLineF(pos, project(world)).length();
                    float d = QVector3D::dotProduct(world - near, direction);
                    if (pixels > best || d < 0 ||
                        (closest != std::numeric_limits<float>::max() &&
                         d > closest + qMax(.1f, span * .015f)))
                        continue;
                    if (pixels < best - .2 || d < depth) {
                        best = pixels;
                        depth = d;
                        vertexHit = {"Vertex", vertexId(key.left(key.indexOf("/edge/")), end),
                                     instance.id};
                    }
                }
            }
        }
        return vertexHit;
    }
    if (filter != "Edge")
        return hit;
    Selection edgeHit;
    double best = 8;
    float depth = std::numeric_limits<float>::max();
    for (const auto &instance : mesh->instances)
        for (int e = instance.firstEdge;
             e < (instance.edgeCount < 0 ? mesh->edgeIds.size()
                                         : instance.firstEdge + instance.edgeCount);
             ++e) {
            if (mesh->edgeIds[e].startsWith("cosmetic/"))
                continue;
            auto a = instance.map(mesh->edges[e * 2]), b = instance.map(mesh->edges[e * 2 + 1]);
            auto pa = project(a), pb = project(b), ab = pb - pa;
            double length = QPointF::dotProduct(ab, ab);
            double u = length > 0 ? qBound(0., QPointF::dotProduct(pos - pa, ab) / length, 1.) : 0;
            double pixels = QLineF(pos, pa + ab * u).length();
            auto point = a + (b - a) * u;
            if (sectionActive) {
                QVector3D n = sectionFlip ? -sectionNormal : sectionNormal;
                QVector3D p0 = sectionOrigin + sectionNormal * float(sectionOffset);
                if (QVector3D::dotProduct(point - p0, n) < 0.0f)
                    continue;
            }
            float d = QVector3D::dotProduct(point - near, direction);
            if (pixels <= best && d >= 0 &&
                (closest == std::numeric_limits<float>::max() ||
                 d <= closest + qMax(.1f, span * .015f)) &&
                (pixels < best - .2 || d < depth)) {
                best = pixels;
                depth = d;
                edgeHit = {"Edge", mesh->edgeIds[e], instance.id};
            }
        }
    return edgeHit;
}
void Viewport::mousePressEvent(QMouseEvent *e) {
    previous = press = e->position().toPoint();
    if (manipulatorActive && e->button() == Qt::LeftButton) {
        if (manipulatorKind == "Depth") {
            auto dir = manipulatorReverse ? -manipulatorDirection : manipulatorDirection;
            auto tip = manipulatorOrigin + dir * float(manipulatorDepth);
            auto screenTip = project(tip);
            if ((e->position() - screenTip).manhattanLength() < 24) {
                manipulatorDragging = true;
                setFocus();
                return;
            }
        } else if (manipulatorKind == "Draft") {
            auto screenOrig = project(manipulatorOrigin);
            if ((e->position() - screenOrig).manhattanLength() < 48) {
                manipulatorDragging = true;
                setFocus();
                return;
            }
        }
    }
    draggedOccurrence =
        componentDrag && e->button() == Qt::LeftButton ? pick(e->position()).occurrence : QString();
    setFocus();
}
void Viewport::mouseMoveEvent(QMouseEvent *e) {
    if (manipulatorDragging && (e->buttons() & Qt::LeftButton)) {
        if (manipulatorKind == "Depth") {
            auto dir = manipulatorReverse ? -manipulatorDirection : manipulatorDirection;
            auto originProj = project(manipulatorOrigin);
            auto tipProj = project(manipulatorOrigin + dir * float(manipulatorDepth));
            auto screenAxis = tipProj - originProj;
            float lenSq = screenAxis.x() * screenAxis.x() + screenAxis.y() * screenAxis.y();
            if (lenSq > 1.f) {
                float t = float((e->position().x() - originProj.x()) * screenAxis.x() +
                                (e->position().y() - originProj.y()) * screenAxis.y()) /
                          lenSq;
                double newDepth = qMax(1e-5, manipulatorDepth * double(t));
                manipulatorDepth = newDepth;
                emit depthManipulatorMoved(newDepth);
                update();
                return;
            }
        } else if (manipulatorKind == "Draft") {
            double delta = double(e->position().x() - previous.x()) * 0.5;
            previous = e->position().toPoint();
            manipulatorAngle = qBound(0.0, manipulatorAngle + delta, manipulatorMaximum);
            emit draftManipulatorMoved(manipulatorAngle);
            update();
            return;
        }
    }
    auto delta = e->position().toPoint() - previous;
    previous = e->position().toPoint();
    // SolidWorks mouse: middle rotates, Ctrl+middle pans, Shift+middle zooms. Alt+left
    // mirrors this for trackpads (Alt rotates, Alt+Shift pans).
    auto mods = e->modifiers();
    bool middle = e->buttons() & Qt::MiddleButton;
    bool altLeft = (e->buttons() & Qt::LeftButton) && (mods & Qt::AltModifier) && !componentDrag;
    bool panning = (middle && (mods & (Qt::ControlModifier | Qt::MetaModifier))) ||
                   (altLeft && (mods & Qt::ShiftModifier));
    bool zooming = middle && (mods & Qt::ShiftModifier) && !panning;
    bool rotating = (middle || altLeft) && !panning && !zooming;
    if (zooming) {
        float factor = std::exp(delta.y() * .01f);
        distance = qBound(2.f, distance * factor, 50000.f);
        span = qBound(.5f, span * factor, 20000.f);
    }
    if (rotating) {
        if (customOrientation)
            orientation = QQuaternion::fromAxisAndAngle(1, 0, 0, delta.y() * .5f) *
                          QQuaternion::fromAxisAndAngle(0, 1, 0, delta.x() * .5f) * orientation;
        else {
            yaw += delta.x() * .5f;
            pitch = qBound(-89.f, pitch + delta.y() * .5f, 89.f);
        }
    }
    if (panning)
        pan += QVector2D(delta.x(), -delta.y()) * (2 * span / qMax(height(), 1));
    update();
}
void Viewport::mouseReleaseEvent(QMouseEvent *e) {
    if (manipulatorDragging && e->button() == Qt::LeftButton) {
        manipulatorDragging = false;
        if (manipulatorKind == "Depth")
            emit depthManipulatorReleased(manipulatorDepth);
        else if (manipulatorKind == "Draft")
            emit draftManipulatorReleased(manipulatorAngle);
        return;
    }
    if (componentDrag && e->button() == Qt::LeftButton && !draggedOccurrence.isEmpty() &&
        (e->position().toPoint() - press).manhattanLength() >= 4) {
        auto delta = e->position() - press;
        QMatrix4x4 rotation;
        if (customOrientation)
            rotation.rotate(orientation);
        else {
            rotation.rotate(pitch, 1, 0, 0);
            rotation.rotate(yaw, 0, 1, 0);
        }
        auto world = rotation.inverted().mapVector(
            QVector3D(float(delta.x()), float(-delta.y()), 0) * (2 * span / qMax(height(), 1)));
        emit componentDragged(draggedOccurrence, world);
        draggedOccurrence.clear();
        return;
    }
    if (e->button() == Qt::LeftButton && (e->position().toPoint() - press).manhattanLength() < 4) {
        // Sketch curves take the click before faces, except under the datum filter.
        auto sketch = filter == "Datum" ? QString() : pickSketch(e->position());
        setHighlightedSketch(sketch);
        if (!sketch.isEmpty()) {
            emit sketchPicked(sketch);
            return;
        }
        auto hit = pick(e->position());
        // Ctrl/Cmd-click or Shift-click collects edges, vertices and faces, as SOLIDWORKS
        // does before Convert Entities; a plain click replaces the selection.
        if ((e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::ShiftModifier)) &&
            (hit.kind == "Edge" || hit.kind == "Vertex" || hit.kind == "Face")) {
            emit selectionToggled(hit);
            return;
        }
        emit selected(hit);
    }
}
void Viewport::setExtrudeManipulator(QVector3D origin, QVector3D direction, double depthMM,
                                     bool reverse) {
    manipulatorActive = true;
    manipulatorKind = "Depth";
    manipulatorOrigin = origin;
    manipulatorDirection = direction.isNull() ? QVector3D(0, 0, 1) : direction.normalized();
    manipulatorDepth = depthMM;
    manipulatorReverse = reverse;
    update();
}
void Viewport::setDraftManipulator(QVector3D origin, QVector3D normal, double angleDeg,
                                   double maximum) {
    manipulatorActive = true;
    manipulatorKind = "Draft";
    manipulatorOrigin = origin;
    manipulatorDirection = normal.isNull() ? QVector3D(0, 0, 1) : normal.normalized();
    manipulatorAngle = angleDeg;
    manipulatorMaximum = maximum;
    manipulatorReverse = false;
    update();
}
void Viewport::clearManipulators() {
    manipulatorActive = false;
    manipulatorDragging = false;
    manipulatorKind.clear();
    update();
}
void Viewport::dragExtrudeDepthHandle(double deltaMM) {
    if (!manipulatorActive || manipulatorKind != "Depth")
        return;
    manipulatorDepth = qMax(1e-5, manipulatorDepth + deltaMM);
    emit depthManipulatorMoved(manipulatorDepth);
    emit depthManipulatorReleased(manipulatorDepth);
    update();
}
void Viewport::dragDraftAngleHandle(double deltaDeg) {
    manipulatorAngle = qBound(0.0, manipulatorAngle + deltaDeg, manipulatorMaximum);
    emit draftManipulatorMoved(manipulatorAngle);
    emit draftManipulatorReleased(manipulatorAngle);
    update();
}
void Viewport::contextMenuEvent(QContextMenuEvent *e) {
    // The host window builds the SolidWorks-style shortcut menu for the item under the cursor.
    emit contextRequested(e->globalPos(), pick(QPointF(e->pos())));
    e->accept();
}
void Viewport::wheelEvent(QWheelEvent *e) {
    float factor = std::exp(-e->angleDelta().y() / 120.f * .12f);
    distance = qBound(2.f, distance * factor, 50000.f);
    span = qBound(.5f, span * factor, 20000.f);
    update();
    e->accept();
}
QString Viewport::graphicsDescription() const {
    if (!context())
        return "Unavailable";
    auto f = context()->format();
    return QString("OpenGL %1.%2; DPR %3; initialized %4")
               .arg(f.majorVersion())
               .arg(f.minorVersion())
               .arg(devicePixelRatioF())
               .arg(initialized && !failed) +
           "; " + graphicsDetails;
}
void Viewport::setShadows(bool enabled) {
    shadowsEnabled = enabled;
    update();
}
void Viewport::setSectionClipping(bool active, QVector3D origin, QVector3D normal, double offsetMM,
                                  bool flip) {
    sectionActive = active;
    sectionOrigin = origin;
    sectionNormal = normal.normalized();
    sectionOffset = offsetMM;
    sectionFlip = flip;
    update();
}
void Viewport::setFaceAppearance(const QString &faceId, const QVector4D &rgba) {
    faceColorOverrides[faceId] = rgba;
    update();
}
void Viewport::setFeatureAppearance(const QString &featureId, const QVector4D &rgba) {
    featureColorOverrides[featureId] = rgba;
    update();
}
void Viewport::setBodyAppearance(const QString &bodyId, const QVector4D &rgba) {
    bodyColorOverrides[bodyId] = rgba;
    update();
}
void Viewport::setPartAppearance(const std::optional<QVector4D> &rgba) {
    partColorOverride = rgba;
    update();
}
void Viewport::clearAppearanceOverrides() {
    faceColorOverrides.clear();
    featureColorOverrides.clear();
    bodyColorOverrides.clear();
    partColorOverride.reset();
    update();
}
QVector4D Viewport::resolveAppearance(const QString &faceId, const QVector4D &base) const {
    if (faceColorOverrides.contains(faceId))
        return faceColorOverrides.value(faceId);
    int slash = faceId.indexOf('/');
    if (slash > 0) {
        QString token = faceId.mid(slash + 1);
        if (faceColorOverrides.contains(token))
            return faceColorOverrides.value(token);
    }
    auto feature = faceFeatures.value(faceId);
    if (featureColorOverrides.contains(feature))
        return featureColorOverrides.value(feature);
    if (slash > 0) {
        QString bodyId = faceId.left(slash);
        if (bodyColorOverrides.contains(bodyId))
            return bodyColorOverrides.value(bodyId);
    }
    if (bodyColorOverrides.contains(faceId))
        return bodyColorOverrides.value(faceId);
    if (partColorOverride.has_value())
        return *partColorOverride;
    return base;
}
} // namespace cad

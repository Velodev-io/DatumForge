#pragma once
#include <QPainter>
#include <QPainterPath>
#include <QString>
namespace cad {
// Original 24x24 vector glyphs in a SolidWorks-like visual language: amber solids for
// boss/base features, blue for sketches/curves, grey for reference geometry.
inline void drawCommandIcon(QPainter &p, const QString &id) {
    const QColor outline("#3d4650"), amber("#f0b429"), amberDark("#c98a0b"), blue("#2f74c0"),
        grey("#9aa5b1"), red("#d64545"), green("#2f9e44");
    p.setRenderHint(QPainter::Antialiasing);
    auto pen = [&](QColor c, double w = 1.4) {
        p.setPen(QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    };
    auto box = [&](QRectF r, QColor top, QColor side) {
        // Simple isometric block occupying r.
        double d = r.width() * .3;
        QPolygonF front{{r.left(), r.top() + d},
                        {r.right() - d, r.top() + d},
                        {r.right() - d, r.bottom()},
                        {r.left(), r.bottom()}};
        QPolygonF upper{{r.left(), r.top() + d},
                        {r.left() + d, r.top()},
                        {r.right(), r.top()},
                        {r.right() - d, r.top() + d}};
        QPolygonF right{{r.right() - d, r.top() + d},
                        {r.right(), r.top()},
                        {r.right(), r.bottom() - d},
                        {r.right() - d, r.bottom()}};
        pen(outline, 1);
        p.setBrush(top.lighter(115));
        p.drawPolygon(upper);
        p.setBrush(top);
        p.drawPolygon(front);
        p.setBrush(side);
        p.drawPolygon(right);
    };
    auto arrowUp = [&](QPointF from, QPointF to, QColor c) {
        pen(c, 1.6);
        p.drawLine(from, to);
        QLineF l(to, from);
        auto a = l.angle();
        QLineF h1 = QLineF::fromPolar(4, a + 30).translated(to),
               h2 = QLineF::fromPolar(4, a - 30).translated(to);
        p.drawLine(h1);
        p.drawLine(h2);
    };
    p.setBrush(Qt::NoBrush);
    if (id == "extrude") {
        box({4, 9, 14, 12}, amber, amberDark);
        arrowUp({11, 9}, {11, 2}, blue);
    } else if (id == "extrude.cut") {
        box({3, 8, 18, 13}, QColor("#c9d6e3"), grey);
        pen(outline, 1);
        p.setBrush(Qt::white);
        p.drawRect(QRectF(7, 13, 6, 5));
        arrowUp({10, 8}, {10, 15}, red);
    } else if (id == "revolve" || id == "revolve.cut") {
        pen(blue, 1.2);
        p.drawLine(QPointF(12, 2), QPointF(12, 22));
        p.setBrush(id == "revolve" ? amber : QColor("#c9d6e3"));
        pen(outline, 1);
        p.drawEllipse(QRectF(4, 6, 16, 12));
        p.setBrush(Qt::white);
        p.drawEllipse(QRectF(9, 9.5, 6, 5));
        pen(id == "revolve" ? blue : red, 1.4);
        p.drawArc(QRectF(2, 3, 20, 18), 200 * 16, 140 * 16);
    } else if (id == "sweep") {
        pen(blue, 1.2);
        QPainterPath path({4, 20});
        path.cubicTo({4, 8}, {14, 14}, {20, 4});
        p.drawPath(path);
        pen(outline, 1);
        p.setBrush(amber);
        p.drawEllipse(QRectF(1, 16, 7, 7));
        p.drawEllipse(QRectF(16.5, 1, 7, 7));
    } else if (id == "loft") {
        pen(outline, 1);
        p.setBrush(amber);
        p.drawPolygon(QPolygonF{{3, 20}, {11, 20}, {21, 6}, {15, 6}});
        pen(blue, 1.4);
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(2, 18, 10, 4));
        p.drawEllipse(QRectF(14, 3, 8, 5));
    } else if (id == "fillet") {
        pen(outline, 1);
        p.setBrush(amber);
        QPainterPath path({3, 21});
        path.lineTo(3, 12);
        path.quadTo(3, 3, 12, 3);
        path.lineTo(21, 3);
        path.lineTo(21, 21);
        path.closeSubpath();
        p.drawPath(path);
        pen(blue, 1.6);
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(3, 3, 18, 18), 90 * 16, 90 * 16);
    } else if (id == "chamfer") {
        pen(outline, 1);
        p.setBrush(amber);
        p.drawPolygon(QPolygonF{{3, 21}, {3, 10}, {10, 3}, {21, 3}, {21, 21}});
        pen(blue, 1.8);
        p.drawLine(QPointF(3, 10), QPointF(10, 3));
    } else if (id == "hole") {
        box({3, 8, 18, 13}, amber, amberDark);
        pen(outline, 1);
        p.setBrush(QColor("#5b6670"));
        p.drawEllipse(QRectF(6, 9, 7, 3.5));
        pen(blue, 1.2);
        p.drawLine(QPointF(9.5, 2), QPointF(9.5, 9));
    } else if (id == "draft") {
        pen(outline, 1);
        p.setBrush(amber);
        p.drawPolygon(QPolygonF{{4, 21}, {20, 21}, {16, 5}, {8, 5}});
        pen(blue, 1.2);
        p.drawLine(QPointF(4, 21), QPointF(4, 5));
    } else if (id == "shell") {
        box({3, 6, 18, 15}, amber, amberDark);
        pen(outline, 1);
        p.setBrush(QColor("#fff6dc"));
        p.drawPolygon(QPolygonF{{6, 10}, {8, 8}, {18, 8}, {16, 10}});
    } else if (id == "rib") {
        pen(outline, 1);
        p.setBrush(amber);
        p.drawPolygon(QPolygonF{{3, 21}, {3, 3}, {7, 3}, {7, 17}, {21, 17}, {21, 21}});
        p.setBrush(QColor("#ffd66b"));
        p.drawPolygon(QPolygonF{{7, 9}, {7, 17}, {15, 17}});
    } else if (id == "pattern") {
        pen(outline, 1);
        for (int x = 0; x < 3; ++x)
            for (int y = 0; y < 2; ++y) {
                p.setBrush(x == 0 && y == 0 ? amber : QColor("#ffe29a"));
                p.drawRect(QRectF(2 + x * 7.5, 5 + y * 8, 5, 5));
            }
        arrowUp({3, 21}, {21, 21}, blue);
    } else if (id == "circularPattern") {
        pen(blue, 1.1);
        p.drawEllipse(QRectF(5, 5, 14, 14));
        pen(outline, 1);
        for (int n = 0; n < 6; ++n) {
            p.save();
            p.translate(12, 12);
            p.rotate(60 * n);
            p.setBrush(n == 0 ? amber : QColor("#ffe29a"));
            p.drawEllipse(QRectF(-2.5, -10, 5, 5));
            p.restore();
        }
    } else if (id == "mirror") {
        pen(outline, 1);
        p.setBrush(amber);
        p.drawPolygon(QPolygonF{{2, 18}, {10, 18}, {10, 6}, {6, 6}});
        p.setBrush(QColor("#ffe29a"));
        p.drawPolygon(QPolygonF{{22, 18}, {14, 18}, {14, 6}, {18, 6}});
        p.setPen(QPen(blue, 1.2, Qt::DashLine));
        p.drawLine(QPointF(12, 2), QPointF(12, 22));
    } else if (id == "thread") {
        pen(outline, 1);
        p.setBrush(QColor("#c9d6e3"));
        p.drawRect(QRectF(7, 3, 10, 18));
        pen(blue, 1.3);
        for (int y = 5; y < 20; y += 4)
            p.drawLine(QPointF(7, y + 2), QPointF(17, y));
    } else if (id == "sketch" || id == "sketch.edit") {
        pen(grey, 1);
        p.setBrush(QColor("#eef2f6"));
        p.drawPolygon(QPolygonF{{2, 16}, {8, 10}, {22, 10}, {16, 16}});
        pen(blue, 1.4);
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(7, 3, 9, 7));
        pen(outline, 1.2);
        p.drawLine(QPointF(15, 21), QPointF(21, 15));
        p.setBrush(amber);
        p.drawPolygon(QPolygonF{{13, 22}, {14, 19}, {20, 13}, {22, 15}, {16, 21}});
    } else if (id == "sketch.3d") {
        pen(grey, 1);
        p.drawLine(QPointF(4, 20), QPointF(4, 6));
        p.drawLine(QPointF(4, 20), QPointF(20, 20));
        p.drawLine(QPointF(4, 20), QPointF(13, 13));
        pen(blue, 1.5);
        QPainterPath path({6, 17});
        path.cubicTo({10, 4}, {16, 22}, {21, 6});
        p.drawPath(path);
    } else if (id == "sketch.finish" || id == "featureAccept") {
        pen(green, 2.4);
        p.drawLine(QPointF(4, 12), QPointF(10, 18));
        p.drawLine(QPointF(10, 18), QPointF(21, 5));
    } else if (id == "sketch.cancel" || id == "featureCancel") {
        pen(red, 2.4);
        p.drawLine(QPointF(6, 6), QPointF(18, 18));
        p.drawLine(QPointF(6, 18), QPointF(18, 6));
    } else if (id.startsWith("sketch.op.")) {
        // CM2 sketch tools: blue sketch geometry, amber for what the tool adds, grey dashes
        // for what it leaves or references.
        auto dashed = [&](QColor c) { p.setPen(QPen(c, 1.1, Qt::DashLine, Qt::RoundCap)); };
        auto dot = [&](QPointF c, QColor fill) {
            pen(outline, .9);
            p.setBrush(fill);
            p.drawEllipse(c, 1.8, 1.8);
            p.setBrush(Qt::NoBrush);
        };
        auto op = id.mid(10);
        if (op == "Fillet") {
            pen(blue, 1.6);
            p.drawLine(QPointF(4, 20), QPointF(4, 12));
            p.drawLine(QPointF(12, 4), QPointF(20, 4));
            pen(amber, 2);
            p.drawArc(QRectF(4, 4, 16, 16), 90 * 16, 90 * 16);
            dashed(grey);
            p.drawLine(QPointF(4, 12), QPointF(4, 4));
            p.drawLine(QPointF(4, 4), QPointF(12, 4));
        } else if (op == "Chamfer") {
            pen(blue, 1.6);
            p.drawLine(QPointF(4, 20), QPointF(4, 11));
            p.drawLine(QPointF(11, 4), QPointF(20, 4));
            pen(amber, 2);
            p.drawLine(QPointF(4, 11), QPointF(11, 4));
            dashed(grey);
            p.drawLine(QPointF(4, 11), QPointF(4, 4));
            p.drawLine(QPointF(4, 4), QPointF(11, 4));
        } else if (op == "Offset") {
            pen(blue, 1.6);
            p.drawPolyline(QPolygonF{{4, 20}, {4, 8}, {16, 8}});
            pen(amber, 1.6);
            p.drawPolyline(QPolygonF{{9, 20}, {9, 13}, {16, 13}});
            pen(outline, 1);
            p.drawLine(QPointF(18, 8), QPointF(18, 13));
            p.drawLine(QPointF(17, 8), QPointF(19, 8));
            p.drawLine(QPointF(17, 13), QPointF(19, 13));
        } else if (op == "Mirror" || op == "DynamicMirror") {
            p.setPen(QPen(outline, 1.1, Qt::DashDotLine));
            p.drawLine(QPointF(12, 2), QPointF(12, 22));
            pen(blue, 1.6);
            p.drawPolyline(QPolygonF{{9, 5}, {3, 10}, {9, 18}});
            pen(amber, 1.6);
            p.drawPolyline(QPolygonF{{15, 5}, {21, 10}, {15, 18}});
            if (op == "DynamicMirror") {
                pen(green, 1.4);
                p.drawLine(QPointF(9, 21), QPointF(15, 21));
                p.drawLine(QPointF(9, 21), QPointF(11, 19.5));
                p.drawLine(QPointF(15, 21), QPointF(13, 19.5));
            }
        } else if (op == "LinearPattern" || op == "EditPattern") {
            pen(blue, 1.4);
            p.drawRect(QRectF(3, 13, 5, 5));
            pen(amber, 1.4);
            p.drawRect(QRectF(10, 13, 5, 5));
            p.drawRect(QRectF(17, 13, 5, 5));
            p.drawRect(QRectF(3, 6, 5, 5));
            if (op == "EditPattern") {
                pen(outline, 1.1);
                p.setBrush(amber);
                p.drawPolygon(QPolygonF{{11, 11}, {12, 8}, {19, 1}, {22, 4}, {15, 11}});
                p.setBrush(Qt::NoBrush);
            } else {
                dashed(grey);
                p.drawRect(QRectF(10, 6, 5, 5));
                p.drawRect(QRectF(17, 6, 5, 5));
            }
        } else if (op == "CircularPattern") {
            dashed(grey);
            p.drawEllipse(QRectF(4, 4, 16, 16));
            dot({12, 12}, grey);
            pen(blue, 1.4);
            p.drawEllipse(QPointF(12, 4), 2.5, 2.5);
            pen(amber, 1.4);
            p.drawEllipse(QPointF(20, 12), 2.5, 2.5);
            p.drawEllipse(QPointF(12, 20), 2.5, 2.5);
            p.drawEllipse(QPointF(4, 12), 2.5, 2.5);
        } else if (op == "Move" || op == "Copy") {
            if (op == "Copy") {
                pen(blue, 1.6);
                p.drawLine(QPointF(3, 20), QPointF(10, 13));
            } else {
                dashed(grey);
                p.drawLine(QPointF(3, 20), QPointF(10, 13));
            }
            pen(amber, 1.6);
            p.drawLine(QPointF(13, 11), QPointF(20, 4));
            arrowUp({6, 11}, {14, 3}, outline);
        } else if (op == "Rotate") {
            dot({6, 18}, grey);
            dashed(grey);
            p.drawLine(QPointF(6, 18), QPointF(21, 18));
            pen(amber, 1.6);
            p.drawLine(QPointF(6, 18), QPointF(16, 5));
            pen(outline, 1.2);
            p.drawArc(QRectF(-4, 8, 20, 20), 0, 52 * 16);
        } else if (op == "Scale") {
            pen(blue, 1.4);
            p.drawRect(QRectF(3, 13, 7, 7));
            pen(amber, 1.6);
            p.drawRect(QRectF(3, 4, 16, 16));
            arrowUp({9, 14}, {16, 7}, outline);
        }
    } else if (id == "curve.helix") {
        pen(blue, 1.4);
        for (int i = 0; i < 4; ++i)
            p.drawArc(QRectF(5, 3 + i * 4.5, 14, 5), 0, 180 * 16 * (i % 2 ? -1 : 1));
    } else if (id == "curve.composite") {
        pen(blue, 1.5);
        p.drawLine(QPointF(3, 19), QPointF(10, 12));
        p.drawArc(QRectF(8, 4, 12, 12), 180 * 16, -150 * 16);
        pen(outline, 1);
        p.setBrush(amber);
        p.drawEllipse(QPointF(10, 12), 2, 2);
    } else if (id == "curve.projected") {
        pen(grey, 1);
        p.setBrush(QColor("#eef2f6"));
        p.drawPolygon(QPolygonF{{2, 19}, {8, 14}, {22, 14}, {16, 19}});
        pen(blue, 1.5);
        p.setBrush(Qt::NoBrush);
        QPainterPath path({5, 6});
        path.cubicTo({9, 1}, {13, 11}, {19, 5});
        p.drawPath(path);
        p.setPen(QPen(blue, 1, Qt::DashLine));
        p.drawLine(QPointF(5, 6), QPointF(5, 17));
        p.drawLine(QPointF(19, 5), QPointF(19, 16));
    } else if (id == "massProperties") {
        pen(outline, 1);
        p.setBrush(QColor("#c9d6e3"));
        p.drawPolygon(QPolygonF{{4, 20}, {8, 8}, {16, 8}, {20, 20}});
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(9.5, 2, 5, 5));
    } else if (id == "sectionProperties" || id == "sectionView") {
        box({3, 6, 18, 15}, amber, amberDark);
        p.setPen(QPen(blue, 1.4));
        p.setBrush(QColor(47, 116, 192, 90));
        p.drawPolygon(QPolygonF{{2, 15}, {8, 9}, {23, 9}, {17, 15}});
    } else if (id == "material.manage") {
        pen(outline, 1);
        p.setBrush(QColor("#b8c4cf"));
        p.drawPolygon(QPolygonF{{3, 9}, {12, 4}, {21, 9}, {12, 14}});
        p.setBrush(QColor("#8996a3"));
        p.drawPolygon(QPolygonF{{3, 9}, {12, 14}, {12, 21}, {3, 16}});
        p.setBrush(QColor("#a3afbb"));
        p.drawPolygon(QPolygonF{{21, 9}, {12, 14}, {12, 21}, {21, 16}});
    } else if (id == "appearance.manage") {
        pen(outline, 1);
        p.setBrush(QColor("#e03131"));
        p.drawEllipse(QRectF(3, 3, 9, 9));
        p.setBrush(QColor("#2f9e44"));
        p.drawEllipse(QRectF(12, 3, 9, 9));
        p.setBrush(QColor("#1971c2"));
        p.drawEllipse(QRectF(7.5, 11, 9, 9));
    } else if (id == "view.normalTo" || id.startsWith("view.")) {
        box({4, 5, 16, 15}, QColor("#dbe4ee"), QColor("#b8c4cf"));
        pen(blue, 1.4);
        p.setBrush(QColor(47, 116, 192, 110));
        if (id == "view.Front" || id == "view.normalTo")
            p.drawRect(QRectF(4, 9.8, 11.2, 10.2));
        else if (id == "view.Top")
            p.drawPolygon(QPolygonF{{4, 9.8}, {8.8, 5}, {20, 5}, {15.2, 9.8}});
        else if (id == "view.Right")
            p.drawPolygon(QPolygonF{{15.2, 9.8}, {20, 5}, {20, 15.2}, {15.2, 20}});
    } else if (id == "history") {
        pen(outline, 1.3);
        p.drawEllipse(QRectF(4, 4, 16, 16));
        p.drawLine(QPointF(12, 12), QPointF(12, 7));
        p.drawLine(QPointF(12, 12), QPointF(16, 13));
        pen(blue, 1.6);
        p.drawArc(QRectF(1.5, 1.5, 21, 21), 120 * 16, 60 * 16);
    } else if (id == "assembly") {
        box({2, 9, 11, 11}, amber, amberDark);
        box({11, 3, 11, 11}, QColor("#9ec5ec"), QColor("#6fa3d6"));
    } else if (id.startsWith("drawing")) {
        pen(outline, 1);
        p.setBrush(Qt::white);
        p.drawRect(QRectF(3, 3, 18, 18));
        pen(blue, 1.2);
        p.drawRect(QRectF(6, 7, 6, 6));
        p.drawRect(QRectF(14, 7, 4, 6));
        p.drawLine(QPointF(4, 18), QPointF(20, 18));
    } else if (id.startsWith("datum") || id == "supports.edit") {
        pen(QColor("#6b7785"), 1.1);
        p.setBrush(QColor(154, 165, 177, 80));
        p.drawPolygon(QPolygonF{{2, 16}, {8, 8}, {22, 8}, {16, 16}});
        pen(blue, 1.4);
        p.drawLine(QPointF(12, 2), QPointF(12, 22));
    }
}
// True when drawCommandIcon has a dedicated glyph for this command id.
inline bool hasCommandIcon(const QString &id) {
    static const QStringList ids{"extrude",
                                 "extrude.cut",
                                 "revolve",
                                 "revolve.cut",
                                 "sweep",
                                 "loft",
                                 "fillet",
                                 "chamfer",
                                 "hole",
                                 "draft",
                                 "shell",
                                 "rib",
                                 "pattern",
                                 "circularPattern",
                                 "mirror",
                                 "thread",
                                 "sketch",
                                 "sketch.edit",
                                 "sketch.3d",
                                 "sketch.finish",
                                 "sketch.cancel",
                                 "curve.helix",
                                 "curve.composite",
                                 "curve.projected",
                                 "massProperties",
                                 "sectionProperties",
                                 "sectionView",
                                 "material.manage",
                                 "appearance.manage",
                                 "history",
                                 "assembly"};
    // CM2 sketch tools (sketch.op.*) each have their own glyph.
    static const QStringList sketchOps{
        "Fillet",      "Chamfer",         "Offset", "Mirror", "DynamicMirror", "LinearPattern",
        "EditPattern", "CircularPattern", "Move",   "Copy",   "Rotate",        "Scale"};
    return ids.contains(id) || id.startsWith("view.") || id.startsWith("drawing") ||
           id.startsWith("datum") || id == "supports.edit" ||
           (id.startsWith("sketch.op.") && sketchOps.contains(id.mid(10)));
}
} // namespace cad

// SolidWorks-parity SP-E: light grey workspace chrome independent of the OS dark mode.
#include "Theme.hpp"
#include <QApplication>
#include <QPalette>
#include <QStyleFactory>
namespace cad {
void applySolidWorksTheme() {
    auto *app = qobject_cast<QApplication *>(QCoreApplication::instance());
    if (!app || app->property("cadTheme").toString() == "SolidWorks")
        return;
    app->setProperty("cadTheme", "SolidWorks");
    // The native macOS style ignores application palettes and follows dark mode.
    if (auto *fusion = QStyleFactory::create("Fusion"))
        app->setStyle(fusion);
    QPalette p;
    const QColor window("#ececec"), base("#ffffff"), text("#1e1e1e"), button("#e4e4e4"),
        highlight("#3b84d6"), mid("#b8b8b8");
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, QColor("#f5f7fa"));
    p.setColor(QPalette::ToolTipBase, QColor("#ffffe1"));
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, QColor("#8a8a8a"));
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Light, Qt::white);
    p.setColor(QPalette::Midlight, QColor("#d6d6d6"));
    p.setColor(QPalette::Mid, mid);
    p.setColor(QPalette::Dark, QColor("#8c8c8c"));
    p.setColor(QPalette::Shadow, QColor("#5a5a5a"));
    p.setColor(QPalette::Highlight, highlight);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Link, QColor("#1f6fc5"));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, QColor("#9a9a9a"));
    p.setColor(QPalette::Disabled, QPalette::Base, window);
    p.setColor(QPalette::Disabled, QPalette::Button, QColor("#e9e9e9"));
    app->setPalette(p);
}
QString solidWorksStyleSheet() {
    return QStringLiteral(
        "QMainWindow { background: #ececec; }"
        "QToolBar { spacing: 2px; padding: 2px; border: 0; background: #f4f4f4; }"
        "QToolBar#commandsFeatures, QToolBar#commandsSketch, QToolBar#commandsEvaluate,"
        " QToolBar#commandsAssembly, QToolBar#commandsDrawing {"
        " background: qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #fbfbfb, stop:1 #e9e9e9); }"
        "QToolButton { padding: 3px 5px; border: 1px solid transparent; border-radius: 3px; }"
        "QToolButton:hover { background: #dce9f7; border-color: #9cc1e8; }"
        "QToolButton:checked { background: #c4dcf5; border-color: #5b9be0; color: #1e1e1e; }"
        "QToolButton:disabled { color: #9a9a9a; }"
        "QTabWidget#commandTabs::pane { border: 0; border-top: 1px solid #c8c8c8; }"
        "QTabWidget#commandTabs QTabBar::tab { background: #e4e4e4; border: 1px solid #c8c8c8;"
        " border-top: 0; padding: 3px 14px; margin-right: 1px; color: #333; }"
        "QTabWidget#commandTabs QTabBar::tab:selected { background: #fbfbfb; color: #000;"
        " font-weight: 600; }"
        "QDockWidget::title { padding: 4px; background: #e4e4e4; }"
        "QTreeWidget#modelTree { border: 0; background: #ffffff; }"
        "QTreeWidget#modelTree::item { padding: 2px 0; }"
        "QTreeWidget#modelTree::item:selected { background: #c4dcf5; color: #000; }"
        "QTabWidget#managerTabs::pane { border: 0; }"
        "QLineEdit { padding: 3px; }"
        "QGroupBox { margin-top: 8px; padding-top: 10px; }"
        "QStatusBar { background: #e4e4e4; border-top: 1px solid #c8c8c8; }");
}
} // namespace cad

#include "editor_style.hpp"

#include <QApplication>
#include <QPalette>

namespace foundation {

void apply_editor_style(QApplication& app) {
    const QColor window("#16191f"), base("#1c2027"), raised("#262c36");
    const QColor text("#e1e7ef"), muted("#94a0af"), accent("#386290");
    QPalette palette;
    palette.setColor(QPalette::Window, window);
    palette.setColor(QPalette::Base, base);
    palette.setColor(QPalette::AlternateBase, raised);
    palette.setColor(QPalette::Button, raised);
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::ToolTipBase, raised);
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::HighlightedText, Qt::white);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        palette.setColor(QPalette::Disabled, role, muted);
    app.setPalette(palette);
    app.setStyleSheet(QStringLiteral(
        "QMainWindow, QStatusBar { background: palette(window); color: palette(window-text); }"
        "QStatusBar { padding: 4px 8px; }"
        "QToolBar { spacing: 4px; padding: 4px; }"
        "QDockWidget::title { padding: 5px; background: palette(button); }"
        "QToolButton { padding: 4px 6px; }"
        "QToolButton:hover { background: palette(button); }"
        "QToolButton:focus { border: 1px solid palette(highlight); }"));
}

} // namespace foundation

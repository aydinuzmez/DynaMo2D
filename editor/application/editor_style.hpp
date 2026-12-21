#pragma once

#include <QColor>
#include <QString>

class QApplication;
class QDockWidget;
class QMainWindow;
class QWidget;
class QIcon;
class QPalette;

namespace foundation {

/// Configures the shared native widget palette and editor spacing.
void apply_editor_style(QApplication& app);
/// Uses the shared dock drag preview for a standalone title bar.
void install_dock_header_drag(QWidget& header, QMainWindow& window, QDockWidget& dock);

/// Visual design system: centralized color tokens, icon factory, and
/// component/canvas style helpers used across the editor.
namespace visual_design {

/// Standardized color tokens (dark theme).
struct ColorTokens {
    static QColor window() { return QColor("#16191f"); }
    static QColor base() { return QColor("#1c2027"); }
    static QColor raised() { return QColor("#262c36"); }
    static QColor text() { return QColor("#e1e7ef"); }
    static QColor muted() { return QColor("#94a0af"); }
    static QColor accent() { return QColor("#386290"); }
    static QColor highlight() { return QColor("#4a7ab5"); }
    static QColor border() { return QColor("#343d49"); }
    static QColor canvasBackground() { return QColor("#1a1d23"); }
    static QColor canvasGrid() { return QColor("#2a3038"); }
    static QColor canvasSelection() { return QColor("#386290"); }
    static QColor canvasHover() { return QColor("#4a7ab5"); }
};

/// Standardized spacing values.
struct Spacing {
    static constexpr int xs = 2;
    static constexpr int sm = 4;
    static constexpr int md = 8;
    static constexpr int lg = 12;
    static constexpr int xl = 16;
};

/// Standardized icon size.
struct IconSize {
    static constexpr int sm = 12;
    static constexpr int md = 16;
    static constexpr int lg = 20;
    static constexpr int xl = 24;
};

/// Returns a consistent icon for a named editor action.
QIcon editor_icon(const QString& name);

/// Returns a standardized stylesheet fragment for canvas widgets.
QString canvas_style_sheet();

/// Returns a standardized stylesheet fragment for component widgets.
QString component_style_sheet();

} // namespace visual_design

} // namespace foundation

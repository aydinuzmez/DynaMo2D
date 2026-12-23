#pragma once

#include "foundation/project.hpp"

#include <QWidget>
#include <cstdint>
#include <tuple>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTimer;

namespace foundation {

class Viewport;

/// One weight fix at a time, between the viewport and its tools. The mesh shows the result of the current settings
/// until Apply writes it as one undo step or Cancel drops it. Without selected points the whole mesh is fixed.
class WeightFixBar final : public QWidget {
  public:
    enum class Fix { clean, copy };

    WeightFixBar(QWidget* parent, Viewport& viewport);
    /// Shows the settings of a fix and previews it. The Weights tool must be active.
    void open(Fix fix);
    /// Drops the preview and hides the bar.
    void cancel();
    /// Cancels after the current key event, so that Escape does not reach another command.
    void cancel_later();
    /// Previews again after the selection, the project or the locked bones changed.
    void sync();

  private:
    void preview();
    void apply();
    [[nodiscard]] bool ready() const;
    void fill_sources();

    using Context = std::tuple<std::uint64_t, Revision, ObjectId, ObjectId, std::vector<MeshVertexId>,
                               std::vector<ObjectId>>;
    [[nodiscard]] Context context() const;

    Viewport& viewport_;
    Fix fix_ = Fix::clean;
    Context context_;
    bool previewed_{};
    QLabel* title_{};
    QWidget *clean_{}, *copy_{};
    QDoubleSpinBox* threshold_{};
    QSpinBox* limit_{};
    QComboBox* source_{};
    QLabel* message_{};
    QPushButton *apply_{}, *cancel_{};
    QTimer* timer_{};
};

} // namespace foundation

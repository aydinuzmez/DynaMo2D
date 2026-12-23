#pragma once

#include "foundation/project.hpp"

#include <QWidget>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

class QComboBox;
class QLabel;
class QTimer;

namespace foundation {

class Viewport;

/// Asks for one object of the rig, between the viewport and its tools. The object can be clicked in the viewport or
/// the hierarchy, or chosen in the bar.
class PickBar final : public QWidget {
  public:
    /// Uses the picked object. Returns the problem, or an empty text when the bar can close.
    using Pick = std::function<QString(ObjectId)>;

    PickBar(QWidget* parent, Viewport& viewport);
    /// Asks for one of the choices. A click on a part of a choice, such as its image, counts for the choice.
    void open(const QString& request, std::vector<std::pair<ObjectId, QString>> choices, Pick pick);
    /// Closes the bar and selects the objects that were selected before.
    void cancel();
    /// Cancels after the current key event, so that Escape does not reach another command.
    void cancel_later();
    /// Follows the selection, and closes the bar when the project or the mode changed.
    void sync();

  private:
    void take(ObjectId id);
    void close_bar();

    Viewport& viewport_;
    std::vector<std::pair<ObjectId, QString>> choices_;
    std::vector<ObjectId> selection_;
    Pick pick_;
    std::uint64_t session_{};
    Revision revision_{};
    ObjectId seen_;
    QLabel *request_{}, *problem_{};
    QComboBox* choice_{};
    QTimer* timer_{};
};

} // namespace foundation

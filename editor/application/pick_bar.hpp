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

/// Asks for one object of the rig or one image, between the viewport and its tools. An object can be clicked in the
/// viewport or the hierarchy, or chosen in the bar. An image is chosen in the hierarchy.
class PickBar final : public QWidget {
  public:
    /// Uses the picked object. Returns the problem, or an empty text when the bar can close.
    using Pick = std::function<QString(ObjectId)>;

    PickBar(QWidget* parent, Viewport& viewport);
    /// Uses the image, like Pick.
    using PickImage = std::function<QString(AssetId)>;

    /// Asks for one of the choices. A click on a part of a choice, such as its image, counts for the choice.
    void open(const QString& request, std::vector<std::pair<ObjectId, QString>> choices, Pick pick);
    /// Asks for an image. The hierarchy passes the chosen one to take_image.
    void open_image(const QString& request, PickImage pick);
    [[nodiscard]] bool asks_image() const { return !isHidden() && pick_image_; }
    void take_image(AssetId image);
    /// Closes the bar and selects the objects that were selected before.
    void cancel();
    /// Cancels after the current key event, so that Escape does not reach another command.
    void cancel_later();
    /// Follows the selection, and closes the bar when the project or the mode changed.
    void sync();

  private:
    void begin(const QString& request);
    void finish(const QString& problem, std::uint64_t request);
    void take(ObjectId id);
    void close_bar();

    Viewport& viewport_;
    std::vector<std::pair<ObjectId, QString>> choices_;
    std::vector<ObjectId> selection_;
    Pick pick_;
    PickImage pick_image_;
    /// Counts the requests, because a pick can open the next one.
    std::uint64_t request_number_{};
    std::uint64_t session_{};
    Revision revision_{};
    ObjectId seen_;
    QLabel *request_{}, *problem_{};
    QComboBox* choice_{};
    QTimer* timer_{};
};

} // namespace foundation

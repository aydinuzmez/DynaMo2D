#pragma once

#include "foundation/project.hpp"

#include <QImage>
#include <QString>
#include <QWidget>
#include <functional>
#include <vector>

class QLabel;
class QPushButton;
class QTimer;
class QToolButton;
class QVBoxLayout;

namespace foundation::inspector {

class PropertySpinBox;

/// What the Inspector shows for one slot of the selected bone or artwork.
struct SlotView {
    /// One image that the slot can show. The key selects it, and the asset is empty for shapes without a texture.
    struct Picture {
        QString key, skin;
        AssetId asset;
        bool operator==(const Picture&) const = default;
    };
    ObjectId id;
    /// `note` tells slots with the same name apart, as in the Hierarchy.
    QString name, note;
    std::vector<Picture> pictures;
    /// The values of the current frame. An empty key shows no image.
    QString shown;
    int order{};
    /// Whether the current frame has a key for the image or the draw order.
    bool image_keyed = false, order_keyed = false;
    /// Why the slot may not look as expected, such as "Transparent".
    QString state;
};

/// The slots of the selection at the top of the Inspector: name, images and draw order. A click on an image shows it.
/// The owner writes the project and calls `set` with the result.
class SlotSection final : public QWidget {
  public:
    struct Callbacks {
        /// Selects the slot, which opens all of its fields.
        std::function<void(ObjectId)> open;
        std::function<void(ObjectId, const QString&)> show_image;
        std::function<void(ObjectId, int)> set_order;
        std::function<QImage(AssetId, QSize)> load;
    };
    SlotSection(Callbacks callbacks, QWidget* parent);

    /// Shows these slots, or hides the section without any. Keyboard focus stays while the slots and images do.
    void set(const QString& title, std::vector<SlotView> slots);

    /// The slots as they are shown, to change only their values.
    [[nodiscard]] const std::vector<SlotView>& slots() const { return slots_; }
    [[nodiscard]] std::size_t count() const { return rows_.size(); }
    [[nodiscard]] QPushButton& name(std::size_t slot) const { return *rows_.at(slot).name; }
    /// The image buttons of a slot. The last one of several shows no image.
    [[nodiscard]] const std::vector<QToolButton*>& images(std::size_t slot) const { return rows_.at(slot).images; }
    [[nodiscard]] PropertySpinBox& order(std::size_t slot) const { return *rows_.at(slot).order; }
    [[nodiscard]] QString state(std::size_t slot) const;
    /// Whether the slot shows a key mark for its image.
    [[nodiscard]] bool image_marked(std::size_t slot) const;

  private:
    struct Row {
        QWidget* holder{};
        QPushButton* name{};
        QLabel* order_label{};
        PropertySpinBox* order{};
        std::vector<QToolButton*> images;
        QLabel* state{};
    };
    struct Pending {
        QToolButton* button{};
        AssetId asset;
    };
    void build();
    void show_values();
    void load_next();

    Callbacks callbacks_;
    std::vector<SlotView> slots_;
    std::vector<Row> rows_;
    std::vector<Pending> pending_;
    QToolButton* toggle_{};
    QVBoxLayout* column_{};
    QTimer* loader_{};
};

} // namespace foundation::inspector

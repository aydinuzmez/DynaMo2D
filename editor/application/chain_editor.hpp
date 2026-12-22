#pragma once

#include "foundation/project.hpp"

#include <QString>
#include <QWidget>
#include <functional>
#include <span>
#include <utility>
#include <vector>

class QListWidget;
class QPushButton;
class QToolButton;

namespace foundation::inspector {

/// Edits an ordered list of bones, such as the bones that follow a path. The list keeps at least one bone.
/// The owner writes the project. The editor reports each complete new order.
class ChainEditor final : public QWidget {
  public:
    using Commit = std::function<void(std::vector<ObjectId>)>;
    ChainEditor(const QString& name, Commit commit, QWidget* parent);

    /// Shows `chain`, and offers the other `bones` for adding.
    void set(std::vector<std::pair<QString, ObjectId>> bones, std::span<const ObjectId> chain);

    [[nodiscard]] QListWidget& list() const { return *list_; }
    [[nodiscard]] QPushButton& add() const { return *add_; }
    [[nodiscard]] QToolButton& up() const { return *up_; }
    [[nodiscard]] QToolButton& down() const { return *down_; }
    [[nodiscard]] QToolButton& remove() const { return *remove_; }

  private:
    void move(int distance);
    void update_buttons();
    /// Reports `chain` and keeps `selected` as the current bone.
    void submit(std::vector<ObjectId> chain, ObjectId selected);

    Commit commit_;
    std::vector<std::pair<QString, ObjectId>> bones_;
    std::vector<ObjectId> chain_;
    ObjectId selected_;
    QListWidget* list_{};
    QPushButton* add_{};
    QToolButton *up_{}, *down_{}, *remove_{};
};

} // namespace foundation::inspector

#pragma once

#include "ordered_list.hpp"
#include "property_rows.hpp"

#include <array>
#include <functional>

class QLabel;

namespace foundation::inspector {

class ResponseGraph;

/// The response curve of a driven parameter: its keys, a graph and the output for a test input.
/// The owner writes the project.
class ResponseEditor final : public QWidget {
  public:
    using Commit = std::function<void(std::vector<ResponseKey>)>;
    /// `refuse` reports an edit that the curve cannot hold.
    ResponseEditor(Commit commit, std::function<void(const QString&)> refuse, QWidget* parent);

    /// Shows `drive`. `subject` names what drives what. `restart` begins at the first key and its input.
    void set(const DriveDefinition& drive, const QString& subject, bool restart);

    [[nodiscard]] OrderedList& keys() const { return *keys_; }
    [[nodiscard]] PropertySpinBox& input() const { return *fields_[0]; }
    [[nodiscard]] PropertySpinBox& output() const { return *fields_[1]; }
    [[nodiscard]] PropertySpinBox& probe() const { return *probe_; }
    [[nodiscard]] QString result() const;

  private:
    [[nodiscard]] std::size_t current() const;
    void show_key();
    void show_result();
    void edit(std::size_t field, double value);

    Commit commit_;
    std::function<void(const QString&)> refuse_;
    DriveDefinition drive_;
    QLabel *subject_{}, *result_{};
    OrderedList* keys_{};
    std::array<PropertySpinBox*, 2> fields_{};
    std::array<double, 2> displayed_{};
    PropertySpinBox* probe_{};
    ResponseGraph* graph_{};
};

/// The curve with a new key behind `after`: halfway to the next key, or one step past the last one.
/// The new key keeps the current shape as closely as its interpolation allows.
[[nodiscard]] std::vector<ResponseKey> insert_response_key(const DriveDefinition& drive, std::size_t after);

} // namespace foundation::inspector

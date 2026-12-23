#pragma once

#include "foundation/project.hpp"
#include "skills.hpp"

#include <QWidget>
#include <memory>
#include <vector>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSettings;
class QToolButton;
class QVBoxLayout;

namespace foundation {

/// The skills that a connected agent can read, with a switch for each. Skills of DynaMo start on. Skills in the project
/// folder can come from someone else, so they start off, and turn off again when their file changes.
class SkillSection final : public QWidget {
  public:
    explicit SkillSection(QWidget* parent);
    ~SkillSection() override;

    /// Keeps the switches in other settings. Tests use a file of their own.
    void use_settings(std::unique_ptr<QSettings> settings);
    /// Shows the skills for a project. The folder is empty for a project that was never saved.
    void open(DocumentId document, const std::filesystem::path& folder);
    /// Reads the project folder again. Rows are only built again when a skill changed.
    void reload();
    void turn(const std::string& name, bool on);
    /// Opens the form for a new skill, or for a skill of the project with this name.
    void write(const std::string& name = {});
    /// Saves the form as a file in the project folder. A new skill is on, and an edited one stays as it was. Returns why
    /// it was not saved, or nothing.
    [[nodiscard]] QString save();
    void cancel();
    /// The skills that are on and whose needs are on. Reads the project folder first.
    [[nodiscard]] Skills available();

  private:
    struct Entry {
        Skill skill;
        bool from_project{};
        /// Marks the content of a project skill, so that a permission does not carry over to another text.
        QString mark;
        std::filesystem::path file{};
        QCheckBox* box{};
        QLabel* note{};
    };
    [[nodiscard]] QString key(const Entry& entry) const;
    [[nodiscard]] bool chosen(const Entry& entry) const;
    [[nodiscard]] Skills usable() const;
    [[nodiscard]] Entry* find(const std::string& name);
    void build_form();
    void build();
    void refresh();

    std::unique_ptr<QSettings> settings_;
    DocumentId document_;
    std::filesystem::path folder_;
    std::vector<Entry> entries_;
    int unreadable_{};
    QToolButton* toggle_{};
    QWidget* body_{};
    QVBoxLayout* rows_{};
    QPushButton* add_{};
    QWidget* form_{};
    QLabel *form_title_{}, *form_problem_{};
    QLineEdit *form_name_{}, *form_description_{};
    QPlainTextEdit* form_text_{};
    /// The skill in the form and its content when the form opened. Both are empty for a new one.
    std::string edited_;
    QString edited_mark_;
    std::vector<QWidget*> frames_;
};

} // namespace foundation

#pragma once

#include "foundation/project.hpp"

#include <QString>
#include <QWidget>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

class QComboBox;
class QFormLayout;
class QLabel;
class QPushButton;
class QToolButton;

namespace foundation::inspector {

class OrderedList;
class PropertySpinBox;

/// What the Inspector shows for one linked character.
struct CharacterView {
    /// A slot and key of the character's skins that can show a mesh.
    struct Mapping {
        QString label;
        ObjectId slot, current;
        std::string key;
        std::vector<std::pair<QString, ObjectId>> meshes;
    };
    ObjectId id;
    CharacterDefinition link;
    /// Set when the pinned external rig cannot be read. The sections then show this text alone.
    QString unavailable;
    /// Whether showing the character in the viewport loads the pinned rig.
    bool can_show = false;
    std::vector<ObjectRecord> skins, bones, attachments, meshes;
    std::vector<std::pair<QString, AssetId>> images;
    std::vector<Mapping> mappings;
};

/// Sections for the values that a linked character changes from its rig. Lists hold the changed images and bones
/// only. The owner writes the project and calls `set` with the result.
class CharacterSections final : public QWidget {
  public:
    enum class Part { skin, images, meshes, bones, weights };
    struct Callbacks {
        std::function<void(CharacterDefinition)> commit;
        /// Gives this character a skin variant that shows a mesh for a slot and key.
        std::function<void(const CharacterView::Mapping&, ObjectId mesh)> assign_mesh;
        std::function<void(ObjectId mesh)> paint_weights;
        std::function<void()> show_character;
    };
    CharacterSections(Callbacks callbacks, QWidget* parent);

    /// Shows a character, or hides every section.
    void set(std::optional<CharacterView> view);
    /// Opens a section and gives its first field keyboard focus.
    void reveal(Part part);
    void set_problem(const QString& text);
    [[nodiscard]] QString problem() const;
    [[nodiscard]] OrderedList& images() const { return *images_; }
    [[nodiscard]] OrderedList& bones() const { return *bones_; }
    /// Visible controls in keyboard order.
    [[nodiscard]] std::vector<QWidget*> focus_order() const;

  private:
    struct Section {
        QToolButton* toggle{};
        QWidget* body{};
        QFormLayout* form{};
    };
    Section section(const char* title, const char* name);
    QComboBox* choice(QWidget& parent, const char* name, const char* label);
    PropertySpinBox* number(QWidget& parent, const char* name, const char* label, double minimum, double maximum);
    QToolButton* reset(QWidget& parent, const char* name, const char* label);
    void build_images();
    void build_meshes();
    void build_bones();
    void build_weights();

    void show_images();
    void show_image();
    void show_bones();
    void show_bone();
    void show_mesh_choices();
    void show_weights();
    [[nodiscard]] const ObjectRecord* current_image() const;
    [[nodiscard]] const ObjectRecord* current_bone() const;
    void edit_image(const std::function<void(CharacterRegionOverride&)>& change);
    void edit_bone(const std::function<void(CharacterBoneOverride&)>& change);
    void commit(CharacterDefinition next);

    Callbacks callbacks_;
    std::optional<CharacterView> view_;
    /// The chosen list entries. A new entry stays here until its first change is written.
    ObjectId image_, new_image_, bone_, new_bone_, weight_mesh_;

    QLabel *unavailable_{}, *problem_{};
    QPushButton* show_{};
    QWidget* sections_{};
    Section skin_section_, mesh_section_, weight_section_;
    QComboBox* skin_{};
    OrderedList *images_{}, *bones_{};
    QWidget *image_fields_{}, *bone_fields_{};
    QComboBox* asset_{};
    PropertySpinBox *offset_x_{}, *offset_y_{};
    QToolButton* offset_reset_{};
    QComboBox *mapping_{}, *mesh_{};
    QPushButton* assign_{};
    PropertySpinBox *length_{}, *position_x_{}, *position_y_{};
    QToolButton *length_reset_{}, *position_reset_{};
    QLabel* bone_note_{};
    QComboBox* weighted_{};
    QLabel* weight_note_{};
    QPushButton *paint_{}, *weights_reset_{};
    std::vector<QWidget*> order_;
};

} // namespace foundation::inspector

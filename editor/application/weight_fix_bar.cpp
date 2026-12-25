#include "weight_fix_bar.hpp"

#include "../viewport/viewport.hpp"

#include <foundation/project_format.hpp>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <utility>

namespace foundation {
namespace {
QString explain(const QString& problem) {
    if (problem.contains("does not cover"))
        return QStringLiteral("The other image does not cover all of these points. Select only the points it covers.");
    if (problem.contains("matching saved bind palettes"))
        return QStringLiteral("Both images must be bound to the same bones in the same pose.");
    if (problem.contains("positive unlocked survivor"))
        return QStringLiteral("This would leave a point without a bone. Use a lower percentage or unlock a bone.");
    if (problem.contains("Locked influences exceed"))
        return QStringLiteral("More bones are locked than this limit allows.");
    if (problem.contains("unlocked bind bone")) return QStringLiteral("Every bone is locked. Unlock one first.");
    return problem;
}

const char* title(WeightFixBar::Fix fix) {
    switch (fix) {
    case WeightFixBar::Fix::clean: return "Clean up weights";
    case WeightFixBar::Fix::copy: return "Copy weights";
    case WeightFixBar::Fix::automatic: return "Automatic weights";
    case WeightFixBar::Fix::bind: return "Bind bones";
    }
    return "";
}

QIcon bound_icon(bool bound) {
    QPixmap image(24, 24);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(bound ? "#ff9d3a" : "#8b96a5"), 2));
    if (bound) painter.setBrush(QColor("#ff9d3a"));
    painter.drawEllipse(QRectF(6, 6, 12, 12));
    return QIcon(image);
}
} // namespace

WeightFixBar::WeightFixBar(QWidget* parent, Viewport& viewport, std::function<bool()> start_tool)
    : QWidget(parent), viewport_(viewport), start_tool_(std::move(start_tool)) {
    setObjectName("dynamo.weight-fix");
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet("#dynamo\\.weight-fix { background: #1c2027; border-top: 1px solid #343d49; }");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(10, 6, 10, 6);
    column->setSpacing(6);
    auto* settings = new QHBoxLayout;
    settings->setSpacing(8);
    column->addLayout(settings);
    title_ = new QLabel(this);
    title_->setStyleSheet("font-weight: 600;");
    settings->addWidget(title_);
    settings->addSpacing(8);
    const auto page = [&] {
        auto* widget = new QWidget(this);
        auto* row = new QHBoxLayout(widget);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(6);
        settings->addWidget(widget);
        return widget;
    };
    const auto add = [](QWidget* row, const QString& label, QWidget* field, const char* name) {
        auto* text = new QLabel(label, row);
        text->setBuddy(field);
        field->setObjectName(QString::fromLatin1(name));
        field->setAccessibleName(label);
        row->layout()->addWidget(text);
        row->layout()->addWidget(field);
    };
    choose_ = page();
    mesh_ = new QComboBox(choose_);
    mesh_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    mesh_->setMinimumContentsLength(18);
    mesh_->setPlaceholderText(QStringLiteral("Choose an image"));
    add(choose_, QStringLiteral("Image"), mesh_, "dynamo.weight-fix.mesh");
    clean_ = page();
    threshold_ = new QDoubleSpinBox(clean_);
    threshold_->setRange(0, 50);
    threshold_->setDecimals(1);
    threshold_->setSingleStep(0.5);
    threshold_->setSuffix(QStringLiteral(" %"));
    threshold_->setSpecialValueText(QStringLiteral("Off"));
    threshold_->setValue(1);
    threshold_->setToolTip(QStringLiteral("Remove a bone from a point when its share is below this"));
    add(clean_, QStringLiteral("Remove below"), threshold_, "dynamo.weight-fix.threshold");
    limit_ = new QSpinBox(clean_);
    limit_->setSpecialValueText(QStringLiteral("No limit"));
    limit_->setRange(0, 0);
    limit_->setToolTip(QStringLiteral("Keep only the strongest bones of each point"));
    add(clean_, QStringLiteral("Bones per point"), limit_, "dynamo.weight-fix.limit");
    copy_ = page();
    source_ = new QComboBox(copy_);
    source_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    source_->setMinimumContentsLength(18);
    add(copy_, QStringLiteral("From image"), source_, "dynamo.weight-fix.source");
    bind_ = page();
    bones_ = new QComboBox(bind_);
    bones_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    bones_->setMinimumContentsLength(16);
    bones_->setToolTip(QStringLiteral("Choose a bone to bind it, or to remove it when it is bound"));
    add(bind_, QStringLiteral("Bones"), bones_, "dynamo.weight-fix.bones");
    automatic_ = new QCheckBox(QStringLiteral("Set automatic weights"), bind_);
    automatic_->setObjectName("dynamo.weight-fix.automatic");
    automatic_->setToolTip(QStringLiteral("Replace the weights of the mesh. When off, new bones start without weights"));
    bind_->layout()->addWidget(automatic_);
    blend_row_ = page();
    blend_ = new QDoubleSpinBox(blend_row_);
    blend_->setRange(0, 100);
    blend_->setDecimals(0);
    blend_->setSingleStep(5);
    blend_->setSuffix(QStringLiteral(" %"));
    blend_->setValue(50);
    blend_->setToolTip(QStringLiteral("Width of the transition between two bones, relative to their length"));
    add(blend_row_, QStringLiteral("Blend"), blend_, "dynamo.weight-fix.blend");
    settings->addStretch(1);

    auto* result = new QHBoxLayout;
    result->setSpacing(8);
    column->addLayout(result);
    message_ = new QLabel(this);
    message_->setObjectName("dynamo.weight-fix.message");
    message_->setTextFormat(Qt::PlainText);
    message_->setWordWrap(true);
    result->addWidget(message_, 1);
    apply_ = new QPushButton(QStringLiteral("Apply"), this);
    apply_->setObjectName("dynamo.weight-fix.apply");
    cancel_ = new QPushButton(QStringLiteral("Cancel"), this);
    cancel_->setObjectName("dynamo.weight-fix.cancel");
    result->addWidget(apply_, 0, Qt::AlignBottom);
    result->addWidget(cancel_, 0, Qt::AlignBottom);
    hide();

    connect(threshold_, &QDoubleSpinBox::valueChanged, this, [this] { preview(); });
    connect(limit_, &QSpinBox::valueChanged, this, [this] { preview(); });
    connect(source_, &QComboBox::currentIndexChanged, this, [this] { preview(); });
    connect(blend_, &QDoubleSpinBox::valueChanged, this, [this] { preview(); });
    connect(automatic_, &QCheckBox::toggled, this, [this](bool on) {
        if (fix_ != Fix::bind) return;
        blend_row_->setVisible(on);
        preview();
    });
    connect(bones_, &QComboBox::activated, this, [this](int index) {
        if (index >= 0 && static_cast<std::size_t>(index) < rig_.size()) toggle_bone(rig_[static_cast<std::size_t>(index)].first);
    });
    connect(mesh_, &QComboBox::activated, this, [this](int index) {
        if (index < 0 || static_cast<std::size_t>(index) >= meshes_.size()) return;
        viewport_.select_object(meshes_[static_cast<std::size_t>(index)].first);
        if (this->start_tool()) begin();
    });
    connect(apply_, &QPushButton::clicked, this, [this] { apply(); });
    connect(cancel_, &QPushButton::clicked, this, [this] { cancel(); });
    timer_ = new QTimer(this);
    timer_->setInterval(100);
    connect(timer_, &QTimer::timeout, this, [this] { sync(); });
}

bool WeightFixBar::start_tool() {
    if (!start_tool_()) return false;
    started_tool_ = true;
    return true;
}

void WeightFixBar::open(Fix fix) {
    fix_ = fix;
    viewport_.pick_bones({});
    viewport_.cancel_weight_cleanup();
    viewport_.cancel_weight_copy();
    title_->setText(QString::fromLatin1(title(fix)));
    setAccessibleName(title_->text());
    if (!viewport_.weight_tool_active() && !start_tool()) return ask_for_mesh();
    begin();
}

void WeightFixBar::show_page(QWidget* page) {
    for (auto* other : {choose_, clean_, copy_, bind_, blend_row_}) other->setVisible(other == page);
    show();
}

void WeightFixBar::say(const QString& text) {
    message_->setText(text);
    message_->setAccessibleName(text);
    message_->setToolTip({});
}

void WeightFixBar::ask_for_mesh() {
    waiting_ = true;
    previewed_ = false;
    apply_->setEnabled(false);
    meshes_ = viewport_.weight_meshes(fix_ == Fix::bind);
    mesh_->clear();
    for (const auto& [id, name] : meshes_) mesh_->addItem(name, QString::fromStdString(id_string(id)));
    mesh_->setCurrentIndex(-1);
    mesh_->setEnabled(!meshes_.empty());
    show_page(choose_);
    say(meshes_.empty() ? QStringLiteral("No visible image has a mesh with bones. Create one in Mesh first.")
                        : QStringLiteral("Choose the image here, or select its mesh in the hierarchy."));
    timer_->start();
    if (!meshes_.empty()) mesh_->setFocus(Qt::OtherFocusReason);
}

void WeightFixBar::begin() {
    waiting_ = false;
    show_page(fix_ == Fix::clean ? clean_ : fix_ == Fix::copy ? copy_ : fix_ == Fix::bind ? bind_ : blend_row_);
    // The viewport drops previews when it loses the focus, so move the focus first.
    const std::array<QWidget*, 4> first{threshold_, source_, blend_, bones_};
    first[static_cast<std::size_t>(fix_)]->setFocus(Qt::OtherFocusReason);
    timer_->start();
    if (fix_ == Fix::bind) return load_binding();
    preview();
}

void WeightFixBar::cancel() {
    if (isHidden()) return;
    timer_->stop();
    waiting_ = false;
    previewed_ = false;
    viewport_.pick_bones({});
    viewport_.cancel_weight_cleanup();
    viewport_.cancel_weight_copy();
    const bool focused = isAncestorOf(window()->focusWidget());
    hide();
    if (focused && parentWidget()) parentWidget()->setFocus(Qt::OtherFocusReason);
    // The next click on the mesh must not paint.
    if (std::exchange(started_tool_, false) && viewport_.weight_tool_active()) static_cast<void>(start_tool_());
}

void WeightFixBar::cancel_later() { QTimer::singleShot(0, this, [this] { cancel(); }); }

WeightFixBar::Context WeightFixBar::context() const {
    return {viewport_.project_session(), viewport_.document().revision(), viewport_.weight_attachment(),
            viewport_.previewed_character(), viewport_.weight_fix_vertices(), viewport_.weight_brush().locked};
}

bool WeightFixBar::ready() const {
    if (fix_ == Fix::bind) return viewport_.picking_bones();
    return fix_ == Fix::copy ? viewport_.weight_copy_ready() : viewport_.weight_cleanup_ready();
}

void WeightFixBar::load_binding() {
    context_ = context();
    const auto binding = viewport_.mesh_binding();
    bound_ = chosen_ = binding.bound;
    rig_ = binding.rig;
    scope_ = binding.scope;
    const QSignalBlocker blocked(automatic_);
    automatic_->setChecked(binding.unpainted);
    blend_row_->setVisible(binding.unpainted);
    for (auto* field : {static_cast<QWidget*>(bones_), static_cast<QWidget*>(automatic_)})
        field->setEnabled(binding.problem.isEmpty());
    if (binding.problem.isEmpty()) return show_binding();
    viewport_.pick_bones({});
    bones_->clear();
    blend_row_->hide();
    previewed_ = false;
    apply_->setEnabled(false);
    say(binding.problem);
}

void WeightFixBar::toggle_bone(ObjectId bone) {
    if (!std::ranges::contains(rig_, bone, &std::pair<ObjectId, QString>::first)) {
        say(QStringLiteral("That bone belongs to another rig."));
        return;
    }
    if (!std::erase(chosen_, bone)) chosen_.push_back(bone);
    show_binding();
}

void WeightFixBar::show_binding() {
    const QSignalBlocker blocked(bones_);
    const auto current = std::max(0, bones_->currentIndex());
    bones_->clear();
    QStringList names;
    for (const auto& [id, name] : rig_) {
        const bool bound = std::ranges::contains(chosen_, id);
        bones_->addItem(bound_icon(bound), name, QString::fromStdString(id_string(id)));
        bones_->setItemData(bones_->count() - 1, name + (bound ? QStringLiteral(", bound") : QStringLiteral(", not bound")),
                            Qt::AccessibleTextRole);
        if (bound) names.append(name);
    }
    bones_->setCurrentIndex(std::min(current, bones_->count() - 1));
    viewport_.pick_bones([this](ObjectId bone) { toggle_bone(bone); }, chosen_);
    previewed_ = true;
    apply_->setEnabled(!chosen_.empty() && (chosen_ != bound_ || (automatic_->isChecked() && chosen_.size() > 1)));
    say(names.empty() ? QStringLiteral("Click the bones on the character that move this mesh.")
                      : QStringLiteral("Click a bone on the character to add or remove it. Bound: %1 · %2")
                            .arg(names.join(QStringLiteral(", ")), scope_));
}

void WeightFixBar::sync() {
    if (isHidden()) return;
    if (waiting_) {
        if (viewport_.weight_tool_active() || (viewport_.selected_object() && start_tool())) begin();
        return;
    }
    if (!viewport_.weight_tool_active()) return cancel();
    // A stroke shows its own preview. Its result changes the project, which starts a new one here.
    if (viewport_.painting_weights()) return;
    if (fix_ == Fix::bind) {
        const auto now = context();
        const auto same = [&]<std::size_t... I>(std::index_sequence<I...>) {
            return ((std::get<I>(now) == std::get<I>(context_)) && ...);
        };
        // The selected points and the locks do not matter here, so they keep the chosen bones.
        if (!same(std::make_index_sequence<4>{})) load_binding();
        return;
    }
    if (context() != context_ || (previewed_ && !ready())) preview();
}

void WeightFixBar::fill_sources() {
    const QSignalBlocker blocked(source_);
    const auto previous = source_->currentData();
    source_->clear();
    for (const auto& [id, label] : viewport_.weight_copy_sources()) {
        // The stored label ends with the object id. It only helps when two names are equal.
        source_->addItem(label.section(QStringLiteral(" · "), 0, 0), QString::fromStdString(id_string(id)));
        source_->setItemData(source_->count() - 1, label, Qt::ToolTipRole);
    }
    source_->setCurrentIndex(std::max(source_->count() ? 0 : -1, source_->findData(previous)));
    source_->setEnabled(source_->count() > 0);
}

void WeightFixBar::preview() {
    if (isHidden() || !viewport_.weight_tool_active() || viewport_.painting_weights()) return;
    if (fix_ == Fix::bind) return show_binding();
    context_ = context();
    QString text;
    if (fix_ == Fix::clean) {
        if (const auto target = viewport_.weight_target()) {
            const QSignalBlocker blocked(limit_);
            limit_->setMaximum(static_cast<int>(std::min<std::size_t>(target->geometry.bones.size(), 1000)));
        }
        WeightCleanupOptions options;
        if (threshold_->value() > 0) options.threshold = threshold_->value() / 100;
        options.maximum_influences = static_cast<std::size_t>(limit_->value());
        text = viewport_.stage_weight_cleanup(options, true);
    } else if (fix_ == Fix::automatic) {
        text = viewport_.stage_smooth_weights(blend_->value() / 100, true);
    } else {
        fill_sources();
        if (source_->count() == 0) {
            viewport_.cancel_weight_copy();
            text = QStringLiteral("This character has no other mesh to copy from.");
        } else {
            text = viewport_.stage_weight_projection(parse_object_id(source_->currentData().toString().toStdString()), true);
        }
    }
    previewed_ = ready();
    apply_->setEnabled(previewed_);
    if (previewed_) {
        const auto [changed, total] = viewport_.weight_fix_counts();
        // The scope names every other owner that this write reaches.
        text = (std::get<4>(context_).empty() ? QStringLiteral("%1 of %2 points change · ")
                                             : QStringLiteral("%1 of %2 selected points change · "))
                   .arg(changed).arg(total) + text.section(QStringLiteral(" · "), 1);
    } else {
        text = explain(text);
    }
    // Two lines fit without taking height from the viewport. The tooltip holds every affected owner.
    const auto lines = text.split(u'\n');
    auto shown = lines.first();
    if (const auto shared = lines.value(1); shared.startsWith(QStringLiteral("Also uses"))) shown += u'\n' + shared;
    message_->setText(shown);
    message_->setAccessibleName(text);
    message_->setToolTip(lines.size() > 1 ? Qt::convertFromPlainText(text, Qt::WhiteSpaceNormal) : QString{});
}

void WeightFixBar::apply() {
    // A click on Apply can take the focus from the viewport, which drops the preview. The same context and settings
    // give the same result, so stage it again.
    if (previewed_ && !ready() && context() == context_) preview();
    const auto changed = viewport_.weight_fix_counts().first;
    const auto problem = fix_ == Fix::copy ? viewport_.apply_weight_copy()
        : fix_ != Fix::bind ? viewport_.apply_weight_cleanup()
        : viewport_.bind_mesh(chosen_, automatic_->isChecked() ? std::optional{blend_->value() / 100} : std::nullopt);
    if (!problem.isEmpty()) {
        previewed_ = false;
        apply_->setEnabled(false);
        say(explain(problem));
        return;
    }
    const bool unweighted = fix_ == Fix::bind && !automatic_->isChecked() && !bound_.empty() &&
        std::ranges::any_of(chosen_, [this](ObjectId bone) { return !std::ranges::contains(bound_, bone); });
    cancel();
    if (auto* window = qobject_cast<QMainWindow*>(this->window())) {
        // Frame statistics leave the notice in place until this time.
        window->statusBar()->setProperty("dynamo.noticeUntil", QDateTime::currentMSecsSinceEpoch() + 5000);
        window->statusBar()->showMessage(
            fix_ == Fix::bind ? (chosen_.size() == 1 ? QStringLiteral("Mesh bound to %1 bone")
                                                     : QStringLiteral("Mesh bound to %1 bones")).arg(chosen_.size()) +
                (unweighted ? QStringLiteral(". New bones have no weight yet. Paint them, or use Auto Weights.") : QString{})
            : (fix_ == Fix::clean ? QStringLiteral("Weights cleaned on %1 points")
               : fix_ == Fix::copy ? QStringLiteral("Weights copied to %1 points")
                                   : QStringLiteral("Automatic weights set on %1 points")).arg(changed), 5000);
    }
}

} // namespace foundation

#include "weight_fix_bar.hpp"

#include "../viewport/viewport.hpp"

#include <foundation/project_format.hpp>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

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
    return problem;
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
    connect(mesh_, &QComboBox::activated, this, [this](int index) {
        if (index < 0 || static_cast<std::size_t>(index) >= meshes_.size()) return;
        viewport_.select_object(meshes_[static_cast<std::size_t>(index)].first);
        if (start_tool_()) begin();
    });
    connect(apply_, &QPushButton::clicked, this, [this] { apply(); });
    connect(cancel_, &QPushButton::clicked, this, [this] { cancel(); });
    timer_ = new QTimer(this);
    timer_->setInterval(100);
    connect(timer_, &QTimer::timeout, this, [this] { sync(); });
}

void WeightFixBar::open(Fix fix) {
    fix_ = fix;
    title_->setText(fix == Fix::clean ? QStringLiteral("Clean up weights") : QStringLiteral("Copy weights"));
    setAccessibleName(title_->text());
    if (!viewport_.weight_tool_active() && !start_tool_()) return ask_for_mesh();
    begin();
}

void WeightFixBar::show_page(QWidget* page) {
    for (auto* other : {choose_, clean_, copy_}) other->setVisible(other == page);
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
    meshes_ = viewport_.weight_meshes();
    mesh_->clear();
    for (const auto& [id, name] : meshes_) mesh_->addItem(name, QString::fromStdString(id_string(id)));
    mesh_->setCurrentIndex(-1);
    mesh_->setEnabled(!meshes_.empty());
    show_page(choose_);
    say(meshes_.empty() ? QStringLiteral("No visible image has a mesh with bones. Create one in Mesh first.")
                        : QStringLiteral("Choose the image to fix here, or select its mesh in the hierarchy."));
    timer_->start();
    if (!meshes_.empty()) mesh_->setFocus(Qt::OtherFocusReason);
}

void WeightFixBar::begin() {
    waiting_ = false;
    show_page(fix_ == Fix::clean ? clean_ : copy_);
    // The viewport drops previews when it loses the focus, so move the focus first.
    auto* first = fix_ == Fix::clean ? static_cast<QWidget*>(threshold_) : source_;
    first->setFocus(Qt::OtherFocusReason);
    timer_->start();
    preview();
}

void WeightFixBar::cancel() {
    if (isHidden()) return;
    timer_->stop();
    waiting_ = false;
    previewed_ = false;
    viewport_.cancel_weight_cleanup();
    viewport_.cancel_weight_copy();
    const bool focused = isAncestorOf(window()->focusWidget());
    hide();
    if (focused && parentWidget()) parentWidget()->setFocus(Qt::OtherFocusReason);
}

void WeightFixBar::cancel_later() { QTimer::singleShot(0, this, [this] { cancel(); }); }

WeightFixBar::Context WeightFixBar::context() const {
    return {viewport_.project_session(), viewport_.document().revision(), viewport_.weight_attachment(),
            viewport_.previewed_character(), viewport_.weight_fix_vertices(), viewport_.weight_brush().locked};
}

bool WeightFixBar::ready() const {
    return fix_ == Fix::clean ? viewport_.weight_cleanup_ready() : viewport_.weight_copy_ready();
}

void WeightFixBar::sync() {
    if (isHidden()) return;
    if (waiting_) {
        if (viewport_.weight_tool_active() || (viewport_.selected_object() && start_tool_())) begin();
        return;
    }
    if (!viewport_.weight_tool_active()) return cancel();
    // A stroke shows its own preview. Its result changes the project, which starts a new one here.
    if (viewport_.painting_weights()) return;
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
    const auto problem = fix_ == Fix::clean ? viewport_.apply_weight_cleanup() : viewport_.apply_weight_copy();
    if (!problem.isEmpty()) {
        previewed_ = false;
        apply_->setEnabled(false);
        say(explain(problem));
        return;
    }
    cancel();
    if (auto* window = qobject_cast<QMainWindow*>(this->window())) {
        // Frame statistics leave the notice in place until this time.
        window->statusBar()->setProperty("dynamo.noticeUntil", QDateTime::currentMSecsSinceEpoch() + 5000);
        window->statusBar()->showMessage((fix_ == Fix::clean ? QStringLiteral("Weights cleaned on %1 points")
                                                             : QStringLiteral("Weights copied to %1 points")).arg(changed), 5000);
    }
}

} // namespace foundation

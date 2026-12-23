#include "pick_bar.hpp"

#include "../viewport/viewport.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

namespace foundation {

PickBar::PickBar(QWidget* parent, Viewport& viewport) : QWidget(parent), viewport_(viewport) {
    setObjectName("dynamo.pick");
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet("#dynamo\\.pick { background: #1c2027; border-top: 1px solid #343d49; }");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(10, 6, 10, 6);
    column->setSpacing(6);
    request_ = new QLabel(this);
    request_->setObjectName("dynamo.pick.request");
    request_->setTextFormat(Qt::PlainText);
    request_->setWordWrap(true);
    auto* heading = new QHBoxLayout;
    heading->setSpacing(8);
    column->addLayout(heading);
    heading->addWidget(request_, 1);
    problem_ = new QLabel(this);
    problem_->setObjectName("dynamo.pick.problem");
    problem_->setTextFormat(Qt::PlainText);
    problem_->setWordWrap(true);
    problem_->setStyleSheet("color: #ffb4a8;");
    column->addWidget(problem_);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    column->addLayout(row);
    choice_ = new QComboBox(this);
    choice_->setObjectName("dynamo.pick.choice");
    choice_->setMinimumContentsLength(16);
    row->addWidget(choice_, 1);
    row->addStretch(1);
    auto* cancel_button = new QPushButton(QStringLiteral("Cancel"), this);
    cancel_button->setObjectName("dynamo.pick.cancel");
    heading->addWidget(cancel_button);
    hide();

    connect(cancel_button, &QPushButton::clicked, this, [this] { cancel(); });
    connect(choice_, &QComboBox::activated, this, [this](int index) {
        if (index > 0) take(choices_[static_cast<std::size_t>(index - 1)].first);
    });
    timer_ = new QTimer(this);
    timer_->setInterval(100);
    connect(timer_, &QTimer::timeout, this, [this] { sync(); });
}

void PickBar::open(const QString& request, std::vector<std::pair<ObjectId, QString>> choices, Pick pick) {
    choices_ = std::move(choices);
    pick_ = std::move(pick);
    pick_image_ = {};
    choice_->clear();
    choice_->setAccessibleName(request);
    choice_->addItem(QStringLiteral("Choose…"));
    for (const auto& [id, name] : choices_) choice_->addItem(name);
    choice_->show();
    begin(request);
    choice_->setFocus(Qt::OtherFocusReason);
}

void PickBar::open_image(const QString& request, PickImage pick) {
    choices_.clear();
    pick_ = {};
    pick_image_ = std::move(pick);
    choice_->hide();
    begin(request);
}

void PickBar::begin(const QString& request) {
    ++request_number_;
    const auto selected = viewport_.selected_objects();
    selection_.assign(selected.begin(), selected.end());
    session_ = viewport_.project_session();
    revision_ = viewport_.document().revision();
    seen_ = viewport_.selected_object();
    request_->setText(request);
    problem_->hide();
    // Anything can be the answer, also what is away.
    viewport_.show_put_away(true);
    show();
    timer_->start();
}

void PickBar::close_bar() {
    timer_->stop();
    viewport_.show_put_away(false);
    pick_ = {};
    pick_image_ = {};
    const bool focused = isAncestorOf(window()->focusWidget());
    hide();
    if (focused && parentWidget()) parentWidget()->setFocus(Qt::OtherFocusReason);
}

void PickBar::cancel() {
    if (isHidden()) return;
    const bool same = session_ == viewport_.project_session();
    close_bar();
    if (!same) return;
    std::erase_if(selection_, [this](ObjectId id) { return !viewport_.document().object(id); });
    if (!selection_.empty()) viewport_.select_objects(selection_);
}

void PickBar::cancel_later() { QTimer::singleShot(0, this, [this] { cancel(); }); }

void PickBar::sync() {
    if (isHidden()) return;
    if (session_ != viewport_.project_session() || revision_ != viewport_.document().revision() ||
        !viewport_.editing_setup() || viewport_.previewed_character()) return close_bar();
    const auto selected = viewport_.selected_object();
    if (selected == seen_) return;
    seen_ = selected;
    if (!selected) return;
    // Images belong to the slot that was selected. Another selection means that the user moved on.
    if (choices_.empty()) return close_bar();
    const auto offered = [this](ObjectId id) {
        return std::ranges::find(choices_, id, &std::pair<ObjectId, QString>::first) != choices_.end();
    };
    // An image stands for the mesh that it uses.
    if (const auto record = viewport_.document().object(selected))
        if (const auto* attachment = std::get_if<MeshAttachmentDefinition>(&record->rig); attachment && offered(attachment->mesh))
            return take(attachment->mesh);
    // An image lies below its slot, and the slot below its bone.
    for (auto id = selected; id;) {
        if (offered(id)) return take(id);
        const auto record = viewport_.document().object(id);
        id = record && !std::holds_alternative<BoneDefinition>(record->rig) ? record->parent : ObjectId{};
    }
    problem_->setText(QStringLiteral("This object cannot be used here. Choose one from the list."));
    problem_->show();
}

void PickBar::take(ObjectId id) {
    const auto pick = pick_;
    const auto request = request_number_;
    finish(pick(id), request);
}

void PickBar::take_image(AssetId image) {
    if (!pick_image_) return;
    const auto pick = pick_image_;
    const auto request = request_number_;
    finish(pick(image), request);
}

void PickBar::finish(const QString& problem, std::uint64_t request) {
    if (request != request_number_) return;
    if (problem.isEmpty()) return close_bar();
    problem_->setText(problem);
    problem_->show();
    choice_->setCurrentIndex(0);
}

} // namespace foundation

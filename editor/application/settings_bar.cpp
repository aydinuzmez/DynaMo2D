#include "settings_bar.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace foundation {

SettingsBar::SettingsBar(QWidget* parent, const QString& name, const QString& title) : QWidget(parent) {
    setObjectName(name);
    setAccessibleName(title);
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral("#%1 { background: #1c2027; border-top: 1px solid #343d49; }")
                      .arg(QString(name).replace(QLatin1Char('.'), QStringLiteral("\\."))));
    auto* column = new QHBoxLayout(this);
    column->setContentsMargins(10, 6, 10, 6);
    column->setSpacing(8);
    rows_ = new QVBoxLayout;
    rows_->setSpacing(6);
    column->addLayout(rows_, 1);
    auto* close = new QPushButton(QStringLiteral("Close"), this);
    close->setObjectName(name + QStringLiteral(".close"));
    connect(close, &QPushButton::clicked, this, [this] { close_bar(); });
    column->addWidget(close, 0, Qt::AlignBottom);
    add_row();
    auto* heading = new QLabel(title, this);
    heading->setStyleSheet("font-weight: 600;");
    row_->insertWidget(0, heading);
    hide();
}

void SettingsBar::add_row() {
    row_ = new QHBoxLayout;
    row_->setSpacing(6);
    row_->addStretch(1);
    rows_->addLayout(row_);
}

void SettingsBar::add(const QString& label, QWidget* field, const QString& name, const QString& accessible_name) {
    field->setObjectName(name);
    field->setAccessibleName(accessible_name.isEmpty() ? label : accessible_name);
    if (!label.isEmpty()) {
        auto* text = new QLabel(label, this);
        text->setBuddy(field);
        row_->insertWidget(row_->count() - 1, text);
    }
    row_->insertWidget(row_->count() - 1, field);
    if (!first_) first_ = field;
}

void SettingsBar::open() {
    show();
    if (first_) first_->setFocus(Qt::OtherFocusReason);
}

void SettingsBar::close_bar() {
    if (isHidden()) return;
    hide();
    if (closed) closed();
}

void SettingsBar::close_later() { QTimer::singleShot(0, this, [this] { close_bar(); }); }

} // namespace foundation

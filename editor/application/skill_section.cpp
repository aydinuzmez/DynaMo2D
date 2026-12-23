#include "skill_section.hpp"

#include "agent_text.hpp"
#include "foundation/project_format.hpp"
#include "property_rows.hpp"

#include <QCheckBox>
#include <QCryptographicHash>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QSettings>
#include <QSignalBlocker>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace foundation {

SkillSection::SkillSection(QWidget* parent) : QWidget(parent), settings_(std::make_unique<QSettings>("DynaMo", "DynaMo")) {
    setObjectName("dynamo.agent.skills");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(6);
    body_ = new QWidget(this);
    rows_ = new QVBoxLayout(body_);
    rows_->setContentsMargins(12, 0, 0, 0);
    rows_->setSpacing(8);
    toggle_ = inspector::section_toggle(QStringLiteral("Skills"), *body_, *this);
    toggle_->setObjectName("dynamo.agent.skills.toggle");
    toggle_->setChecked(false);
    body_->hide();
    connect(toggle_, &QToolButton::toggled, this, [this](bool on) { if (on) reload(); });
    column->addWidget(toggle_);
    column->addWidget(body_);
    reload();
}
SkillSection::~SkillSection() = default;

void SkillSection::use_settings(std::unique_ptr<QSettings> settings) {
    settings_ = std::move(settings);
    refresh();
}

void SkillSection::open(DocumentId document, const std::filesystem::path& folder) {
    if (document_ == document && folder_ == folder) return;
    document_ = document;
    folder_ = folder;
    reload();
}

void SkillSection::reload() {
    std::vector<Entry> read;
    int unreadable = 0;
    Skills all = read_shipped_skills();
    for (const auto& [name, skill] : all) read.push_back({skill, false, {}});
    if (!folder_.empty()) {
        const auto files = project_skill_files(folder_);
        if (!files) ++unreadable;
        for (const auto& file : files.value_or(std::vector<std::filesystem::path>{})) {
            Skills one;
            const auto text = read_skill_file(file);
            // A project cannot replace a skill of DynaMo or another one of its own.
            if (!text || !add_skill(one, *text) || !all.emplace(*one.begin()).second) {
                ++unreadable;
                continue;
            }
            const auto mark = QCryptographicHash::hash(QByteArray::fromStdString(*text), QCryptographicHash::Sha256).toHex();
            read.push_back({one.begin()->second, true, QString::fromLatin1(mark)});
        }
    }
    const auto same = [](const Entry& a, const Entry& b) { return a.skill == b.skill && a.from_project == b.from_project && a.mark == b.mark; };
    if (!frames_.empty() && unreadable == unreadable_ && std::ranges::equal(read, entries_, same)) return refresh();
    entries_ = std::move(read);
    unreadable_ = unreadable;
    build();
}

QString SkillSection::key(const Entry& entry) const {
    return QStringLiteral("agent/skills/%1/%2")
        .arg(QString::fromStdString(id_string(document_)), QString::fromLatin1(QUrl::toPercentEncoding(QString::fromStdString(entry.skill.name))));
}

bool SkillSection::chosen(const Entry& entry) const {
    const auto saved = settings_->value(key(entry)).toString();
    return entry.from_project ? saved == entry.mark : saved != QStringLiteral("off");
}

Skills SkillSection::usable() const {
    Skills on;
    for (const auto& entry : entries_)
        if (chosen(entry)) on.emplace(entry.skill.name, entry.skill);
    return usable_skills(on);
}

Skills SkillSection::available() {
    reload();
    return usable();
}

void SkillSection::turn(const std::string& name, bool on) {
    const auto found = std::ranges::find(entries_, name, [](const Entry& entry) { return entry.skill.name; });
    if (found == entries_.end()) return;
    if (on == !found->from_project) settings_->remove(key(*found));
    else settings_->setValue(key(*found), on ? found->mark : QStringLiteral("off"));
    refresh();
}

void SkillSection::build() {
    for (auto* frame : frames_) {
        frame->hide();
        rows_->removeWidget(frame);
        // Its switch can still be handling the click.
        frame->deleteLater();
    }
    frames_.clear();
    for (auto& entry : entries_) {
        auto* frame = new QWidget(body_);
        auto* column = new QVBoxLayout(frame);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(2);
        auto* row = new QHBoxLayout;
        const auto name = one_line(entry.skill.name, 60);
        // An ampersand would mark a shortcut.
        entry.box = new QCheckBox(QString(name).replace('&', QStringLiteral("&&")), frame);
        entry.box->setObjectName("dynamo.agent.skill");
        entry.box->setProperty("dynamo.skill", QString::fromStdString(entry.skill.name));
        connect(entry.box, &QCheckBox::toggled, this, [this, id = entry.skill.name](bool on) { turn(id, on); });
        row->addWidget(entry.box, 1);
        auto* read = new QToolButton(frame);
        read->setObjectName("dynamo.agent.skill.read");
        read->setText(QStringLiteral("Read"));
        read->setAccessibleName(QStringLiteral("Read ") + name);
        read->setCheckable(true);
        read->setFocusPolicy(Qt::StrongFocus);
        row->addWidget(read);
        column->addLayout(row);
        entry.note = new QLabel(frame);
        entry.note->setObjectName("dynamo.agent.skill.note");
        entry.note->setTextFormat(Qt::PlainText);
        entry.note->setWordWrap(true);
        entry.note->setStyleSheet("color: #9aa7b5;");
        column->addWidget(entry.note);
        auto* text = new QPlainTextEdit(QString::fromStdString(entry.skill.prompt), frame);
        text->setObjectName("dynamo.agent.skill.text");
        text->setAccessibleName(name);
        text->setReadOnly(true);
        text->setFixedHeight(220);
        text->hide();
        connect(read, &QToolButton::toggled, text, &QWidget::setVisible);
        column->addWidget(text);
        rows_->addWidget(frame);
        frames_.push_back(frame);
    }
    if (unreadable_ != 0) {
        auto* problem = new QLabel(QStringLiteral("Some files in the skill folder of this project cannot be used."), body_);
        problem->setObjectName("dynamo.agent.skills.problem");
        problem->setWordWrap(true);
        problem->setStyleSheet("color: #ffb870;");
        rows_->addWidget(problem);
        frames_.push_back(problem);
    }
    toggle_->setText(QStringLiteral("Skills (%1)").arg(entries_.size()));
    toggle_->setAccessibleName(QStringLiteral("Skills section, %1 skills").arg(entries_.size()));
    refresh();
}

void SkillSection::refresh() {
    const auto active = usable();
    for (const auto& entry : entries_) {
        const bool on = chosen(entry);
        const QSignalBlocker quiet(entry.box);
        entry.box->setChecked(on);
        QStringList note;
        if (!entry.skill.description.empty()) note.append(one_line(entry.skill.description, 200));
        note.append(entry.from_project ? QStringLiteral("From this project") : QStringLiteral("From DynaMo"));
        note.append(QStringLiteral("Version ") + one_line(entry.skill.version, 20));
        if (!entry.skill.script.empty()) note.append(QStringLiteral("Its script never runs here"));
        if (on && !active.contains(entry.skill.name)) {
            QStringList needs;
            for (const auto& [name, version] : entry.skill.dependencies)
                if (const auto found = active.find(name); found == active.end() || found->second.version != version)
                    needs.append(one_line(name, 60));
            note.append(QStringLiteral("Not used, because it needs ") + needs.join(QStringLiteral(", ")));
        }
        entry.note->setText(note.join(QStringLiteral(" · ")));
    }
}

} // namespace foundation

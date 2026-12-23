#include "skill_section.hpp"

#include "agent_text.hpp"
#include "foundation/project_format.hpp"
#include "property_rows.hpp"

#include <QCheckBox>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <nlohmann/json.hpp>

namespace foundation {
namespace {

QString mark_of(const std::string& manifest) {
    return QString::fromLatin1(QCryptographicHash::hash(QByteArray::fromStdString(manifest), QCryptographicHash::Sha256).toHex());
}

/// A free file name that resembles the name of the skill.
std::filesystem::path new_file(const std::filesystem::path& folder, const std::string& name) {
    std::string base;
    for (const auto sign : name) {
        const bool plain = (sign >= 'a' && sign <= 'z') || (sign >= '0' && sign <= '9');
        if (plain) base += sign;
        else if (sign >= 'A' && sign <= 'Z') base += static_cast<char>(sign - 'A' + 'a');
        else if (!base.empty() && base.back() != '-') base += '-';
    }
    while (!base.empty() && base.back() == '-') base.pop_back();
    if (base.empty()) base = "skill";
    auto file = folder / (base + ".json");
    std::error_code error;
    for (int next = 2; std::filesystem::symlink_status(file, error).type() != std::filesystem::file_type::not_found; ++next)
        file = folder / (base + '-' + std::to_string(next) + ".json");
    return file;
}

} // namespace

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
    add_ = new QPushButton(QStringLiteral("Add skill"), body_);
    add_->setObjectName("dynamo.agent.skills.add");
    connect(add_, &QPushButton::clicked, this, [this] { write(); });
    rows_->addWidget(add_, 0, Qt::AlignLeft);
    build_form();
    reload();
}

void SkillSection::build_form() {
    form_ = new QWidget(body_);
    form_->setObjectName("dynamo.agent.card");
    form_->setAttribute(Qt::WA_StyledBackground);
    auto* column = new QVBoxLayout(form_);
    column->setContentsMargins(10, 8, 10, 8);
    column->setSpacing(6);
    const auto label = [&](const char* text, const char* name, const char* style) {
        auto* added = new QLabel(QString::fromLatin1(text), form_);
        added->setObjectName(QString::fromLatin1(name));
        added->setTextFormat(Qt::PlainText);
        added->setWordWrap(true);
        added->setStyleSheet(QString::fromLatin1(style));
        column->addWidget(added);
        return added;
    };
    const auto line = [&](const char* title, const char* name, const char* example, int length) {
        label(title, "dynamo.agent.skill.form.label", "color: #9aa7b5;");
        auto* added = new QLineEdit(form_);
        added->setObjectName(QString::fromLatin1(name));
        added->setAccessibleName(QString::fromLatin1(title));
        added->setPlaceholderText(QString::fromLatin1(example));
        added->setMaxLength(length);
        column->addWidget(added);
        return added;
    };
    form_title_ = label("", "dynamo.agent.skill.form.title", "font-weight: 600;");
    form_name_ = line("Name", "dynamo.agent.skill.form.name", "Our style", 60);
    form_description_ = line("In one sentence", "dynamo.agent.skill.form.description", "How the characters of this project move", 200);
    label("Guidance for the agent", "dynamo.agent.skill.form.label", "color: #9aa7b5;");
    form_text_ = new QPlainTextEdit(form_);
    form_text_->setObjectName("dynamo.agent.skill.form.text");
    form_text_->setAccessibleName(QStringLiteral("Guidance for the agent"));
    form_text_->setPlaceholderText(QStringLiteral("Use a warp for soft parts such as the body and hair.\nKeep the feet on the ground."));
    // The keyboard can leave the field again.
    form_text_->setTabChangesFocus(true);
    form_text_->setFixedHeight(180);
    column->addWidget(form_text_);
    form_problem_ = label("", "dynamo.agent.skill.form.problem", "color: #ffb870;");
    auto* buttons = new QHBoxLayout;
    auto* save_button = new QPushButton(QStringLiteral("Save"), form_);
    save_button->setObjectName("dynamo.agent.skill.form.save");
    save_button->setAccessibleName(QStringLiteral("Save skill"));
    connect(save_button, &QPushButton::clicked, this, [this] {
        const auto problem = save();
        form_problem_->setText(problem);
        form_problem_->setHidden(problem.isEmpty());
    });
    auto* cancel_button = new QPushButton(QStringLiteral("Cancel"), form_);
    cancel_button->setObjectName("dynamo.agent.skill.form.cancel");
    connect(cancel_button, &QPushButton::clicked, this, [this] { cancel(); });
    buttons->addWidget(save_button);
    buttons->addWidget(cancel_button);
    column->addLayout(buttons);
    rows_->addWidget(form_);
    form_->hide();
}

SkillSection::Entry* SkillSection::find(const std::string& name) {
    const auto found = std::ranges::find(entries_, name, [](const Entry& entry) -> const std::string& { return entry.skill.name; });
    return found == entries_.end() ? nullptr : &*found;
}

void SkillSection::write(const std::string& name) {
    const auto* entry = name.empty() ? nullptr : find(name);
    if (folder_.empty() || (!name.empty() && (!entry || !entry->from_project))) return;
    edited_ = name;
    edited_mark_ = entry ? entry->mark : QString{};
    form_title_->setText(entry ? QStringLiteral("Edit skill") : QStringLiteral("New skill"));
    form_name_->setText(QString::fromStdString(name));
    // Other skills can need it by its name.
    form_name_->setReadOnly(entry != nullptr);
    form_description_->setText(entry ? QString::fromStdString(entry->skill.description) : QString{});
    auto text = entry ? QString::fromStdString(entry->skill.prompt) : QString{};
    if (text.endsWith('\n')) text.chop(1);
    form_text_->setPlainText(text);
    form_problem_->hide();
    toggle_->setChecked(true);
    add_->hide();
    form_->show();
    if (entry) form_text_->setFocus(Qt::OtherFocusReason);
    else form_name_->setFocus(Qt::OtherFocusReason);
}

void SkillSection::cancel() {
    const bool focused = form_->isAncestorOf(window()->focusWidget());
    edited_.clear();
    edited_mark_.clear();
    form_->hide();
    add_->show();
    if (focused) add_->setFocus(Qt::OtherFocusReason);
}

QString SkillSection::save() {
    const auto name = form_name_->text().simplified().toStdString();
    const auto text = form_text_->toPlainText();
    if (name.empty()) return QStringLiteral("The skill needs a name.");
    if (text.simplified().isEmpty()) return QStringLiteral("Write what the agent should know.");
    if (folder_.empty()) return QStringLiteral("Save the project first. The skill is kept next to it.");
    reload();
    const auto* entry = find(name);
    const bool fresh = edited_.empty();
    if (fresh && entry) return QStringLiteral("There is a skill with this name already.");
    if (!fresh && (!entry || entry->mark != edited_mark_))
        return QStringLiteral("The file of this skill changed. Copy your text, cancel, and open the skill again.");
    const auto files = project_skill_files(folder_);
    if (!files) return QStringLiteral("The skill folder of this project cannot be used.");
    if (fresh && files->size() >= max_project_skills) return QStringLiteral("The project has the largest number of skills already.");

    // Fields that the form does not show stay as they are in the file.
    using Json = nlohmann::ordered_json;
    Json manifest{{"name", name}, {"version", "1"}};
    if (!fresh) {
        const auto old = read_skill_file(entry->file);
        manifest = Json::parse(old.value_or(std::string{}), nullptr, false);
        if (!manifest.is_object()) return QStringLiteral("The file of this skill cannot be read.");
    }
    manifest["description"] = form_description_->text().simplified().toStdString();
    auto lines = Json::array();
    for (const auto& line : text.split('\n')) lines.push_back(line.toStdString());
    manifest["prompt"] = std::move(lines);
    const auto body = manifest.dump(2) + '\n';
    // The reader has the last word about size and content.
    Skills check;
    if (body.size() > max_skill_file || !add_skill(check, body)) return QStringLiteral("The text is too long for one skill.");

    const auto folder = folder_ / ".dynamo-skills";
    std::error_code error;
    std::filesystem::create_directory(folder, error);
    if (error) return QStringLiteral("The skill folder cannot be made next to the project.");
    QSaveFile file(QString::fromStdString((fresh ? new_file(folder, name) : entry->file).string()));
    if (!file.open(QIODevice::WriteOnly) || file.write(body.data(), static_cast<qint64>(body.size())) != static_cast<qint64>(body.size()) || !file.commit())
        return QStringLiteral("The skill cannot be saved: ") + file.errorString();
    const bool on = fresh || chosen(*entry);
    reload();
    // A new text needs a new mark for its switch. The animator wrote this one.
    if (on) turn(name, true);
    cancel();
    return {};
}
SkillSection::~SkillSection() = default;

void SkillSection::use_settings(std::unique_ptr<QSettings> settings) {
    settings_ = std::move(settings);
    refresh();
}

void SkillSection::open(DocumentId document, const std::filesystem::path& folder) {
    if (document_ == document && folder_ == folder) return;
    // A text for another project is not kept.
    if (document_ != document) cancel();
    document_ = document;
    folder_ = folder;
    add_->setEnabled(!folder_.empty());
    add_->setToolTip(folder_.empty() ? QStringLiteral("Save the project first. The skill is kept next to it.")
                                     : QStringLiteral("Write guidance that every agent reads in this project"));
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
            read.push_back({one.begin()->second, true, mark_of(*text), file});
        }
    }
    const auto same = [](const Entry& a, const Entry& b) { return a.skill == b.skill && a.from_project == b.from_project && a.mark == b.mark && a.file == b.file; };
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
    const auto* found = find(name);
    if (!found) return;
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
        if (entry.from_project) {
            auto* edit = new QToolButton(frame);
            edit->setObjectName("dynamo.agent.skill.edit");
            edit->setText(QStringLiteral("Edit"));
            edit->setAccessibleName(QStringLiteral("Edit ") + name);
            edit->setFocusPolicy(Qt::StrongFocus);
            connect(edit, &QToolButton::clicked, this, [this, id = entry.skill.name] { write(id); });
            row->addWidget(edit);
        }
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
        rows_->insertWidget(rows_->count() - 2, frame);
        frames_.push_back(frame);
    }
    if (unreadable_ != 0) {
        auto* problem = new QLabel(QStringLiteral("Some files in the skill folder of this project cannot be used."), body_);
        problem->setObjectName("dynamo.agent.skills.problem");
        problem->setWordWrap(true);
        problem->setStyleSheet("color: #ffb870;");
        rows_->insertWidget(rows_->count() - 2, problem);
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

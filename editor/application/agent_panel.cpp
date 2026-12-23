#include "agent_panel.hpp"

#include "../viewport/viewport.hpp"
#include "agent_link.hpp"
#include "animation_panel.hpp"
#include "dock_tab_header.hpp"
#include "property_rows.hpp"
#include "skill_section.hpp"

#include <QCheckBox>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollArea>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace foundation {
namespace {

QLabel* plain_label(const QString& text, QWidget* parent) {
    auto* label = new QLabel(parent);
    // Titles and names come from a script or another program.
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    label->setWordWrap(true);
    return label;
}

QString effect_text(ProposalEffect effect) {
    switch (effect) {
    case ProposalEffect::created: return QStringLiteral("new");
    case ProposalEffect::modified: return QStringLiteral("changed");
    case ProposalEffect::keys: return QStringLiteral("keys");
    case ProposalEffect::deleted: return QStringLiteral("deleted");
    }
    return {};
}

} // namespace

ProposalBar::ProposalBar(QWidget* parent) : QWidget(parent) {
    setObjectName("dynamo.proposal");
    setAccessibleName(QStringLiteral("Previewing a proposal"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet("#dynamo\\.proposal { background: #1c2027; border-top: 1px solid #343d49; }");
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(10, 6, 10, 6);
    row->setSpacing(8);
    auto* heading = new QLabel(QStringLiteral("Previewing a proposal"), this);
    heading->setStyleSheet("font-weight: 600;");
    row->addWidget(heading);
    title_ = plain_label({}, this);
    title_->setObjectName("dynamo.proposal.title");
    row->addWidget(title_, 1);
    const auto button = [&](const char* text, const char* name, const char* tip, std::function<void()> ProposalBar::* action) {
        auto* added = new QPushButton(QString::fromLatin1(text), this);
        added->setObjectName(QString::fromLatin1(name));
        added->setToolTip(QString::fromLatin1(tip));
        connect(added, &QPushButton::clicked, this, [this, action] { if (this->*action) (this->*action)(); });
        row->addWidget(added);
    };
    button("Apply", "dynamo.proposal.apply", "Write the proposal to the project as one Undo step", &ProposalBar::apply);
    button("Discard", "dynamo.proposal.discard", "Remove the proposal. Escape only ends the preview", &ProposalBar::discard);
    hide();
}

void ProposalBar::open(const QString& title) {
    title_->setText(title);
    show();
}

void ProposalBar::leave_later() {
    QTimer::singleShot(0, this, [this] { if (leave) leave(); });
}

AgentPanel::AgentPanel(QMainWindow& window, Viewport& viewport, AnimationPanel& animation)
    : QDockWidget(QStringLiteral("Agent"), &window), window_(window), viewport_(viewport), animation_(animation),
      guard_(&viewport), session_(viewport.project_session()), revision_(viewport.document().revision()) {
    setObjectName("agent");
    setTitleBarWidget(new DockTabHeader(window, *this));
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* content = new QWidget(scroll);
    content->setStyleSheet("#dynamo\\.agent\\.card { background: #1c2027; border: 1px solid #343d49; border-radius: 6px; }");
    column_ = new QVBoxLayout(content);
    column_->setSpacing(8);
    build_connection(*content);
    empty_ = plain_label(QStringLiteral("No proposals. Changes that a script or an agent suggests appear here. "
                                        "The project stays as it is until you choose Apply."), content);
    empty_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    empty_->setObjectName("dynamo.agent.empty");
    empty_->setStyleSheet("color: #9aa7b5;");
    column_->addWidget(empty_);
    column_->addStretch(1);
    scroll->setWidget(content);
    setWidget(scroll);
    window.addDockWidget(Qt::RightDockWidgetArea, this);
    hide();

    bar_ = new ProposalBar(&window);
    bar_->apply = [this] { static_cast<void>(apply(previewed_)); };
    bar_->discard = [this] { discard(previewed_); };
    bar_->leave = [this] { end_preview(); };
    viewport_.on_project_preview_ended([this] {
        previewed_ = {};
        created_.clear();
        bar_->hide();
        if (!ending_) {
            return_ = {};
            say(QStringLiteral("The preview ended. The project does not contain the proposal."));
        }
        refresh_cards();
        if (changed) changed();
    });
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { sync(); });
    timer->start(150);
}

AgentPanel::~AgentPanel() {
    // The window can destroy the viewport first.
    if (guard_) viewport_.on_project_preview_ended({});
}

void AgentPanel::build_connection(QWidget& content) {
    link_ = new AgentLink(viewport_, this);
    link_->propose = [this](ProposalRequest request) {
        auto id = add(std::move(request));
        if (id) say(QStringLiteral("A new proposal is in the Agent panel."));
        return id;
    };
    link_->is_current = [this](ProposalId id) -> std::optional<bool> {
        const auto* proposal = proposals_.find(id);
        return proposal ? std::optional{ProposalList::current(viewport_.own_document(), *proposal)} : std::nullopt;
    };
    link_->changed = [this] { refresh_connection(); };
    link_->skills = [this] { return skills_->available(); };
    link_->analyzed = [this](AgentAnalysis analysis) { show_analysis(analysis); };
    connections_ = new QCheckBox(QStringLiteral("Allow agents to connect"), &content);
    connections_->setObjectName("dynamo.agent.connections");
    connections_->setToolTip(QStringLiteral("Programs on this computer can ask to read the open project. You allow each one."));
    connect(connections_, &QCheckBox::toggled, this, [this](bool on) { allow_connections(on, agent_folder()); });
    column_->addWidget(connections_);
    connection_state_ = plain_label({}, &content);
    connection_state_->setObjectName("dynamo.agent.state");
    connection_state_->setStyleSheet("color: #9aa7b5;");
    column_->addWidget(connection_state_);
    clients_ = new QVBoxLayout;
    clients_->setSpacing(8);
    column_->addLayout(clients_);

    auto* help = new QWidget(&content);
    auto* rows = new QVBoxLayout(help);
    rows->setContentsMargins(12, 0, 0, 0);
    rows->setSpacing(6);
    rows->addWidget(plain_label(QStringLiteral("Run one of these commands in a terminal once. Then ask for a change in that program."), help));
    const auto program = QStringLiteral("\"%1\" --mcp").arg(QCoreApplication::applicationFilePath());
    const auto line = [&](const char* name, const QString& command) {
        rows->addWidget(plain_label(QString::fromLatin1(name), help));
        auto* row = new QHBoxLayout;
        auto* text = new QLineEdit(command, help);
        text->setReadOnly(true);
        text->setCursorPosition(0);
        text->setAccessibleName(QString::fromLatin1(name) + QStringLiteral(" command"));
        auto* copy = new QPushButton(QStringLiteral("Copy"), help);
        copy->setAccessibleName(QStringLiteral("Copy the command for ") + QString::fromLatin1(name));
        connect(copy, &QPushButton::clicked, this, [this, command] {
            QGuiApplication::clipboard()->setText(command);
            say(QStringLiteral("The command is copied."));
        });
        row->addWidget(text, 1);
        row->addWidget(copy);
        rows->addLayout(row);
    };
    line("Claude Code", QStringLiteral("claude mcp add --scope user dynamo -- ") + program);
    line("Codex", QStringLiteral("codex mcp add dynamo -- ") + program);
    auto* toggle = inspector::section_toggle(QStringLiteral("How to connect"), *help, content);
    toggle->setObjectName("dynamo.agent.help");
    toggle->setChecked(false);
    help->hide();
    column_->addWidget(toggle);
    column_->addWidget(help);

    skills_ = new SkillSection(&content);
    column_->addWidget(skills_);
    analysis_ = new QWidget(&content);
    analysis_->setObjectName("dynamo.agent.analysis");
    analysis_rows_ = new QVBoxLayout(analysis_);
    analysis_rows_->setContentsMargins(12, 0, 0, 0);
    analysis_rows_->setSpacing(6);
    analysis_toggle_ = inspector::section_toggle(QStringLiteral("Analysis"), *analysis_, content);
    analysis_toggle_->setObjectName("dynamo.agent.analysis.toggle");
    column_->addWidget(analysis_toggle_);
    column_->addWidget(analysis_);
    clear_analysis();
    refresh_connection();
}

void AgentPanel::clear_analysis() {
    while (auto* item = analysis_rows_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    // Nothing to open before an agent sent one.
    analysis_toggle_->hide();
    analysis_->hide();
}

void AgentPanel::show_analysis(const AgentAnalysis& analysis) {
    clear_analysis();
    const auto add = [this](const QString& text, const char* name, const char* style) {
        auto* label = plain_label(text, analysis_);
        label->setObjectName(QString::fromLatin1(name));
        label->setStyleSheet(QString::fromLatin1(style));
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        analysis_rows_->addWidget(label);
    };
    if (!analysis.questions.isEmpty()) {
        add(QStringLiteral("Questions for you. Answer in %1.").arg(analysis.source), "dynamo.agent.analysis.ask", "font-weight: 600; color: #ffb870;");
        for (const auto& question : analysis.questions) add(question, "dynamo.agent.analysis.question", "");
    }
    for (const auto& [title, text] : analysis.points) {
        add(title, "dynamo.agent.analysis.title", "color: #9aa7b5;");
        add(text, "dynamo.agent.analysis.text", "");
    }
    add(QStringLiteral("From %1. DynaMo cannot check these answers.").arg(analysis.source), "dynamo.agent.analysis.source", "color: #9aa7b5;");
    const auto heading = QStringLiteral("Analysis: ") + (analysis.clip.size() > 40 ? analysis.clip.left(39) + QChar(0x2026) : analysis.clip);
    analysis_toggle_->setText(QString(heading).replace('&', QStringLiteral("&&")));
    analysis_toggle_->setAccessibleName(heading + QStringLiteral(" section"));
    analysis_toggle_->show();
    // Questions wait for the animator. Without them the section keeps the state that the animator chose.
    if (!analysis.questions.isEmpty()) {
        analysis_toggle_->setChecked(true);
        show();
        raise();
        say(QStringLiteral("The agent has questions. They are in the Agent panel."));
    }
    analysis_->setVisible(analysis_toggle_->isChecked());
}

void AgentPanel::allow_connections(bool allowed, const std::filesystem::path& folder) {
    QString problem;
    if (allowed) problem = link_->open(folder);
    else link_->close();
    const QSignalBlocker quiet(connections_);
    connections_->setChecked(link_->is_open());
    refresh_connection();
    if (!problem.isEmpty()) connection_state_->setText(problem);
}

void AgentPanel::refresh_connection() {
    const bool focused = std::ranges::any_of(client_rows_, [this](const auto* row) { return row->isAncestorOf(window_.focusWidget()); });
    for (auto* row : client_rows_) {
        row->hide();
        clients_->removeWidget(row);
        // Its button can still be handling the click.
        row->deleteLater();
    }
    client_rows_.clear();
    const auto clients = link_->clients();
    for (const auto& client : clients) {
        const auto id = client.id;
        auto* frame = new QWidget(connections_->parentWidget());
        frame->setObjectName("dynamo.agent.card");
        frame->setAttribute(Qt::WA_StyledBackground);
        frame->setAccessibleName(QStringLiteral("Connection: ") + client.name);
        auto* column = new QVBoxLayout(frame);
        column->setContentsMargins(10, 8, 10, 8);
        column->setSpacing(6);
        auto* row = new QHBoxLayout;
        const auto button = [&](const char* text, const char* name, bool allow) {
            auto* added = new QPushButton(QString::fromLatin1(text), frame);
            added->setObjectName(QString::fromLatin1(name));
            added->setAccessibleDescription(client.name);
            connect(added, &QPushButton::clicked, this, [this, id, allow] { link_->allow(id, allow); });
            row->addWidget(added);
        };
        if (client.access == AgentLink::Access::waiting) {
            auto* text = plain_label(QStringLiteral("%1 asks to read this project").arg(client.name), frame);
            text->setStyleSheet("font-weight: 600;");
            column->addWidget(text);
            column->addWidget(plain_label(QStringLiteral("It gets names, structure, values and keys, and passes them to the service it runs on. "
                                                         "It can suggest changes. You decide about each one."), frame));
            button("Allow", "dynamo.agent.allow", true);
            button("Refuse", "dynamo.agent.refuse", false);
        } else {
            auto* text = plain_label(QStringLiteral("%1 can read this project").arg(client.name), frame);
            text->setStyleSheet("font-weight: 600;");
            column->addWidget(text);
            auto* images = new QCheckBox(QStringLiteral("Images"), frame);
            images->setObjectName("dynamo.agent.images");
            images->setToolTip(QStringLiteral("The program can also see the images of the character, and with them the frames of an animation"));
            images->setChecked(client.images);
            connect(images, &QCheckBox::toggled, this, [this, id](bool on) { link_->show_images(id, on); });
            row->addWidget(images, 1);
            button("Disconnect", "dynamo.agent.disconnect", false);
        }
        column->addLayout(row);
        clients_->addWidget(frame);
        client_rows_.push_back(frame);
    }
    connection_state_->setText(!link_->is_open() ? QStringLiteral("Off. No program can read the project.")
                               : clients.empty() ? QStringLiteral("On. No program is connected.") : QString{});
    connection_state_->setVisible(clients.empty());
    const auto waiting = static_cast<std::size_t>(std::ranges::count(clients, AgentLink::Access::waiting, &AgentLink::Client::access));
    if (waiting > waiting_clients_) {
        show();
        raise();
        say(QStringLiteral("A program asks to read the project. Answer in the Agent panel."));
    }
    waiting_clients_ = waiting;
    if (focused) connections_->setFocus(Qt::OtherFocusReason);
}

void AgentPanel::say(const QString& text) {
    // The viewport reports its metrics here too. Keep the message readable for its full time.
    window_.statusBar()->setProperty("dynamo.noticeUntil", QDateTime::currentMSecsSinceEpoch() + 6000);
    window_.statusBar()->showMessage(text, 6000);
}

void AgentPanel::sync() {
    if (viewport_.previewing_project()) return;
    const auto session = viewport_.project_session();
    const auto revision = viewport_.document().revision();
    const auto path = viewport_.project_path();
    skills_->open(viewport_.document().id(), path.isEmpty() ? std::filesystem::path{}
                                                            : std::filesystem::path(QFileInfo(path).absolutePath().toStdString()));
    if (session != session_) {
        clear_analysis();
        proposals_.clear();
        link_->project_changed();
        build_cards();
    } else if (revision != revision_) {
        refresh_cards();
    }
    session_ = session;
    revision_ = revision;
}

ProjectResult<ProposalId> AgentPanel::add(ProposalRequest request) {
    sync();
    auto id = proposals_.add(viewport_.own_document(), std::move(request));
    if (!id) return id;
    build_cards();
    show();
    raise();
    return id;
}

ObjectId AgentPanel::shown_object(const Proposal& proposal, const ProposalChange& change) const {
    if (change.effect != ProposalEffect::created) return viewport_.document().object(change.id) ? change.id : ObjectId{};
    if (previewed_ != proposal.id) return {};
    std::size_t index = 0;
    for (const auto& other : proposal.changes) {
        if (other == change) return index < created_.size() ? created_[index] : ObjectId{};
        if (other.effect == ProposalEffect::created) ++index;
    }
    return {};
}

ObjectId AgentPanel::changed_clip(const Proposal& proposal) const {
    for (const auto& change : proposal.changes) {
        const auto object = viewport_.document().object(shown_object(proposal, change));
        if (object && std::holds_alternative<AnimationDefinition>(object->rig)) return object->id;
    }
    return {};
}

bool AgentPanel::preview(ProposalId id) {
    sync();
    end_preview();
    const auto* proposal = proposals_.find(id);
    if (!proposal) return false;
    auto shown = proposals_.preview(viewport_.document(), id);
    if (!shown) {
        refresh_cards();
        say(QString::fromStdString(shown.error().detail));
        return false;
    }
    const auto view = animation_.view();
    viewport_.preview_project(std::move(shown->project));
    previewed_ = id;
    created_ = std::move(shown->created);
    if (const auto clip = changed_clip(*proposal)) {
        if (!animation_.is_animating() && open_timeline) return_ = open_timeline();
        static_cast<void>(animation_.show_clip(clip, clip == view.clip ? view.time : 0));
    }
    bar_->open(QString::fromStdString(proposal->request.title));
    refresh_cards();
    if (changed) changed();
    return true;
}

void AgentPanel::end_preview() {
    if (!viewport_.previewing_project()) return;
    ending_ = true;
    const auto ended = qScopeGuard([this] { ending_ = false; });
    const auto back = std::exchange(return_, {});
    viewport_.end_project_preview();
    if (back) back();
}

ProjectResult<EditReceipt> AgentPanel::apply(ProposalId id) {
    sync();
    const auto* proposal = proposals_.find(id);
    if (!proposal) return std::unexpected(ProjectError{ProjectErrorCode::invalid_id, "The proposal is no longer open"});
    const auto title = QString::fromStdString(proposal->request.title);
    // The timeline stays on the clip and the frame that the preview shows. A new clip gets another ID in the project.
    const bool previewing = previewed_ == id;
    auto view = animation_.view();
    const auto created = std::ranges::find(created_, view.clip);
    const auto position = created == created_.end() ? std::nullopt : std::optional{created - created_.begin()};
    if (previewing) return_ = {};
    end_preview();
    auto receipt = proposals_.apply(viewport_.document(), id);
    if (!receipt) {
        refresh_cards();
        say(QString::fromStdString(receipt.error().detail));
        return receipt;
    }
    link_->decided(id, true);
    animation_.refresh();
    if (previewing) {
        if (position) view.clip = receipt->created_objects[static_cast<std::size_t>(*position)];
        static_cast<void>(animation_.show_clip(view.clip, view.time));
    }
    viewport_.redraw();
    revision_ = viewport_.document().revision();
    build_cards();
    say(QStringLiteral("Applied: %1. Undo takes it back.").arg(title));
    if (changed) changed();
    return receipt;
}

void AgentPanel::discard(ProposalId id) {
    if (previewed_ == id) end_preview();
    if (!proposals_.discard(id)) return;
    link_->decided(id, false);
    build_cards();
}

void AgentPanel::select(const Proposal& proposal, const ProposalChange& change) {
    const auto id = shown_object(proposal, change);
    const auto object = viewport_.document().object(id);
    if (!object) {
        say(QStringLiteral("Preview the proposal to select its new objects."));
        return;
    }
    if (std::holds_alternative<AnimationDefinition>(object->rig) && animation_.is_animating()) {
        const auto view = animation_.view();
        if (view.clip != id) static_cast<void>(animation_.show_clip(id, 0));
    } else {
        viewport_.select_object(id);
    }
}

void AgentPanel::add_card(const Proposal& proposal) {
    const auto id = proposal.id;
    Card card;
    card.id = id;
    card.frame = new QWidget(empty_->parentWidget());
    card.frame->setObjectName("dynamo.agent.card");
    card.frame->setAttribute(Qt::WA_StyledBackground);
    const auto title = QString::fromStdString(proposal.request.title);
    card.frame->setAccessibleName(QStringLiteral("Proposal: ") + title);
    auto* column = new QVBoxLayout(card.frame);
    column->setContentsMargins(10, 8, 10, 8);
    column->setSpacing(6);
    auto* heading = plain_label(title, card.frame);
    heading->setObjectName("dynamo.agent.card.title");
    heading->setStyleSheet("font-weight: 600;");
    column->addWidget(heading);
    if (!proposal.request.source.empty()) {
        auto* source = plain_label(QStringLiteral("From ") + QString::fromStdString(proposal.request.source), card.frame);
        source->setStyleSheet("color: #9aa7b5;");
        column->addWidget(source);
    }
    QStringList deleted;
    card.objects = new QListWidget(card.frame);
    card.objects->setObjectName("dynamo.agent.card.objects");
    card.objects->setAccessibleName(QStringLiteral("Changed objects"));
    card.objects->setToolTip(QStringLiteral("Click an object to select it"));
    card.objects->setProperty("dynamo.localInput", true);
    // Long names must not widen the panel.
    card.objects->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    for (std::size_t i = 0; i < proposal.changes.size(); ++i) {
        const auto& change = proposal.changes[i];
        const auto name = QString::fromStdString(change.name);
        if (change.effect == ProposalEffect::deleted) {
            deleted.append(name);
            continue;
        }
        auto* item = new QListWidgetItem(QStringLiteral("%1 · %2").arg(name, effect_text(change.effect)), card.objects);
        item->setData(Qt::UserRole, static_cast<qulonglong>(i));
    }
    if (!deleted.isEmpty()) {
        auto* warning = plain_label(QStringLiteral("Deletes: ") + deleted.join(QStringLiteral(", ")), card.frame);
        warning->setObjectName("dynamo.agent.card.deletes");
        warning->setStyleSheet("color: #ff9d8a;");
        column->addWidget(warning);
    }
    const auto rows = std::min(card.objects->count(), 6);
    card.objects->setFixedHeight(rows * std::max(card.objects->sizeHintForRow(0), 18) + 2 * card.objects->frameWidth());
    card.objects->setVisible(rows != 0);
    column->addWidget(card.objects);
    if (proposal.changed_assets != 0 || proposal.changes_settings) {
        QStringList more;
        if (proposal.changed_assets != 0) more.append(QStringLiteral("image files (%1)").arg(proposal.changed_assets));
        if (proposal.changes_settings) more.append(QStringLiteral("project settings"));
        column->addWidget(plain_label(QStringLiteral("Also changes: ") + more.join(QStringLiteral(", ")), card.frame));
    }
    const auto open = [this, id](QListWidgetItem* item) {
        const auto* current = proposals_.find(id);
        if (item && current) select(*current, current->changes[item->data(Qt::UserRole).toULongLong()]);
    };
    connect(card.objects, &QListWidget::itemClicked, this, open);
    connect(card.objects, &QListWidget::itemActivated, this, open);

    card.problem = plain_label({}, card.frame);
    card.problem->setObjectName("dynamo.agent.card.problem");
    card.problem->setStyleSheet("color: #ffb870;");
    column->addWidget(card.problem);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    column->addLayout(buttons);
    const auto button = [&](const char* text, const char* name, auto action) {
        auto* added = new QPushButton(QString::fromLatin1(text), card.frame);
        added->setObjectName(QString::fromLatin1(name));
        added->setAccessibleDescription(title);
        connect(added, &QPushButton::clicked, this, action);
        buttons->addWidget(added);
        return added;
    };
    card.preview = button("Preview", "dynamo.agent.card.preview", [this, id] {
        if (previewed_ == id) end_preview();
        else static_cast<void>(preview(id));
    });
    card.apply = button("Apply", "dynamo.agent.card.apply", [this, id] { static_cast<void>(apply(id)); });
    card.discard = button("Discard", "dynamo.agent.card.discard", [this, id] { discard(id); });
    if (!proposal.request.details.empty()) {
        auto* text = new QPlainTextEdit(QString::fromStdString(proposal.request.details), card.frame);
        text->setObjectName("dynamo.agent.card.details");
        text->setAccessibleName(QStringLiteral("Commands"));
        text->setReadOnly(true);
        text->setFixedHeight(120);
        auto* toggle = inspector::section_toggle(QStringLiteral("Details"), *text, *card.frame);
        toggle->setChecked(false);
        text->hide();
        column->addWidget(toggle);
        column->addWidget(text);
    }
    column_->insertWidget(column_->count() - 1, card.frame);
    cards_.push_back(card);
}

void AgentPanel::build_cards() {
    const bool focused = isAncestorOf(window_.focusWidget());
    for (const auto& card : cards_) {
        card.frame->hide();
        column_->removeWidget(card.frame);
        // A button of the card can still be handling its click.
        card.frame->deleteLater();
    }
    cards_.clear();
    for (const auto& proposal : proposals_.items()) add_card(proposal);
    empty_->setVisible(cards_.empty());
    refresh_cards();
    if (focused && !cards_.empty()) cards_.front().discard->setFocus(Qt::OtherFocusReason);
}

void AgentPanel::refresh_cards() {
    for (const auto& card : cards_) {
        const auto* proposal = proposals_.find(card.id);
        if (!proposal) continue;
        const bool current = ProposalList::current(viewport_.own_document(), *proposal);
        const bool shown = previewed_ == card.id;
        card.problem->setText(current ? QString{} : QStringLiteral("The project changed. Ask for a new proposal."));
        card.problem->setHidden(current);
        card.preview->setText(shown ? QStringLiteral("Stop") : QStringLiteral("Preview"));
        card.preview->setAccessibleName(shown ? QStringLiteral("Stop preview") : QStringLiteral("Preview"));
        card.preview->setEnabled(current);
        card.apply->setEnabled(current);
    }
}

} // namespace foundation

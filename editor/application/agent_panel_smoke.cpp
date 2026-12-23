#include "agent_panel.hpp"

#include "../viewport/viewport.hpp"
#include "agent_link.hpp"
#include "animation_panel.hpp"
#include "foundation/project_format.hpp"
#include "skill_section.hpp"
#ifdef FOUNDATION_PYTHON
#include "python_console.hpp"
#endif

#include <QCheckBox>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QToolButton>

namespace foundation {

namespace {

/// An agent, as another program starts it. It reaches the panel only through the connection.
class Agent {
  public:
    Agent(const QString& folder, const char* name) {
        process_.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        process_.start(QCoreApplication::applicationFilePath(), {"--mcp", "--agent-folder", folder});
        const auto hello = request("initialize", {{"protocolVersion", "2025-06-18"}, {"clientInfo", QJsonObject{{"name", name}}}});
        instructed_ = hello["instructions"].toString().contains("propose_plan");
        write({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}});
    }
    ~Agent() {
        process_.closeWriteChannel();
        process_.waitForFinished(5000);
    }
    [[nodiscard]] bool instructed() const { return instructed_; }
    /// The text of the answer. `failed` says whether the tool refused.
    QString call(const char* tool, const QJsonObject& arguments = {}) {
        const auto result = request("tools/call", {{"name", tool}, {"arguments", arguments}});
        failed = result["isError"].toBool(true);
        const auto content = result["content"].toArray();
        last_text = content.isEmpty() ? QString{} : content.last().toObject()["text"].toString();
        return last_text;
    }
    QJsonObject read(const char* tool, const QJsonObject& arguments = {}) {
        return QJsonDocument::fromJson(call(tool, arguments).toUtf8()).object();
    }
    bool failed{};
    QString last_text;

  private:
    void write(const QJsonObject& message) { process_.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n'); }
    QJsonObject request(const char* method, const QJsonObject& params) {
        write({{"jsonrpc", "2.0"}, {"id", ++last_}, {"method", method}, {"params", params}});
        QElapsedTimer time;
        time.start();
        // The editor answers the agent in this same loop.
        while (!process_.canReadLine() && time.elapsed() < 10'000 && process_.state() != QProcess::NotRunning)
            QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
        return QJsonDocument::fromJson(process_.readLine()).object()["result"].toObject();
    }
    QProcess process_;
    int last_{};
    bool instructed_{};
};

/// The skill list decides what the connected agent can read. Skills of the project wait for the animator.
int exercise_skills(AgentPanel& panel, const QString& project_folder, Agent& agent) {
    const auto readable = [&] {
        QStringList names;
        for (const auto& item : agent.read("read_skill")["skills"].toArray()) names.append(item.toObject()["name"].toString());
        return names.join(',');
    };
    const auto box = [&](const char* name) -> QCheckBox* {
        for (auto* found : panel.skills().findChildren<QCheckBox*>("dynamo.agent.skill"))
            if (!found->parentWidget()->isHidden() && found->property("dynamo.skill") == QString::fromLatin1(name)) return found;
        return nullptr;
    };
    const auto note = [&](const char* name) { return box(name)->parentWidget()->findChild<QLabel*>("dynamo.agent.skill.note")->text(); };
    const auto write = [&](const char* file, const QByteArray& text) {
        QFile out(project_folder + "/.dynamo-skills/" + file);
        return out.open(QIODevice::WriteOnly) && out.write(text) == text.size();
    };
    const QString shipped = "animation-analysis,animation-principles,walk-cycle";
    const QString all = "animation-analysis,animation-principles,style & more,walk-cycle";
    if (readable() != shipped || !box("walk-cycle") || !box("walk-cycle")->isChecked()) return __LINE__;
    // A project skill is listed, but the agent gets it only after the animator turned it on.
    const QByteArray style = R"json({"name":"style & more","version":"1","prompt":"Snappy poses.","script":"submit([])","dependencies":{"walk-cycle":"1"}})json";
    if (!QDir().mkpath(project_folder + "/.dynamo-skills") || !write("style.json", style)) return __LINE__;
    if (readable() != shipped || !box("style & more") || box("style & more")->isChecked()) return __LINE__;
    if (box("style & more")->text() != "style && more" || !note("style & more").contains("script never runs")) return __LINE__;
    box("style & more")->click();
    if (readable() != all) return __LINE__;
    const auto text = agent.read("read_skill", {{"name", "style & more"}});
    if (agent.failed || text["text"] != "Snappy poses." || text.contains("script")) return __LINE__;
    // Without the principles, the skills that need them are not used. Their own switches stay.
    box("animation-principles")->click();
    if (readable() != "animation-analysis" || !box("walk-cycle")->isChecked() ||
        !note("walk-cycle").contains("needs animation-principles") || !note("style & more").contains("needs walk-cycle")) return __LINE__;
    if (agent.call("read_skill", {{"name", "walk-cycle"}}); !agent.failed) return __LINE__;
    box("animation-principles")->click();
    if (readable() != all) return __LINE__;
    // Another text under the same name needs another permission.
    if (!write("style.json", QByteArray(style).replace("Snappy", "Other")) || readable() != shipped || box("style & more")->isChecked()) return __LINE__;
    // A project cannot replace a skill of DynaMo.
    if (panel.findChild<QLabel*>("dynamo.agent.skills.problem")) return __LINE__;
    if (!write("walk.json", R"({"name":"walk-cycle","version":"1","prompt":"Replaced"})")) return __LINE__;
    if (agent.call("read_skill", {{"name", "walk-cycle"}}).contains("Replaced") || agent.failed ||
        !panel.findChild<QLabel*>("dynamo.agent.skills.problem")) return __LINE__;
    // The text opens in place.
    auto* row = box("walk-cycle")->parentWidget();
    row->findChild<QToolButton*>("dynamo.agent.skill.read")->click();
    const auto* shown = row->findChild<QPlainTextEdit*>("dynamo.agent.skill.text");
    return shown->isHidden() || !shown->toPlainText().startsWith("# ") ? __LINE__ : 0;
}

/// The animator writes a skill in the panel, and the agent reads it without another step.
int exercise_own_skill(AgentPanel& panel, const QString& project_folder, Agent& agent) {
    auto& skills = panel.skills();
    const auto part = [&]<typename Widget>(const char* name, Widget*) { return skills.findChild<Widget*>(QString::fromLatin1(name)); };
    auto* add = part("dynamo.agent.skills.add", static_cast<QPushButton*>(nullptr));
    auto* save = part("dynamo.agent.skill.form.save", static_cast<QPushButton*>(nullptr));
    auto* name = part("dynamo.agent.skill.form.name", static_cast<QLineEdit*>(nullptr));
    auto* description = part("dynamo.agent.skill.form.description", static_cast<QLineEdit*>(nullptr));
    auto* text = part("dynamo.agent.skill.form.text", static_cast<QPlainTextEdit*>(nullptr));
    auto* problem = part("dynamo.agent.skill.form.problem", static_cast<QLabel*>(nullptr));
    auto* form = name->parentWidget();
    if (!add->isEnabled() || !form->isHidden()) return __LINE__;
    add->click();
    save->click();
    if (form->isHidden() || problem->isHidden() || !problem->text().contains("name")) return __LINE__;
    name->setText("walk-cycle");
    text->setPlainText("Use a warp for \"soft\" parts.\n\nKeep the feet down.");
    save->click();
    if (form->isHidden() || !problem->text().contains("already")) return __LINE__;
    name->setText(QString::fromUtf8("Bizim stil \xc4\xb1\xc5\x9f\xc4\xb1k"));
    description->setText("How we move");
    save->click();
    if (!form->isHidden() || add->isHidden() || !QFile::exists(project_folder + "/.dynamo-skills/bizim-stil-k.json")) return __LINE__;
    const auto listed = [&](const QString& wanted) {
        for (const auto& item : agent.read("read_skill")["skills"].toArray())
            if (item.toObject()["name"] == wanted) return item.toObject();
        return QJsonObject{};
    };
    const auto own = name->text();
    if (listed(own)["from"] != "project" || listed(own)["description"] != "How we move" || listed("walk-cycle")["from"] != "DynaMo") return __LINE__;
    if (agent.read("read_skill", {{"name", own}})["text"] != "Use a warp for \"soft\" parts.\n\nKeep the feet down.\n") return __LINE__;
    // An edit keeps the switch. Turned off, the skill stays off after an edit.
    const auto edit = [&] {
        for (auto* button : skills.findChildren<QToolButton*>("dynamo.agent.skill.edit"))
            if (!button->parentWidget()->isHidden() && button->accessibleName().endsWith(own)) button->click();
        return !form->isHidden() && name->isReadOnly() && name->text() == own;
    };
    if (!edit() || text->toPlainText() != "Use a warp for \"soft\" parts.\n\nKeep the feet down.") return __LINE__;
    text->setPlainText("Second text");
    save->click();
    if (!form->isHidden() || agent.read("read_skill", {{"name", own}})["text"] != "Second text\n") return __LINE__;
    skills.turn(own.toStdString(), false);
    if (!edit()) return __LINE__;
    text->setPlainText("Third text");
    save->click();
    if (!form->isHidden() || !listed(own).isEmpty()) return __LINE__;
    // A file that changed under the form is not overwritten.
    if (!edit()) return __LINE__;
    QFile file(project_folder + "/.dynamo-skills/bizim-stil-k.json");
    if (!file.open(QIODevice::Append) || file.write("\n") != 1) return __LINE__;
    file.close();
    text->setPlainText("Lost");
    save->click();
    if (form->isHidden() || !problem->text().contains("changed")) return __LINE__;
    if (!file.open(QIODevice::ReadOnly) || !file.readAll().contains("Third text")) return __LINE__;
    // A long text is refused, and Cancel leaves no file.
    part("dynamo.agent.skill.form.cancel", static_cast<QPushButton*>(nullptr))->click();
    add->click();
    if (name->isReadOnly() || !name->text().isEmpty() || !text->toPlainText().isEmpty()) return __LINE__;
    name->setText("Long");
    text->setPlainText(QString(70'000, 'a'));
    save->click();
    if (form->isHidden() || !problem->text().contains("too long") || QFile::exists(project_folder + "/.dynamo-skills/long.json")) return __LINE__;
    // The form belongs to the project. An unsaved project has no folder for skills.
    skills.open({1, 1}, {});
    if (!form->isHidden() || add->isEnabled()) return __LINE__;
    panel.sync();
    return add->isEnabled() ? 0 : __LINE__;
}

/// A connected agent reads, waits for Allow, proposes, and learns about the decision. Returns the line that failed.
int exercise_connection(Viewport& viewport, AgentPanel& panel, const QString& folder, const QString& path, Agent& agent) {
    const auto button = [&](const char* name) -> QPushButton* {
        for (auto* found : panel.findChildren<QPushButton*>(QString::fromLatin1(name)))
            if (!found->parentWidget()->isHidden()) return found;
        return nullptr;
    };
    const auto place = std::filesystem::path(folder.toStdString());
    if (!agent.instructed()) return __LINE__;
    if (!agent.call("read_rig").contains("does not allow agents") || !agent.failed) return __LINE__;
    // Skills need no connection.
    if (!agent.call("read_skill", {{"name", "animation-principles"}}).contains("\\n") || agent.failed) return __LINE__;
    if (agent.call("read_skill", {{"name", "none"}}); !agent.failed) return __LINE__;

    panel.allow_connections(true, place);
    if (!panel.link().is_open()) return __LINE__;
    // The folder is closed to other users.
    using std::filesystem::perms;
    if ((std::filesystem::status(place).permissions() & (perms::group_all | perms::others_all)) != perms::none) return __LINE__;
    panel.hide();
    if (!agent.call("read_rig").contains("not allowed") || !agent.failed || panel.isHidden() || !button("dynamo.agent.allow")) return __LINE__;
    if (panel.link().clients().size() != 1 || panel.link().clients()[0].name != "Test agent") return __LINE__;
    button("dynamo.agent.allow")->click();
    const auto rig = agent.read("read_rig");
    if (agent.failed || rig["rig"].toString().isEmpty()) return __LINE__;
    QString walk;
    for (const auto& item : rig["clips"].toArray())
        if (item.toObject()["name"] == "Walk") walk = item.toObject()["id"].toString();
    if (walk.isEmpty()) return __LINE__;

    const auto arm = [&] {
        for (const auto& item : rig["parts"].toArray())
            if (item.toObject()["name"] == "Arm") return item.toObject()["id"].toString();
        return QString{};
    }();
    if (const auto line = exercise_skills(panel, QFileInfo(path).absolutePath(), agent)) return line;
    if (const auto line = exercise_own_skill(panel, QFileInfo(path).absolutePath(), agent)) return line;

    // Images are a permission of their own.
    const QJsonObject look{{"clip", walk}, {"frames", QJsonArray{0}}, {"bones", true}, {"focus", QJsonArray{arm}}};
    if (!agent.call("view_frames", look).contains("Images") || !agent.failed) return __LINE__;
    for (auto* images : panel.findChildren<QCheckBox*>("dynamo.agent.images"))
        if (!images->parentWidget()->isHidden()) images->click();
    if (agent.call("view_frames", look); agent.failed) return __LINE__;

    // A plan stays with the agent until it is proposed. The project does not change before Apply.
    const auto analyze = [&](const QString& clip, const QJsonArray& questions = {}) {
        QJsonObject analysis{{"rig", rig["rig"]}, {"clip", clip}, {"view", "three_quarter"}, {"view_basis", "guess"}, {"questions", questions}};
        if (questions.isEmpty()) analysis["view_basis"] = "animator";
        for (const auto* point : {"action", "character", "style", "rig_findings", "missing", "deformation", "plan"}) analysis[point] = "Test answer";
        agent.call("submit_analysis", analysis);
        return !agent.failed;
    };
    const auto keys = [&](double value) {
        return QJsonArray{QJsonObject{{"keys", QJsonArray{QJsonObject{{"part", arm}, {"channel", "rotation"}, {"frame", 6}, {"value", value}}}}}};
    };
    // The analysis is on the panel before the first proposal, and its questions open it.
    const auto lines = [&](const char* name) {
        QStringList texts;
        for (const auto* label : panel.findChildren<QLabel*>(QString::fromLatin1(name))) texts.append(label->text());
        return texts;
    };
    const auto* heading = panel.findChild<QToolButton*>("dynamo.agent.analysis.toggle");
    const auto* report = panel.findChild<QWidget*>("dynamo.agent.analysis");
    if (!heading->isHidden() || !report->isHidden()) return __LINE__;
    panel.hide();
    if (!analyze(walk, {"Is this a <b>calm</b> walk?"}) || panel.isHidden() || report->isHidden() || heading->text() != "Analysis: Walk") return __LINE__;
    if (lines("dynamo.agent.analysis.question") != QStringList{"Is this a <b>calm</b> walk?"} ||
        lines("dynamo.agent.analysis.title").size() != 8 || lines("dynamo.agent.analysis.text")[1] != "three quarter, a guess") return __LINE__;
    if (arm.isEmpty() || !analyze(walk) || !lines("dynamo.agent.analysis.question").isEmpty() ||
        lines("dynamo.agent.analysis.text")[1] != "three quarter, from the animator") return __LINE__;
    const auto revision = viewport.own_document().revision();
    auto plan = agent.read("preview_animation", {{"clip", walk}, {"steps", keys(40)}});
    if (agent.failed || !panel.proposals().items().empty()) return __LINE__;
    const auto offered = agent.read("propose_plan", {{"plan", plan["plan"]}, {"title", "Swing\nthe arm"}});
    if (agent.failed || panel.proposals().items().size() != 1 || viewport.own_document().revision() != revision) return __LINE__;
    const auto& request = panel.proposals().items().front().request;
    if (request.title != "Swing the arm" || request.source != "Test agent" || request.details.empty()) return __LINE__;
    if (agent.call("propose_plan", {{"plan", plan["plan"]}, {"title", "Again"}}); !agent.failed) return __LINE__;
    const auto state = [&](int index) {
        return agent.read("read_proposals")["proposals"].toArray().at(index).toObject()["state"].toString();
    };
    if (state(0) != "waiting") return __LINE__;
    // The agent keeps reading the project itself while its proposal is previewed.
    if (!panel.preview(static_cast<ProposalId>(offered["proposal"].toInteger()))) return __LINE__;
    if (agent.call("read_clip", {{"clip", walk}}).contains("40.0") || agent.failed) return __LINE__;
    if (!panel.apply(panel.previewed()) || state(0) != "applied" || viewport.document().undo_description() != "Swing the arm") return __LINE__;
    if (!agent.call("read_clip", {{"clip", walk}}).contains("40.0") || agent.failed) return __LINE__;

    // An edit of the animator withdraws a plan and makes an open card outdated.
    plan = agent.read("preview_animation", {{"clip", walk}, {"steps", keys(20)}});
    if (agent.failed || (agent.call("propose_plan", {{"plan", plan["plan"]}, {"title", "Swing less"}}), agent.failed)) return __LINE__;
    plan = agent.read("preview_animation", {{"clip", walk}, {"steps", keys(10)}});
    if (agent.failed || !viewport.document().undo()) return __LINE__;
    if (agent.call("propose_plan", {{"plan", plan["plan"]}, {"title", "Late"}}); !agent.failed || state(1) != "outdated") return __LINE__;
    panel.discard(panel.proposals().items().front().id);
    if (state(1) != "discarded") return __LINE__;

    // A new clip is analyzed once, and its first correction needs no other analysis.
    if (!analyze("Wave")) return __LINE__;
    plan = agent.read("preview_animation", {{"new_clip", QJsonObject{{"name", "Wave"}, {"rig", rig["rig"]}, {"frames", 12}}}, {"steps", keys(15)}});
    if (agent.failed || (agent.call("propose_plan", {{"plan", plan["plan"]}, {"title", "Add a wave"}}), agent.failed)) return __LINE__;
    const auto made = panel.apply(panel.proposals().items().front().id);
    if (!made) return __LINE__;
    const auto wave = QString::fromStdString(id_string(made->created_objects.at(0)));
    if (agent.call("preview_animation", {{"clip", wave}, {"steps", keys(25)}}); agent.failed) return __LINE__;

    // Another project needs another permission.
    if (!viewport.open_project(path)) return __LINE__;
    panel.sync();
    if (!heading->isHidden() || !report->isHidden() || !lines("dynamo.agent.analysis.text").isEmpty()) return __LINE__;
    if (!agent.call("read_rig").contains("not allowed") || !agent.failed || !button("dynamo.agent.refuse")) return __LINE__;
    button("dynamo.agent.refuse")->click();
    if (!agent.call("read_rig").contains("refused") || !agent.failed || !panel.link().clients().empty()) return __LINE__;
    // Off ends the connection. On starts with a new question.
    panel.allow_connections(false, place);
    if (!agent.call("read_rig").contains("does not allow agents") || !agent.failed) return __LINE__;
    panel.allow_connections(true, place);
    if (!agent.call("read_rig").contains("not allowed") || panel.link().clients().size() != 1) return __LINE__;
    panel.allow_connections(false, place);
    return std::filesystem::is_empty(place) ? 0 : __LINE__;
}

} // namespace

int run_agent_panel_smoke() {
    const auto fail = [](int line) {
        qCritical() << "Agent panel smoke failed at line" << line;
        return 1;
    };
    QTemporaryDir files;
    if (!files.isValid()) return fail(__LINE__);
    QMainWindow window;
    // The window owns the viewport here, because no container widget is created without a visible window.
    auto* viewport = new Viewport([](QSize) {}, [] {}, false, {});
    input::ActionRegistry actions;
    viewport->new_project();
    const auto made = viewport->document().execute(std::vector<ProjectCommand>{
        CreateObject{"Rig", {}, {}, {}, SkeletonDefinition{}},
        CreateObject{"Arm", rig_transaction_ref(0), {}, {}, BoneDefinition{48}},
        CreateObject{"Hand", rig_transaction_ref(1), {{}, {48, 0}}, {}, BoneDefinition{20}}});
    if (!made) return fail(__LINE__);
    const auto rig = made->created_objects[0], arm = made->created_objects[1], hand = made->created_objects[2];
    AnimationDefinition clip{rig, 48'000};
    clip.tracks = {{arm, AnimationChannel::rotation, {{1, 0, 0.0}, {2, 24'000, 0.5}}}};
    clip.last_identity = 2;
    const auto first = viewport->document().execute(CreateObject{"Idle", {}, {}, {}, clip});
    const auto second = viewport->document().execute(CreateObject{"Walk", {}, {}, {}, clip});
    if (!first || !second) return fail(__LINE__);
    const auto walk = second->created_objects[0];
    const auto path = files.filePath("Agent.dynamo");
    if (!viewport->save_project(path)) return fail(__LINE__);

    AnimationPanel animation(window, *viewport, actions);
    viewport->use_animation_panel(animation);
    AgentPanel panel(window, *viewport, animation);
    panel.skills().use_settings(std::make_unique<QSettings>(files.filePath("settings.ini"), QSettings::IniFormat));
    animation.refresh();
    if (!panel.isHidden() || !panel.bar().isHidden()) return fail(__LINE__);
    const auto cards = [&](const char* name) {
        QList<QPushButton*> shown;
        for (auto* button : panel.findChildren<QPushButton*>(QString::fromLatin1(name)))
            if (!button->parentWidget()->isHidden()) shown.append(button);
        return shown;
    };

    // A preview shows other keys on the same clip and frame. The project, its file state and its session stay.
    const auto unchanged = ProjectFormat::encode(viewport->document()).value();
    const auto revision = viewport->document().revision();
    const auto session = viewport->project_session();
    const auto* document = &viewport->document();
    actions.set_mode(input::EditorMode::animate);
    if (!animation.show_clip(walk, 24'000)) return fail(__LINE__);
    viewport->select_object(hand);
    auto wider = clip;
    wider.tracks[0].keys[1].value = 1.0;
    const auto swing = panel.add({"Swing the arm further", "Test", "[]", {UpdateRig{walk, wider}}});
    if (!swing || panel.isHidden() || cards("dynamo.agent.card.apply").size() != 1) return fail(__LINE__);
    viewport->prepare_authoring_frame();
    const auto before = viewport->bone_world(hand);
    if (!panel.preview(*swing) || !viewport->previewing_project() || panel.bar().isHidden()) return fail(__LINE__);
    if (&viewport->document() == document || &viewport->own_document() != document) return fail(__LINE__);
    if (animation.view().clip != walk || animation.view().time != 24'000) return fail(__LINE__);
    if (viewport->selected_object() != hand) return fail(__LINE__);
    viewport->prepare_authoring_frame();
    const auto shown = viewport->bone_world(hand);
    if (!before || !shown || *before == *shown) return fail(__LINE__);
    if (viewport->document().execute(RenameObject{arm, "Lost"}) || viewport->document().undo()) return fail(__LINE__);
    if (viewport->project_dirty() || viewport->project_path() != path) return fail(__LINE__);
    panel.end_preview();
    viewport->prepare_authoring_frame();
    if (viewport->previewing_project() || !panel.bar().isHidden() || &viewport->document() != document ||
        viewport->project_session() != session || viewport->document().revision() != revision ||
        ProjectFormat::encode(viewport->document()).value() != unchanged || viewport->selected_object() != hand ||
        animation.view().clip != walk || animation.view().time != 24'000 || *viewport->bone_world(hand) != *before ||
        panel.proposals().items().size() != 1) return fail(__LINE__);

    // An unkeyed pose waits during the preview.
    const std::array pose{AnimationPreviewValue{arm, AnimationChannel::rotation, 0.75}};
    animation.stage_inspector_values(pose);
    const auto pending = animation.exercise_pending_snapshot();
    if (pending.second.empty()) return fail(__LINE__);
    if (!panel.preview(*swing) || !animation.exercise_pending_snapshot().second.empty()) return fail(__LINE__);
    panel.end_preview();
    if (animation.exercise_pending_snapshot() != pending) return fail(__LINE__);

    // Saving ends the preview and writes the project without the proposal.
    if (!panel.preview(*swing) || !viewport->save_project(path) || viewport->previewing_project() ||
        panel.previewed() || !panel.bar().isHidden()) return fail(__LINE__);
    const auto saved = ProjectFormat::load(std::filesystem::path(path.toStdString()));
    if (!saved || std::get<AnimationDefinition>((*saved)->object(walk)->rig) != clip) return fail(__LINE__);

    // Apply from the bar is one named step, and Undo restores the clip.
    const auto stale = panel.add({"Rename the hand", "Test", {}, {RenameObject{hand, "Palm"}}});
    if (!stale || !panel.preview(*swing)) return fail(__LINE__);
    const auto history = viewport->own_document().history_usage().undo_entries;
    panel.bar().findChild<QPushButton*>("dynamo.proposal.apply")->click();
    if (viewport->previewing_project() || viewport->document().history_usage().undo_entries != history + 1 ||
        viewport->document().undo_description() != "Swing the arm further" || animation.view().clip != walk ||
        animation.view().time != 24'000 ||
        std::get<AnimationDefinition>(viewport->document().object(walk)->rig).tracks != wider.tracks) return fail(__LINE__);

    // The other proposal is stale now. Its card says so and refuses.
    const auto stale_apply = cards("dynamo.agent.card.apply");
    if (stale_apply.size() != 1 || stale_apply.front()->isEnabled() || panel.preview(*stale) || panel.apply(*stale) ||
        viewport->document().object(hand)->name != "Hand") return fail(__LINE__);
    if (!viewport->document().undo() ||
        std::get<AnimationDefinition>(viewport->document().object(walk)->rig).tracks != clip.tracks) return fail(__LINE__);
    cards("dynamo.agent.card.discard").front()->click();
    if (!panel.proposals().items().empty() || !cards("dynamo.agent.card.apply").empty()) return fail(__LINE__);

    // A new clip opens in the preview and stays open after Apply, although it gets another ID.
    const auto jump = panel.add({"Add a jump and drop the idle", "Test", {},
        {CreateObject{"Jump", {}, {}, {}, clip}, DeleteObject{first->created_objects[0]}}});
    if (!jump) return fail(__LINE__);
    const auto* warning = panel.findChild<QLabel*>("dynamo.agent.card.deletes");
    if (!warning || warning->text() != "Deletes: Idle") return fail(__LINE__);
    if (!panel.preview(*jump)) return fail(__LINE__);
    const auto draft = viewport->document().object(animation.view().clip);
    if (!draft || draft->name != "Jump") return fail(__LINE__);
    const auto applied = panel.apply(*jump);
    if (!applied || animation.view().clip != applied->created_objects.at(0) ||
        viewport->document().object(first->created_objects[0])) return fail(__LINE__);

#ifdef FOUNDATION_PYTHON
    // A script only adds a proposal. Running it again replaces that one, and its Apply writes the same proposal.
    editor::PythonConsole console(*viewport, panel, nullptr);
    auto* script = console.findChild<QPlainTextEdit*>("python.script");
    auto* run = console.findChild<QPushButton*>("python.run");
    auto* write = console.findChild<QPushButton*>("python.apply");
    const auto scripted = viewport->document().revision();
    script->setPlainText("# Add a marker\nsubmit([{'type':'create','name':'Marker'}])");
    run->click();
    run->click();
    if (viewport->document().revision() != scripted || panel.proposals().items().size() != 1 || !write->isEnabled() ||
        panel.proposals().items().front().request.title != "Add a marker") return fail(__LINE__);
    write->click();
    if (viewport->document().revision() != scripted + 1 || viewport->document().undo_description() != "Add a marker" ||
        !panel.proposals().items().empty() || write->isEnabled()) return fail(__LINE__);
#endif

    // Another project closes the preview and its proposals.
    const auto last = panel.add({"Rename the hand", "Test", {}, {RenameObject{hand, "Palm"}}});
    if (!last || !panel.preview(*last)) return fail(__LINE__);
    if (!viewport->open_project(path) || viewport->previewing_project() || !panel.bar().isHidden()) return fail(__LINE__);
    panel.sync();
    if (!panel.proposals().items().empty()) return fail(__LINE__);
#ifndef _WIN32
    Agent agent(files.filePath("agents"), "Test agent");
    if (const auto line = exercise_connection(*viewport, panel, files.filePath("agents"), path, agent)) {
        qCritical().noquote() << "Last answer of the agent host:" << agent.last_text;
        return fail(line);
    }
#endif
    qInfo("Proposal preview, Apply, Discard, stale state and one Undo step verified without a window");
    return 0;
}

} // namespace foundation

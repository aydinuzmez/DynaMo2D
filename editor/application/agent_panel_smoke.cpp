#include "agent_panel.hpp"

#include "../viewport/viewport.hpp"
#include "animation_panel.hpp"
#include "foundation/project_format.hpp"
#ifdef FOUNDATION_PYTHON
#include "python_console.hpp"
#endif

#include <QCoreApplication>
#include <QDebug>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QPushButton>
#include <QTemporaryDir>

namespace foundation {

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
    qInfo("Proposal preview, Apply, Discard, stale state and one Undo step verified without a window");
    return 0;
}

} // namespace foundation

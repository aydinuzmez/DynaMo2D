#pragma once

#include "../viewport/viewport.hpp"
#include "agent_panel.hpp"
#include "python_script.hpp"

#include <QDialog>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace foundation::editor {

/// The first line of a script names its proposal when it is a comment.
[[nodiscard]] inline std::string script_title(const QString& script) {
    const auto line = script.trimmed().section('\n', 0, 0).trimmed();
    auto title = line.startsWith('#') ? line.mid(1).trimmed() : QString{};
    if (title.isEmpty()) title = QStringLiteral("Run a Python script");
    while (title.toUtf8().size() > static_cast<qsizetype>(ProposalList::max_title)) title.chop(1);
    return title.toStdString();
}

/// Runs a script on a private copy. Its commands become a proposal in the Agent panel, which Apply writes.
class PythonConsole final : public QWidget {
public:
    PythonConsole(Viewport& viewport, AgentPanel& agent, QWidget* parent) : QWidget(parent) {
        auto* layout = new QVBoxLayout(this);
        auto* notice = new QLabel(
            "Run only code you trust. Python runs with the editor's operating-system permissions.", this);
        notice->setWordWrap(true);
        layout->addWidget(notice);
        auto* script = new QPlainTextEdit(this);
        auto* output = new QPlainTextEdit(this);
        script->setObjectName("python.script");
        output->setObjectName("python.history");
        script->setAccessibleName("Python script");
        output->setAccessibleName("Python output and command history");
        output->setReadOnly(true);
        output->setMaximumBlockCount(2000);
        script->setPlaceholderText("# The first comment names the proposal\nprint(snapshot)\n# submit([...]) queues project commands for review");
        layout->addWidget(script);
        layout->addWidget(output);
        auto* buttons = new QHBoxLayout;
        auto* run = new QPushButton("Run and Preview", this);
        auto* apply = new QPushButton("Apply Changes", this);
        run->setObjectName("python.run");
        apply->setObjectName("python.apply");
        apply->setEnabled(false);
        buttons->addWidget(run);
        buttons->addWidget(apply);
        buttons->addStretch();
        layout->addLayout(buttons);
        connect(script, &QPlainTextEdit::textChanged, this, [this, apply] {
            proposal_ = {};
            apply->setEnabled(false);
        });
        connect(run, &QPushButton::clicked, this, [this, &viewport, &agent, script, output, apply] {
            // Running again replaces the proposal of the same script.
            agent.discard(std::exchange(proposal_, {}));
            const auto text = script->toPlainText();
            const auto plan = prepare_python_script(viewport.own_document(), text.toStdString());
            output->appendPlainText(">>> " + text);
            output->appendPlainText(QString::fromStdString(plan.output));
            if (plan.ok) output->appendPlainText(QString::fromStdString(plan.commands));
            if (plan.ok && !plan.commands.empty() && plan.commands != "[]") {
                auto commands = python_script_commands(plan);
                const auto added = commands
                    ? agent.add({script_title(text), "Python", plan.commands, std::move(*commands)})
                    : ProjectResult<ProposalId>{std::unexpected(commands.error())};
                if (added) proposal_ = *added;
                else output->appendPlainText(QString::fromStdString(added.error().detail));
            }
            apply->setEnabled(proposal_ != ProposalId{});
        });
        connect(apply, &QPushButton::clicked, this, [this, &agent, output, apply] {
            const auto result = agent.apply(std::exchange(proposal_, {}));
            output->appendPlainText(result ? QStringLiteral("Changes applied.")
                                          : QString::fromStdString(result.error().detail));
            apply->setEnabled(false);
        });
    }

private:
    ProposalId proposal_{};
};

inline void show_python_console(QWidget& owner, Viewport& viewport, AgentPanel& agent) {
    QDialog dialog(&owner);
    dialog.setObjectName("python.console");
    dialog.setWindowTitle("Python Console");
    QVBoxLayout layout(&dialog);
    layout.addWidget(new PythonConsole(viewport, agent, &dialog));
    dialog.resize(680, 480);
    dialog.exec();
}

} // namespace foundation::editor

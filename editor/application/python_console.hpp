#pragma once

#include "../viewport/viewport.hpp"
#include "python_script.hpp"

#include <QDialog>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace foundation::editor {

class PythonConsole final : public QWidget {
public:
    PythonConsole(Viewport& viewport, QWidget* parent) : QWidget(parent) {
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
        script->setPlaceholderText("print(snapshot)\n# submit([...]) queues project commands for review");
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
            plan_.reset();
            apply->setEnabled(false);
        });
        connect(run, &QPushButton::clicked, this, [this, &viewport, script, output, apply] {
            session_ = viewport.project_session();
            plan_ = prepare_python_script(viewport.document(), script->toPlainText().toStdString());
            output->appendPlainText(">>> " + script->toPlainText());
            output->appendPlainText(QString::fromStdString(plan_->output));
            if (plan_->ok) output->appendPlainText(QString::fromStdString(plan_->commands));
            apply->setEnabled(plan_->ok && !plan_->commands.empty() && plan_->commands != "[]");
        });
        connect(apply, &QPushButton::clicked, this, [this, &viewport, output, apply] {
            if (!plan_ || session_ != viewport.project_session()) {
                output->appendPlainText("The document changed. Run and review the script again.");
            } else {
                const auto result = apply_python_script(viewport.document(), *plan_);
                output->appendPlainText(result ? QStringLiteral("Changes applied.")
                                              : QString::fromStdString(result.error().detail));
            }
            plan_.reset();
            apply->setEnabled(false);
        });
    }

private:
    std::optional<PythonScriptPlan> plan_;
    std::uint64_t session_{};
};

inline void show_python_console(QWidget& owner, Viewport& viewport) {
    QDialog dialog(&owner);
    dialog.setObjectName("python.console");
    dialog.setWindowTitle("Python Console");
    QVBoxLayout layout(&dialog);
    layout.addWidget(new PythonConsole(viewport, &dialog));
    dialog.resize(680, 480);
    dialog.exec();
}

} // namespace foundation::editor

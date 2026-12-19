#pragma once

#include "../viewport/viewport.hpp"
#include "python_script.hpp"

#include <QDialog>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace foundation::editor {

inline void show_python_console(QWidget& owner, Viewport& viewport) {
    QDialog dialog(&owner);
    dialog.setObjectName("python.console");
    dialog.setWindowTitle("Python Console");
    QVBoxLayout layout(&dialog);
    QLabel notice("Run only code you trust. Python runs with the editor's operating-system permissions.", &dialog);
    notice.setWordWrap(true);
    layout.addWidget(&notice);
    QPlainTextEdit script(&dialog), output(&dialog);
    script.setObjectName("python.script");
    output.setObjectName("python.history");
    script.setAccessibleName("Python script");
    output.setAccessibleName("Python output and command history");
    output.setReadOnly(true);
    output.setMaximumBlockCount(2000);
    script.setPlaceholderText("print(snapshot)\n# submit([...]) queues project commands for review");
    layout.addWidget(&script);
    layout.addWidget(&output);
    QPushButton run("Run and Preview", &dialog), apply("Apply Changes", &dialog);
    run.setObjectName("python.run");
    apply.setObjectName("python.apply");
    apply.setEnabled(false);
    layout.addWidget(&run);
    layout.addWidget(&apply);
    std::optional<PythonScriptPlan> plan;
    std::uint64_t session{};
    QObject::connect(&script, &QPlainTextEdit::textChanged, &dialog, [&] {
        plan.reset();
        apply.setEnabled(false);
    });
    QObject::connect(&run, &QPushButton::clicked, &dialog, [&] {
        session = viewport.project_session();
        plan = prepare_python_script(viewport.document(), script.toPlainText().toStdString());
        output.appendPlainText(">>> " + script.toPlainText());
        output.appendPlainText(QString::fromStdString(plan->output));
        if (plan->ok) output.appendPlainText(QString::fromStdString(plan->commands));
        apply.setEnabled(plan->ok && !plan->commands.empty() && plan->commands != "[]");
    });
    QObject::connect(&apply, &QPushButton::clicked, &dialog, [&] {
        if (!plan || session != viewport.project_session()) {
            output.appendPlainText("The document changed. Run and review the script again.");
        } else {
            const auto result = apply_python_script(viewport.document(), *plan);
            output.appendPlainText(result ? QStringLiteral("Changes applied.") : QString::fromStdString(result.error().detail));
        }
        plan.reset();
        apply.setEnabled(false);
    });
    dialog.resize(680, 480);
    dialog.exec();
}

} // namespace foundation::editor

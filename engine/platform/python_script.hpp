#pragma once

#include "foundation/project.hpp"

namespace foundation {

struct PythonScriptPlan {
    bool ok{};
    EditContext context;
    std::string commands;
    std::string output;
};

/// Run an explicitly trusted script and validate its staged commands on a private snapshot.
[[nodiscard]] PythonScriptPlan prepare_python_script(const Project&, std::string_view script);

/// Commit the exact reviewed plan at its captured document revision.
[[nodiscard]] ProjectResult<EditReceipt> apply_python_script(Project&, const PythonScriptPlan&);

} // namespace foundation

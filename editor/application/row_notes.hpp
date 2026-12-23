#pragma once

#include <algorithm>
#include <cstddef>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace foundation::ui {

/// The parents of a hierarchy row from the root of its rig down, without the row itself.
using RowPath = std::vector<std::string_view>;

/// Short notes that tell rows with the same name apart. The words come from the parents where the paths split first, and
/// only words that the other rows lack are used, so "Hand" below "Upper Arm Back" gets "Back" and "Hand" below "Upper Arm"
/// gets nothing. Rows that no parent name tells apart stay without a note.
inline std::vector<std::string> duplicate_row_notes(std::span<const RowPath> paths) {
    std::vector<std::string> notes(paths.size());
    const auto words = [](std::string_view name) {
        std::vector<std::string_view> result;
        while (!name.empty()) {
            const auto end = std::min(name.find_first_of(" _-."), name.size());
            if (end) result.push_back(name.substr(0, end));
            name.remove_prefix(std::min(end + 1, name.size()));
        }
        return result;
    };
    const auto split = [&](const auto& self, const std::vector<std::size_t>& rows, std::size_t depth) -> void {
        if (rows.size() < 2) return;
        std::map<std::string_view, std::vector<std::size_t>> groups;
        bool deeper = false;
        for (const auto row : rows) {
            deeper |= depth < paths[row].size();
            groups[depth < paths[row].size() ? paths[row][depth] : std::string_view{}].push_back(row);
        }
        if (!deeper) return;
        if (groups.size() > 1) {
            std::map<std::string_view, std::size_t> uses;
            for (const auto& [parent, members] : groups) {
                auto unique = words(parent);
                std::ranges::sort(unique);
                unique.erase(std::unique(unique.begin(), unique.end()), unique.end());
                for (const auto word : unique) ++uses[word];
            }
            std::vector<std::string> labels;
            for (const auto& [parent, members] : groups) {
                std::string label;
                for (const auto word : words(parent))
                    if (uses[word] < groups.size()) label += (label.empty() ? "" : " ") + std::string(word);
                labels.push_back(std::move(label));
            }
            // Two groups with the same words, such as "A B" and "B A", need their whole names.
            std::size_t at = 0;
            for (const auto& [parent, members] : groups) {
                const auto label = std::ranges::count(labels, labels[at]) > 1 ? std::string(parent) : labels[at];
                ++at;
                for (const auto row : members)
                    if (!label.empty()) notes[row] += (notes[row].empty() ? "" : " ") + label;
            }
        }
        for (const auto& [parent, members] : groups) self(self, members, depth + 1);
    };
    std::vector<std::size_t> all(paths.size());
    for (std::size_t i = 0; i < all.size(); ++i) all[i] = i;
    split(split, all, 0);
    return notes;
}

} // namespace foundation::ui
